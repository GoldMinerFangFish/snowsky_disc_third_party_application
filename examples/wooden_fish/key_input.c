#include "key_input.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "disc_hw.h"
#include "screen_control.h"
#include "settings_ui.h"
#include "ui.h"

static int key_fd = -1;

static void adjust_volume(int step)
{
    if (!app.audio)
        return;

    int next = (int)app.volume + step * APP_SETTING_STEP;
    if (next < 0)
        next = 0;
    if (next > 100)
        next = 100;

    if ((unsigned int)next != app.volume) {
        int result = app_set_volume((unsigned int)next);
        if (result != 0) {
            fprintf(stderr, "Cannot set volume: %s\n", strerror(-result));
            settings_ui_feedback("Volume error");
            ui_show_volume_popup();
            return;
        }
        settings_ui_refresh_volume();
        settings_ui_feedback("");
    }
    ui_show_volume_popup();
}

bool key_input_open(void)
{
    key_fd = disc_hw_keys_open();
    settings_ui_set_keys_available(key_fd >= 0);
    return key_fd >= 0;
}

void key_input_close(void)
{
    if (key_fd < 0)
        return;
    close(key_fd);
    key_fd = -1;
}

void key_input_poll(void)
{
    if (key_fd >= 0) {
        for (unsigned int count = 0; count < 32; ++count) {
            unsigned int code;
            int value;
            int result = disc_hw_keys_read(key_fd, &code, &value);
            if (result != 1) {
                if (result != -EAGAIN && result != -EINTR) {
                    key_input_close();
                    settings_ui_set_keys_available(false);
                }
                break;
            }
            disc_hw_key key = disc_hw_key_from_code(code);
            if (value == 1 && key == DISC_HW_KEY_POWER)
                screen_control_toggle();
            else if (value == 1 && key == DISC_HW_KEY_VOLUME_UP)
                adjust_volume(1);
            else if (value == 1 && key == DISC_HW_KEY_VOLUME_DOWN)
                adjust_volume(-1);
            settings_ui_key_event(key, value);
        }
    }
    settings_ui_key_tick();
}
