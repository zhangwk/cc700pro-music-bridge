#include "music_bluedroid.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

/* UUIDs in Bluetooth byte order. Only the first byte differs. */
#define MUSIC_UUID(id) { .len = ESP_UUID_LEN_128, \
    .uuid.uuid128 = { (id), 0xca, 0x75, 0x21, 0x23, 0x6d, 0x89, 0x9b, \
                     0x5e, 0x4c, 0xfd, 0x24, 0xb0, 0x1a, 0x6d, 0x9d } }

static const esp_bt_uuid_t service_uuid = MUSIC_UUID(1);
static const esp_bt_uuid_t state_uuid = MUSIC_UUID(2);
static const esp_bt_uuid_t command_uuid = MUSIC_UUID(3);

enum phase { IDLE, OPENING, DISCOVERING, SEARCHING, READY, READING, WRITING, CLOSING, WAIT_CLOSE };

typedef struct {
    SemaphoreHandle_t lock;
    esp_gatt_if_t interface;
    enum phase phase;
    bool app_requested, active, has_connection, cache_ready, update_pending, state_available;
    uint16_t app_id, conn, cache_conn, start, end, state, command;
    TickType_t since, delay;
    uint8_t pending_command;
    esp_bd_addr_t peer;
    size_t frame_length;
    uint8_t frame[MUSIC_LINK_MAX_FRAME];
#ifdef CC700_INCOMING_LINK
    esp_bd_addr_t incoming;
    uint8_t incoming_type;
    bool incoming_present, incoming_tried;
#endif
#ifdef CC700_TRACE_BLUETOOTH
    volatile uint32_t trace_count;
    volatile uint32_t trace[32];
#endif
} music_client_t;

#ifdef CC700_STOCK_BLUEDROID
/* The pinned image appends this storage to its boot-time ride registry
 * allocation. The registry is zeroed before publishing its address. */
extern void *stock_dynamic_registry;
enum { STOCK_REGISTRY_BYTES = 560, MUSIC_STORAGE_BYTES = 496 };
_Static_assert(sizeof(music_client_t) <= MUSIC_STORAGE_BYTES, "Music client storage exceeds allocation");
#define client (*(music_client_t *)((uint8_t *)stock_dynamic_registry + STOCK_REGISTRY_BYTES))
static bool storage_available(void) { return stock_dynamic_registry != NULL; }
extern uint32_t stock_uptime_ms(void);
static uint32_t now(void) { return stock_uptime_ms(); }
static uint32_t duration(unsigned milliseconds) { return milliseconds; }
#else
static music_client_t client;
static bool storage_available(void) { return true; }
static TickType_t now(void) { return xTaskGetTickCount(); }
static TickType_t duration(unsigned milliseconds) { return pdMS_TO_TICKS(milliseconds); }
#endif

#ifdef CC700_TRACE_BLUETOOTH
static void trace_event(unsigned event, unsigned status)
{
    uint32_t index = client.trace_count;
    client.trace[index % 32] = (status << 16) | ((unsigned)client.phase << 8) | event;
    client.trace_count = index + 1;
}
#else
#define trace_event(event, status) ((void)0)
#endif

static bool client_initialized(void)
{
    return storage_available() && __atomic_load_n(&client.lock, __ATOMIC_ACQUIRE) != NULL;
}

static void schedule(enum phase phase, unsigned milliseconds)
{
    client.phase = phase;
    client.since = now();
    client.delay = duration(milliseconds);
}

static void invalidate_page(void)
{
    client.pending_command = 0;
    client.state_available = false;
    client.frame_length = 0;
    client.update_pending = true;
}

static void reset_connection(void)
{
    client.has_connection = false;
    client.cache_ready = false;
    client.start = client.end = client.state = client.command = 0;
    invalidate_page();
    schedule(IDLE, 1000);
}

