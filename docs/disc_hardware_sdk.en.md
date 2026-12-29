# SNOWSKY DISC hardware SDK

English | [中文](disc_hardware_sdk.md)

A third-party app can link `libdisc_hw.so.1`, or follow this document and drive the devices itself. The firmware hands the foreground process over; the app owns playback, UI and key behaviour. The first release targets the SNOWSKY DISC with dual CS43131, other models need their own validation.

## Delivery and rollout order

1. Record the device nodes, parameter encodings and hardware lifecycle, and publish the C header plus a shared library that can be built on its own.
2. Integrate the wooden fish example and validate audio, volume, sample rate, brightness and keys on device. Acceptance covers repeated enter and exit, and restoring stock playback.
3. Add launcher support for apps that manage hardware themselves. Once the stock player exits, self-managed apps hold the DAC directly. For firmware-managed audio, `mq_player --app` configures and holds the DAC. After the app exits, `fiio_init.sh` restores the stock processes.

The current source contains the first SDK version: the wooden fish already drives volume and the launcher already supports self-managed audio. The supported firmware versions still need confirming before a public release.

## Interfaces and devices

| Function | Public API | DISC layer |
| --- | --- | --- |
| Analog audio session | `disc_hw_audio_open`, `disc_hw_audio_close` | `LO3_MUX` on card 0 selects `LI11`, DMA3 feeds the local analog output through I2S3. The PCM is `hw:0,3`, two channels, `S32_LE`. |
| Sample rate | `disc_hw_audio_set_rate` | `SAMPLE_SET` on both DACs encodes 44100, 48000, 88200, 96000, 176400, 192000, 352800 and 384000 Hz as 1–8. The first round of on-device acceptance covered 48000 Hz, the other rates are still unverified. |
| PCM filter | `disc_hw_audio_set_filter` | `SET_FILTER` on both DACs offers the six stock menu entries in order — short delay sharp roll-off, short delay slow roll-off, slow roll-off, sharp roll-off, super slow roll-off reference, super sharp roll-off reference — with register values `0x00`, `0x80`, `0xC0`, `0x40`, `0x20`, `0x02`. |
| DRE | `disc_hw_audio_set_dre` | Pass 0 to turn it off, 1 to turn it on. `DRE_SET` on the left DAC configures both. |
| Mute | `disc_hw_audio_set_mute` | Pass 1 to mute, 0 to unmute. A command to the left DAC controls both. |
| Power | `disc_hw_audio_set_power` | Pass 0 to put both DACs into the driver's low power mode, 1 to restore the configuration. The session still holds the device and the lock; closing the session cuts DAC power in the driver. |
| Volume | `disc_hw_audio_set_attenuation` | Writes the raw attenuation code 0–255 to `SET_VOLUME_A/B` on both DACs, larger means quieter, one value per channel. The default is 72, which the validated hand-off flow uses. |
| Backlight | `disc_hw_backlight_get`, `disc_hw_backlight_set` | Converts between the raw `brightness` value and 0–100% using `/sys/class/backlight/backlight/max_brightness`. Writing 0 turns the screen off. |
| Screen on/off | `disc_hw_screen_set` | 0 turns the backlight off and sleeps the LCD, 1–100 wakes the LCD and sets backlight brightness. The panel uses `_IO(0xEF, 1)` and `_IO(0xEF, 2)` on `/dev/lcd_st77916`. |
| Touch sleep | `disc_hw_touch_set_awake` | 0 sleeps, 1 wakes. Uses `_IO(0xEF, 3)` and `_IO(0xEF, 4)` on `/dev/cst816t`. |
| Battery readings | `disc_hw_battery_current_raw`, `disc_hw_battery_voltage_uv`, `disc_hw_battery_temperature_decic` | Reads `current_now`, `voltage_now` and `temp` under `/sys/class/power_supply/cw221X-bat/`. Voltage is in µV, temperature in 0.1 °C, current keeps the signed raw value the driver returns. |
| Physical keys | `disc_hw_keys_open`, `disc_hw_keys_read`, `disc_hw_key_from_code` | Finds `x2000_key` via `EVIOCGNAME` and reads `EV_KEY` non-blocking. Event values 0, 1 and 2 mean release, press and repeat. Add the returned fd to `poll`, release it with `close`. |

