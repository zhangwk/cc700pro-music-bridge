#include "stock_music_view.h"

/* Keep stock objects opaque. The original label constructor, for example,
 * writes its text pointer at byte 36 and label flags at byte 72. */
typedef struct stock_event stock_event_t;
typedef void (*stock_event_cb)(stock_event_t *);
extern stock_obj_t *stock_obj_create(stock_obj_t *);
extern stock_obj_t *stock_label_create(stock_obj_t *);
extern stock_obj_t *stock_obj_get_parent(stock_obj_t *);
extern void stock_obj_delete(stock_obj_t *);
extern void stock_obj_set_position(stock_obj_t *, int16_t, int16_t);
extern void stock_obj_set_size(stock_obj_t *, int16_t, int16_t);
extern void stock_obj_set_font(stock_obj_t *, const stock_font_t *, uint32_t);
extern void stock_obj_set_bg_color(stock_obj_t *, uint16_t, uint32_t);
extern void stock_obj_set_bg_opa(stock_obj_t *, uint8_t, uint32_t);
extern void stock_obj_set_text_color(stock_obj_t *, uint16_t, uint32_t);
extern void stock_obj_set_text_opa(stock_obj_t *, uint8_t, uint32_t);
extern void stock_obj_set_pad_top(stock_obj_t *, int16_t, uint32_t);
extern void stock_obj_set_pad_bottom(stock_obj_t *, int16_t, uint32_t);
extern void stock_obj_set_pad_left(stock_obj_t *, int16_t, uint32_t);
extern void stock_obj_set_pad_right(stock_obj_t *, int16_t, uint32_t);
extern void stock_obj_add_flags(stock_obj_t *, uint32_t);
extern void stock_obj_clear_flags(stock_obj_t *, uint32_t);
extern void stock_label_set_text(stock_obj_t *, const char *);
extern void stock_label_set_long_mode(stock_obj_t *, uint8_t);
extern void *stock_obj_on_event(stock_obj_t *, stock_event_cb, uint8_t, void *);
extern void *stock_event_user_data(stock_event_t *);
extern stock_obj_t *stock_event_current_target(stock_event_t *);
extern void *stock_active_input(void);
extern unsigned stock_gesture_direction(void *);
extern uint16_t stock_color_hex(uint32_t);

enum {
    CLICKED = 7, DELETE = 33,
    CLICKABLE = 1 << 1, SCROLLABLE = 1 << 4, GESTURE_BUBBLE = 1 << 15,
    LONG_DOT = 1, LONG_SCROLL_CIRCULAR = 3,
};

static stock_obj_t *panel(stock_obj_t *parent, int16_t x, int16_t y,
                          int16_t w, int16_t h, uint32_t color)
{
    stock_obj_t *obj = stock_obj_create(parent);
    if (!obj) return NULL;
    stock_obj_set_pad_top(obj, 0, 0);
    stock_obj_set_pad_bottom(obj, 0, 0);
    stock_obj_set_pad_left(obj, 0, 0);
    stock_obj_set_pad_right(obj, 0, 0);
    stock_obj_set_position(obj, x, y);
    stock_obj_set_size(obj, w, h);
    stock_obj_set_bg_color(obj, stock_color_hex(color), 0);
    stock_obj_set_bg_opa(obj, 255, 0);
    stock_obj_clear_flags(obj, SCROLLABLE | CLICKABLE);
    stock_obj_add_flags(obj, GESTURE_BUBBLE);
    return obj;
}

static stock_obj_t *label(stock_obj_t *parent, int16_t x, int16_t y,
                          int16_t w, int16_t h, const stock_font_t *font,
                          uint32_t color, const char *text, uint8_t long_mode)
{
    stock_obj_t *obj = stock_label_create(parent);
    if (!obj) return NULL;
    stock_obj_set_position(obj, x, y);
    if (font) stock_obj_set_font(obj, font, 0);
    stock_obj_set_text_color(obj, stock_color_hex(color), 0);
    stock_obj_set_text_opa(obj, 255, 0);
    stock_label_set_long_mode(obj, long_mode);
    stock_obj_set_size(obj, w, h);
    stock_label_set_text(obj, text);
    stock_obj_clear_flags(obj, SCROLLABLE | CLICKABLE);
    stock_obj_add_flags(obj, GESTURE_BUBBLE);
    return obj;
}

static void clicked(stock_event_t *event)
{
    stock_music_view_t *view = stock_event_user_data(event);
    stock_obj_t *obj = stock_event_current_target(event);
    void *input = stock_active_input();
    if (!view || !obj || (input && stock_gesture_direction(input))) return;
    music_command_t action;
    if (obj == view->controls[0]) action = MUSIC_PREVIOUS;
    else if (obj == view->controls[1]) action = view->toggle_action;
    else if (obj == view->controls[2]) action = MUSIC_NEXT;
    else return;
    if (view->actions & action) music_link_command(action, &view->link);
}

