/* Mount the music view from the pinned stock application's ride page. */
#include "stock_music_view.h"
#include <stddef.h>
#include <string.h>
#ifdef CC700_STOCK_BLUEDROID
#include "music_bluedroid.h"
#include "esp_gap_ble_api.h"
#endif

enum { MUSIC_COMPONENT = 0x43d, MAX_RIDE_PAGES = 15 };
enum { FIRST_CUSTOM_MODE = 10, LAST_RIDE_MODE = 21, MODE_NAME_BYTES = 32 };

typedef struct {
    uint16_t fields, component, rest[19];
} stock_layout_t;

typedef struct {
    uint16_t id;
    uint8_t index, select_on_insert;
    stock_layout_t layout;
    bool (*enabled)(void);
    void (*inserted)(void);
} stock_dynamic_layout_t;

typedef struct {
    uint16_t count, current;
    stock_layout_t pages[MAX_RIDE_PAGES];
} stock_ride_layout_t;

_Static_assert(sizeof(stock_layout_t) == 42, "Stock ride layout size");
_Static_assert(sizeof(stock_dynamic_layout_t) == 56, "Stock descriptor size");
_Static_assert(offsetof(stock_dynamic_layout_t, enabled) == 48, "Stock callback offset");

extern bool stock_register_dynamic(const stock_dynamic_layout_t *);
extern void stock_ride_timer(void *);
extern void *stock_gui_alloc(size_t);
extern void stock_gui_free(void *);
extern void stock_obj_clear_children(stock_obj_t *);
extern void stock_set_ride_data_type(unsigned);
extern int16_t stock_display_width(void *);
extern int16_t stock_display_height(void *);
extern uint8_t stock_active_ride_mode(void);
extern int stock_custom_mode_name(uint8_t mode, char name[MODE_NAME_BYTES]);
extern volatile stock_ride_layout_t stock_ride_layout;
extern stock_obj_t *volatile stock_ride_overlay;
extern volatile unsigned stock_ride_fields;
extern const stock_font_t *volatile stock_text_font;
extern const void *volatile stock_dynamic_registry;

#ifdef CC700_STOCK_BLUEDROID
enum { MUSIC_GATT_APP = 0x4343, VIEW_STORAGE_OFFSET = 1056 };
enum { MUSIC_SCAN_SECONDS = 3, MUSIC_SCAN_INTERVAL_MS = 12000 };
typedef struct {
    stock_music_view_t *page;
    uint32_t next_registration;
    uint32_t last_scan;
#ifdef CC700_POWER_KEY_CONTROLS
    uint8_t power_hold_stage;
#endif
} ride_music_t;

typedef struct {
    uint32_t reserved[5];
    uint32_t state, requested_state;
} stock_scan_manager_t;

_Static_assert(sizeof(ride_music_t) <= 16, "Ride view state exceeds allocation");
_Static_assert(offsetof(esp_ble_gap_cb_param_t, scan_rst.bda) == 4 &&
               offsetof(esp_ble_gap_cb_param_t, scan_rst.ble_addr_type) == 16 &&
               offsetof(esp_ble_gap_cb_param_t, scan_rst.ble_adv) == 28 &&
               offsetof(esp_ble_gap_cb_param_t, scan_rst.adv_data_len) == 100,
               "Unexpected scan report ABI");
#ifdef CC700_INCOMING_LINK
_Static_assert(offsetof(esp_ble_gattc_cb_param_t, connect.link_role) == 2 &&
               offsetof(esp_ble_gattc_cb_param_t, connect.remote_bda) == 3 &&
               offsetof(esp_ble_gattc_cb_param_t, connect.ble_addr_type) == 16 &&
               offsetof(esp_ble_gattc_cb_param_t, disconnect.remote_bda) == 6,
               "Unexpected GATT connection ABI");
#endif

extern uint32_t stock_uptime_ms(void);
extern void stock_gap_callback(esp_gap_ble_cb_event_t, esp_ble_gap_cb_param_t *);
extern void stock_gatt_callback(esp_gattc_cb_event_t, esp_gatt_if_t, esp_ble_gattc_cb_param_t *);
extern void stock_sensor_tick(void);
extern const volatile stock_scan_manager_t stock_ble_scan_manager;

static ride_music_t *ride_music(void)
{
    const void *registry = stock_dynamic_registry;
    return registry ? (ride_music_t *)((uintptr_t)registry + VIEW_STORAGE_OFFSET) : NULL;
}

#ifdef CC700_POWER_KEY_CONTROLS
enum { POWER_KEY_INDEX = 0, KEY_SHORT = 1, KEY_HOLD_START = 4, KEY_HOLD_REPEAT = 6 };
enum { HOLD_IDLE = 0, HOLD_STARTED = 1, HOLD_SHUTDOWN = HOLD_STARTED + 3 };
enum { RIDE_STATE_ONGOING = 3, RIDE_STATE_PAUSING = 4 };
typedef struct {
    uint32_t type;
    uint8_t index, value, reserved[2];
} stock_key_event_t;