The DAC devices are `/dev/cs43131` and `/dev/cs43131c`. `ioctl` type is `'M'`, and every parameter carrying data is a `uint8_t` pointer. Power on and off are `_IO` 48 and 47, mute and unmute `_IO` 45 and 46. Mode, sample rate, word width and filter use `_IOW` 56/60, 52/54, 41/50 and 62/64 for the left and right DAC, DRE uses `_IOW` 70 on the left DAC. Volume A/B is `_IOW` 45/66 on the left DAC and 47/68 on the right one. Initialisation powers up first, then sets the mode on both sides to 3 and then to 0, sets the sample rate and word width code 0, and finally writes attenuation and unmutes.

## Charging during third-party apps

When `power_manage` is omitted or set to `"y"`, `mq_player --app` sets USB-C to the sink role, detects USB power and applies the saved stock charging protection setting. With protection enabled, charging stops at 80% and resumes below 80% when USB power is present. Apps can read battery data for display.

Set `"power_manage": "n"` in `app.json` to let the app manage charging and the USB power role. When `long_press_exit` is omitted or set to `"y"`, holding the power button for about three seconds returns to the stock interface. Set it to `"n"` to disable the gesture. Both fields accept the lowercase strings `"y"` and `"n"` and are independent of `audio_mode`. Apps that enable the gesture should share the hardware key device. After editing an installed app's manifest, reinstall it from the same `app.json` path.

Run `ps w | grep '[m]q_player.*--app '` in the device's serial console to find the app session process. Firmware with the CW2217 conversion fix reports `current_now` in µA. Positive values indicate net charging and negative values indicate net discharging. Older firmware may truncate nonzero current to `0`.

## Session rules

After taking over the foreground hardware, an app calls `disc_hw_audio_open` and then opens the PCM itself. The returned DAC session must stay valid for the whole playback. Closing the left DAC's file descriptor makes the driver cut power, and the PCM may still report successful playback at that point. On exit, stop and close the PCM first, then release the DAC session.

Before switching sample rate, the app stops and closes the old PCM, calls `disc_hw_audio_set_rate` to reconfigure the DAC, and reopens the PCM at the same new rate. After a sample rate or filter change, the mute state from before the call is restored. The driver reconfigures the audio path when writing a filter, so switch filters while the PCM is closed.

Before putting the DAC into low power, stop and close the PCM. After waking, the library restores the sample rate, attenuation, filter and DRE from the session and stays muted. Once the app reopens the PCM it calls `disc_hw_audio_set_mute(audio, 0)` to bring sound back. During low power, setting sample rate, attenuation, filter, DRE or mute returns `-EHOSTDOWN`.

If hardware configuration fails, close the session and build it again. A single audio session is used serially by its caller. The library's `/run/disc-hw-audio.lock` coordinates processes using the same library, and the firmware handles the hand-off with the stock player. The library returns negative `errno` values, and returns 1 when a key read succeeds.

## Building

This SDK already ships the prebuilt `libdisc_hw.so.1` and `disc_hw.h`, so an app does not build the library:

```sh
toolchain/bin/mips-linux-gnu-gcc app.c -Iinclude -Llib -ldisc_hw
```

When shipping an app, put `libdisc_hw.so.1` next to the executable and link with `-Wl,-rpath,'$ORIGIN'`. The DISC firmware already installs the library in `/usr/lib`.

`toolchain/` holds Linux x86_64 binaries, so it cannot run natively on Windows; run the command above inside WSL2, see the Windows section of the README for the steps.

Omitting `audio_mode` in `app.json` defaults to `"self"`. Set `"audio_mode": "managed"` for the firmware to configure and hold the DAC. The launcher stores the mode at install time. After taking over the foreground hardware, a self-managed app can follow the call order below. Wooden fish uses the same calls to manage the DAC and volume.

