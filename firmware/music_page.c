#include "music_page.h"
#include <string.h>

#if LVGL_VERSION_MAJOR >= 9
#define music_button_create lv_button_create
#define music_active_input lv_indev_active
#else
#define music_button_create lv_btn_create
#define music_active_input lv_indev_get_act
#endif

static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

static const char *word(const music_page_t *page, const char *english, const char *chinese)
{
    return page->chinese ? chinese : english;
}

static void command_clicked(lv_event_t *event)
{
    music_page_t *page = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_current_target(event);
    if (!page->command || lv_obj_has_state(button, LV_STATE_DISABLED)) return;

    lv_indev_t *input = music_active_input();
    if (input && lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER &&
        lv_indev_get_gesture_dir(input) != LV_DIR_NONE) return;

    music_command_t command = page->toggle_command;
    if (button == page->previous) command = MUSIC_PREVIOUS;
    else if (button == page->next) command = MUSIC_NEXT;
    page->command(command, page->context);
}

static lv_obj_t *make_button(music_page_t *page, lv_obj_t *row,
                             const lv_font_t *font, const char *symbol, const char *caption)
{
    lv_obj_t *button = music_button_create(row);
    lv_obj_remove_style_all(button);
    lv_obj_set_height(button, 56);
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_style_radius(button, 9, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0xE3EBEA), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_set_style_opa(button, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_set_style_outline_width(button, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(button, lv_color_hex(0x075648), LV_STATE_FOCUSED);
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(button, 2, 0);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(button, command_clicked, LV_EVENT_CLICKED, page);

    lv_obj_t *icon = make_label(button, LV_FONT_DEFAULT, 0x172522);
    lv_label_set_text(icon, symbol);
    lv_obj_t *label = make_label(button, font, 0x172522);
    lv_label_set_text(label, caption);
    return button;
}

void music_page_create(music_page_t *page, lv_obj_t *parent,
                       const lv_font_t *text_font, const lv_font_t *title_font,
                       bool chinese, music_command_cb command, void *context)
{
    *page = (music_page_t){ .chinese = chinese, .command = command, .context = context };
    if (!text_font) text_font = LV_FONT_DEFAULT;
    if (!title_font) title_font = text_font;

    lv_obj_t *root = page->root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(root, lv_color_hex(0xF8FBFA), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(root, 12, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(root, 10, 0);

    lv_obj_t *header = make_label(root, text_font, 0x172522);
    lv_label_set_text(header, word(page, "Phone music", "手机音乐"));

    lv_obj_t *track = lv_obj_create(root);
    lv_obj_remove_style_all(track);
    lv_obj_clear_flag(track, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(track, lv_pct(100));
    lv_obj_set_flex_grow(track, 1);
    lv_obj_set_flex_flow(track, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(track, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(track, 7, 0);

    page->status = make_label(track, text_font, 0x435950);
    page->title = make_label(track, title_font, 0x172522);
    page->artist = make_label(track, text_font, 0x435950);
    lv_obj_set_width(page->title, lv_pct(100));
    lv_obj_set_width(page->artist, lv_pct(100));
    lv_label_set_long_mode(page->title, LV_LABEL_LONG_DOT);
    lv_label_set_long_mode(page->artist, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_height(page->title, lv_font_get_line_height(title_font) * 2, 0);
    lv_obj_set_style_max_height(page->artist, lv_font_get_line_height(text_font), 0);

    lv_obj_t *controls = lv_obj_create(root);
    lv_obj_remove_style_all(controls);
    lv_obj_clear_flag(controls, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(controls, lv_pct(100), 58);
    lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(controls, 6, 0);
    page->previous = make_button(page, controls, text_font, LV_SYMBOL_PREV, word(page, "Prev", "上一首"));
    page->toggle = make_button(page, controls, text_font, LV_SYMBOL_PLAY, word(page, "Play", "播放"));
    lv_obj_set_style_bg_color(page->toggle, lv_color_hex(0x075648), 0);
    page->toggle_icon = lv_obj_get_child(page->toggle, 0);
    page->toggle_label = lv_obj_get_child(page->toggle, 1);
    lv_obj_set_style_text_color(page->toggle_icon, lv_color_white(), 0);
    lv_obj_set_style_text_color(page->toggle_label, lv_color_white(), 0);
    page->next = make_button(page, controls, text_font, LV_SYMBOL_NEXT, word(page, "Next", "下一首"));
    music_page_update(page, NULL);
}

static void set_enabled(lv_obj_t *button, bool enabled)
{
    if (enabled) lv_obj_clear_state(button, LV_STATE_DISABLED);
    else lv_obj_add_state(button, LV_STATE_DISABLED);
}

static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

void music_page_update(music_page_t *page, const music_state_t *state)
{
    const music_playback_t playback = state ? state->playback : MUSIC_DISCONNECTED;
    const bool has_track = playback == MUSIC_PLAYING || playback == MUSIC_PAUSED || playback == MUSIC_BUFFERING;
    const unsigned actions = has_track && page->command ? state->actions : 0;
    const char *status;
    switch (playback) {
    case MUSIC_PLAYING: status = word(page, "Playing", "正在播放"); break;
    case MUSIC_PAUSED: status = word(page, "Paused", "已暂停"); break;
    case MUSIC_BUFFERING: status = word(page, "Buffering", "正在缓冲"); break;
    case MUSIC_IDLE: status = word(page, "No active playback", "未播放"); break;
    default: status = word(page, "Phone disconnected", "手机未连接"); break;
    }

    const char *title = has_track && state->title && *state->title ? state->title : "";
    const char *artist = has_track && state->artist ? state->artist : "";
    if (!*title && has_track) title = word(page, "Unknown track", "未知歌曲");
    set_text(page->status, status);
    set_text(page->title, title);
    set_text(page->artist, artist);

    const bool show_pause = playback == MUSIC_PLAYING || playback == MUSIC_BUFFERING;
    page->toggle_command = show_pause ? MUSIC_PAUSE : MUSIC_PLAY;
    set_text(page->toggle_icon, show_pause ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    set_text(page->toggle_label, show_pause ? word(page, "Pause", "暂停") : word(page, "Play", "播放"));
    set_enabled(page->previous, (actions & MUSIC_PREVIOUS) != 0);
    set_enabled(page->toggle, (actions & page->toggle_command) != 0);
    set_enabled(page->next, (actions & MUSIC_NEXT) != 0);
}
