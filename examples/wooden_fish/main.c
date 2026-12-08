#include "audio.h"
#include "music.h"
#include "disc_hw.h"
#include "lvgl/lvgl.h"
#include "fbdev.h"
#include "evdev.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <glob.h>
#include <limits.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SCREEN_SIZE 360
#define TOUCH_NAME "cst816t"
#define SETTING_STEP 10
#define MIN_BRIGHTNESS 10
#define KEY_HIGHLIGHT_MS 180
#define VOLUME_POPUP_MS 1400
#define TF_ROOT "/tmp/sdcard"
#define MUSIC_PAGE_SIZE 24
#define KNOCK_RATE 48000

typedef struct {
    const char *name;
    disc_hw_key key;
    lv_obj_t *indicator;
    bool pressed;
    uint32_t pressed_at;
} key_indicator;

static key_indicator key_indicators[] = {
    {.name = "Power", .key = DISC_HW_KEY_POWER},
    {.name = "Play", .key = DISC_HW_KEY_PLAY},
    {.name = "Vol -", .key = DISC_HW_KEY_VOLUME_DOWN},
    {.name = "Vol +", .key = DISC_HW_KEY_VOLUME_UP},
};

typedef struct {
    unsigned int percent;
    unsigned int minimum;
    int (*apply)(unsigned int percent);
    lv_obj_t *value;
    lv_obj_t *minus;
    lv_obj_t *plus;
} percent_control;

typedef struct {
    pthread_t thread;
    atomic_bool finished;
    unsigned int initial_volume;
    disc_hw_audio *session;
} audio_startup;

static volatile sig_atomic_t exiting;
static bool audio_enabled = true;
static bool audio_error;
static bool knock_ready;
static disc_hw_audio *audio_session;
static unsigned long knocks;
static lv_obj_t *counter;
static lv_obj_t *status_label;
static lv_obj_t *main_screen;
static lv_obj_t *settings_screen;
static lv_obj_t *settings_feedback;
static lv_obj_t *volume_popup;
static lv_obj_t *volume_popup_value;
static lv_obj_t *volume_popup_bar;
static uint32_t volume_popup_at;
static lv_obj_t *key_test_title;
static lv_obj_t *music_button;
static lv_obj_t *music_screen;
static lv_obj_t *music_list;
static lv_obj_t *music_path_label;
static lv_obj_t *music_status_label;
static lv_obj_t *music_prev;
static lv_obj_t *music_next;
static lv_font_t *music_font;
static char music_dir[PATH_MAX] = TF_ROOT;
static unsigned int music_page;
static music_status displayed_music_status;
static int key_fd = -1;
static lv_color_t pixels[SCREEN_SIZE * SCREEN_SIZE];

static void request_exit(int signal_number)
{
    (void)signal_number;
    exiting = 1;
}

static void exit_clicked(lv_event_t *event)
{
    (void)event;
    exiting = 1;
}

static int apply_volume(disc_hw_audio *session, unsigned int percent)
{
    static const unsigned int attenuation_by_step[] = {
        255, 92, 88, 84, 80, 76, 72, 54, 36, 18, 0,
    };
    unsigned int attenuation = attenuation_by_step[percent / SETTING_STEP];
    // 敲击音效和曲目共用同一个 DAC 会话，也共用这一份衰减值。
    music_set_attenuation(attenuation);
    return disc_hw_audio_set_attenuation(session, attenuation, attenuation);
}

static int set_volume(unsigned int percent)
{
    return apply_volume(audio_session, percent);
}

static percent_control volume = {.percent = 60, .apply = set_volume};
static percent_control brightness = {.minimum = MIN_BRIGHTNESS, .apply = disc_hw_backlight_set};

static disc_hw_audio *open_knock_audio(unsigned int initial_volume)
{
    disc_hw_audio *session = NULL;
    int result = disc_hw_audio_open(&session, KNOCK_RATE);
    if (result != 0) {
        fprintf(stderr, "Cannot initialize DISC audio: %s\n", strerror(-result));
        return NULL;
    }
    if (knock_audio_open(DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE) < 0) {
        disc_hw_audio_close(session);
        return NULL;
    }
    result = apply_volume(session, initial_volume);
    if (result != 0)
        fprintf(stderr, "Cannot set initial volume: %s\n", strerror(-result));
    return session;
}

