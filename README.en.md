# SNOWSKY DISC third-party app SDK

English | [中文](README.md)

Reference material for building and installing third-party apps on the SNOWSKY DISC. The hardware library ships as a binary; examples, UI dependencies and interface docs ship as source.

## Contents

```
include/disc_hw.h          hardware interface header
lib/libdisc_hw.so.1        shared library the app links against (MIPS32 rel2)
lib/libdisc_hw.so          symlink used at link time
examples/disc_hw_demo.c    minimal example, SDK calls only
examples/wooden_fish/      full wooden fish example, builds as is
apps/wooden_fish/          packaged wooden fish app, ready for a TF card
toolchain/                 bundled MIPS cross toolchain, unpack and use
third_party/lvgl/          LVGL 8.4: headers, prebuilt library, source
third_party/freetype/      FreeType 2.10.2: headers, static library, source
third_party/lv_drivers/    fbdev and evdev drivers used by the example
third_party/tinyalsa/      tinyalsa headers and runtime library
third_party/fiio_decoder/  decoder library headers
docs/                      interface docs and example notes
```

## Install the example

1. Copy the whole `apps/wooden_fish` directory into `apps/` at the root of the TF card.
2. Insert the card and boot. On the home screen open File browser, browse into `apps/wooden_fish/`, tap `app.json` and confirm the install.
3. Return to the home screen, swipe to Wooden fish and start it. Tap `Exit` to quit and go back to the stock UI.

The app draws its UI first and prepares audio in the background. While `Starting audio...` is on screen, taps are only counted.

Install records live in `/usr/data/fiio/third_party_apps.json` on the device; app files stay on the TF card. Remove the app under Settings → App management: only the record goes away, the files on the card stay.

## Integrating an app

Once started, an app owns the display, touch and audio; when it exits, the firmware restores the stock processes.

- Header: `include/disc_hw.h`, self-contained, standard C headers only.
- Link: `toolchain/bin/mips-linux-gnu-gcc app.c -Iinclude -Llib -ldisc_hw`.
- The library targets MIPS 32-bit rel2, its `SONAME` is `libdisc_hw.so.1`, and at runtime it needs `libtinyalsa.so.1` and `libc.so.6`.
- When you ship an app, put `libdisc_hw.so.1` next to the executable and link with `-Wl,-rpath,'$ORIGIN'`.
- In `app.json`, `schema_version` is always `1` and `executable` is the file name in the same directory. Omitting `audio_mode` defaults to `"self"`, so the app manages the DAC and PCM. Set `"audio_mode": "managed"` for the firmware to configure and hold the DAC.
- On firmware that supports `power_manage`, charging is managed by the firmware when the field is omitted or set to `"y"`. Set `"power_manage": "n"` in `app.json` to let the app manage charging and the USB power role.

What each call is for, the device nodes, the ioctl encodings and the session ordering are in [docs/disc_hardware_sdk.en.md](docs/disc_hardware_sdk.en.md). The example's command-line flags, on-device checks and install flow are in [docs/wooden_fish.en.md](docs/wooden_fish.en.md).

## Toolchain

The bundle ships `toolchain/`, unpacked and ready, so there is no separate cross compiler to install and no chip vendor SDK involved:

- The entry point is `toolchain/bin/mips-linux-gnu-gcc`, which already adds `--sysroot`, `-EL -march=mips32r2 -mhard-float -mfp64`.
- The target is MIPS32 rel2, little endian, O32, hard float with a 64-bit FPU, matching the device firmware.
- The front end is C only, without C++ or LTO; output stays non-PIE as the stock build does.
- The directory can be moved anywhere, or copied to another machine.

The compilers inside are binaries and want host glibc 2.28 or newer (Debian 10, Ubuntu 18.04, Deepin 20 and later all qualify). Only the libraries needed for dynamic linking are kept, so `-static` is not supported.

The `Makefile`s in `examples/wooden_fish`, `third_party/lvgl` and `third_party/freetype` prefer this toolchain. To use your own, pass `CROSS_COMPILE=/path/to/bin/mips-linux-gnu-`.

After a build, check the result like this:

```sh
file build/wooden_fish
toolchain/bin/mips-linux-gnu-readelf -V build/wooden_fish | grep GLIBC
```

`file` should report `MIPS32 rel2`, and `readelf -V` must not list a glibc version newer than the device firmware, otherwise the device fails with `GLIBC_x.xx not found`. The highest version used is `GLIBC_2.28`; the firmware is at 2.29.

## Build the example

LVGL and FreeType were already built into static libraries with the same toolchain and sit in `third_party/*/lib`, so only the app's own code needs building:

```sh
cd examples/wooden_fish
make
make package
```

