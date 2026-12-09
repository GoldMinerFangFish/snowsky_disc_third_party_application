# SNOWSKY DISC 硬件 SDK

[English](disc_hardware_sdk.en.md) | 中文

第三方应用可链接 `libdisc_hw.so.1`，也可依据本文直接访问设备。固件负责交接前台进程，应用负责播放内容、界面和按键行为。首版面向使用双 CS43131 的 SNOWSKY DISC，其他机型需各自验证。

## 交付与实施顺序

1. 记录设备节点、参数编码和硬件生命周期，发布 C 头文件与可独立构建的动态库源码。
2. 接入木鱼示例并在设备上验证音频、音量、采样率、亮度和按键。验收包含多次进入退出和原厂播放恢复。
3. 增加启动器对自管硬件应用的支持。原厂播放进程退出后，自管应用直接持有 DAC。现有应用继续由 `mq_player --run-third-party-audio-app` 持有 DAC。自管应用退出后由 `fiio_init.sh` 恢复原厂进程。

当前源码包含 SDK 初版，木鱼已接入音量控制，启动器已支持自管音频。正式对外发布时需确认源码许可和支持的固件版本。

## 接口与设备

| 功能 | 公开 API | DISC 底层接口 |
| --- | --- | --- |
| 模拟音频会话 | `disc_hw_audio_open`、`disc_hw_audio_close` | 声卡 0 的 `LO3_MUX` 选择 `LI11`，DMA3 经 I2S3 供本机模拟输出。PCM 为 `hw:0,3`、双声道 `S32_LE`。 |
| 采样率 | `disc_hw_audio_set_rate` | 两个 DAC 的 `SAMPLE_SET` 将 44100、48000、88200、96000、176400、192000、352800、384000 Hz 依次编码为 1–8。首轮实机验收覆盖 48000 Hz，其他采样率待验证。 |
| PCM 滤波器 | `disc_hw_audio_set_filter` | 两个 DAC 的 `SET_FILTER` 按原厂菜单顺序提供短延时陡降、短延时缓降、缓降、陡降、参考超级缓降、参考超级陡降六档，寄存器值依次为 `0x00`、`0x80`、`0xC0`、`0x40`、`0x20`、`0x02`。 |
| DRE | `disc_hw_audio_set_dre` | 传 0 关闭，传 1 开启。左 DAC 的 `DRE_SET` 同时设置两颗 DAC。 |
| 静音 | `disc_hw_audio_set_mute` | 传 1 静音，传 0 解除静音。左 DAC 的命令同时控制两颗 DAC。 |
| 上下电 | `disc_hw_audio_set_power` | 传 0 让两颗 DAC 进入驱动低功耗模式，传 1 恢复配置。会话仍持有设备和锁，关闭会话时驱动切断 DAC 电源。 |
| 音量 | `disc_hw_audio_set_attenuation` | 向两个 DAC 的 `SET_VOLUME_A/B` 写入原始衰减码 0–255，数值越大越安静，两声道分别设置。默认用已验证交接流程的 72。 |
| 屏幕亮度 | `disc_hw_backlight_get`、`disc_hw_backlight_set` | 使用 `/sys/class/backlight/backlight/max_brightness` 在 `brightness` 原始值和 0–100% 之间换算。写入 0 会关屏。 |
| 屏幕亮灭 | `disc_hw_screen_set` | 传 0 时关闭背光并休眠 LCD，传 1–100 时唤醒 LCD 并设置背光亮度。面板使用 `/dev/lcd_st77916` 的 `_IO(0xEF, 1)` 和 `_IO(0xEF, 2)`。 |
| 触摸休眠 | `disc_hw_touch_set_awake` | 传 0 休眠，传 1 唤醒。使用 `/dev/cst816t` 的 `_IO(0xEF, 3)` 和 `_IO(0xEF, 4)`。 |
| 电池读数 | `disc_hw_battery_current_raw`、`disc_hw_battery_voltage_uv`、`disc_hw_battery_temperature_decic` | 读取 `/sys/class/power_supply/cw221X-bat/` 下的 `current_now`、`voltage_now` 和 `temp`。电压单位为 µV，温度单位为 0.1 °C，电流保留驱动返回的有符号原始值。 |
| 物理按键 | `disc_hw_keys_open`、`disc_hw_keys_read`、`disc_hw_key_from_code` | 按 `EVIOCGNAME` 查找 `x2000_key`，以非阻塞方式读取 `EV_KEY`。事件值 0、1、2 分别表示释放、按下、重复。将返回的 fd 加入 `poll`，用 `close` 释放。 |

