#include "app.h"
#include "audio.h"
#include "key_input.h"
#include "music.h"
#include "music_ui.h"
#include "radio_ui.h"
#include "screen_control.h"
#include "status_bar.h"
#include "ui.h"
#include "disc_hw.h"
#include "lvgl/lvgl.h"
#include "fbdev.h"
#include "evdev.h"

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
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define SCREEN_SIZE 360
#define TOUCH_NAME "cst816t"

typedef struct {
    pthread_t thread;
    atomic_bool finished;
    unsigned int initial_volume;
    disc_hw_audio *session;
} audio_startup;

static lv_color_t pixels[SCREEN_SIZE * SCREEN_SIZE];

static void request_exit(int signal_number)
{
    (void)signal_number;
    app_request_exit();
}

static disc_hw_audio *open_knock_audio(unsigned int initial_volume)
{
    disc_hw_audio *session = NULL;
    int result = disc_hw_audio_open(&session, APP_KNOCK_RATE);
    if (result != 0) {
        fprintf(stderr, "Cannot initialize DISC audio: %s\n", strerror(-result));
        return NULL;
    }
    if (knock_audio_open(DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE) < 0) {
        disc_hw_audio_close(session);
        return NULL;
    }
    result = app_apply_volume(session, initial_volume);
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
    app.audio = startup->session;
    app.knock_ready = app.audio != NULL;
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
    audio_startup startup = {.initial_volume = app.volume};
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

    ui_create();
    lv_refr_now(NULL);
    if (app.audio_enabled && !app_exiting() && fbdev_is_ready()) {
        int error = pthread_create(&startup.thread, NULL, start_audio_worker, &startup);
        if (error == 0) {
            audio_starting = true;
        } else {
            fprintf(stderr, "Cannot start audio worker: %s\n", strerror(error));
            ui_set_status_text("Audio error");
            ui_set_music_enabled(true);
        }
    }
    key_input_open();
    screen_control_init();
    uint32_t previous = monotonic_ms();
    while (!app_exiting() && fbdev_is_ready()) {
        uint32_t now = monotonic_ms();
        lv_tick_inc(now - previous);
        previous = now;
        if (audio_starting && atomic_load(&startup.finished)) {
            finish_audio_startup(&startup);
            audio_starting = false;
            ui_audio_ready_changed();
        }
        key_input_poll();
        ui_volume_popup_poll();
        status_bar_update();
        radio_ui_poll();
        music_ui_poll();
        // 熄屏时不再刷新界面，回到亮屏后由第一帧补齐。
        if (!screen_control_is_off())
            lv_timer_handler();
        usleep(5000);
    }
    result = fbdev_is_ready() ? 0 : -1;

cleanup:
    screen_control_wake();
    radio_ui_close();
    if (audio_starting)
        finish_audio_startup(&startup);
    key_input_close();
    music_ui_destroy();
    ui_destroy();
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
            app.audio_enabled = false;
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
    if (optind != argc || (audio_test && (!app.audio_enabled || touch_path)))
        goto invalid;

    struct sigaction action = {.sa_handler = request_exit};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    if (app.audio_enabled) {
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
        app.audio = open_knock_audio(app.volume);
        if (!app.audio)
            return EXIT_FAILURE;
        app.knock_ready = true;
    }
    int result = audio_test ? knock_audio_test() : run_ui(touch_path);
    music_stop();
    if (app.knock_ready && knock_audio_close() < 0)
        result = -1;
    disc_hw_audio_close(app.audio);
    if (app.poweroff_requested) {
        sync();
        execl("/sbin/poweroff", "poweroff", (char *)NULL);
        perror("poweroff");
        return EXIT_FAILURE;
    }
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;

invalid:
    usage(stderr);
    return 2;
}