#ifdef CC700_INCOMING_LINK
void music_bluedroid_observe_link(esp_gattc_cb_event_t event,
                                  const esp_ble_gattc_cb_param_t *data)
{
    if (!data || (event != ESP_GATTC_CONNECT_EVT && event != ESP_GATTC_DISCONNECT_EVT) ||
        !client_initialized()) return;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    if (event == ESP_GATTC_CONNECT_EVT && data->connect.link_role == 1 &&
        data->connect.ble_addr_type <= BLE_ADDR_TYPE_RPA_RANDOM &&
        (!client.incoming_present || memcmp(client.incoming, data->connect.remote_bda, sizeof(client.incoming)))) {
        memcpy(client.incoming, data->connect.remote_bda, sizeof(client.incoming));
        client.incoming_type = data->connect.ble_addr_type;
        client.incoming_present = true;
        client.incoming_tried = false;
        trace_event(0xfb, client.incoming_type);
    } else if (event == ESP_GATTC_DISCONNECT_EVT && client.incoming_present &&
               !memcmp(client.incoming, data->disconnect.remote_bda, sizeof(client.incoming))) {
        client.incoming_present = false;
        trace_event(0xfa, data->disconnect.reason);
    }
    xSemaphoreGive(client.lock);
}
#endif

static void close_connection(void)
{
    invalidate_page();
    /* Close this app's virtual GATT connection only. The host may also use
     * the physical connection for other services. */
    if (esp_ble_gattc_close(client.interface, client.conn) == ESP_OK)
        schedule(WAIT_CLOSE, 12000);
    else
        schedule(CLOSING, 2000);
}

static bool has_service(const uint8_t *data, size_t length)
{
    while (length > 0) {
        size_t size = data[0];
        if (size == 0 || size >= length) return false;
        if (data[1] == 0x06 || data[1] == 0x07) {
            for (size_t offset = 2; offset + ESP_UUID_LEN_128 <= size + 1;
                 offset += ESP_UUID_LEN_128) {
                if (memcmp(data + offset, service_uuid.uuid.uuid128, ESP_UUID_LEN_128) == 0) return true;
            }
        }
        data += size + 1;
        length -= size + 1;
    }
    return false;
}

bool music_ble_init(void)
{
    if (client_initialized()) return true;
    if (!storage_available()) return false;
    SemaphoreHandle_t lock = xSemaphoreCreateMutex();
    if (!lock) return false;
    __atomic_store_n(&client.interface, ESP_GATT_IF_NONE, __ATOMIC_RELAXED);
    __atomic_store_n(&client.lock, lock, __ATOMIC_RELEASE);
    return true;
}

esp_err_t music_bluedroid_register(uint16_t app_id)
{
    if (!music_ble_init()) return ESP_ERR_NO_MEM;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (!client.app_requested) {
        client.app_id = app_id;
        result = esp_ble_gattc_app_register(app_id);
        client.app_requested = result == ESP_OK;
    } else result = ESP_OK;
    xSemaphoreGive(client.lock);
    return result;
}

bool music_bluedroid_offer_peer(esp_bd_addr_t address, esp_ble_addr_type_t address_type,
                               const uint8_t *advertisement, size_t length)
{
    if (!client_initialized() || !advertisement || !has_service(advertisement, length)) return false;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    bool claimed = false;
    if (client.active && client.interface != ESP_GATT_IF_NONE && client.phase == IDLE &&
        now() - client.since >= client.delay) {
        memcpy(client.peer, address, sizeof(client.peer));
        schedule(OPENING, 35000);
        esp_err_t status = esp_ble_gattc_open(client.interface, address, address_type, true);
        trace_event(0xff, status);
        claimed = status == ESP_OK;
        if (!claimed) reset_connection();
    }
    xSemaphoreGive(client.lock);
    return claimed;
}

bool music_bluedroid_needs_scan(void)
{
    if (!client_initialized()) return false;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    const bool needs_scan = client.active && client.interface != ESP_GATT_IF_NONE &&
                            client.phase == IDLE && now() - client.since >= client.delay;
    xSemaphoreGive(client.lock);
    return needs_scan;
}

