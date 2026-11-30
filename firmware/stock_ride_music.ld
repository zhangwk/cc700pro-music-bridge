INCLUDE stock_gui_symbols.ld
ENTRY(stock_render_entry)
PROVIDE(stock_register_dynamic = 0x420f58d4);
PROVIDE(stock_ride_timer = 0x4208e5a8);
PROVIDE(stock_gui_alloc = 0x42018700);
PROVIDE(stock_gui_free = 0x420186c8);
PROVIDE(stock_obj_clear_children = 0x42012c78);
PROVIDE(stock_set_ride_data_type = 0x4210bf50);
PROVIDE(stock_display_width = 0x42017a80);
PROVIDE(stock_display_height = 0x42017aa4);
PROVIDE(stock_active_ride_mode = 0x42056634);
PROVIDE(stock_custom_mode_name = 0x42037c20);
PROVIDE(stock_ride_layout = 0x3c779580);
PROVIDE(stock_ride_overlay = 0x3c779818);
PROVIDE(stock_ride_fields = 0x3c77957c);
PROVIDE(stock_text_font = 0x3fcaca68);
PROVIDE(stock_dynamic_registry = 0x3fcacb28);
PROVIDE(stock_render_continue = 0x4208b89c);
PROVIDE(memset = 0x400011e8);
PROVIDE(memcpy = 0x400011f4);
PROVIDE(memchr = 0x40001344);
PROVIDE(memcmp = 0x4000120c);
PROVIDE(stock_uptime_ms = 0x4038d634);
PROVIDE(xQueueCreateMutex = 0x40386cd4);
PROVIDE(xQueueSemaphoreTake = 0x40386f50);
PROVIDE(xQueueGenericSend = 0x40386b54);
PROVIDE(stock_gap_callback = 0x421d0a08);
PROVIDE(stock_gatt_callback = 0x421d08e4);
PROVIDE(stock_sensor_tick = 0x421c9d90);
PROVIDE(stock_ride_state = 0x4205306c);
PROVIDE(stock_key_screen_asleep = 0x421818c0);
PROVIDE(stock_key_queue_receive = 0x42059420);
PROVIDE(stock_power_key_held = 0x3c76296d);
PROVIDE(stock_key_queue_has_event = 0x4205a647);
PROVIDE(stock_key_queue_no_event = 0x4205a595);
PROVIDE(stock_ble_scan_manager = 0x3c7b2284);
PROVIDE(esp_ble_gap_start_scanning = 0x421f5b04);
PROVIDE(esp_ble_gattc_app_register = 0x421f5ff8);
PROVIDE(esp_ble_gattc_open = 0x421f603c);
PROVIDE(esp_ble_gattc_close = 0x421f608c);
PROVIDE(esp_ble_gattc_search_service = 0x421f6114);
PROVIDE(esp_ble_gattc_get_char_by_uuid = 0x421f6240);
PROVIDE(esp_ble_gattc_read_char = 0x421f637c);
PROVIDE(esp_ble_gattc_write_char = 0x421f640c);

SECTIONS
{
    .stock_render_patch 0x4208b88b : { KEEP(*(.stock_render_patch)) }
    .stock_power_key_patch 0x4205a638 : { KEEP(*(.stock_power_key_patch)) }
    .rodata 0x3c741760 : { *(.rodata .rodata.*) }
    .text 0x422f4d20 :
    {
        *(.literal .literal.* .stock_render_entry.literal .stock_power_key_entry.literal)
        . = DEFINED(music_bluedroid_integration) ? 0x12e0 : 0x2e0;
        KEEP(*(.stock_render_entry))
        . = DEFINED(stock_power_key_entry) ? 0x22e0 : .;
        KEEP(*(.stock_power_key_entry))
        KEEP(*(.text.stock_music_ride_timer))
        KEEP(*(.text.stock_music_gap_callback))
        KEEP(*(.text.stock_music_gatt_callback))
        KEEP(*(.text.stock_music_sensor_tick))
        *(.text .text.*)
    }
    .data : { *(.data .data.* .sdata .sdata.*) }
    .bss : { *(.bss .bss.* .sbss .sbss.* COMMON) }
}

ASSERT(stock_render_entry == (DEFINED(music_bluedroid_integration) ? 0x422f6000 : 0x422f5000), "Render bridge address")
ASSERT(SIZEOF(.stock_render_patch) == 17, "Render patch size")
ASSERT(SIZEOF(.stock_power_key_patch) == (DEFINED(stock_power_key_entry) ? 15 : 0), "Power key patch size")
ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0, "Unexpected writable global data")
ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x42300000, "Code exceeds stock mapping")
ASSERT(ADDR(.rodata) + SIZEOF(.rodata) <= 0x3c750000, "Constants exceed stock mapping")
