#include "ui.h"

#include <unistd.h>

#include "app.h"
#include "audio.h"
#include "knock_ui.h"
#include "music_ui.h"
#include "settings_ui.h"
#include "status_bar.h"

#define VOLUME_POPUP_MS 1400

static lv_obj_t *status_label;
static lv_obj_t *music_button;
static lv_obj_t *main_screen;
static lv_obj_t *volume_popup;
static lv_obj_t *volume_popup_value;
static lv_obj_t *volume_popup_bar;
static uint32_t volume_popup_at;
static lv_font_t *music_font;

static void exit_clicked(lv_event_t *event)
{
    (void)event;
    app_request_exit();
}

/* 木槌落到木鱼上的瞬间出声，和画面里的落点对齐。 */
static void knock_hit(void)
{
    if (app.knock_ready && app.volume > 0 && !app.audio_error && knock_audio_play() < 0) {
        app.audio_error = true;
        lv_label_set_text(status_label, "Audio error");
    }
}

static void settings_clicked(lv_event_t *event)
{
    (void)event;
    settings_ui_open();
}

static void music_clicked(lv_event_t *event)
{
    (void)event;
    music_ui_open();
}

static void make_volume_popup(void)
{
    // 音量弹窗挂在顶层，敲击页、设置页和曲目页都能显示同一份音量。
    volume_popup = lv_obj_create(lv_layer_top());
    lv_obj_clear_flag(volume_popup, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(volume_popup, 176, LV_SIZE_CONTENT);
    lv_obj_center(volume_popup);
    lv_obj_set_flex_flow(volume_popup, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(volume_popup, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(volume_popup, 12, 0);
    lv_obj_set_style_pad_row(volume_popup, 5, 0);
    lv_obj_set_style_radius(volume_popup, 18, 0);
    lv_obj_set_style_bg_color(volume_popup, lv_color_hex(0x2A1E18), 0);
    lv_obj_set_style_bg_opa(volume_popup, LV_OPA_90, 0);
    lv_obj_set_style_border_width(volume_popup, 1, 0);
    lv_obj_set_style_border_color(volume_popup, lv_color_hex(0x523D30), 0);
    lv_obj_set_style_shadow_width(volume_popup, 20, 0);
    lv_obj_set_style_shadow_opa(volume_popup, LV_OPA_40, 0);

    lv_obj_t *icon = lv_label_create(volume_popup);
    lv_label_set_text(icon, LV_SYMBOL_VOLUME_MAX);
    lv_obj_set_style_text_font(icon, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(icon, lv_color_hex(0xFFD18A), 0);

    volume_popup_value = lv_label_create(volume_popup);
    lv_obj_set_style_text_font(volume_popup_value, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_color(volume_popup_value, lv_color_hex(0xFFF0D9), 0);

    volume_popup_bar = lv_bar_create(volume_popup);
    lv_obj_set_size(volume_popup_bar, 132, 6);
    lv_bar_set_range(volume_popup_bar, 0, 100);
    lv_obj_set_style_radius(volume_popup_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(volume_popup_bar, lv_color_hex(0x4A382C), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(volume_popup_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(volume_popup_bar, 3, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(volume_popup_bar, lv_color_hex(0xFFD18A), LV_PART_INDICATOR);

    lv_obj_add_flag(volume_popup, LV_OBJ_FLAG_HIDDEN);
}

void ui_show_volume_popup(void)
{
    lv_label_set_text_fmt(volume_popup_value, "%u", app.volume);
    lv_bar_set_value(volume_popup_bar, app.volume, LV_ANIM_ON);
    lv_obj_clear_flag(volume_popup, LV_OBJ_FLAG_HIDDEN);
    volume_popup_at = lv_tick_get();
}

void ui_volume_popup_poll(void)
{
    if (lv_obj_has_flag(volume_popup, LV_OBJ_FLAG_HIDDEN))
        return;
    if (lv_tick_elaps(volume_popup_at) >= VOLUME_POPUP_MS)
        lv_obj_add_flag(volume_popup, LV_OBJ_FLAG_HIDDEN);
}

void ui_style_screen(lv_obj_t *screen)
{
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x211812), 0);
    lv_obj_set_style_text_color(screen, lv_color_hex(0xFFF0D9), 0);
}

lv_obj_t *ui_make_button(lv_obj_t *parent, const char *text, lv_coord_t width,
                         lv_event_cb_t callback, void *data)
{
    lv_obj_t *button = lv_btn_create(parent);
    lv_obj_set_size(button, width, 44);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x523D30), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x3C2E27), LV_STATE_DISABLED);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, data);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

const lv_font_t *ui_music_font(void)
{
    return music_font;
}

lv_obj_t *ui_main_screen(void)
{
    return main_screen;
}

void ui_set_status_text(const char *text)
{
    lv_label_set_text(status_label, text);
}

void ui_set_music_enabled(bool enabled)
{
    if (enabled)
        lv_obj_clear_state(music_button, LV_STATE_DISABLED);
    else
        lv_obj_add_state(music_button, LV_STATE_DISABLED);
}

void ui_audio_ready_changed(void)
{
    lv_label_set_text(status_label, app.knock_ready ? "Wooden Fish" : "Audio error");
    lv_obj_clear_state(music_button, LV_STATE_DISABLED);
    settings_ui_audio_state_changed();
}

void ui_create(void)
{
    lv_ft_info_t font = {
        .name = "/usr/project/config/fonts/SourceHanSans-Regular.ttc",
        .weight = 16,
    };
    if (access(font.name, R_OK) == 0 && lv_ft_font_init(&font))
        music_font = font.font;

    main_screen = lv_scr_act();
    ui_style_screen(main_screen);

    status_label = lv_label_create(main_screen);
    lv_label_set_text(status_label, app.audio_enabled ? "Starting audio..." : "Wooden Fish (muted)");
    lv_obj_set_style_text_font(status_label, &lv_font_montserrat_20, 0);
    lv_obj_align(status_label, LV_ALIGN_TOP_MID, 0, 36);

    knock_ui_create(main_screen, knock_hit);

    lv_obj_t *settings = ui_make_button(main_screen, LV_SYMBOL_SETTINGS, 52, settings_clicked, NULL);
    lv_obj_set_style_text_font(settings, &lv_font_montserrat_20, 0);
    lv_obj_align(settings, LV_ALIGN_BOTTOM_MID, 84, -36);
    lv_obj_t *exit_button = ui_make_button(main_screen, "Exit", 64, exit_clicked, NULL);
    lv_obj_align(exit_button, LV_ALIGN_BOTTOM_MID, -84, -36);
    music_button = ui_make_button(main_screen, "Music", 86, music_clicked, NULL);
    lv_obj_align(music_button, LV_ALIGN_BOTTOM_MID, 0, -36);
    if (app.audio_enabled)
        lv_obj_add_state(music_button, LV_STATE_DISABLED);

    settings_ui_create();
    music_ui_create();
    status_bar_create();
    make_volume_popup();
}

void ui_destroy(void)
{
    if (!music_font)
        return;
    lv_ft_font_destroy(music_font);
    music_font = NULL;
}