```c
#include <stddef.h>
#include "disc_hw.h"

int run_audio(void)
{
    disc_hw_audio *audio = NULL;
    int result = disc_hw_audio_open(&audio, 48000);
    if (result != 0)
        return result;

    result = disc_hw_audio_set_attenuation(audio, 80, 80);
    if (result == 0)
        result = play_and_close_pcm(DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE, 48000);

    disc_hw_audio_close(audio);
    return result;
}
```

`play_and_close_pcm` is the app's own function: it opens the PCM, writes samples and closes the PCM. When no key event is pending on the fd, `disc_hw_keys_read` returns `-EAGAIN`.

`disc_hw_key_from_code` folds the driver's short-press, long-press and double-click codes into the four physical keys: power, play, volume down and volume up. Unrecognised codes come back as `DISC_HW_KEY_UNKNOWN`. Use the raw code returned by `disc_hw_keys_read` when gestures have to be told apart. A short press may report press and release back to back when the key is let go, so the wooden fish's key test keeps a brief highlight.

## Hardware library example

Run `make -C fiio_music_mvc/hardware/disc_hw examples`, then copy `build/disc_hw_demo` and the `libdisc_hw.so.1` next to it to the device.

| Command | Behaviour |
| --- | --- |
| `./disc_hw_demo battery` | Shows the raw current value, battery voltage and battery temperature. |
| `./disc_hw_demo screen` | Turns the screen off, wakes it three seconds later and restores the previous brightness. |
| `./disc_hw_demo touch` | Puts touch to sleep for three seconds, then wakes it. |
| `./disc_hw_demo screen-touch` | Sleeps touch and the screen in turn, then wakes the screen and touch three seconds later. |
| `./disc_hw_demo dac` | Mutes, configures filter and DRE, switches the DAC from 48 kHz to 44.1 kHz, exercises low power and wake-up, then unmutes and closes the session. The example only touches configuration, it writes no PCM. |

Before running the sleep examples, make sure the test program can control the screen and touch, and start the screen-off test from a lit screen. An app may call the two control interfaces independently. When combining them, sleep touch before turning the screen off, and on the way back light the screen before waking touch. The example also tries to restore the devices on `SIGINT` or `SIGTERM`.

Run the DAC example in an environment where a third-party app already holds the audio hardware. With firmware that carries the DAC driver return value fix, you get meaningful `ioctl` return values and errors for sample rate and filter register writes.

## Third-party playback integration

### TF card local playback

The first release keeps `"audio_mode": "self"`. The app reads tracks from `/tmp/sdcard` through the firmware's `/usr/lib/libfiio_decoder.so` and the matching `fiio_decoder.h`. Initialise the decoder, read decoded data with `AudioCodecOpen` and `AudioCodecRead`, seek with `AudioCodecSeek`. When releasing, record the firmware version, decoder ABI and dependency versions, and in particular account for what `MAKE_NEW_FIIO_DECODER` does to the `MediaInfo` layout.

The app owns the queue, pause, progress, output buffering and format adaptation. Analog output configures the DAC through `libdisc_hw` and writes two-channel `S32_LE` PCM to `hw:0,3` through tinyalsa. When moving to a track with a different sample rate, close the old PCM first, configure the DAC and reopen the PCM at the same new rate.

