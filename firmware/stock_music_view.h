#ifndef CC700_STOCK_MUSIC_VIEW_H
#define CC700_STOCK_MUSIC_VIEW_H

#include "music_link.h"

typedef struct stock_obj stock_obj_t;
typedef struct stock_font stock_font_t;

typedef struct {
    stock_obj_t *root, *status, *title, *artist, *toggle;
    stock_obj_t *controls[3];
    bool chinese;
    unsigned actions;
    music_command_t toggle_action;
    music_link_t link;
    void (*on_close)(struct stock_obj *, void *);
    void *close_context;
} stock_music_view_t;

/* Internal widget entry points from the pinned V1.905 stock image.
 * Parent and font handles are supplied by the ride-page host. */
bool stock_music_view_open(stock_music_view_t *view, stock_obj_t *parent,
                           const stock_font_t *font,
                           bool chinese, music_link_write_fn write, void *context,
                           void (*on_close)(stock_obj_t *, void *));
void stock_music_view_close(stock_music_view_t *view);

#endif