static void *start_audio_worker(void *argument)
{
    audio_startup *startup = argument;
    startup->session = open_knock_audio(startup->initial_volume);
    atomic_store(&startup->finished, true);
    return NULL;
}

static void finish_audio_startup(audio_startup *startup)
{
    pthread_join(startup->thread, NULL);
    audio_session = startup->session;
    knock_ready = audio_session != NULL;
}

static void knock_clicked(lv_event_t *event)
{
    (void)event;
    lv_label_set_text_fmt(counter, "%lu", ++knocks);
    if (knock_ready && volume.percent > 0 && !audio_error && knock_audio_play() < 0) {
        audio_error = true;
        lv_label_set_text(status_label, "Audio error");
    }
}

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
    int next = (int)control->percent + (increase ? SETTING_STEP : -SETTING_STEP);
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

static void show_volume_popup(void)
{
    lv_label_set_text_fmt(volume_popup_value, "%u", volume.percent);
    lv_bar_set_value(volume_popup_bar, volume.percent, LV_ANIM_ON);
    lv_obj_clear_flag(volume_popup, LV_OBJ_FLAG_HIDDEN);
    volume_popup_at = lv_tick_get();
}

static void update_volume_popup(void)
{
    if (lv_obj_has_flag(volume_popup, LV_OBJ_FLAG_HIDDEN))
        return;
    if (lv_tick_elaps(volume_popup_at) >= VOLUME_POPUP_MS)
        lv_obj_add_flag(volume_popup, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *make_button(lv_obj_t *screen, const char *text, lv_coord_t width,
                             lv_event_cb_t callback, void *data)
{
    lv_obj_t *button = lv_btn_create(screen);
    lv_obj_set_size(button, width, 44);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x523D30), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x3C2E27), LV_STATE_DISABLED);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, data);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

static void make_percent_control(percent_control *control, const char *title, lv_coord_t top)
{
    lv_obj_t *label = lv_label_create(settings_screen);
    lv_label_set_text(label, title);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, top);

    control->value = lv_label_create(settings_screen);
    lv_obj_align(control->value, LV_ALIGN_TOP_MID, 0, top + 35);
    control->minus = make_button(settings_screen, "-", 50, adjust_percent, control);
    lv_obj_align(control->minus, LV_ALIGN_TOP_MID, -88, top + 24);
    control->plus = make_button(settings_screen, "+", 50, adjust_percent, control);
    lv_obj_align(control->plus, LV_ALIGN_TOP_MID, 88, top + 24);
}

static void close_keys(void)
{
    if (key_fd < 0)
        return;

    close(key_fd);
    key_fd = -1;
}

static void adjust_volume(int step)
{
    if (!audio_session)
        return;

    int next = (int)volume.percent + step * SETTING_STEP;
    if (next < 0)
        next = 0;
    if (next > 100)
        next = 100;

    if ((unsigned int)next != volume.percent) {
        int result = set_volume((unsigned int)next);
        if (result != 0) {
            fprintf(stderr, "Cannot set volume: %s\n", strerror(-result));
            lv_label_set_text(settings_feedback, "Volume error");
            show_volume_popup();
            return;
        }
        volume.percent = (unsigned int)next;
        refresh_percent_control(&volume, true);
        lv_label_set_text(settings_feedback, "");
    }
    show_volume_popup();
}

static void update_keys(void)
{
    if (key_fd < 0)
        return;

    for (unsigned int count = 0; count < 32; ++count) {
        unsigned int code;
        int value;
        int result = disc_hw_keys_read(key_fd, &code, &value);
        if (result != 1) {
            if (result != -EAGAIN && result != -EINTR) {
                close_keys();
                lv_label_set_text(key_test_title, "Keys unavailable");
            }
            break;
        }
        disc_hw_key physical_key = disc_hw_key_from_code(code);
        if (value == 1 && physical_key == DISC_HW_KEY_VOLUME_UP)
            adjust_volume(1);
        else if (value == 1 && physical_key == DISC_HW_KEY_VOLUME_DOWN)
            adjust_volume(-1);

        for (size_t index = 0; index < sizeof(key_indicators) / sizeof(key_indicators[0]); ++index) {
            key_indicator *key = &key_indicators[index];
            if (physical_key != key->key)
                continue;
            if (value == 0) {
                key->pressed = false;
            } else if ((value == 1 || value == 2) && !key->pressed) {
                key->pressed = true;
                key->pressed_at = lv_tick_get();
                lv_obj_add_state(key->indicator, LV_STATE_CHECKED);
            }
            break;
        }
    }

    for (size_t index = 0; index < sizeof(key_indicators) / sizeof(key_indicators[0]); ++index) {
        key_indicator *key = &key_indicators[index];
        if (!key->pressed && lv_tick_elaps(key->pressed_at) >= KEY_HIGHLIGHT_MS)
            lv_obj_clear_state(key->indicator, LV_STATE_CHECKED);
    }
}

