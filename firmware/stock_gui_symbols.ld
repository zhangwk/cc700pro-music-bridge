/* Stock widget functions for the pinned CC700 Pro V1.905 application.
 * Use a windowed Xtensa ABI with long calls. Do not use with other images. */
PROVIDE(stock_obj_create = 0x4200e1f4);
PROVIDE(stock_label_create = 0x42029400);
PROVIDE(stock_obj_get_parent = 0x422e16b4);
PROVIDE(stock_obj_delete = 0x42012c0c);
PROVIDE(stock_obj_set_position = 0x4200f050);
PROVIDE(stock_obj_set_size = 0x4200f0d4);
PROVIDE(stock_obj_set_font = 0x42012850);
PROVIDE(stock_obj_set_bg_color = 0x42012784);
PROVIDE(stock_obj_set_bg_opa = 0x4201279c);
PROVIDE(stock_obj_set_text_color = 0x42012820);
PROVIDE(stock_obj_set_text_opa = 0x4201283c);
PROVIDE(stock_obj_set_pad_top = 0x42012688);
PROVIDE(stock_obj_set_pad_bottom = 0x420126a0);
PROVIDE(stock_obj_set_pad_left = 0x420126b8);
PROVIDE(stock_obj_set_pad_right = 0x420126d0);
PROVIDE(stock_obj_add_flags = 0x4200e124);
PROVIDE(stock_obj_clear_flags = 0x4200e18c);
PROVIDE(stock_label_set_text = 0x42029414);
PROVIDE(stock_label_set_long_mode = 0x42029578);
PROVIDE(stock_obj_on_event = 0x4201956c);
PROVIDE(stock_event_user_data = 0x422e20cc);
PROVIDE(stock_event_current_target = 0x422e20b4);
PROVIDE(stock_active_input = 0x42019bb4);
PROVIDE(stock_gesture_direction = 0x422e21f0);
PROVIDE(stock_color_hex = 0x422e3074);
