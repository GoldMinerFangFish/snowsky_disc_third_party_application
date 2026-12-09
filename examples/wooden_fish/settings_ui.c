#include "settings_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "radio_ui.h"
#include "ui.h"
#include "version.h"

#define SETTING_ROW_HEIGHT 36
#define KEY_HIGHLIGHT_MS 180

typedef struct {
    const char *name;
    disc_hw_key key;
    lv_obj_t *indicator;
    bool pressed;
    uint32_t pressed_at;
} key_indicator;

typedef struct {
    unsigned int percent;
    unsigned int minimum;
    int (*apply)(unsigned int percent);
    lv_obj_t *value;
    lv_obj_t *minus;
    lv_obj_t *plus;
} percent_control;

static key_indicator key_indicators[] = {
    {.name = "Power", .key = DISC_HW_KEY_POWER},
    {.name = "Play", .key = DISC_HW_KEY_PLAY},
    {.name = "Vol -", .key = DISC_HW_KEY_VOLUME_DOWN},
    {.name = "Vol +", .key = DISC_HW_KEY_VOLUME_UP},
};

static percent_control volume = {.percent = 60, .apply = app_set_volume};
static percent_control brightness = {.minimum = APP_MIN_BRIGHTNESS, .apply = disc_hw_backlight_set};

static lv_obj_t *settings_screen;
static lv_obj_t *settings_list;
static lv_obj_t *settings_feedback;
static lv_obj_t *device_screen;
static lv_obj_t *device_status;
static lv_obj_t *about_screen;
static lv_obj_t *key_test_title;

static void refresh_percent_control(percent_control *control, bool available)
{
    if (available)
        lv_label_set_text_fmt(control->value, "%u%%", control->percent);
    else
        lv_label_set_text(control->value, "Unavailable");

    if (available && control->percent > control->minimum)
        lv_obj_clear_state(control->minus, LV_STATE_DISABLED);
    else
        lv_obj_add_state(control->minus, LV_STATE_DISABLED);
    if (available && control->percent < 100)
        lv_obj_clear_state(control->plus, LV_STATE_DISABLED);
    else
        lv_obj_add_state(control->plus, LV_STATE_DISABLED);
}

static void adjust_percent(lv_event_t *event)
{
    percent_control *control = lv_event_get_user_data(event);
    bool increase = lv_event_get_target(event) == control->plus;
    int next = (int)control->percent + (increase ? APP_SETTING_STEP : -APP_SETTING_STEP);
    if (next < (int)control->minimum)
        next = control->minimum;
    if (next > 100)
        next = 100;

    int result = control->apply(next);
    if (result != 0) {
        fprintf(stderr, "Cannot set %s: %s\n", control == &volume ? "volume" : "brightness", strerror(-result));
        lv_label_set_text(settings_feedback, control == &volume ? "Volume error" : "Brightness error");
        return;
    }

    control->percent = next;
    refresh_percent_control(control, true);
    lv_label_set_text(settings_feedback, "");
}

/* 设置页的每一项都是一行：左侧标题占满剩余宽度，右侧放控件或数值。 */
static lv_obj_t *make_setting_row(const char *title)
{
    lv_obj_t *row = lv_obj_create(settings_list);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(row, lv_pct(100), SETTING_ROW_HEIGHT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(row, 12, 0);
    lv_obj_set_style_pad_ver(row, 0, 0);
    lv_obj_set_style_pad_column(row, 5, 0);
    lv_obj_set_style_radius(row, 9, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(0x392A21), 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_text_color(row, lv_color_white(), 0);

    lv_obj_t *label = lv_label_create(row);
    lv_label_set_text(label, title);
    lv_obj_set_flex_grow(label, 1);
    return row;
}

static lv_obj_t *make_row_button(lv_obj_t *parent, const char *text, lv_event_cb_t callback, void *data)
{
    lv_obj_t *button = lv_btn_create(parent);
    lv_obj_set_size(button, 32, 26);
    lv_obj_set_style_radius(button, 7, 0);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x523D30), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x3C2E27), LV_STATE_DISABLED);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, data);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

/* 可点击的行，右侧显示数值或箭头。 */
static void make_link_row(const char *title, const char *value, lv_event_cb_t callback)
{
    lv_obj_t *row = make_setting_row(title);
    lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(row, lv_color_hex(0x4A382C), LV_STATE_PRESSED);

    lv_obj_t *label = lv_label_create(row);
    if (value)
        lv_label_set_text(label, value);
    else
        lv_label_set_text(label, LV_SYMBOL_RIGHT);
}

static void make_percent_control(percent_control *control, const char *title)
{
    lv_obj_t *row = make_setting_row(title);
    control->minus = make_row_button(row, "-", adjust_percent, control);
    control->value = lv_label_create(row);
    control->plus = make_row_button(row, "+", adjust_percent, control);
}

