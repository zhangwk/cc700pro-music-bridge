#ifndef CC700_MUSIC_LINK_H
#define CC700_MUSIC_LINK_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "music_state.h"

/* BLE protocol v1. After an encrypted connection and user approval on
 * Android, read STATE (a long read when needed). The complete value is
 * [version, playback, actions, title_len, title..., artist_len, artist...].
 * Both strings are UTF-8. Write one MUSIC_* action to COMMAND with response.
 * Poll STATE again after writes to display the media player's actual state. */
#define MUSIC_LINK_SERVICE_UUID "9d6d1ab0-24fd-4c5e-9b89-6d232175ca01"
#define MUSIC_LINK_STATE_UUID   "9d6d1ab0-24fd-4c5e-9b89-6d232175ca02"
#define MUSIC_LINK_COMMAND_UUID "9d6d1ab0-24fd-4c5e-9b89-6d232175ca03"
#define MUSIC_LINK_MAX_TEXT 96u
#define MUSIC_LINK_MAX_FRAME (5u + 2u * MUSIC_LINK_MAX_TEXT)

typedef bool (*music_link_write_fn)(void *context, uint8_t command);
typedef void (*music_link_state_fn)(void *context, const music_state_t *state);

typedef struct {
    music_link_state_fn update;
    void *update_context;
    music_link_write_fn write;
    void *context;
    bool ready;
} music_link_t;

/* Use music_link_command as the page's command callback, with link as its context.
 * Run these functions on the LVGL thread. The BLE adapter must queue callbacks
 * to that thread and serialize its characteristic reads and writes. */
void music_link_init(music_link_t *link, music_link_state_fn update, void *update_context,
                     music_link_write_fn write, void *context);
bool music_link_receive(music_link_t *link, const uint8_t *data, size_t length);
void music_link_disconnected(music_link_t *link);
void music_link_command(music_command_t command, void *context);

#endif