static void settings_back(lv_event_t *event)
{
    (void)event;
    lv_scr_load(main_screen);
}

static void settings_open(lv_event_t *event)
{
    (void)event;
    refresh_percent_control(&volume, audio_session != NULL);
    int result = disc_hw_backlight_get(&brightness.percent);
    if (result != 0)
        fprintf(stderr, "Cannot get brightness: %s\n", strerror(-result));
    refresh_percent_control(&brightness, result == 0);
    lv_label_set_text(settings_feedback, "");
    lv_scr_load(settings_screen);
}

static void style_screen(lv_obj_t *screen)
{
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x211812), 0);
    lv_obj_set_style_text_color(screen, lv_color_hex(0xFFF0D9), 0);
}

static void render_music_directory(void);

static bool track_name(const char *name)
{
    const char *extension = strrchr(name, '.');
    return extension && (!strcasecmp(extension, ".wav") ||
                         !strcasecmp(extension, ".flac") || !strcasecmp(extension, ".mp3"));
}

static int visible_music_entry(const struct dirent *entry)
{
    return entry->d_name[0] != '.' &&
           (entry->d_type == DT_DIR || entry->d_type == DT_UNKNOWN || track_name(entry->d_name));
}

static void music_entry_deleted(lv_event_t *event)
{
    free(lv_event_get_user_data(event));
}

static void music_entry_clicked(lv_event_t *event)
{
    const char *name = lv_event_get_user_data(event);
    char path[PATH_MAX];
    int length = snprintf(path, sizeof(path), "%s/%s", music_dir, name);
    struct stat entry;
    if (length < 0 || length >= (int)sizeof(path) || lstat(path, &entry) < 0) {
        lv_label_set_text(music_status_label, "File unavailable");
        return;
    }
    if (S_ISDIR(entry.st_mode)) {
        memcpy(music_dir, path, length + 1);
        music_page = 0;
        render_music_directory();
    } else if (S_ISREG(entry.st_mode) && track_name(name)) {
        if (!audio_session) {
            lv_label_set_text(music_status_label, audio_enabled ? "Audio error" : "Audio disabled");
            return;
        }
        int result = music_play(audio_session, path);
        displayed_music_status = result == 0 ? MUSIC_OPENING : MUSIC_STOPPED;
        lv_label_set_text(music_status_label, result == 0 ? "Opening track..." : "Cannot start playback");
    }
}