static void update(void *context, const music_state_t *state)
{
    stock_music_view_t *view = context;
    music_playback_t playback = state ? state->playback : MUSIC_DISCONNECTED;
    bool pause = playback == MUSIC_PLAYING || playback == MUSIC_BUFFERING;
    bool has_track = pause || playback == MUSIC_PAUSED;
    const char *title = "", *artist = "";
    const char *status;
    switch (playback) {
    case MUSIC_PLAYING: status = view->chinese ? "正在播放" : "Playing"; break;
    case MUSIC_PAUSED: status = view->chinese ? "已暂停" : "Paused"; break;
    case MUSIC_BUFFERING: status = view->chinese ? "正在缓冲" : "Buffering"; break;
    case MUSIC_IDLE: status = view->chinese ? "未播放" : "No active playback"; break;
    default: status = view->chinese ? "手机未连接" : "Phone disconnected"; break;
    }
    if (has_track) {
        title = state->title && *state->title ? state->title
            : (view->chinese ? "未知歌曲" : "Unknown track");
        artist = state->artist ? state->artist : "";
    }
    view->actions = has_track ? state->actions : 0;
    view->toggle_action = pause ? MUSIC_PAUSE : MUSIC_PLAY;
    stock_label_set_text(view->status, status);
    stock_label_set_text(view->title, title);
    stock_label_set_text(view->artist, artist);
    const char *toggle = view->chinese ? (pause ? "暂停" : "播放") : (pause ? "Pause" : "Play");
    stock_label_set_text(view->toggle, toggle);
    const music_command_t buttons[] = {MUSIC_PREVIOUS, view->toggle_action, MUSIC_NEXT};
    for (unsigned i = 0; i < 3; i++) {
        bool enabled = (view->actions & buttons[i]) != 0;
        uint32_t color = enabled ? (i == 1 ? 0x075648 : 0xE3EBEA) : 0xD0D8D5;
        stock_obj_set_bg_color(view->controls[i], stock_color_hex(color), 0);
        if (enabled) stock_obj_add_flags(view->controls[i], CLICKABLE);
        else stock_obj_clear_flags(view->controls[i], CLICKABLE);
        if (i == 1)
            stock_obj_set_text_color(view->toggle, stock_color_hex(enabled ? 0xFFFFFF : 0x172522), 0);
    }
}

static void deleted(stock_event_t *event)
{
    stock_music_view_t *view = stock_event_user_data(event);
    if (!view) return;
    stock_obj_t *root = view->root;
    void (*on_close)(stock_obj_t *, void *) = view->on_close;
    void *context = view->close_context;
    *view = (stock_music_view_t){0};
    if (on_close) on_close(root, context);
}

bool stock_music_view_open(stock_music_view_t *view, stock_obj_t *parent,
                           const stock_font_t *font,
                           bool chinese, music_link_write_fn write, void *context,
                           void (*on_close)(stock_obj_t *, void *))
{
    if (!view || !parent || view->root || (chinese && !font)) return false;
    view->chinese = chinese;
    view->root = panel(parent, 0, 24, 240, 248, 0xF8FBFA);
    if (!view->root) return false;
    stock_obj_on_event(view->root, deleted, DELETE, view);
    if (!label(view->root, 12, 17, 216, 26, font, 0x172522, chinese ? "手机音乐" : "Phone music", LONG_DOT))
        goto fail;
    view->status = label(view->root, 12, 60, 216, 26, font, 0x435950, "", LONG_DOT);
    view->title = label(view->root, 12, 94, 216, 50, font, 0x172522, "", LONG_SCROLL_CIRCULAR);
    view->artist = label(view->root, 12, 151, 216, 26, font, 0x435950, "", LONG_DOT);
    if (!view->status || !view->title || !view->artist) goto fail;
    for (unsigned i = 0; i < 3; i++) {
        stock_obj_t *button = panel(view->root, (int16_t)(12 + i * 74), 185, 68, 53, 0xD0D8D5);
        if (!button) goto fail;
        view->controls[i] = button;
        const char *caption = i == 0 ? (chinese ? "上一首" : "Prev")
            : (i == 2 ? (chinese ? "下一首" : "Next") : "");
        stock_obj_t *text = label(button, 4, 14, 59, 26, font,
                                  i == 1 ? 0x101F1D : 0x172522, caption, LONG_DOT);
        if (!text) goto fail;
        if (i == 1) view->toggle = text;
        stock_obj_on_event(button, clicked, CLICKED, view);
    }
    music_link_init(&view->link, update, view, write, context);
    view->on_close = on_close;
    view->close_context = context;
    update(view, NULL);
    return true;
fail:
    stock_music_view_close(view);
    return false;
}

void stock_music_view_close(stock_music_view_t *view)
{
    if (view->root) stock_obj_delete(view->root);
}