DAC 设备为 `/dev/cs43131` 与 `/dev/cs43131c`。`ioctl` 的类型为 `'M'`，带数据的参数均为 `uint8_t` 指针。上下电分别为 `_IO` 48 和 47，静音与解除静音分别为 `_IO` 45 和 46。左右 DAC 的模式、采样率、位宽和滤波器分别使用 `_IOW` 56/60、52/54、41/50、62/64，DRE 使用左 DAC 的 `_IOW` 70。左 DAC 的音量 A/B 是 `_IOW` 45/66，右 DAC 是 47/68。初始化时先上电，再将两侧模式先置 3、再置 0，设置采样率和位宽码 0，最后写入衰减并解除静音。

## 第三方应用充电

在支持 `power_manage` 的 DISC 固件上，省略该字段或填 `"y"` 时，固件在应用会话期间运行 `mq_player --app-power`。服务将 USB-C 切为受电角色，检测 USB 插拔并按原厂保存的充电保护设置启停充电。开启保护时，电量达到 80% 停充，低于 80% 且接入 USB 电源时恢复充电。应用可读取电池数据用于显示。

在 `app.json` 中填写 `"power_manage": "n"` 时，固件跳过充电服务，由应用自行管理充电和 USB 供电角色。该字段仅接受小写字符串 `"y"` 或 `"n"`，与 `audio_mode` 独立。修改已安装应用的清单后，重新安装同一路径的 `app.json` 即可生效。

在设备串口执行 `ps w | grep '[m]q_player.*--app-power'` 可查看服务进程。`/run/fiio-apps/power-ready` 显示 `ready` 时，服务已完成首次检查。包含 CW2217 换算修正的固件以 µA 返回 `current_now`，正值表示净充电，负值表示净放电。旧固件可能把非零电流截断为 `0`。

## 会话约定

应用取得前台硬件后，先调用 `disc_hw_audio_open`，再自行打开 PCM。整个播放期间都必须保持返回的 DAC 会话有效。关闭左 DAC 的文件描述符会让驱动断电，此时 PCM 仍可能报告播放成功。退出时应先停止并关闭 PCM，再释放 DAC 会话。

切换采样率前，应用停止并关闭旧 PCM，随后调用 `disc_hw_audio_set_rate` 重配 DAC，再以相同的新采样率打开 PCM。采样率和滤波器设置完成后会恢复调用前的静音状态。驱动在写滤波器时会重新配置音频路径，请在停止 PCM 后切换滤波器。

让 DAC 进入低功耗前，先停止并关闭 PCM。唤醒后，库恢复会话中设置的采样率、衰减、滤波器和 DRE，并保持静音。应用重新打开 PCM 后，调用 `disc_hw_audio_set_mute(audio, 0)` 恢复声音。低功耗期间，设置采样率、衰减、滤波器、DRE 和静音会返回 `-EHOSTDOWN`。

硬件配置失败时关闭会话并重新建立。单个音频会话由调用方串行使用。库的 `/run/disc-hw-audio.lock` 协调使用同一库的进程，固件负责与原厂播放器交接。库会返回负的 `errno` 值，按键读取成功时返回 1。

## 构建

本 SDK 直接提供预编译的 `libdisc_hw.so.1` 与 `disc_hw.h`，应用无需构建本库：

```sh
toolchain/bin/mips-linux-gnu-gcc app.c -Iinclude -Llib -ldisc_hw
```

发布应用时把 `libdisc_hw.so.1` 放在可执行文件同目录，链接时加 `-Wl,-rpath,'$ORIGIN'`。DISC 固件已把该库安装到 `/usr/lib`。

`toolchain/` 是 Linux x86_64 二进制，Windows 原生环境无法执行，请在 WSL2 里跑上面这条命令，具体步骤见 README 的「Windows 用户」一节。