`make` produces `build/wooden_fish`, `make package` produces the TF card directory `build/tfcard/apps/wooden_fish/`; copy that to the card and install.

The link line always carries `-no-pie -Wl,--dynamic-linker=/lib/ld-linux-mipsn8.so.1`, matching the firmware's nan2008 loader; override `DYNAMIC_LINKER` in the `Makefile` if you need a different one.

Every dependency path can be overridden: `LVGL`, `FREETYPE`, `LV_DRIVERS`, `TINYALSA`, `DISC_HW`, `FIIO_DECODER`.

## Windows

`toolchain/` holds Linux x86_64 binaries, so it will not run natively on Windows, and Git Bash, MSYS2 and Cygwin are no help either. Go through WSL2:

```powershell
wsl --install -d Ubuntu
```

Inside WSL only `make` is missing:

```sh
sudo apt install -y make
make -C examples/wooden_fish package
```

Keep the SDK on WSL's own filesystem (say `~/disc_mod`), not under `/mnt/c`. Cross-filesystem builds are much slower and do not preserve permission bits, so `install -m 0755` degrades into a plain copy. Pick the output up from Explorer at `\\wsl$\Ubuntu\home\<user>\disc_mod\examples\wooden_fish\build\tfcard\`.

Use Ubuntu 20.04 or Debian 10 and later so the host glibc reaches 2.28. Rebuilding FreeType or LVGL adds `sudo apt install cmake`; app-only builds do not need it.

With Docker already installed you can skip WSL and borrow Debian 10's glibc 2.28:

```powershell
docker run --rm -v ${PWD}:/work -w /work/examples/wooden_fish debian:buster make package
```

## Rebuilding dependencies

Only relevant when a third-party library itself changes; ordinary app builds do not touch this.

LVGL headers are in `third_party/lvgl/include`, source in `third_party/lvgl/source`, the same 8.4 release (including DISC's local changes). Configuration sits in `source/src/lv_conf.h`, currently enabling FreeType, PNG, BMP, SJPG, GIF and the stdio filesystem.

```sh
cd third_party/lvgl
make OUT=lib/liblvgl.a
```

After editing `lv_conf.h`, sync it to `include/lvgl/src/lv_conf.h`; the two disagreeing leads to mismatched declarations and implementation.

FreeType 2.10.2 source lives in `third_party/freetype/source` and rebuilds through CMake with the stock configuration: static library, no PNG, ZLIB or HARFBUZZ.

```sh
cd third_party/freetype
make
```

Rebuilding dependencies needs `cmake` on the host; skip this section if you only use the prebuilt libraries.

## Licenses

The repository's own parts, including `examples/`, `include/disc_hw.h`, `third_party/fiio_decoder/include/fiio_decoder.h`, `apps/`, `docs/` and DISC's local changes in `third_party/lvgl`, are under the MIT license. The full text is in `LICENSE` and the scope is described in `NOTICE`.

| Component | License | Location |
| --- | --- | --- |
| Project's own parts | MIT | `LICENSE`, `NOTICE` |
| `libdisc_hw.so.1` | May be redistributed unmodified with SNOWSKY DISC apps | `NOTICE` |
| LVGL | MIT | `third_party/lvgl/LICENSE` |
| lv_drivers | MIT | `third_party/lv_drivers/LICENSE` |
| FreeType | FTL or GPLv2 | `third_party/freetype/LICENSE.TXT`, `FTL.TXT` |
| tinyalsa | BSD | `third_party/tinyalsa/NOTICE` |
| GCC, binutils | GPLv3 / LGPLv3 | `toolchain/` |
| glibc | LGPLv2.1 | `toolchain/usr/mipsel-linux-gnu/lib` |

FreeType is used under the FTL, which permits static linking into closed-source apps as long as the copyright notice is kept; taking the GPLv2 branch instead brings the GPL's copyleft obligations. `libdisc_hw.so.1` is delivered as a binary, the header documents the interface, source is not provided; it may be redistributed unmodified with SNOWSKY DISC apps and comes as is, without warranty of any kind.

GCC, binutils and glibc in `toolchain/` come from Debian buster cross packages (`gcc-mipsel-linux-gnu`, `binutils-mipsel-linux-gnu`, `libc6-mipsel-cross`) and are distributed under their own terms; matching sources can be fetched from the Debian archive by package name.

## Notes

- Apps run with system privileges and can reach device nodes, so install only programs from sources you trust.
- Peripherals vary a lot between models; the interfaces were validated on the dual CS43131 SNOWSKY DISC, other models need their own checks.
- After an app exits the firmware restarts the stock UI and player processes, so close the PCM and then release the DAC session before quitting.
