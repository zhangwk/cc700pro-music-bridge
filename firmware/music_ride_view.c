#include "music_ride_view.h"

#include "music_ble.h"

static void update_page(void *context, const music_state_t *state)
{
    music_page_update(context, state);
}

static void root_deleted(lv_event_t *event)
{
    music_ride_view_t *view = lv_event_get_user_data(event);
    music_ble_set_active(false);
    view->link.ready = false;
    view->link.update = NULL;
    view->page.root = NULL;
}

void music_ride_view_open(music_ride_view_t *view, lv_obj_t *parent,
                          const lv_font_t *text, const lv_font_t *title, bool chinese)
{
    if (!parent) return;
    if (view->page.root) {
        if (lv_obj_get_parent(view->page.root) == parent) return;
        music_ride_view_close(view);
    }
    music_link_init(&view->link, NULL, NULL, music_ble_write, NULL);
    /* Discard any update queued for the previous view before binding widgets. */
    music_ble_update_page(&view->link);
    music_page_create(&view->page, parent, text, title, chinese, music_link_command, &view->link);
    view->link.update = update_page;
    view->link.update_context = &view->page;
    lv_obj_add_event_cb(view->page.root, root_deleted, LV_EVENT_DELETE, view);
    music_ble_set_active(true);
}

void music_ride_view_close(music_ride_view_t *view)
{
    if (!view->page.root) return;
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_delete(view->page.root);
#else
    lv_obj_del(view->page.root);
#endif
}

void music_ride_view_tick(music_ride_view_t *view)
{
    music_ble_update_page(&view->link);
}
