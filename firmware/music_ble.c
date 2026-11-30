#include "music_ble.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "os/os_mbuf.h"

enum phase { INACTIVE, SCANNING, CONNECTING, SECURING, SERVICES, CHARACTERISTICS,
             READY, READING, WRITING, DISCONNECTING };

typedef struct {
    size_t length;
    uint8_t bytes[MUSIC_LINK_MAX_FRAME];
} frame_t;

static struct {
    struct ble_npl_callout timer;
    QueueHandle_t frames;
    QueueHandle_t requests;
    QueueHandle_t enabled;
    ble_uuid_any_t service_uuid, state_uuid, command_uuid;
    enum phase phase;
    uint16_t conn, start, end, state, command;
    uint8_t address_type;
    bool active, refresh;
    unsigned retry_ticks;
    frame_t frame;
} client;

static int gap_event(struct ble_gap_event *event, void *arg);

static void clear_connection(void)
{
    client.conn = BLE_HS_CONN_HANDLE_NONE;
    client.start = client.end = client.state = client.command = 0;
    client.phase = INACTIVE;
    client.retry_ticks = 4;
    client.refresh = false;
    client.frame.length = 0;
    xQueueReset(client.requests);
    xQueueOverwrite(client.frames, &client.frame);
}

static void disconnect(void)
{
    client.frame.length = 0;
    xQueueOverwrite(client.frames, &client.frame);
    xQueueReset(client.requests);
    if (client.conn == BLE_HS_CONN_HANDLE_NONE ||
        ble_gap_terminate(client.conn, BLE_ERR_REM_USER_CONN_TERM) == BLE_HS_ENOTCONN) {
        clear_connection();
    } else {
        client.phase = DISCONNECTING;
    }
}

static int read_result(uint16_t conn, const struct ble_gatt_error *error,
                       struct ble_gatt_attr *attr, void *arg)
{
    (void)arg;
    if (conn != client.conn || client.phase != READING) return BLE_HS_EDONE;
    if (error->status == 0 && attr && attr->om) {
        size_t length = OS_MBUF_PKTLEN(attr->om);
        if (attr->offset == client.frame.length &&
            length <= sizeof(client.frame.bytes) - client.frame.length &&
            os_mbuf_copydata(attr->om, 0, length, client.frame.bytes + client.frame.length) == 0) {
            client.frame.length += length;
            return 0;
        }
        disconnect();
        return BLE_HS_EDONE;
    }
    if (error->status == BLE_HS_EDONE || error->status == BLE_HS_ATT_ERR(BLE_ATT_ERR_READ_NOT_PERMITTED)) {
        if (error->status != BLE_HS_EDONE) client.frame.length = 0;
        xQueueOverwrite(client.frames, &client.frame);
        client.phase = READY;
        client.retry_ticks = 3;
    } else {
        disconnect();
    }
    return 0;
}

static int write_result(uint16_t conn, const struct ble_gatt_error *error,
                        struct ble_gatt_attr *attr, void *arg)
{
    (void)attr;
    (void)arg;
    if (conn != client.conn || client.phase != WRITING) return BLE_HS_EDONE;
    if (error->status == BLE_HS_ENOTCONN || error->status == BLE_HS_ETIMEOUT) {
        disconnect();
    } else {
        client.phase = READY;
        client.refresh = true;
    }
    return 0;
}

static int characteristic_result(uint16_t conn, const struct ble_gatt_error *error,
                                 const struct ble_gatt_chr *characteristic, void *arg)
{
    (void)arg;
    if (conn != client.conn || client.phase != CHARACTERISTICS) return BLE_HS_EDONE;
    if (error->status == 0 && characteristic) {
        if (ble_uuid_cmp(&characteristic->uuid.u, &client.state_uuid.u) == 0 &&
            (characteristic->properties & BLE_GATT_CHR_PROP_READ)) client.state = characteristic->val_handle;
        if (ble_uuid_cmp(&characteristic->uuid.u, &client.command_uuid.u) == 0 &&
            (characteristic->properties & BLE_GATT_CHR_PROP_WRITE)) client.command = characteristic->val_handle;
    } else if (error->status == BLE_HS_EDONE && client.state && client.command) {
        client.phase = READY;
        client.refresh = true;
        client.retry_ticks = 0;
    } else {
        disconnect();
    }
    return 0;
}

static int service_result(uint16_t conn, const struct ble_gatt_error *error,
                          const struct ble_gatt_svc *service, void *arg)
{
    (void)arg;
    if (conn != client.conn || client.phase != SERVICES) return BLE_HS_EDONE;
    if (error->status == 0 && service) {
        client.start = service->start_handle;
        client.end = service->end_handle;
    } else if (error->status == BLE_HS_EDONE && client.start && client.end >= client.start) {
        client.phase = CHARACTERISTICS;
        if (ble_gattc_disc_all_chrs(conn, client.start, client.end, characteristic_result, NULL)) disconnect();
    } else {
        disconnect();
    }
    return 0;
}

static void discover(uint16_t conn)
{
    client.phase = SERVICES;
    if (ble_gattc_disc_svc_by_uuid(conn, &client.service_uuid.u, service_result, NULL)) disconnect();
}

static bool encrypted(uint16_t conn)
{
    struct ble_gap_conn_desc desc;
    return ble_gap_conn_find(conn, &desc) == 0 && desc.sec_state.encrypted;
}

