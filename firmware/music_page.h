#ifndef CC700_MUSIC_PAGE_H
#define CC700_MUSIC_PAGE_H

#include <stdbool.h>
#include "lvgl.h"
#include "music_state.h"

typedef struct {
    lv_obj_t *root;
    lv_obj_t *status;
    lv_obj_t *title;
    lv_obj_t *artist;
    lv_obj_t *previous;
    lv_obj_t *toggle;
    lv_obj_t *next;
    lv_obj_t *toggle_icon;
    lv_obj_t *toggle_label;
    bool chinese;
    music_command_t toggle_command;
    music_command_cb command;
    void *context;
} music_page_t;

/* Call on the LVGL thread. Keep page and fonts alive until its root is deleted.
 * A Chinese font enables Chinese labels. The title font may differ in size. */
void music_page_create(music_page_t *page, lv_obj_t *parent,
                       const lv_font_t *text_font, const lv_font_t *title_font,
                       bool chinese, music_command_cb command, void *context);

/* LVGL copies both strings. Call with NULL to clear the session on disconnect. */
void music_page_update(music_page_t *page, const music_state_t *state);

#endif