static void render_music_directory(void)
{
    lv_obj_clean(music_list);
    lv_obj_scroll_to_y(music_list, 0, LV_ANIM_OFF);
    lv_label_set_text(music_path_label, music_dir);
    lv_obj_add_state(music_next, LV_STATE_DISABLED);
    if (music_page)
        lv_obj_clear_state(music_prev, LV_STATE_DISABLED);
    else
        lv_obj_add_state(music_prev, LV_STATE_DISABLED);

    struct dirent **entries;
    int count = scandir(music_dir, &entries, visible_music_entry, alphasort);
    if (count < 0) {
        lv_label_set_text(lv_label_create(music_list), "Cannot open directory");
        return;
    }

    unsigned int offset = music_page * MUSIC_PAGE_SIZE;
    unsigned int visible = 0;
    int directory = open(music_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    for (int index = 0; index < count; ++index) {
        const char *name = entries[index]->d_name;
        struct stat entry;
        if (directory >= 0 && fstatat(directory, name, &entry, AT_SYMLINK_NOFOLLOW) == 0 &&
            (S_ISDIR(entry.st_mode) || (S_ISREG(entry.st_mode) && track_name(name)))) {
            if (visible == offset + MUSIC_PAGE_SIZE)
                lv_obj_clear_state(music_next, LV_STATE_DISABLED);
            if (visible >= offset && visible < offset + MUSIC_PAGE_SIZE) {
                char *button_name = strdup(name);
                if (button_name) {
                    lv_obj_t *button = make_button(music_list, "", 236, music_entry_clicked, button_name);
                    lv_obj_add_event_cb(button, music_entry_deleted, LV_EVENT_DELETE, button_name);
                    lv_obj_t *label = lv_obj_get_child(button, 0);
                    lv_obj_set_width(label, 216);
                    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
                    if (music_font)
                        lv_obj_set_style_text_font(label, music_font, 0);
                    lv_label_set_text_fmt(label, "%s%s", S_ISDIR(entry.st_mode) ? "/ " : "", name);
                }
            }
            ++visible;
        }
        free(entries[index]);
    }
    if (directory >= 0)
        close(directory);
    free(entries);
    if (visible <= offset)
        lv_label_set_text(lv_label_create(music_list), directory < 0 ? "Cannot open directory" : "No tracks or folders");
}

static void music_navigate(lv_event_t *event)
{
    lv_obj_t *button = lv_event_get_target(event);
    if (button == music_prev) {
        --music_page;
    } else if (button == music_next) {
        ++music_page;
    } else {
        if (strcmp(music_dir, TF_ROOT) != 0)
            *strrchr(music_dir, '/') = '\0';
        music_page = 0;
    }
    render_music_directory();
}

static void update_music_status(void)
{
    static const char *const messages[] = {
        [MUSIC_STOPPED] = "Stopped",
        [MUSIC_OPENING] = "Opening track...",
        [MUSIC_PLAYING] = "Playing",
        [MUSIC_FINISHED] = "Track finished",
        [MUSIC_DECODER_UNAVAILABLE] = "FiiO decoder unavailable",
        [MUSIC_DECODE_ERROR] = "Track decode failed",
        [MUSIC_OUTPUT_ERROR] = "Audio output failed",
    };
    music_status status = music_get_status();
    if (status != displayed_music_status) {
        displayed_music_status = status;
        lv_label_set_text(music_status_label, messages[status]);
    }
}

static void music_stop_clicked(lv_event_t *event)
{
    (void)event;
    music_stop();
    displayed_music_status = MUSIC_STOPPED;
    lv_label_set_text(music_status_label, "Stopped");
}

static void music_back(lv_event_t *event)
{
    music_stop_clicked(event);
    if (audio_session) {
        knock_ready = disc_hw_audio_set_rate(audio_session, KNOCK_RATE) == 0 &&
                      knock_audio_open(DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE) == 0;
        audio_error = !knock_ready;
        // 切回敲击采样率同样会重配 DAC，重新写入全局音量。
        if (knock_ready && set_volume(volume.percent) != 0)
            fprintf(stderr, "Cannot restore volume\n");
        lv_label_set_text(status_label, knock_ready ? "Wooden Fish" : "Audio error");
    }
    lv_scr_load(main_screen);
}

static void music_open(lv_event_t *event)
{
    (void)event;
    if (knock_ready) {
        knock_audio_close();
        knock_ready = false;
    }
    strcpy(music_dir, TF_ROOT);
    music_page = 0;
    render_music_directory();
    lv_label_set_text(music_status_label, "Select a track");
    lv_scr_load(music_screen);
}

static void make_music_screen(void)
{
    lv_ft_info_t font = {
        .name = "/usr/project/config/fonts/SourceHanSans-Regular.ttc",
        .weight = 16,
    };
    if (access(font.name, R_OK) == 0 && lv_ft_font_init(&font))
        music_font = font.font;

    music_screen = lv_obj_create(NULL);
    style_screen(music_screen);
    music_prev = make_button(music_screen, LV_SYMBOL_LEFT, 52, music_navigate, NULL);
    lv_obj_align(music_prev, LV_ALIGN_TOP_MID, -70, 37);
    lv_obj_t *up = make_button(music_screen, "Up", 62, music_navigate, NULL);
    lv_obj_align(up, LV_ALIGN_TOP_MID, 0, 37);
    music_next = make_button(music_screen, LV_SYMBOL_RIGHT, 52, music_navigate, NULL);
    lv_obj_align(music_next, LV_ALIGN_TOP_MID, 70, 37);

    music_path_label = lv_label_create(music_screen);
    lv_obj_set_width(music_path_label, 220);
    lv_label_set_long_mode(music_path_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(music_path_label, LV_TEXT_ALIGN_CENTER, 0);
    if (music_font)
        lv_obj_set_style_text_font(music_path_label, music_font, 0);
    lv_obj_align(music_path_label, LV_ALIGN_TOP_MID, 0, 86);

    music_list = lv_obj_create(music_screen);
    lv_obj_set_size(music_list, 260, 145);
    lv_obj_align(music_list, LV_ALIGN_TOP_MID, 0, 109);
    lv_obj_set_flex_flow(music_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(music_list, 8, 0);
    lv_obj_set_style_pad_row(music_list, 5, 0);
    lv_obj_set_style_bg_color(music_list, lv_color_hex(0x392A21), 0);
    lv_obj_set_style_border_width(music_list, 0, 0);
    lv_obj_set_scroll_dir(music_list, LV_DIR_VER);

    music_status_label = lv_label_create(music_screen);
    lv_obj_align(music_status_label, LV_ALIGN_TOP_MID, 0, 258);
    lv_obj_t *back = make_button(music_screen, "Back", 78, music_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, -48, -34);
    lv_obj_t *stop = make_button(music_screen, "Stop", 78, music_stop_clicked, NULL);
    lv_obj_align(stop, LV_ALIGN_BOTTOM_MID, 48, -34);
}

static void make_key_test(void)
{
    key_test_title = lv_label_create(settings_screen);
    lv_obj_align(key_test_title, LV_ALIGN_TOP_MID, 0, 210);
    for (size_t index = 0; index < sizeof(key_indicators) / sizeof(key_indicators[0]); ++index) {
        key_indicator *key = &key_indicators[index];
        key->indicator = lv_obj_create(settings_screen);
        lv_obj_clear_flag(key->indicator, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(key->indicator, 62, 32);
        lv_obj_align(key->indicator, LV_ALIGN_TOP_MID, 68 * (lv_coord_t)index - 102, 233);
        lv_obj_set_style_border_width(key->indicator, 0, 0);
        lv_obj_set_style_pad_all(key->indicator, 0, 0);
        lv_obj_set_style_radius(key->indicator, 8, 0);
        lv_obj_set_style_bg_color(key->indicator, lv_color_hex(0x523D30), 0);
        lv_obj_set_style_bg_color(key->indicator, lv_color_hex(0xFFD18A), LV_STATE_CHECKED);
        lv_obj_set_style_text_color(key->indicator, lv_color_hex(0x211812), LV_STATE_CHECKED);
        lv_obj_t *label = lv_label_create(key->indicator);
        lv_label_set_text(label, key->name);
        lv_obj_center(label);
    }
}

static void make_settings(void)
{
    settings_screen = lv_obj_create(NULL);
    style_screen(settings_screen);
    lv_obj_t *title = lv_label_create(settings_screen);
    lv_label_set_text(title, "Settings");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 27);

    make_percent_control(&volume, "Volume", 60);
    make_percent_control(&brightness, "Brightness", 133);
    make_key_test();
    settings_feedback = lv_label_create(settings_screen);
    lv_obj_align(settings_feedback, LV_ALIGN_TOP_MID, 0, 269);
    lv_obj_t *back = make_button(settings_screen, "Back", 110, settings_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -24);
}

static void make_page(void)
{
    main_screen = lv_scr_act();
    lv_obj_t *screen = main_screen;
    style_screen(screen);

    status_label = lv_label_create(screen);
    lv_label_set_text(status_label, audio_enabled ? "Starting audio..." : "Wooden Fish (muted)");
    lv_obj_set_style_text_font(status_label, &lv_font_montserrat_20, 0);
    lv_obj_align(status_label, LV_ALIGN_TOP_MID, 0, 36);

    counter = lv_label_create(screen);
    lv_label_set_text(counter, "0");
    lv_obj_set_style_text_font(counter, &lv_font_montserrat_48, 0);
    lv_obj_align(counter, LV_ALIGN_TOP_MID, 0, 75);

    lv_obj_t *knock = lv_btn_create(screen);
    lv_obj_set_size(knock, 190, 112);
    lv_obj_align(knock, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(knock, 52, 0);
    lv_obj_set_style_bg_color(knock, lv_color_hex(0xA3542D), 0);
    lv_obj_set_style_bg_color(knock, lv_color_hex(0x79381C), LV_STATE_PRESSED);
    lv_obj_add_event_cb(knock, knock_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(knock);
    lv_label_set_text(label, "Knock");
    lv_obj_set_style_text_font(label, &lv_font_montserrat_24, 0);
    lv_obj_center(label);

    lv_obj_t *settings = make_button(screen, LV_SYMBOL_SETTINGS, 52, settings_open, NULL);
    lv_obj_set_style_text_font(settings, &lv_font_montserrat_20, 0);
    lv_obj_align(settings, LV_ALIGN_BOTTOM_MID, 84, -36);
    lv_obj_t *exit_button = make_button(screen, "Exit", 64, exit_clicked, NULL);
    lv_obj_align(exit_button, LV_ALIGN_BOTTOM_MID, -84, -36);
    music_button = make_button(screen, "Music", 86, music_open, NULL);
    lv_obj_align(music_button, LV_ALIGN_BOTTOM_MID, 0, -36);
    if (audio_enabled)
        lv_obj_add_state(music_button, LV_STATE_DISABLED);
    make_settings();
    make_music_screen();
    make_volume_popup();
}

static bool open_touch(const char *path)
{
    if (path)
        return evdev_set_file(path);

    glob_t devices = {0};
    bool opened = false;
    if (glob("/dev/input/event*", 0, NULL, &devices) == 0) {
        for (size_t i = 0; i < devices.gl_pathc; ++i) {
            char name[64] = {0};
            int fd = open(devices.gl_pathv[i], O_RDONLY | O_CLOEXEC);
            if (fd < 0)
                continue;
            int result = ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
            close(fd);
            if (result > 0 && strcmp(name, TOUCH_NAME) == 0) {
                opened = evdev_set_file(devices.gl_pathv[i]);
                break;
            }
        }
    }
    globfree(&devices);
    return opened;
}

static void read_touch(lv_indev_drv_t *driver, lv_indev_data_t *data)
{
    data->continue_reading = evdev_read(driver, data);
}

static uint32_t monotonic_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)((uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000);
}

static int run_ui(const char *touch_path)
{
    int result = -1;
    audio_startup startup = {.initial_volume = volume.percent};
    bool audio_starting = false;
    struct fb_var_screeninfo original;
    int framebuffer = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (framebuffer < 0) {
        perror("open /dev/fb0");
        return -1;
    }
    if (ioctl(framebuffer, FBIOGET_VSCREENINFO, &original) < 0) {
        perror("FBIOGET_VSCREENINFO");
        close(framebuffer);
        return -1;
    }
    if (original.xres != SCREEN_SIZE || original.yres != SCREEN_SIZE ||
        original.bits_per_pixel != 32 || original.yres_virtual < 2 * SCREEN_SIZE) {
        fprintf(stderr, "Expected a 360x360 32-bit framebuffer with two pages\n");
        close(framebuffer);
        return -1;
    }
    if (!open_touch(touch_path)) {
        fprintf(stderr, "Cannot open touch device: %s\n", touch_path ? touch_path : TOUCH_NAME);
        close(framebuffer);
        return -1;
    }

    lv_init();
    fbdev_init();
    if (!fbdev_is_ready()) {
        fprintf(stderr, "Framebuffer page flipping is unavailable\n");
        goto cleanup;
    }

    lv_disp_draw_buf_t buffer;
    lv_disp_draw_buf_init(&buffer, pixels, NULL, SCREEN_SIZE * SCREEN_SIZE);
    lv_disp_drv_t display;
    lv_disp_drv_init(&display);
    display.draw_buf = &buffer;
    display.flush_cb = fbdev_flush;
    display.hor_res = SCREEN_SIZE;
    display.ver_res = SCREEN_SIZE;
    display.rotated = LV_DISP_ROT_180;
    display.sw_rotate = 1;
    if (!lv_disp_drv_register(&display))
        goto cleanup;

    lv_indev_drv_t touch;
    lv_indev_drv_init(&touch);
    touch.type = LV_INDEV_TYPE_POINTER;
    touch.read_cb = read_touch;
    if (!lv_indev_drv_register(&touch))
        goto cleanup;

    make_page();
    lv_refr_now(NULL);
    if (audio_enabled && !exiting && fbdev_is_ready()) {
        int error = pthread_create(&startup.thread, NULL, start_audio_worker, &startup);
        if (error == 0) {
            audio_starting = true;
        } else {
            fprintf(stderr, "Cannot start audio worker: %s\n", strerror(error));
            lv_label_set_text(status_label, "Audio error");
            lv_obj_clear_state(music_button, LV_STATE_DISABLED);
        }
    }
    key_fd = disc_hw_keys_open();
    lv_label_set_text(key_test_title, key_fd >= 0 ? "Key test" : "Keys unavailable");
    uint32_t previous = monotonic_ms();
    while (!exiting && fbdev_is_ready()) {
        uint32_t now = monotonic_ms();
        lv_tick_inc(now - previous);
        previous = now;
        if (audio_starting && atomic_load(&startup.finished)) {
            finish_audio_startup(&startup);
            audio_starting = false;
            lv_label_set_text(status_label, knock_ready ? "Wooden Fish" : "Audio error");
            lv_obj_clear_state(music_button, LV_STATE_DISABLED);
            if (lv_scr_act() == settings_screen)
                refresh_percent_control(&volume, knock_ready);
        }
        update_keys();
        update_volume_popup();
        if (lv_scr_act() == music_screen)
            update_music_status();
        lv_timer_handler();
        usleep(5000);
    }
    result = fbdev_is_ready() ? 0 : -1;

cleanup:
    if (audio_starting)
        finish_audio_startup(&startup);
    close_keys();
    if (music_screen) {
        if (lv_scr_act() == music_screen)
            lv_scr_load(main_screen);
        lv_obj_del(music_screen);
        if (music_font)
            lv_ft_font_destroy(music_font);
    }
    evdev_close();
    fbdev_exit();
    if (ioctl(framebuffer, FBIOPAN_DISPLAY, &original) < 0) {
        perror("restore framebuffer page");
        result = -1;
    }
    close(framebuffer);
    return result;
}

static int parse_number(const char *text, unsigned int *value)
{
    if (*text < '0' || *text > '9')
        return -1;
    char *end;
    errno = 0;
    unsigned long parsed = strtoul(text, &end, 10);
    if (*end || errno == ERANGE || parsed > UINT_MAX)
        return -1;
    *value = (unsigned int)parsed;
    return 0;
}

static void usage(FILE *stream)
{
    fputs("Usage: wooden_fish [--no-audio | --audio-test] [--card N] [--device N]\n"
          "                   [--touch /dev/input/eventN]\n"
          "       wooden_fish --help\n", stream);
}

int main(int argc, char **argv)
{
    static const struct option options[] = {
        {"no-audio", no_argument, NULL, 'n'},
        {"audio-test", no_argument, NULL, 'a'},
        {"card", required_argument, NULL, 'c'},
        {"device", required_argument, NULL, 'd'},
        {"touch", required_argument, NULL, 't'},
        {"help", no_argument, NULL, 'h'},
        {0}
    };
    bool audio_test = false;
    unsigned int card = DISC_HW_PCM_CARD;
    unsigned int device = DISC_HW_PCM_DEVICE;
    const char *touch_path = NULL;
    int option;
    while ((option = getopt_long(argc, argv, "", options, NULL)) != -1) {
        switch (option) {
        case 'n':
            audio_enabled = false;
            break;
        case 'a':
            audio_test = true;
            break;
        case 'c':
            if (parse_number(optarg, &card) < 0)
                goto invalid;
            break;
        case 'd':
            if (parse_number(optarg, &device) < 0)
                goto invalid;
            break;
        case 't':
            touch_path = optarg;
            break;
        case 'h':
            usage(stdout);
            return EXIT_SUCCESS;
        default:
            goto invalid;
        }
    }
    if (optind != argc || (audio_test && (!audio_enabled || touch_path)))
        goto invalid;

    struct sigaction action = {.sa_handler = request_exit};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    if (audio_enabled) {
        const char *audio_mode = getenv("FIIO_APP_AUDIO_MODE");
        if (audio_mode && strcmp(audio_mode, "managed") == 0) {
            fprintf(stderr, "Reinstall app.json to enable self-managed DISC audio\n");
            return EXIT_FAILURE;
        }
        if (card != DISC_HW_PCM_CARD || device != DISC_HW_PCM_DEVICE) {
            fprintf(stderr, "DISC audio requires hw:%d,%d\n", DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE);
            return EXIT_FAILURE;
        }
    }
    if (audio_test) {
        audio_session = open_knock_audio(volume.percent);
        if (!audio_session)
            return EXIT_FAILURE;
        knock_ready = true;
    }
    int result = audio_test ? knock_audio_test() : run_ui(touch_path);
    music_stop();
    if (knock_ready && knock_audio_close() < 0)
        result = -1;
    disc_hw_audio_close(audio_session);
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;

invalid:
    usage(stderr);
    return 2;
}