static bool advert_matches(const struct ble_gap_disc_desc *advert)
{
    struct ble_hs_adv_fields fields;
    if (advert->event_type != BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
        ble_hs_adv_parse_fields(&fields, advert->data, advert->length_data)) return false;
    for (unsigned index = 0; index < fields.num_uuids128; ++index) {
        if (ble_uuid_cmp(&fields.uuids128[index].u, &client.service_uuid.u) == 0) return true;
    }
    return false;
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
        case BLE_GAP_EVENT_DISC:
            if (client.phase == SCANNING && advert_matches(&event->disc) && ble_gap_disc_cancel() == 0) {
                client.phase = CONNECTING;
                if (ble_gap_connect(client.address_type, &event->disc.addr, 8000, NULL, gap_event, NULL)) {
                    clear_connection();
                }
            }
            break;
        case BLE_GAP_EVENT_DISC_COMPLETE:
            if (client.phase == SCANNING) clear_connection();
            break;
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status) {
                clear_connection();
            } else {
                client.conn = event->connect.conn_handle;
                if (!client.active) {
                    disconnect();
                } else if (encrypted(client.conn)) {
                    discover(client.conn);
                } else {
                    client.phase = SECURING;
                    int status = ble_gap_security_initiate(client.conn);
                    if (status && status != BLE_HS_EALREADY) disconnect();
                }
            }
            break;
        case BLE_GAP_EVENT_ENC_CHANGE:
            if (client.phase == SECURING && client.conn == event->enc_change.conn_handle) {
                if (!event->enc_change.status && encrypted(client.conn)) discover(client.conn);
                else disconnect();
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            if (event->disconnect.conn.conn_handle == client.conn) clear_connection();
            break;
        default:
            break;
    }
    return 0;
}

static void step(void)
{
    bool enabled;
    if (xQueueReceive(client.enabled, &enabled, 0) == pdTRUE) client.active = enabled;
    if (!ble_hs_synced()) {
        if (client.phase != INACTIVE) clear_connection();
        return;
    }
    if (!client.active) {
        if (client.phase == SCANNING && ble_gap_disc_cancel() == 0) clear_connection();
        else if (client.phase == CONNECTING) ble_gap_conn_cancel();
        else if (client.conn != BLE_HS_CONN_HANDLE_NONE && client.phase != DISCONNECTING) disconnect();
        return;
    }
    if (client.retry_ticks) --client.retry_ticks;
    if (client.phase == INACTIVE && !client.retry_ticks) {
        struct ble_gap_disc_params params = {
            .itvl = 160,
            .window = 48,
            .passive = 1,
            .filter_duplicates = 1,
        };
        if (!ble_hs_util_ensure_addr(0) && !ble_hs_id_infer_auto(0, &client.address_type)) {
            client.phase = SCANNING;
            if (ble_gap_disc(client.address_type, 4000, &params, gap_event, NULL)) clear_connection();
        } else {
            client.retry_ticks = 4;
        }
    } else if (client.phase == READY) {
        uint8_t command;
        if (xQueueReceive(client.requests, &command, 0) == pdTRUE) {
            client.phase = WRITING;
            if (ble_gattc_write_flat(client.conn, client.command, &command, sizeof(command), write_result, NULL)) {
                disconnect();
            }
        } else if (client.refresh || !client.retry_ticks) {
            client.frame.length = 0;
            client.refresh = false;
            client.phase = READING;
            if (ble_gattc_read_long(client.conn, client.state, 0, read_result, NULL)) disconnect();
        }
    }
}

static void tick(struct ble_npl_event *event)
{
    (void)event;
    step();
    ble_npl_callout_reset(&client.timer, ble_npl_time_ms_to_ticks32(250));
}

bool music_ble_init(void)
{
    if (client.frames) return true;
    if (ble_uuid_from_str(&client.service_uuid, MUSIC_LINK_SERVICE_UUID) ||
        ble_uuid_from_str(&client.state_uuid, MUSIC_LINK_STATE_UUID) ||
        ble_uuid_from_str(&client.command_uuid, MUSIC_LINK_COMMAND_UUID)) return false;
    client.frames = xQueueCreate(1, sizeof(frame_t));
    client.requests = xQueueCreate(3, sizeof(uint8_t));
    client.enabled = xQueueCreate(1, sizeof(bool));
    if (client.frames && client.requests && client.enabled) {
        client.conn = BLE_HS_CONN_HANDLE_NONE;
        if (ble_npl_callout_init(&client.timer, nimble_port_get_dflt_eventq(), tick, NULL) == 0 &&
            ble_npl_callout_reset(&client.timer, ble_npl_time_ms_to_ticks32(250)) == 0) return true;
    }
    if (client.frames) vQueueDelete(client.frames);
    if (client.requests) vQueueDelete(client.requests);
    if (client.enabled) vQueueDelete(client.enabled);
    client.frames = client.requests = client.enabled = NULL;
    return false;
}

void music_ble_set_active(bool active)
{
    if (client.enabled) xQueueOverwrite(client.enabled, &active);
}

bool music_ble_write(void *context, uint8_t command)
{
    (void)context;
    return client.requests && xQueueSend(client.requests, &command, 0) == pdTRUE;
}

void music_ble_update_page(music_link_t *link)
{
    frame_t frame;
    if (!client.frames || xQueueReceive(client.frames, &frame, 0) != pdTRUE) return;
    if (frame.length) music_link_receive(link, frame.bytes, frame.length);
    else music_link_disconnected(link);
}
