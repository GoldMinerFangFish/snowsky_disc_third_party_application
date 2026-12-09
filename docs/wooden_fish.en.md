# Wooden fish example and third-party playback

English | [中文](wooden_fish.md)

## Third-party playback

- Local playback from the TF card keeps `"audio_mode": "self"`. The app reads tracks with the FiiO decoder library, configures the DAC through the hardware SDK and pushes PCM out with tinyalsa.
- Wi-Fi streaming splits into the app pulling an HTTP(S) audio stream itself and a phone casting to the device. Casting is planned to reuse the stock DLNA/QPlay renderer and the AirPlay receive path.
- Bluetooth transmit sends DISC playback to headphones or a speaker. The example starts the firmware's BlueZ and BlueALSA itself and writes PCM to the `bluealsa:` PCM through the firmware's alsa-lib. Bluetooth receive feeds phone audio into DISC playback and is planned to live in the stock playback service.

The current launcher stops the stock playback, Wi-Fi and Bluetooth services during the hand-off. Streaming over the network needs the firmware to keep or rebuild the Wi-Fi link, while casting and Bluetooth receive need new playback service modes; Bluetooth transmit can start the services from the app. The split of responsibilities and the acceptance items are in [the hardware SDK's third-party playback plan](disc_hardware_sdk.en.md#third-party-playback-integration).

## The wooden fish example

`examples/wooden_fish` targets the SNOWSKY DISC. `wooden_fish` runs in a single dedicated process. The main thread runs LVGL and handles touch, while the audio thread plays short synthesised sounds through tinyalsa. The knock page is drawn from LVGL shapes: tap the fish area and the mallet lifts, then swings into the upper right corner of the fish; on impact the fish is pressed down, ripples spread from the contact point, the counter in the upper left goes up by one and the knock plays. Tap `Exit` to quit; the counter resets when the app exits.

The app draws its UI first and sets up the DAC and PCM in the background. While `Starting audio...` is shown, taps are only counted and track playback or volume control is not available yet. Once audio is ready, sound works.

### Build and try it on a TF card

Run these from the SDK root. Dependencies already live in `third_party`.

```sh
make -C examples/wooden_fish package
file examples/wooden_fish/build/wooden_fish
```

The build uses the bundled `toolchain/` directly, so no separate cross compiler is needed. The output is MIPS32 rel2, little endian, hard float, stays non-PIE and uses the firmware's nan2008 loader. To use your own toolchain, pass `CROSS_COMPILE` pointing at the prefix. On Windows, run this inside WSL2, see the Windows section of the README. `third_party` provides the matching LVGL 8.4, FreeType 2.10.2, tinyalsa and decoder headers, `lib` provides `libdisc_hw.so.1`. The Makefile lets you override `CROSS_COMPILE`, `LVGL`, `FREETYPE`, `LV_DRIVERS`, `TINYALSA`, `DISC_HW` and `FIIO_DECODER`. To deploy, copy the whole `build/tfcard/apps/wooden_fish/` directory.

Copy the `wooden_fish` directory from the packaged output onto the TF card as a whole. The commands below run on the DISC dev serial console, after changing into the app directory on the TF card. Use `mount` to confirm the mount allows execution, and confirm the files are executable. If the TF card is mounted `noexec`, copy the app directory to an executable location on the device and debug there.

```sh
cd /the/actual/tf-card/mount-point
./wooden_fish --help
cat /proc/asound/cards
cat /proc/bus/input/devices
```

| Command | On-device precondition |
| --- | --- |
| `./wooden_fish --help` | Check that the binary runs from the TF card without touching the display, input or audio devices. |
| `./wooden_fish --audio-test` | After the stock player has exited and the audio hardware is handed over, initialise the analog output through the SDK, play once and exit. |
| `./wooden_fish --no-audio` | With display and touch already yielded by the system, check orientation, touch points and exit. This mode does not open the PCM. |
| `./wooden_fish` | With display, touch and PCM all handed over, check tap counting, sound, exit and the stock UI coming back. |

Audio uses the DISC's local analog output `hw:0,3`. Touch is looked up by the name `cst816t`, and `--touch /dev/input/eventN` can pin the node. Bad command-line arguments return `2`, initialisation or runtime errors return `1`, a clean exit returns `0`. Error details go to stderr.

### Source layout

| File | Responsibility |
| --- | --- |
| `main.c` | Entry point, command-line arguments, framebuffer and touch setup, audio thread startup, main loop and exit cleanup. |
| `app.c` / `app.h` | Shared state (DAC session, volume, exit request) and attenuation writes. |
| `ui.c` / `ui.h` | Main screen, fonts, common buttons and colours, volume popup. |
| `knock_ui.c` / `knock_ui.h` | Fish and mallet drawing, knock animation, counter and impact effects. |
| `settings_ui.c` / `settings_ui.h` | Settings page, Wi-Fi and Bluetooth entries, about page and key test indicators. |
| `music_ui.c` / `music_ui.h` | TF card directory browsing and the track playback page. |
| `key_input.c` / `key_input.h` | Physical key reads, power and volume key handling, key highlight. |
| `screen_control.c` / `screen_control.h` | Screen off, screen on and backlight restore. |
| `status_bar.c` / `status_bar.h` | Battery status capsule at the top. |
| `radio_ui.c` / `radio_ui.h` | Wi-Fi and Bluetooth pages. |
| `audio.c` / `audio.h` | Knock sound synthesis, the Bluetooth silence stream and the PCM thread. |
| `audio_out.c` / `audio_out.h` | Local and Bluetooth PCM output, switching route when the link changes. |
| `music.c` / `music.h` | Decoder library wrapper and the playback thread. |
| `version.h` | App version number. |

UI modules reuse styles, buttons and the volume popup through `ui.h`, so `main.c` no longer carries LVGL page code.

### UI and audio interfaces

| Interface | Behaviour |
| --- | --- |
| `fbdev_init()` / `fbdev_is_ready()` / `fbdev_exit()` | Opens `/dev/fb0`, checks the DISC double buffering page flip and sync state, unmaps and closes the device on exit. The example uses 360×360, 32-bit, rotated 180°. |
| `evdev_set_file()` / `evdev_read()` / `evdev_close()` | Opens the touch node, reads touch points, closes the device. LVGL objects and touch callbacks stay on the main thread. |
| `knock_ui_create(parent, on_hit)` | Lays out the fish, mallet, counter and impact effects on the main screen. A press plays lift, strike and rebound in sequence, and the strike calls `on_hit`, which the screen uses to fire the sound at the contact point. |
| `knock_audio_open(card, device)` | After the SDK builds the DAC session, opens the local PCM through tinyalsa (two channels, 48 kHz, `S32_LE`) and starts the audio thread. |
| `knock_audio_play()` | Queues one knock and returns immediately. At most one request is kept while a sound is playing, and rapid taps still count one by one. Returns `0` when accepted, `-1` when a playback error has already been seen. |
| `knock_audio_test()` | Queues one sound and waits for it to finish, for checking audio from the command line. |
| `knock_audio_close()` | Drops the queued request, waits for the current short sound to finish, joins the audio thread and closes the PCM. Returns `-1` if the playback thread reported an error. |

The sound is synthesised in-process, 3,840 frames per submission, about 80 ms. The wooden fish configures the DAC and playback path through the [hardware SDK](disc_hardware_sdk.en.md). Tap the gear on the main screen to open settings, and use `−` and `+` to adjust volume and brightness. Each step is 10 percentage points. Volume starts at 60%, and at 0% taps are only counted. Brightness is read from the current system value when settings opens, and the settings page adjusts it between 10% and 100%.

Settings are laid out as a single list, top to bottom `Volume`, `Brightness`, `Key test`, `Wi-Fi`, `Bluetooth`, `About`, `Power off`. The list scrolls when it is taller than one screen; tap `Back` to return to the knock screen. The `About` row shows the app version on the right, taken from `WOODEN_FISH_VERSION` in `version.h`; opening the about page also shows the firmware version (read from `MAIN_OS_VER` in `/etc/product_version/version.in`). `Power off` opens the confirmation dialog and shuts down when confirmed.

The screen is a circle of radius 180, so the status bar is a small capsule centred at the top that stays inside the visible circle instead of spanning the full width. It shows a battery icon and percentage, refreshing from `/sys/class/power_supply/cw221X-bat` every 3 seconds. That gauge has no `status` node, so `current_now` above 0 counts as charging: the icon turns green and shows a lightning bolt. Below 15% the icon turns red, and `--` appears when the reading is unavailable. The bar sits on the LVGL top layer, visible on the knock, settings, track and wireless pages, and it does not intercept touch. On exit the app closes the PCM first, then releases the DAC.

There is only one volume value: it is written to the DAC at startup, and the hardware volume keys, the `−` and `+` in settings, the knock sound and track playback all read and write the same percentage; after a track changes sample rate the attenuation is written again from the current value. While running, the volume up and volume down keys pop a volume hint in the centre of the screen with a number and progress bar that disappears after about 1.4 seconds, visible on the knock, settings and track pages. In `--no-audio` mode the volume keys are ignored.

`Key test` in settings shows the four physical keys: power, play, volume down and volume up. An event highlights the matching indicator. A short press stays lit for at least about 180 ms, a long press clears once the driver reports the release. The key device is opened at startup and held for the lifetime of the app, so the volume keys keep working outside the settings page.

The power key turns the screen on and off. One press sleeps touch first, then cuts the backlight and the LCD; another press lights the screen, then wakes touch, restoring the brightness from before it went dark. Audio keeps playing while the screen is off, and taps and touch are ignored. On exit the app lights the screen again before handing back to the stock UI.

### Wireless settings

Start the wooden fish from the DISC home screen and open Settings. `Wi-Fi` and `Bluetooth` each have their own entry in the settings list and open the matching wireless page. Both pages follow the DISC R2R settings page: back, toggle and refresh buttons on top, a scrollable result list below. The page starts scanning on entry. Tap a list item to connect, tap a connected item to disconnect.

While the Bluetooth toggle is on, the page keeps its service, switch, list and connection state. Going back to Settings does not stop Bluetooth, and entering the page again reuses everything without starting `disc-demo.sh` again. Turning the toggle off or quitting the app releases the service. The Wi-Fi page releases its service when you go back. Both pages share one wireless script, so opening Wi-Fi while Bluetooth is on ends the Bluetooth service first. Devices marked `Paired` connect directly when tapped; only unpaired devices enter the pairing flow.

| Button | Behaviour and how to check it |
| --- | --- |
| `Wi-Fi` | Pick an open network or a WPA/WPA2 Personal one. For encrypted networks type the password on the on-screen keyboard and tap `Connect` below it. A successful connection shows the IPv4 address from DHCP. The password is used for the current session and the temporary configuration lives in `/tmp`. |
| `Bluetooth` | Put the headphones or speaker into pairing mode, refresh, then tap the device. The example uses the firmware's BlueZ and BlueALSA and supports devices that pair without a PIN. The first tap pairs and connects, already paired devices connect directly. Once connected, knock sounds and TF card tracks play through the headphones or speaker: the example opens the `bluealsa:` PCM through the firmware's alsa-lib and falls back to the local analog output when the link drops. While Bluetooth output is active the example keeps a silence stream running to hold the A2DP link and mixes each knock into it; once running it adds roughly 150 ms of buffering, while the first knock after connecting waits one or two seconds for the stream to start. The volume is controlled by the headphones or speaker. |
| `Power off` | Tap `Cancel` to return to Settings. Open the confirmation again and pick `Power off`: the wooden fish stops its test, releases display, input, PCM and DAC, then requests a normal shutdown through `/sbin/poweroff`. The USB plug-in charge and reboot flow owned by the stock player is only triggered from the stock UI. |

On-device acceptance should use an open hotspot and a WPA2 hotspot to check scanning, connecting, retrying a wrong password and disconnecting. With Bluetooth headphones, check scanning, first pairing, disconnecting and reconnecting, play a track and confirm sound comes from the headphones, then disconnect them and confirm the local output returns. With Bluetooth on, go back to Settings and enter the page again; the list and connection state should still be there and the script should not restart. Then quit the wooden fish and confirm the stock Wi-Fi and Bluetooth still work. For shutdown, test both cancel and confirm, and check whether the device really powers off after confirming.

### TF card track playback

1. Put WAV, FLAC or MP3 files on the TF card, start the wooden fish and tap `Music`.
2. Pick a folder from the TF card root, or use `Up` to go back a level. Long lists page with the left and right arrows. Tap a track to play it, tap another to switch.
3. Tap `Stop` to stop, tap `Back` to return to the wooden fish and bring the knock sound back. Tracks and knocks share one volume value, so the volume keys work during playback.

Track playback reuses the firmware's `/usr/lib/libfiio_decoder.so` and its runtime dependencies and needs the newer decoder. When `FiiO decoder unavailable` appears, check the firmware's decoder version and dependencies. Packaging only needs the compile-time `fiio_decoder.h`, and a standalone build can point at its directory with `FIIO_DECODER`.

### Entering the app and returning to the stock UI

Run `make -C examples/wooden_fish package` in the SDK root, then copy the `apps` directory from `examples/wooden_fish/build/tfcard/` to the root of the TF card. On a DISC with the updated `mq_ui`, home screen configuration and `fiio_init.sh`, the app directory is `/tmp/sdcard/apps/wooden_fish/` once the card is inserted.

```text
TF card root/
└── apps/
    └── wooden_fish/
        ├── app.json
        ├── disc-demo.sh
        ├── icon.png
        ├── libdisc_hw.so.1
        └── wooden_fish
```

`examples/wooden_fish/app.json` is the app manifest. `schema_version` must be `1`, `executable` is the file name in the same directory and accepts ASCII letters, digits, dots, underscores and hyphens. The home screen shows `name`, falling back to the executable file name. The optional `icon` names a PNG in the same directory, at most 180 pixels on each side and 256 KiB in size. A missing or invalid icon falls back to the default. `"audio_mode": "self"` declares that the app manages audio itself. The TF card must allow executing files, and the app runs with system privileges.

1. In File browser open the app directory on the TF card, for example `apps/wooden_fish/`. Tap `app.json` and confirm the install. After validating the manifest and the executable, the UI writes the install record to `/usr/data/fiio/third_party_apps.json`. Reinstalling from the same path updates that record.
2. Go back to the home screen, swipe to Wooden fish and tap it. After checking the app path, the UI writes a launch request to `/run/fiio-apps/launch`. The app files stay on the TF card, so the card must be inserted to launch it.
3. `fiio_init.sh` confirms the TF card is mounted and the target file is executable, then stops `mq_ui`, `mq_player` and the stock background services. Wooden fish enables firmware-managed charging with `"power_manage": "y"`. Firmware that supports the field waits for `mq_player --app-power` to become ready before launching the app. Wooden fish manages its own audio. Apps without `audio_mode` get their DAC configured and held by `mq_player --run-third-party-audio-app`. The script keeps feeding the hardware watchdog. See [Charging during third-party apps](disc_hardware_sdk.en.md#charging-during-third-party-apps) for charging protection, how to opt out, and serial checks.
4. On normal or abnormal exit, or if the app fails to start, `fiio_init.sh` stops the power service and restarts `mq_ui` and `mq_player` to restore the stock interface.

The home screen shows one entry per installed app, and install records survive a reboot. Open Settings → App management, tap an app and confirm to uninstall; files on the TF card are kept. Older install records still work, and reinstalling a newer `app.json` updates the name, icon and audio mode.

The wooden fish example works end to end today.