_Static_assert(sizeof(stock_key_event_t) == 8 && offsetof(stock_key_event_t, value) == 5,
               "Unexpected stock key event layout");

extern int stock_key_queue_receive(stock_key_event_t *);
extern volatile uint8_t stock_power_key_held;
extern uint8_t stock_ride_state(void);
extern bool stock_key_screen_asleep(void);

static bool music_ride_active(void)
{
    const uint8_t state = stock_ride_state();
    return state == RIDE_STATE_ONGOING || state == RIDE_STATE_PAUSING;
}

int stock_music_key_queue_receive(stock_key_event_t *event)
{
    const int received = stock_key_queue_receive(event);
    ride_music_t *ride = ride_music();
    if (!ride) return received;
    if (received != 1 || event->index != POWER_KEY_INDEX) {
        if (stock_power_key_held != KEY_HOLD_START) ride->power_hold_stage = HOLD_IDLE;
        return received;
    }

    if (event->value == KEY_HOLD_START) {
        ride->power_hold_stage = HOLD_IDLE;
        if (!music_ride_active()) return received;
        ride->power_hold_stage = HOLD_STARTED;
        music_bluedroid_key_toggle();
        return 0;
    }
    if (ride->power_hold_stage == HOLD_IDLE) {
        if (event->value != KEY_SHORT || !music_ride_active()) return received;
        music_bluedroid_key_next();
        return stock_key_screen_asleep() ? received : 0;
    }
    if (event->value == KEY_HOLD_REPEAT) {
        if (ride->power_hold_stage < HOLD_SHUTDOWN &&
            (!music_ride_active() || ++ride->power_hold_stage == HOLD_SHUTDOWN)) {
            ride->power_hold_stage = HOLD_SHUTDOWN;
            event->value = KEY_HOLD_START;
            return received;
        }
        return 0;
    }

    ride->power_hold_stage = HOLD_IDLE;
    return event->value == KEY_SHORT ? 0 : received;
}
#endif

#ifndef CC700_INCOMING_LINK
void stock_music_gap_callback(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *data)
{
    if (data && event == ESP_GAP_BLE_SCAN_RESULT_EVT &&
        data->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT &&
        data->scan_rst.ble_evt_type == ESP_BLE_EVT_CONN_ADV &&
        data->scan_rst.adv_data_len <= ESP_BLE_ADV_DATA_LEN_MAX) {
        music_bluedroid_offer_peer(data->scan_rst.bda, data->scan_rst.ble_addr_type,
                                   data->scan_rst.ble_adv, data->scan_rst.adv_data_len);
    }
    stock_gap_callback(event, data);
}
#endif

void stock_music_gatt_callback(esp_gattc_cb_event_t event, esp_gatt_if_t interface,
                               esp_ble_gattc_cb_param_t *data)
{
    const bool for_music = event == ESP_GATTC_REG_EVT ?
        (data && data->reg.app_id == MUSIC_GATT_APP) : music_bluedroid_owns_interface(interface);
    if (!for_music) stock_gatt_callback(event, interface, data);
#ifdef CC700_INCOMING_LINK
    music_bluedroid_observe_link(event, data);
#endif
    if (for_music) music_bluedroid_gatt_event(event, interface, data);
}

void stock_music_sensor_tick(void)
{
    stock_sensor_tick();
    ride_music_t *ride = ride_music();
#if defined(CC700_INCOMING_LINK) || defined(CC700_POWER_KEY_CONTROLS)
    if (!ride) return;
    const uint32_t now = stock_uptime_ms();
    if ((int32_t)(now - ride->next_registration) >= 0) {
        ride->next_registration = now + 3000;
        music_bluedroid_register(MUSIC_GATT_APP);
    }
#ifdef CC700_POWER_KEY_CONTROLS
    music_bluedroid_service(music_ride_active());
#endif
#endif
#ifndef CC700_INCOMING_LINK
    if (!ride || stock_ble_scan_manager.state || stock_ble_scan_manager.requested_state ||
        !music_bluedroid_needs_scan()) return;
    const uint32_t scan_time = stock_uptime_ms();
    if (ride->last_scan && scan_time - ride->last_scan < MUSIC_SCAN_INTERVAL_MS) return;
    ride->last_scan = scan_time ? scan_time : 1;
    esp_ble_gap_start_scanning(MUSIC_SCAN_SECONDS);
#endif
}

static void service_music(ride_music_t *ride, bool initial)
{
    if (!ride) return;
#ifdef CC700_POWER_KEY_CONTROLS
    if (ride->page) music_bluedroid_update_view(&ride->page->link, initial);
#else
    (void)initial;
#ifdef CC700_INCOMING_LINK
    if (ride->page) music_ble_set_active(true);
#else
    if (ride->page) {
        uint32_t now = stock_uptime_ms();
        if ((int32_t)(now - ride->next_registration) >= 0) {
            ride->next_registration = now + 3000;
            if (music_bluedroid_register(MUSIC_GATT_APP) == ESP_OK)
                music_ble_set_active(true);
        }
    }
#endif
    music_ble_update_page(ride->page ? &ride->page->link : NULL);
#endif
}
#endif

