set(lvgl "$ENV{LVGL_DIR}")
set(music "${CMAKE_CURRENT_LIST_DIR}/../..")
if(NOT EXISTS "${lvgl}/lvgl.h")
    message(FATAL_ERROR "Set LVGL_DIR to the LVGL 8.4.0 source directory.")
endif()
file(GLOB_RECURSE lvgl_sources "${lvgl}/src/*.c")
if(CONFIG_BT_BLUEDROID_ENABLED)
    set(music_transport "${music}/music_bluedroid.c")
else()
    set(music_transport "${music}/music_ble.c")
endif()
idf_component_register(SRCS "main.c" "${music}/music_page.c" "${music}/music_link.c"
    "${music}/music_ride_view.c" ${music_transport} ${lvgl_sources}
    INCLUDE_DIRS "." "${music}" "${lvgl}"
    REQUIRES bt nvs_flash)
target_compile_definitions(${COMPONENT_LIB} PRIVATE LV_CONF_INCLUDE_SIMPLE)
