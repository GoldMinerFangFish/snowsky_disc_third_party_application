#include "disc_hw.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t interrupted;

static void request_restore(int signal_number)
{
    (void)signal_number;
    interrupted = 1;
}

static int report_error(const char *operation, int result)
{
    if (result < 0)
        fprintf(stderr, "%s: %s\n", operation, strerror(-result));
    return result;
}

static int print_battery(void)
{
    int value;
    int failed = 0;
    if (report_error("Battery current", disc_hw_battery_current_raw(&value)) == 0)
        printf("Battery current (driver raw): %d\n", value);
    else
        failed = 1;
    if (report_error("Battery voltage", disc_hw_battery_voltage_uv(&value)) == 0)
        printf("Battery voltage: %.3f V\n", value / 1000000.0);
    else
        failed = 1;
    if (report_error("Battery temperature", disc_hw_battery_temperature_decic(&value)) == 0)
        printf("Battery temperature: %.1f C\n", value / 10.0);
    else
        failed = 1;
    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}

static int cycle_devices(int screen, int touch)
{
    unsigned int brightness = 0;
    if (screen && report_error("Read brightness", disc_hw_backlight_get(&brightness)) < 0)
        return EXIT_FAILURE;
    if (screen && brightness == 0) {
        fprintf(stderr, "Turn the screen on before running this example\n");
        return EXIT_FAILURE;
    }

    struct sigaction action = {.sa_handler = request_restore};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    puts("Testing sleep for three seconds before automatic wake");
    int touch_requested = touch && !interrupted;
    int result = touch_requested ? report_error("Sleep touch", disc_hw_touch_set_awake(0)) : 0;
    int screen_requested = screen && result == 0 && !interrupted;
    if (screen_requested)
        result = report_error("Turn screen off", disc_hw_screen_set(0));
    if (result == 0 && !interrupted)
        sleep(3);

    int screen_result = screen_requested ? report_error("Restore screen", disc_hw_screen_set(brightness)) : 0;
    int touch_result = touch_requested ? report_error("Wake touch", disc_hw_touch_set_awake(1)) : 0;
    return result || screen_result || touch_result ? EXIT_FAILURE : EXIT_SUCCESS;
}

static int test_dac(void)
{
    disc_hw_audio *audio = NULL;
    int result = report_error("Open DAC at 48000 Hz", disc_hw_audio_open(&audio, 48000));
    if (result == 0)
        result = report_error("Mute DAC", disc_hw_audio_set_mute(audio, 1));
    if (result == 0)
        result = report_error("Set DAC filter", disc_hw_audio_set_filter(audio, DISC_HW_DAC_FILTER_LOW_LATENCY_SLOW));
    if (result == 0)
        result = report_error("Enable DRE", disc_hw_audio_set_dre(audio, 1));
    if (result == 0)
        result = report_error("Switch DAC to 44100 Hz", disc_hw_audio_set_rate(audio, 44100));
    if (result == 0)
        result = report_error("Put DAC into low power", disc_hw_audio_set_power(audio, 0));
    if (result == 0)
        result = report_error("Wake DAC", disc_hw_audio_set_power(audio, 1));
    if (result == 0)
        result = report_error("Disable DRE", disc_hw_audio_set_dre(audio, 0));
    if (result == 0)
        result = report_error("Unmute DAC", disc_hw_audio_set_mute(audio, 0));
    disc_hw_audio_close(audio);
    if (result == 0)
        puts("DAC configuration completed at 44100 Hz");
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char **argv)
{
    if (argc == 1 || (argc == 2 && strcmp(argv[1], "battery") == 0))
        return print_battery();
    if (argc == 2 && strcmp(argv[1], "screen") == 0)
        return cycle_devices(1, 0);
    if (argc == 2 && strcmp(argv[1], "touch") == 0)
        return cycle_devices(0, 1);
    if (argc == 2 && strcmp(argv[1], "screen-touch") == 0)
        return cycle_devices(1, 1);
    if (argc == 2 && strcmp(argv[1], "dac") == 0)
        return test_dac();

    int help = argc == 2 && strcmp(argv[1], "--help") == 0;
    fputs("Usage: disc_hw_demo [battery|screen|touch|screen-touch|dac]\n", help ? stdout : stderr);
    return help ? EXIT_SUCCESS : EXIT_FAILURE;
}