The wooden fish's `Music` page demonstrates browsing WAV, FLAC and MP3 files, playing one track, switching tracks and stopping. Decoder adaptation and the playback thread live in `examples/wooden_fish/music.c` and run inside the wooden fish's own process. The launcher yields the hardware through the self-managed audio flow, and the app loads the newer decoder from the firmware directly, with the matching decoder and dependencies provided by the firmware. Track playback and the knock sound share one DAC session, closing and reopening the PCM in sequence. The trial run is described in the [example notes](wooden_fish.en.md#tf-card-track-playback).

### Wi-Fi streaming and Bluetooth

The current third-party launch flow stops `mq_player` in normal mode and terminates `wpa_supplicant`, `udhcpc`, `bluetoothd`, `bluealsa` and similar processes. The third-party entry points do not yet hand these services over or expose control over them.

Bluetooth transmit does not need a new playback service: the app can start the firmware's `bluetoothd` and `bluealsa --profile=a2dp-source` itself, scan, pair and connect with `bluetoothctl`, then write audio to the BlueALSA PCM through the firmware's alsa-lib:

```c
snd_pcm_open(&pcm, "bluealsa:SRV=org.bluealsa,DEV=<address>,PROFILE=a2dp",
             SND_PCM_STREAM_PLAYBACK, 0);
```

`/etc/alsa/conf.d/20-bluealsa.conf` defines `pcm.bluealsa` as a `plug`, so the app writes two-channel `S32_LE` and alsa-lib converts format and rate to the codec negotiated with the headphones. The wooden fish example uses this output in `examples/wooden_fish/audio_out.c` and falls back to `hw:0,3` when the link drops. libasound is a runtime dependency of the firmware; the SDK does not ship its headers or link library.

| Purpose | Suggested approach |
| --- | --- |
| Wi-Fi pull streaming | The firmware keeps or rebuilds the Wi-Fi link and DHCP. The third-party app handles HTTP(S) fetching, buffering and reconnects, then hands the data to a compatible decoder and output path. Verify URL, container and protocol compatibility case by case. |
| Wi-Fi casting target | Reuse the stock DLNA/QPlay renderer and the AirPlay receive path. The firmware handles discovery, receiving and audio output; the third-party app asks for the mode switch and subscribes to playback state. |
| Bluetooth transmit (A2DP Source) | The app starts BlueZ and BlueALSA (`a2dp-source`) itself, scans, pairs and connects, then writes decoded PCM to the `bluealsa:` PCM. The wooden fish example implements this in `examples/wooden_fish/audio_out.c`. |
| Bluetooth receive (A2DP Sink) | A phone sends audio to the DISC. The firmware handles discoverability, connection and the receive path, and routes the incoming audio to the DISC's analog output. The third-party app controls receive mode and subscribes to connection and playback state. |

### Stock playback engine service

For the shared playback capabilities above, add a separate third-party launch mode that runs `mq_player` as a normal service while the third-party app owns the UI. Expose a versioned IPC, first covering play by TF file path, pause, stop, seek, progress and error events, then Wi-Fi casting, Bluetooth role switching, connection and output device state.

In service mode the stock engine owns the playback route and the DAC. Switching input or output means the service stops the old path, releases resources and starts the new one. After the third-party app exits, the launcher restores the stock UI and hands control back. Once implemented, verify Wi-Fi reconnect, headphone reconnect, audible output from a phone, mode switching and exit recovery, scenario by scenario.

## Package contents and dependencies

- `include/`, `lib/`: SDK header and `libdisc_hw.so.1`, linked directly by the app, no need to build the library.
- `apps/wooden_fish/`: packaged app that installs straight from a TF card.
- `examples/wooden_fish/`: example source and Makefile, builds inside the bundle.
- `toolchain/`: bundled MIPS cross toolchain, unpack and use, the Makefiles find it automatically.
- `third_party/lvgl/`: LVGL 8.4 headers, prebuilt library and source, rebuildable with `make`.
- `third_party/freetype/`: FreeType 2.10.2 headers, static library and source, rebuildable with `make`.
- `third_party/`: lv_drivers, tinyalsa and decoder headers needed by the example build.
- `docs/`: this document and the example notes.

Component licenses are in the LICENSE and NOTICE files under each `third_party` directory; the repository's own parts are under the MIT license, see `LICENSE` and `NOTICE` at the repository root. GCC, binutils and glibc inside `toolchain/` are distributed under their own GPL/LGPL terms. FreeType is used under the FTL, and `libdisc_hw.so.1` is delivered as a binary.

The toolchain ships in `toolchain/`, unpack and use, targeting MIPS32 rel2, little endian, hard float. To swap in your own toolchain or point at different dependency paths, override them on the command line:

```sh
make -C examples/wooden_fish package \
    CROSS_COMPILE=/absolute/path/to/bin/mips-linux-gnu- \
    LVGL=/absolute/path/to/lvgl \
    FREETYPE=/absolute/path/to/freetype \
    LV_DRIVERS=/absolute/path/to/lv_drivers \
    TINYALSA=/absolute/path/to/tinyalsa \
    DISC_HW=/absolute/path/to/sdk-root \
    FIIO_DECODER=/absolute/path/to/fiio_decoder_headers
```
