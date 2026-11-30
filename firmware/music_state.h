#ifndef CC700_MUSIC_STATE_H
#define CC700_MUSIC_STATE_H

typedef enum {
    MUSIC_DISCONNECTED,
    MUSIC_IDLE,
    MUSIC_PLAYING,
    MUSIC_PAUSED,
    MUSIC_BUFFERING,
} music_playback_t;

typedef enum {
    MUSIC_PREVIOUS = 1 << 0,
    MUSIC_PLAY = 1 << 1,
    MUSIC_PAUSE = 1 << 2,
    MUSIC_NEXT = 1 << 3,
} music_command_t;

typedef struct {
    music_playback_t playback;
    unsigned actions;
    const char *title;
    const char *artist;
} music_state_t;

typedef void (*music_command_cb)(music_command_t command, void *context);

#endif