自管应用在 `app.json` 中声明 `"audio_mode": "self"`。安装时启动器保存该模式。应用取得前台硬件后可使用以下调用顺序，木鱼使用同一套接口管理 DAC 和音量。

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

`play_and_close_pcm` 由应用实现，负责打开 PCM、写入样本并关闭 PCM。按键 fd 无待处理事件时，`disc_hw_keys_read` 返回 `-EAGAIN`。

调用 `disc_hw_key_from_code` 可以将驱动的短按、长按和双击键码归到电源、播放、音量减及音量加四个实体键。未识别的键码返回 `DISC_HW_KEY_UNKNOWN`。需要区分手势时使用 `disc_hw_keys_read` 返回的原始键码。短按可能在松开时连续上报按下和释放，木鱼的按键测试会保留短暂的高亮。

## 硬件库示例

运行 `make -C fiio_music_mvc/hardware/disc_hw examples`，将 `build/disc_hw_demo` 和同目录下的 `libdisc_hw.so.1` 一起复制到设备。

| 命令 | 行为 |
| --- | --- |
| `./disc_hw_demo battery` | 显示电流驱动原值、电池电压和电池温度。 |
| `./disc_hw_demo screen` | 熄屏三秒后唤醒，并恢复原亮度。 |
| `./disc_hw_demo touch` | 让触摸休眠三秒后自动唤醒。 |
| `./disc_hw_demo screen-touch` | 依次休眠触摸和屏幕，三秒后唤醒屏幕和触摸。 |
| `./disc_hw_demo dac` | 静音后配置滤波器和 DRE，将 DAC 从 48 kHz 切到 44.1 kHz，验证低功耗和唤醒流程，最后解除静音并关闭会话。示例仅操作配置，不写入 PCM。 |

执行休眠示例前，确保测试程序可以控制屏幕和触摸，并从亮屏状态开始测试熄屏。应用可独立调用两个控制接口。组合使用时先休眠触摸再熄屏，恢复时先亮屏再唤醒触摸。示例收到 `SIGINT` 或 `SIGTERM` 时也会尝试恢复设备。

在第三方应用已取得音频硬件的环境中运行 DAC 示例。使用包含 DAC 驱动返回值修正的固件，可以获得明确的 `ioctl` 返回值以及采样率和滤波器寄存器写入错误。

## 第三方播放接入方案

### TF 卡本地播放

首版沿用 `"audio_mode": "self"`。应用从 `/tmp/sdcard` 读取曲目，使用固件 `/usr/lib/libfiio_decoder.so` 和匹配的 `fiio_decoder.h`。先初始化解码库，再用 `AudioCodecOpen`、`AudioCodecRead` 读取解码数据，用 `AudioCodecSeek` 跳转。发布时记录固件版本、解码库 ABI 和依赖版本，尤其要匹配 `MAKE_NEW_FIIO_DECODER` 对 `MediaInfo` 布局的影响。

应用负责播放队列、暂停、进度、输出缓冲和格式适配。模拟输出通过 `libdisc_hw` 配置 DAC，通过 tinyalsa 向 `hw:0,3` 写入双声道 `S32_LE` PCM。切换到不同采样率的曲目时，先关闭旧 PCM，再配置 DAC 并以相同的新采样率打开 PCM。

