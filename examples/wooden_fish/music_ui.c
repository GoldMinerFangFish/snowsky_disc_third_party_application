#include "music_ui.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "audio.h"
#include "music.h"
#include "ui.h"

#define MUSIC_PAGE_SIZE 24

static lv_obj_t *music_screen;
static lv_obj_t *music_list;
static lv_obj_t *music_path_label;
static lv_obj_t *music_status_label;
static lv_obj_t *music_prev;
static lv_obj_t *music_next;
static char music_dir[PATH_MAX] = APP_TF_ROOT;
static unsigned int music_page;
static music_status displayed_music_status;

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
        if (!app.audio) {
            lv_label_set_text(music_status_label, app.audio_enabled ? "Audio error" : "Audio disabled");
            return;
        }
        int result = music_play(app.audio, path);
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

    const lv_font_t *font = ui_music_font();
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
                    lv_obj_t *button = ui_make_button(music_list, "", 236, music_entry_clicked, button_name);
                    lv_obj_add_event_cb(button, music_entry_deleted, LV_EVENT_DELETE, button_name);
                    lv_obj_t *label = lv_obj_get_child(button, 0);
                    lv_obj_set_width(label, 216);
                    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
                    if (font)
                        lv_obj_set_style_text_font(label, font, 0);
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
        if (strcmp(music_dir, APP_TF_ROOT) != 0)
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
    if (app.audio) {
        app.knock_ready = disc_hw_audio_set_rate(app.audio, APP_KNOCK_RATE) == 0 &&
                          knock_audio_open(DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE) == 0;
        app.audio_error = !app.knock_ready;
        // 切回敲击采样率同样会重配 DAC，重新写入全局音量。
        if (app.knock_ready && app_set_volume(app.volume) != 0)
            fprintf(stderr, "Cannot restore volume\n");
        ui_set_status_text(app.knock_ready ? "Wooden Fish" : "Audio error");
    }
    lv_scr_load(ui_main_screen());
}

void music_ui_open(void)
{
    if (app.knock_ready) {
        knock_audio_close();
        app.knock_ready = false;
    }
    strcpy(music_dir, APP_TF_ROOT);
    music_page = 0;
    render_music_directory();
    lv_label_set_text(music_status_label, "Select a track");
    lv_scr_load(music_screen);
}

void music_ui_create(void)
{
    const lv_font_t *font = ui_music_font();
    music_screen = lv_obj_create(NULL);
    ui_style_screen(music_screen);
    music_prev = ui_make_button(music_screen, LV_SYMBOL_LEFT, 52, music_navigate, NULL);
    lv_obj_align(music_prev, LV_ALIGN_TOP_MID, -70, 37);
    lv_obj_t *up = ui_make_button(music_screen, "Up", 62, music_navigate, NULL);
    lv_obj_align(up, LV_ALIGN_TOP_MID, 0, 37);
    music_next = ui_make_button(music_screen, LV_SYMBOL_RIGHT, 52, music_navigate, NULL);
    lv_obj_align(music_next, LV_ALIGN_TOP_MID, 70, 37);

    music_path_label = lv_label_create(music_screen);
    lv_obj_set_width(music_path_label, 220);
    lv_label_set_long_mode(music_path_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(music_path_label, LV_TEXT_ALIGN_CENTER, 0);
    if (font)
        lv_obj_set_style_text_font(music_path_label, font, 0);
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
    lv_obj_t *back = ui_make_button(music_screen, "Back", 78, music_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, -48, -34);
    lv_obj_t *stop = ui_make_button(music_screen, "Stop", 78, music_stop_clicked, NULL);
    lv_obj_align(stop, LV_ALIGN_BOTTOM_MID, 48, -34);
}

void music_ui_poll(void)
{
    if (music_screen && lv_scr_act() == music_screen)
        update_music_status();
}

void music_ui_destroy(void)
{
    if (!music_screen)
        return;
    if (lv_scr_act() == music_screen)
        lv_scr_load(ui_main_screen());
    lv_obj_del(music_screen);
    music_screen = NULL;
}