static bool music_available(void)
{
    if (stock_display_width(NULL) != 240 || stock_display_height(NULL) < 280)
        return false;

    const uint8_t mode = stock_active_ride_mode();
    if (mode < FIRST_CUSTOM_MODE || mode > LAST_RIDE_MODE) return false;

    /* Custom mode IDs are slots. Match the name so moving or replacing
     * a slot cannot attach music to an unrelated ride layout. */
    char name[MODE_NAME_BYTES];
    static const char music_mode_name[] = "音乐播放器";
    return stock_custom_mode_name(mode, name) == 0 &&
           memcmp(name, music_mode_name, sizeof(music_mode_name)) == 0;
}

static const stock_dynamic_layout_t music_page = {
    .id = MUSIC_COMPONENT,
    .layout = { .fields = 1, .component = MUSIC_COMPONENT },
    .enabled = music_available,
};

void stock_music_ride_timer(void *timer)
{
    /* Register after stock page setup and give the registry handler its usual pass. */
    const stock_dynamic_layout_t *records = stock_dynamic_registry;
    if (records) {
        unsigned i = 0;
        while (i < 10 && records[i].id != MUSIC_COMPONENT) ++i;
        if (i == 10) stock_register_dynamic(&music_page);
    }
    stock_ride_timer(timer);
#ifdef CC700_STOCK_BLUEDROID
    service_music(ride_music(), false);
#endif
}

#ifndef CC700_STOCK_BLUEDROID
typedef struct {
    stock_music_view_t page;
    unsigned track;
    bool playing;
} demo_t;

static void show_track(demo_t *demo)
{
    const music_state_t state = {
        .playback = demo->playing ? MUSIC_PLAYING : MUSIC_PAUSED,
        .actions = MUSIC_PREVIOUS | MUSIC_NEXT |
                   (demo->playing ? MUSIC_PAUSE : MUSIC_PLAY),
        .title = demo->track ? "测试曲目二：这是一首用来检查长中文歌名显示的歌曲" : "测试曲目一",
        .artist = "界面联调",
    };
    demo->page.link.ready = true;
    demo->page.link.update(demo->page.link.update_context, &state);
}

static bool send_demo_command(void *context, uint8_t command)
{
    demo_t *demo = context;
    if (command == MUSIC_PREVIOUS || command == MUSIC_NEXT) demo->track ^= 1;
    else demo->playing = command == MUSIC_PLAY;
    show_track(demo);
    return true;
}

static void close_demo(stock_obj_t *root, void *context)
{
    (void)root;
    stock_gui_free(context);
}
#else
static void close_music(stock_obj_t *root, void *context)
{
    (void)root;
    ride_music_t *ride = ride_music();
    if (ride && ride->page == context) {
        ride->page = NULL;
#ifndef CC700_POWER_KEY_CONTROLS
        music_ble_set_active(false);
#endif
    }
    stock_gui_free(context);
}
#endif

bool stock_try_render_music(stock_obj_t *parent)
{
    const unsigned page = stock_ride_layout.current;
    if (!parent || page >= MAX_RIDE_PAGES || page >= stock_ride_layout.count) return false;
    if (stock_ride_layout.pages[page].fields != 1 ||
        stock_ride_layout.pages[page].component != MUSIC_COMPONENT) return false;

#ifdef CC700_STOCK_BLUEDROID
    ride_music_t *ride = ride_music();
    if (!ride) return false;
    stock_music_view_t *view = stock_gui_alloc(sizeof(*view));
    if (!view) return false;
    *view = (stock_music_view_t){0};
#else
    demo_t *demo = stock_gui_alloc(sizeof(*demo));
    if (!demo) return false;
    *demo = (demo_t){0};
#endif
    stock_obj_clear_children(parent);
    stock_obj_t *overlay = stock_ride_overlay;
    if (overlay) stock_obj_clear_children(overlay);
    stock_set_ride_data_type(0);
    stock_ride_fields = 1;

#ifdef CC700_STOCK_BLUEDROID
    if (!stock_music_view_open(view, parent, stock_text_font, true,
                               music_ble_write, view, close_music)) {
        stock_gui_free(view);
        return false;
    }
    ride->page = view;
#if !defined(CC700_INCOMING_LINK) && !defined(CC700_POWER_KEY_CONTROLS)
    ride->next_registration = stock_uptime_ms();
#endif
    service_music(ride, true);
#else
    if (!stock_music_view_open(&demo->page, parent, stock_text_font, true,
                                send_demo_command, demo, close_demo)) {
        stock_gui_free(demo);
        return false;
    }
    show_track(demo);
#endif
    return true;
}