bool music_bluedroid_owns_peer(const esp_bd_addr_t address)
{
    if (!client_initialized() || !address) return false;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    bool owns = client.active && client.phase != IDLE && client.phase != CLOSING &&
                client.phase != WAIT_CLOSE &&
                memcmp(client.peer, address, sizeof(client.peer)) == 0;
    xSemaphoreGive(client.lock);
    return owns;
}

bool music_bluedroid_owns_interface(esp_gatt_if_t interface)
{
    return interface != ESP_GATT_IF_NONE && client_initialized() &&
           __atomic_load_n(&client.interface, __ATOMIC_RELAXED) == interface;
}

static uint16_t find_characteristic(esp_bt_uuid_t uuid, esp_gatt_char_prop_t property)
{
    esp_gattc_char_elem_t characteristic;
    uint16_t count = 1;
    if (esp_ble_gattc_get_char_by_uuid(client.interface, client.conn, client.start, client.end,
                                      uuid, &characteristic, &count) == ESP_GATT_OK &&
        count == 1 && (characteristic.properties & property)) return characteristic.char_handle;
    return 0;
}

static void discover_service(void)
{
#ifndef CC700_INCOMING_LINK
    if (!client.active) {
        close_connection();
        return;
    }
#endif
    schedule(SEARCHING, 12000);
    esp_bt_uuid_t uuid = service_uuid;
    if (esp_ble_gattc_search_service(client.interface, client.conn, &uuid) != ESP_OK)
        close_connection();
}

