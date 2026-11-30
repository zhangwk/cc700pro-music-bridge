#include "music_ble.h"
#include "music_ride_view.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#if CONFIG_BT_BLUEDROID_ENABLED
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "music_bluedroid.h"
#else
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

void ble_store_config_init(void);
#endif

static music_ride_view_t view;

#if CONFIG_BT_BLUEDROID_ENABLED
static const uint16_t music_app_id = 1;
static esp_ble_scan_params_t scan_params = {
    .scan_type = BLE_SCAN_TYPE_PASSIVE,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
    .scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL,
    .scan_interval = 0xa0,
    .scan_window = 0x30,
    .scan_duplicate = BLE_SCAN_DUPLICATE_DISABLE,
};

static void gap_callback(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *data)
{
    switch (event) {
        case ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT:
            if (data->scan_param_cmpl.status == ESP_BT_STATUS_SUCCESS)
                ESP_ERROR_CHECK(esp_ble_gap_start_scanning(0));
            break;
        case ESP_GAP_BLE_SCAN_RESULT_EVT:
            if (data->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT &&
                data->scan_rst.ble_evt_type == ESP_BLE_EVT_CONN_ADV) {
                music_bluedroid_offer_peer(data->scan_rst.bda, data->scan_rst.ble_addr_type,
                                           data->scan_rst.ble_adv, data->scan_rst.adv_data_len);
            }
            break;
        case ESP_GAP_BLE_SEC_REQ_EVT:
            esp_ble_gap_security_rsp(data->ble_security.ble_req.bd_addr,
                                     music_bluedroid_owns_peer(data->ble_security.ble_req.bd_addr));
            break;
        default:
            break;
    }
}

static void gatt_callback(esp_gattc_cb_event_t event, esp_gatt_if_t interface, esp_ble_gattc_cb_param_t *data)
{
    music_bluedroid_gatt_event(event, interface, data);
    if (event == ESP_GATTC_REG_EVT && data->reg.app_id == music_app_id && data->reg.status == ESP_GATT_OK) {
        ESP_ERROR_CHECK(esp_ble_gap_set_scan_params(&scan_params));
    }
}

static void start_bluetooth(void)
{
    esp_bt_controller_config_t config = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&config));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));
    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());
    uint8_t io = ESP_IO_CAP_NONE;
    uint8_t auth = ESP_LE_AUTH_REQ_SC_BOND;
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &io, sizeof(io)));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth, sizeof(auth)));
    ESP_ERROR_CHECK(esp_ble_gap_register_callback(gap_callback));
    ESP_ERROR_CHECK(esp_ble_gattc_register_callback(gatt_callback));
    ESP_ERROR_CHECK(music_bluedroid_register(music_app_id));
}
#else
static void run_host(void *context)
{
    (void)context;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void start_bluetooth(void)
{
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();
    if (!music_ble_init()) abort();
    nimble_port_freertos_init(run_host);
}
#endif

static void discard_pixels(lv_disp_drv_t *display, const lv_area_t *area, lv_color_t *pixels)
{
    (void)area;
    (void)pixels;
    lv_disp_flush_ready(display);
}

static void inspect_page(void)
{
    const music_page_t *music = &view.page;
    if (!music->root) {
        puts("music page closed");
        return;
    }
    printf("state: %s | title: %s | artist: %s\n",
           lv_label_get_text(music->status), lv_label_get_text(music->title),
           lv_label_get_text(music->artist));
    printf("buttons: p=%s, t=%s, n=%s\n",
           lv_obj_has_state(music->previous, LV_STATE_DISABLED) ? "disabled" : "previous",
           lv_obj_has_state(music->toggle, LV_STATE_DISABLED) ? "disabled" : lv_label_get_text(music->toggle_label),
           lv_obj_has_state(music->next, LV_STATE_DISABLED) ? "disabled" : "next");
}

static void change_page(bool active)
{
    if (active) {
        music_ride_view_open(&view, lv_scr_act(), &lv_font_montserrat_14, &lv_font_montserrat_26, false);
    } else {
        music_ride_view_close(&view);
    }
    printf("music page %s\n", active ? "opened" : "closed");
}

static void handle_console(void)
{
    char key;
    for (unsigned count = 0; count < 8 && read(STDIN_FILENO, &key, 1) == 1; ++count) {
        lv_obj_t *button = NULL;
        switch (key) {
            case 'p': button = view.page.previous; break;
            case 't': button = view.page.toggle; break;
            case 'n': button = view.page.next; break;
            case 'i': inspect_page(); break;
            case 'o': change_page(true); break;
            case 'c': change_page(false); break;
            default: break;
        }
        if (view.page.root && button && !lv_obj_has_state(button, LV_STATE_DISABLED)) {
            lv_event_send(button, LV_EVENT_CLICKED, NULL);
        }
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    start_bluetooth();

    lv_init();
    static lv_color_t pixels[240 * 8];
    static lv_disp_draw_buf_t buffer;
    static lv_disp_drv_t display;
    lv_disp_draw_buf_init(&buffer, pixels, NULL, sizeof(pixels) / sizeof(pixels[0]));
    lv_disp_drv_init(&display);
    display.hor_res = 240;
    display.ver_res = 320;
    display.flush_cb = discard_pixels;
    display.draw_buf = &buffer;
    lv_disp_drv_register(&display);

    puts("CC700 music bench: i inspect, p previous, t play/pause, n next, o open, c close");
    change_page(true);
    for (;;) {
        music_ride_view_tick(&view);
        handle_console();
        lv_tick_inc(20);
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