木鱼的 `Music` 页面演示 WAV、FLAC、MP3 文件浏览、单曲播放、切歌和停止。解码适配和播放线程位于 `examples/wooden_fish/music.c`，随木鱼在独立进程中运行。启动器按自管音频流程让出硬件，应用直接加载固件中的新版解码库，匹配的解码库和依赖由固件提供。曲目页与敲击音效共用一个 DAC 会话，按顺序关闭和重开 PCM。试跑流程见[示例说明](wooden_fish.md#tf-卡曲目播放)。

### Wi-Fi 流媒体和蓝牙

现有第三方启动流程会停止正常模式的 `mq_player`，并结束 `wpa_supplicant`、`udhcpc`、`bluetoothd` 和 `bluealsa` 等进程。第三方入口目前没有提供这些服务的交接或控制接口。`--run-third-party-audio-app` 入口仅配置并持有 DAC。

蓝牙发射不需要等待新的播放服务：应用可以自己启动固件的 `bluetoothd` 和 `bluealsa --profile=a2dp-source`，用 `bluetoothctl` 扫描、配对和连接，再通过固件自带的 alsa-lib 打开 BlueALSA PCM 写音频：

```c
snd_pcm_open(&pcm, "bluealsa:SRV=org.bluealsa,DEV=<address>,PROFILE=a2dp",
             SND_PCM_STREAM_PLAYBACK, 0);
```

`/etc/alsa/conf.d/20-bluealsa.conf` 把 `pcm.bluealsa` 定义为 `plug`，应用按 `S32_LE` 双声道写入，格式和采样率由 alsa-lib 换算成耳机协商的编码。木鱼示例在 `examples/wooden_fish/audio_out.c` 里使用这条输出，链路断开后回退到 `hw:0,3`。libasound 是固件的运行时依赖，SDK 不附带头文件和链接库。

| 用途 | 建议接入方式 |
| --- | --- |
| Wi-Fi 主动拉流 | 固件保留或重建 Wi-Fi 连接和 DHCP。第三方应用管理 HTTP(S) 音频流的访问、缓冲和重连，再交给兼容的解码器和输出链路。逐类验证 URL、容器和协议的兼容性。 |
| Wi-Fi 接收投放 | 复用原厂 DLNA/QPlay 渲染器和 AirPlay 接收链路。固件负责发现、接收和音频输出，第三方应用请求切换模式并订阅播放状态。 |
| 蓝牙发射（A2DP Source） | 应用自行启动 BlueZ 和 BlueALSA（`a2dp-source`），完成扫描、配对和连接后把解码后的 PCM 写入 `bluealsa:` PCM。木鱼示例已实现，见 `examples/wooden_fish/audio_out.c`。 |
| 蓝牙接收（A2DP Sink） | 手机向 DISC 发送音频。固件管理可发现状态、连接和接收链路，并把接收的音频送到 DISC 的模拟输出。第三方应用控制接收模式并订阅连接和播放状态。 |

### 原厂播放引擎服务

建议为上述共享播放能力增加独立的第三方启动模式，让 `mq_player` 以正常服务模式运行，第三方应用接管界面。对外提供版本化 IPC，首批支持 TF 文件路径点播、暂停、停止、跳转、进度和错误事件，再加入 Wi-Fi 投放、蓝牙角色切换、连接和输出设备状态。

服务模式由原厂引擎独占播放路由和 DAC。切换输入或输出时由服务统一停止旧链路、释放资源并启动新链路。退出第三方应用后，启动器恢复原厂界面并交还控制权。实现后按场景验证 Wi-Fi 断线重连、蓝牙耳机回连、手机接收出声、模式切换和退出恢复。

## 包内容与依赖

- `include/`、`lib/`：SDK 头文件与 `libdisc_hw.so.1`，应用直接链接，无需构建本库。
- `apps/wooden_fish/`：可直接装到 TF 卡的成品包。
- `examples/wooden_fish/`：示例源码与 Makefile，可在包内直接编译。
- `toolchain/`：随包的 MIPS 交叉工具链，解压即用，Makefile 会自动找到它。
- `third_party/lvgl/`：LVGL 8.4 的头文件、预编译库与源码，可用 `make` 重建。
- `third_party/freetype/`：FreeType 2.10.2 的头文件、静态库与源码，可用 `make` 重建。
- `third_party/`：示例构建所需的 lv_drivers、tinyalsa 与解码库头文件。
- `docs/`：本文件与示例说明。

各组件许可见 `third_party` 下各目录的 LICENSE、NOTICE 文件，`toolchain/` 内的 GCC、binutils 与 glibc 按各自 GPL/LGPL 条款分发。FreeType 按 FTL 使用，`libdisc_hw.so.1` 为二进制交付。

工具链随包提供在 `toolchain/`，解压即用，目标为 MIPS32 rel2、小端、硬浮点。要换成自己的工具链，或调整依赖路径，同样在命令行覆盖：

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