void music_bluedroid_gatt_event(esp_gattc_cb_event_t event, esp_gatt_if_t interface,
                               const esp_ble_gattc_cb_param_t *data)
{
    if (!client_initialized() || !data) return;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    if (event == ESP_GATTC_REG_EVT) {
        if (client.app_requested && client.interface == ESP_GATT_IF_NONE && data->reg.app_id == client.app_id) {
            if (data->reg.status == ESP_GATT_OK && interface != ESP_GATT_IF_NONE) {
                __atomic_store_n(&client.interface, interface, __ATOMIC_RELAXED);
                reset_connection();
            } else {
                client.app_requested = false;
            }
        }
        goto done;
    }
    if (interface == ESP_GATT_IF_NONE || interface != client.interface) goto done;
    switch (event) {
        case ESP_GATTC_OPEN_EVT:
            trace_event(event, data->open.status);
            if (memcmp(data->open.remote_bda, client.peer, sizeof(client.peer)) != 0) break;
            if (client.phase != OPENING) {
                if (client.phase == WAIT_CLOSE && !client.has_connection) {
                    if (data->open.status == ESP_GATT_OK) {
                        client.conn = data->open.conn_id;
                        client.has_connection = true;
                        close_connection();
                    } else {
                        reset_connection();
                    }
                }
                break;
            }
            if (data->open.status != ESP_GATT_OK) {
                reset_connection();
                break;
            }
            client.conn = data->open.conn_id;
            client.has_connection = true;
#ifdef CC700_INCOMING_LINK
            discover_service();
#else
            if (!client.active) close_connection();
            else if (client.cache_ready && client.cache_conn == client.conn) discover_service();
            else schedule(DISCOVERING, 12000);
#endif
            break;
        case ESP_GATTC_DIS_SRVC_CMPL_EVT:
            trace_event(event, data->dis_srvc_cmpl.status);
            if (client.phase == OPENING) {
                client.cache_ready = data->dis_srvc_cmpl.status == ESP_GATT_OK;
                client.cache_conn = data->dis_srvc_cmpl.conn_id;
            } else if (client.phase == DISCOVERING && data->dis_srvc_cmpl.conn_id == client.conn) {
                if (data->dis_srvc_cmpl.status == ESP_GATT_OK) discover_service();
                else close_connection();
            }
            break;
        case ESP_GATTC_SEARCH_RES_EVT:
            if (client.phase == SEARCHING && data->search_res.conn_id == client.conn &&
                data->search_res.is_primary && data->search_res.srvc_id.uuid.len == ESP_UUID_LEN_128 &&
                !memcmp(data->search_res.srvc_id.uuid.uuid.uuid128, service_uuid.uuid.uuid128, ESP_UUID_LEN_128)) {
                client.start = data->search_res.start_handle;
                client.end = data->search_res.end_handle;
            }
            break;
        case ESP_GATTC_SEARCH_CMPL_EVT:
            trace_event(event, data->search_cmpl.status);
            if (client.phase != SEARCHING || data->search_cmpl.conn_id != client.conn) break;
            if (data->search_cmpl.status == ESP_GATT_OK && client.start && client.end >= client.start) {
                client.state = find_characteristic(state_uuid, ESP_GATT_CHAR_PROP_BIT_READ);
                client.command = find_characteristic(command_uuid, ESP_GATT_CHAR_PROP_BIT_WRITE);
            }
            if (client.state && client.command) schedule(READY, 0);
            else close_connection();
            break;
        case ESP_GATTC_READ_CHAR_EVT:
            trace_event(event, data->read.status);
            if (client.phase != READING || data->read.conn_id != client.conn || data->read.handle != client.state) break;
            if (client.active && data->read.status == ESP_GATT_OK && data->read.value && data->read.value_len >= 5 &&
                data->read.value_len <= sizeof(client.frame)) {
                if (!client.state_available || client.frame_length != data->read.value_len ||
                    memcmp(client.frame, data->read.value, data->read.value_len) != 0) {
                    client.frame_length = data->read.value_len;
                    memcpy(client.frame, data->read.value, client.frame_length);
                    client.state_available = client.update_pending = true;
                }
            } else {
                invalidate_page();
            }
            schedule(READY, 750);
            break;
        case ESP_GATTC_WRITE_CHAR_EVT:
            trace_event(event, data->write.status);
            if (client.phase == WRITING && data->write.conn_id == client.conn && data->write.handle == client.command) {
                schedule(READY, 0);
            }
            break;
        case ESP_GATTC_CLOSE_EVT:
            trace_event(event, data->close.status);
            if (client.has_connection && data->close.conn_id == client.conn) {
                if (data->close.status == ESP_GATT_OK) reset_connection();
                else schedule(CLOSING, 2000);
            }
            break;
        case ESP_GATTC_DISCONNECT_EVT:
            trace_event(event, data->disconnect.reason);
            if (client.has_connection && data->disconnect.conn_id == client.conn) reset_connection();
            break;
        default:
            break;
    }
done:
    xSemaphoreGive(client.lock);
}

static void set_active(bool active)
{
    if (active == client.active) return;
#ifdef CC700_INCOMING_LINK
    if (active) {
        client.incoming_tried = false;
        client.delay = 0;
    }
#endif
    client.active = active;
    if (!active) {
#ifdef CC700_INCOMING_LINK
        invalidate_page();
#else
        if (client.has_connection && client.phase != CLOSING && client.phase != WAIT_CLOSE)
            close_connection();
        else invalidate_page();
#endif
    }
}

void music_ble_set_active(bool active)
{
    if (!client_initialized()) return;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    set_active(active);
    xSemaphoreGive(client.lock);
}

bool music_ble_write(void *context, uint8_t command)
{
    (void)context;
    if (!client_initialized()) return false;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    bool accepted = client.active && client.state_available && !client.pending_command;
    if (accepted) client.pending_command = command;
    xSemaphoreGive(client.lock);
    return accepted;
}

#ifdef CC700_POWER_KEY_CONTROLS
static bool key_state_available(void)
{
    return client.active && client.state_available && client.frame_length >= 5 &&
           client.frame[0] == 1 && client.frame[1] >= MUSIC_IDLE &&
           client.frame[1] <= MUSIC_BUFFERING;
}