static void settings_back(lv_event_t *event)
{
    (void)event;
    lv_scr_load(ui_main_screen());
}

static void open_radio(lv_event_t *event)
{
    radio_ui_open(device_screen, ui_music_font(), lv_event_get_user_data(event) != NULL);
}

static void confirm_poweroff(lv_event_t *event)
{
    lv_obj_t *dialog = lv_event_get_current_target(event);
    uint16_t selection = lv_msgbox_get_active_btn(dialog);
    if (selection == LV_BTNMATRIX_BTN_NONE)
        return;
    lv_msgbox_close_async(dialog);
    if (selection != 1)
        return;

    if (access("/sbin/poweroff", X_OK) < 0 || geteuid() != 0) {
        lv_label_set_text(device_status, "Power off is unavailable");
        return;
    }
    app.poweroff_requested = true;
    app_request_exit();
}

static void open_poweroff(lv_event_t *event)
{
    (void)event;
    static const char *buttons[] = {"Cancel", "Power off", ""};
    lv_obj_t *dialog = lv_msgbox_create(NULL, "Power off", "Turn off this DISC?", buttons, false);
    lv_obj_center(dialog);
    lv_obj_add_event_cb(dialog, confirm_poweroff, LV_EVENT_VALUE_CHANGED, NULL);
}

static void device_back(lv_event_t *event)
{
    (void)event;
    lv_scr_load(settings_screen);
}

static void device_open(lv_event_t *event)
{
    (void)event;
    lv_scr_load(device_screen);
}

static void make_device_screen(void)
{
    device_screen = lv_obj_create(NULL);
    ui_style_screen(device_screen);
    lv_obj_t *title = lv_label_create(device_screen);
    lv_label_set_text(title, "Device demos");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 34);

    lv_obj_t *wifi_button = ui_make_button(device_screen, "Wi-Fi", 106, open_radio, NULL);
    lv_obj_align(wifi_button, LV_ALIGN_TOP_MID, -61, 88);
    lv_obj_t *bluetooth_button = ui_make_button(device_screen, "Bluetooth", 106, open_radio, "bluetooth");
    lv_obj_align(bluetooth_button, LV_ALIGN_TOP_MID, 61, 88);
    device_status = lv_label_create(device_screen);
    lv_obj_set_width(device_status, 238);
    lv_obj_set_style_text_align(device_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(device_status, "");
    lv_obj_align(device_status, LV_ALIGN_TOP_MID, 0, 151);

    lv_obj_t *power = ui_make_button(device_screen, "Power off", 118, open_poweroff, NULL);
    lv_obj_align(power, LV_ALIGN_TOP_MID, 0, 222);
    lv_obj_t *back = ui_make_button(device_screen, "Back", 96, device_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -28);
}

static void about_back(lv_event_t *event)
{
    (void)event;
    lv_scr_load(settings_screen);
}

static void about_open(lv_event_t *event)
{
    (void)event;
    lv_scr_load(about_screen);
}

/* 固件版本记录在 version.in 的 MAIN_OS_VER 里，按原厂习惯显示成 V主.次。 */
static void read_firmware_version(char *buffer, size_t size)
{
    long version = 0;
    char line[128];
    FILE *file = fopen("/etc/product_version/version.in", "r");
    if (file) {
        while (fgets(line, sizeof(line), file)) {
            if (strncmp(line, "MAIN_OS_VER=", 12) == 0) {
                version = strtol(line + 12, NULL, 10);
                break;
            }
        }
        fclose(file);
    }
    if (version > 0)
        snprintf(buffer, size, "V%ld.%02ld", version / 100, version % 100);
    else
        snprintf(buffer, size, "Unknown");
}

static void make_about_screen(void)
{
    about_screen = lv_obj_create(NULL);
    ui_style_screen(about_screen);

    lv_obj_t *title = lv_label_create(about_screen);
    lv_label_set_text(title, "About");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 30);

    lv_obj_t *name = lv_label_create(about_screen);
    lv_label_set_text(name, "Wooden Fish");
    lv_obj_set_style_text_font(name, &lv_font_montserrat_24, 0);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 84);

    lv_obj_t *version_label = lv_label_create(about_screen);
    lv_label_set_text_fmt(version_label, "Version %s", WOODEN_FISH_VERSION);
    lv_obj_align(version_label, LV_ALIGN_TOP_MID, 0, 126);

    char firmware[24];
    read_firmware_version(firmware, sizeof(firmware));
    lv_obj_t *firmware_label = lv_label_create(about_screen);
    lv_label_set_text_fmt(firmware_label, "Firmware %s", firmware);
    lv_obj_set_style_text_color(firmware_label, lv_color_hex(0xD6C2AE), 0);
    lv_obj_align(firmware_label, LV_ALIGN_TOP_MID, 0, 154);

    lv_obj_t *back = ui_make_button(about_screen, "Back", 84, about_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -40);
}

