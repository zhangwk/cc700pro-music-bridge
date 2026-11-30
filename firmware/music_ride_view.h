#ifndef CC700_MUSIC_RIDE_VIEW_H
#define CC700_MUSIC_RIDE_VIEW_H

#include "music_link.h"
#include "music_page.h"

typedef struct {
    music_page_t page;
    music_link_t link;
} music_ride_view_t;

/* Zero initialize the view. The riding UI owns the parent and calls these
 * functions from its LVGL thread. Use one view for the Bluetooth client. */
void music_ride_view_open(music_ride_view_t *view, lv_obj_t *parent,
                          const lv_font_t *text, const lv_font_t *title, bool chinese);
void music_ride_view_close(music_ride_view_t *view);
void music_ride_view_tick(music_ride_view_t *view);

#endif
