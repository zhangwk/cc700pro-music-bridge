#include "music_link.h"

#include <string.h>

static bool take_text(const uint8_t **data, size_t *length, char *text)
{
    if (*length == 0) return false;
    size_t count = **data;
    ++*data;
    --*length;
    if (count > MUSIC_LINK_MAX_TEXT || count > *length ||
        memchr(*data, '\0', count) != NULL) {
        return false;
    }
    memcpy(text, *data, count);
    text[count] = '\0';
    *data += count;
    *length -= count;
    return true;
}

void music_link_init(music_link_t *link, music_link_state_fn update, void *update_context,
                     music_link_write_fn write, void *context)
{
    *link = (music_link_t) {
        .update = update, .update_context = update_context, .write = write, .context = context,
    };
}

void music_link_disconnected(music_link_t *link)
{
    link->ready = false;
    if (link->update) link->update(link->update_context, NULL);
}

bool music_link_receive(music_link_t *link, const uint8_t *data, size_t length)
{
    if (!link->update) return false;
    const unsigned all_actions = MUSIC_PREVIOUS | MUSIC_PLAY | MUSIC_PAUSE | MUSIC_NEXT;
    if (data == NULL || length < 5 || length > MUSIC_LINK_MAX_FRAME || data[0] != 1 ||
        data[1] < MUSIC_IDLE || data[1] > MUSIC_BUFFERING || (data[2] & ~all_actions) != 0) {
        music_link_disconnected(link);
        return false;
    }

    char title[MUSIC_LINK_MAX_TEXT + 1];
    char artist[MUSIC_LINK_MAX_TEXT + 1];
    music_state_t state = {
        .playback = (music_playback_t) data[1],
        .actions = data[2],
        .title = title,
        .artist = artist,
    };
    data += 3;
    length -= 3;
    if (!take_text(&data, &length, title) || !take_text(&data, &length, artist) || length != 0) {
        music_link_disconnected(link);
        return false;
    }

    link->ready = true;
    link->update(link->update_context, &state);
    return true;
}

void music_link_command(music_command_t command, void *context)
{
    music_link_t *link = context;
    if (!link->ready || link->write == NULL) return;
    switch (command) {
        case MUSIC_PREVIOUS:
        case MUSIC_PLAY:
        case MUSIC_PAUSE:
        case MUSIC_NEXT:
            link->write(link->context, (uint8_t) command);
            break;
        default:
            break;
    }
}