static void queue_key_command(uint8_t command)
{
    if (!(client.frame[2] & command) || client.pending_command) return;
    client.pending_command = command;
    trace_event(0xf9, command);
}

void music_bluedroid_key_next(void)
{
    if (!client_initialized()) return;
    if (xSemaphoreTake(client.lock, portMAX_DELAY) != pdTRUE) return;
    if (key_state_available()) queue_key_command(MUSIC_NEXT);
    xSemaphoreGive(client.lock);
}

void music_bluedroid_key_toggle(void)
{
    if (!client_initialized()) return;
    if (xSemaphoreTake(client.lock, portMAX_DELAY) != pdTRUE) return;
    if (key_state_available()) {
        const uint8_t playback = client.frame[1];
        queue_key_command(playback == MUSIC_PLAYING || playback == MUSIC_BUFFERING ?
                          MUSIC_PAUSE : MUSIC_PLAY);
    }
    xSemaphoreGive(client.lock);
}
#endif

static void step(void)
{
#ifdef CC700_INCOMING_LINK
    if (client.active && client.interface != ESP_GATT_IF_NONE && client.phase == IDLE &&
        client.incoming_present && !client.incoming_tried && now() - client.since >= client.delay) {
        client.incoming_tried = true;
        memcpy(client.peer, client.incoming, sizeof(client.peer));
        schedule(OPENING, 35000);
        esp_err_t status = esp_ble_gattc_open(client.interface, client.peer, client.incoming_type, true);
        trace_event(0xfc, status);
        if (status != ESP_OK) reset_connection();
        return;
    }
#endif
    if (client.phase == READY) {
        if (!client.active) return;
        if (client.pending_command) {
            uint8_t value = client.pending_command;
            client.pending_command = 0;
            schedule(WRITING, 12000);
            if (esp_ble_gattc_write_char(client.interface, client.conn, client.command, sizeof(value),
                                        &value, ESP_GATT_WRITE_TYPE_RSP, ESP_GATT_AUTH_REQ_NO_MITM) != ESP_OK)
                schedule(READY, 250);
        } else if (now() - client.since >= client.delay) {
            schedule(READING, 45000);
            if (esp_ble_gattc_read_char(client.interface, client.conn, client.state,
                                       ESP_GATT_AUTH_REQ_NO_MITM) != ESP_OK)
                close_connection();
        }
    } else if (client.phase == OPENING && now() - client.since >= client.delay) {
        /* Let Bluedroid deliver the outstanding open event before offering
         * another address. A late success is closed by the callback. */
        schedule(WAIT_CLOSE, 0);
        invalidate_page();
    } else if (client.has_connection && now() - client.since >= client.delay) {
        close_connection();
    }
}

static void update_view(music_link_t *link, bool poll, bool initial)
{
    if (!client_initialized()) return;
    uint8_t frame[MUSIC_LINK_MAX_FRAME];
    size_t length = 0;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    if (poll) step();
    bool pending = link && (initial || client.update_pending);
    if (pending) {
        if (client.active) length = client.frame_length;
        if (length) memcpy(frame, client.frame, length);
        client.update_pending = false;
    }
    xSemaphoreGive(client.lock);
    if (!link) return;
    if (pending && length) music_link_receive(link, frame, length);
    else if (pending) music_link_disconnected(link);
}

void music_ble_update_page(music_link_t *link)
{
    update_view(link, true, false);
}

#ifdef CC700_POWER_KEY_CONTROLS
void music_bluedroid_service(bool ride_active)
{
    if (!client_initialized()) return;
    xSemaphoreTake(client.lock, portMAX_DELAY);
    set_active(ride_active);
    step();
    xSemaphoreGive(client.lock);
}

void music_bluedroid_update_view(music_link_t *link, bool initial)
{
    update_view(link, false, initial);
}
#endif