static void make_key_test(void)
{
    lv_obj_t *row = make_setting_row("Key test");
    key_test_title = lv_obj_get_child(row, 0);
    for (size_t index = 0; index < sizeof(key_indicators) / sizeof(key_indicators[0]); ++index) {
        key_indicator *key = &key_indicators[index];
        key->indicator = lv_obj_create(row);
        lv_obj_clear_flag(key->indicator, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(key->indicator, 44, 26);
        lv_obj_set_style_border_width(key->indicator, 0, 0);
        lv_obj_set_style_pad_all(key->indicator, 0, 0);
        lv_obj_set_style_radius(key->indicator, 7, 0);
        lv_obj_set_style_bg_color(key->indicator, lv_color_hex(0x523D30), 0);
        lv_obj_set_style_bg_color(key->indicator, lv_color_hex(0xFFD18A), LV_STATE_CHECKED);
        lv_obj_set_style_text_color(key->indicator, lv_color_hex(0x211812), LV_STATE_CHECKED);
        lv_obj_t *label = lv_label_create(key->indicator);
        lv_label_set_text(label, key->name);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
        lv_obj_center(label);
    }
}

static void make_settings(void)
{
    settings_screen = lv_obj_create(NULL);
    ui_style_screen(settings_screen);
    lv_obj_t *title = lv_label_create(settings_screen);
    lv_label_set_text(title, "Settings");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 30);

    settings_list = lv_obj_create(settings_screen);
    lv_obj_clear_flag(settings_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(settings_list, 300, LV_SIZE_CONTENT);
    lv_obj_align(settings_list, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_flex_flow(settings_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(settings_list, 0, 0);
    lv_obj_set_style_pad_row(settings_list, 4, 0);
    lv_obj_set_style_border_width(settings_list, 0, 0);
    lv_obj_set_style_bg_opa(settings_list, LV_OPA_TRANSP, 0);

    // 顺序固定：音量、亮度、按键测试、设备、关于。
    make_percent_control(&volume, "Volume");
    make_percent_control(&brightness, "Brightness");
    make_key_test();
    make_link_row("Device", NULL, device_open);
    make_link_row("About", WOODEN_FISH_VERSION, about_open);

    settings_feedback = lv_label_create(settings_screen);
    lv_obj_align(settings_feedback, LV_ALIGN_TOP_MID, 0, 264);
    lv_obj_t *back = ui_make_button(settings_screen, "Back", 76, settings_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -26);
}

void settings_ui_create(void)
{
    make_settings();
    make_device_screen();
    make_about_screen();
}

void settings_ui_open(void)
{
    settings_ui_refresh_volume();
    int result = disc_hw_backlight_get(&brightness.percent);
    if (result != 0)
        fprintf(stderr, "Cannot get brightness: %s\n", strerror(-result));
    refresh_percent_control(&brightness, result == 0);
    lv_label_set_text(settings_feedback, "");
    lv_scr_load(settings_screen);
}

void settings_ui_refresh_volume(void)
{
    volume.percent = app.volume;
    refresh_percent_control(&volume, app.audio != NULL);
}

void settings_ui_audio_state_changed(void)
{
    settings_ui_refresh_volume();
}

void settings_ui_feedback(const char *text)
{
    if (settings_feedback)
        lv_label_set_text(settings_feedback, text);
}

void settings_ui_set_keys_available(bool available)
{
    if (key_test_title)
        lv_label_set_text(key_test_title, available ? "Key test" : "Keys N/A");
}

void settings_ui_key_event(disc_hw_key key, int value)
{
    for (size_t index = 0; index < sizeof(key_indicators) / sizeof(key_indicators[0]); ++index) {
        key_indicator *indicator = &key_indicators[index];
        if (key != indicator->key)
            continue;
        if (value == 0) {
            indicator->pressed = false;
        } else if ((value == 1 || value == 2) && !indicator->pressed) {
            indicator->pressed = true;
            indicator->pressed_at = lv_tick_get();
            lv_obj_add_state(indicator->indicator, LV_STATE_CHECKED);
        }
        break;
    }
}

void settings_ui_key_tick(void)
{
    for (size_t index = 0; index < sizeof(key_indicators) / sizeof(key_indicators[0]); ++index) {
        key_indicator *indicator = &key_indicators[index];
        if (!indicator->pressed && lv_tick_elaps(indicator->pressed_at) >= KEY_HIGHLIGHT_MS)
            lv_obj_clear_state(indicator->indicator, LV_STATE_CHECKED);
    }
}
