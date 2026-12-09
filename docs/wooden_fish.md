# 敲木鱼示例与第三方播放接入

[English](wooden_fish.en.md) | 中文

## 第三方播放接入

- TF 卡本地播放沿用 `"audio_mode": "self"`。应用调用飞傲解码库读取曲目，通过硬件 SDK 配置 DAC，再用 tinyalsa 输出 PCM。
- Wi-Fi 流媒体分为应用主动拉取 HTTP(S) 音频流和手机投放。手机投放计划复用原厂 DLNA/QPlay 和 AirPlay 接收链路。
- 蓝牙发射把 DISC 播放的音频送到耳机或音箱。示例在应用内拉起固件的 BlueZ 和 BlueALSA，再用固件的 alsa-lib 往 `bluealsa:` PCM 写 PCM 数据。蓝牙接收把手机送来的音频交给 DISC 播放，计划由原厂播放服务管理。

当前启动器在交接时会停止原厂播放、Wi-Fi 和蓝牙相关服务。联网拉流需要固件保留或重建 Wi-Fi 连接，投放和蓝牙接收需要新增播放服务模式；蓝牙发射可以由应用自行启动服务。接口分工和验收项目见 [硬件 SDK 的第三方播放接入方案](disc_hardware_sdk.md#第三方播放接入方案)。

## 敲木鱼示例

`examples/wooden_fish` 面向 SNOWSKY DISC。`wooden_fish` 在一个独立进程中运行。主线程运行 LVGL 并处理触摸，音频线程用 tinyalsa 播放进程内生成的短音效。敲击页用 LVGL 图形拼出木鱼和木槌：点一下木鱼区域，木槌先往上抬，再抡到木鱼右上角；落槌时木鱼被压一下、接触点散出涟漪、左上角计数加一，同时播放敲击音。点击 `Exit` 后退出。退出时计数清零。

应用先显示界面，再在后台初始化 DAC 和 PCM。显示 `Starting audio...` 时敲击只计数，曲目播放和音量调节暂不可用。音频就绪后即可出声。

### 构建与 TF 卡试跑

在 SDK 根目录运行。依赖已放在 `third_party`。

```sh
make -C examples/wooden_fish package
file examples/wooden_fish/build/wooden_fish
```

构建直接用 SDK 自带的 `toolchain/`，不需要另装交叉编译器。产物为 MIPS32 rel2、小端、硬浮点，保持非 PIE 并使用固件的 nan2008 加载器。要换成自己的工具链，传 `CROSS_COMPILE` 指向前缀即可。Windows 下请在 WSL2 里执行，见 README 的「Windows 用户」一节。`third_party` 提供配套的 LVGL 8.4、FreeType 2.10.2、tinyalsa 与解码库，`lib` 提供 `libdisc_hw.so.1`。Makefile 支持覆盖 `CROSS_COMPILE`、`LVGL`、`FREETYPE`、`LV_DRIVERS`、`TINYALSA`、`DISC_HW`、`FIIO_DECODER`。部署时复制 `build/tfcard/apps/wooden_fish/` 整个目录。

将成品包的 `wooden_fish` 目录整个复制到 TF 卡。以下命令在 DISC 的开发串口执行，先进入 TF 卡上的应用目录。用 `mount` 确认挂载允许执行，并确认文件具有执行权限。TF 卡以 `noexec` 挂载时，可将应用目录复制到设备上允许执行的位置进行单独调试。

```sh
cd /实际的TF卡挂载点
./wooden_fish --help
cat /proc/asound/cards
cat /proc/bus/input/devices
```

| 命令 | 上板验证条件 |
| --- | --- |
| `./wooden_fish --help` | 核对二进制能从 TF 卡执行，不访问显示、输入和音频设备。 |
| `./wooden_fish --audio-test` | 在原厂播放进程退出、音频硬件已交接后，通过 SDK 初始化模拟输出，播放一次并退出。 |
| `./wooden_fish --no-audio` | 在系统已让出显示和触摸时验证显示方向、触点和退出。此模式不打开 PCM。 |
| `./wooden_fish` | 在显示、触摸和 PCM 都完成交接后，验证点击计数、出声、退出和原厂恢复。 |

音频使用 DISC 本机模拟输出的 `hw:0,3`。触摸按名称 `cst816t` 查找，可用 `--touch /dev/input/eventN` 指定节点。命令行参数错误返回 `2`，初始化或运行错误返回 `1`，正常退出返回 `0`。错误详情输出到标准错误。

### 源码结构

| 文件 | 职责 |
| --- | --- |
| `main.c` | 入口、命令行参数、帧缓冲与触摸初始化、音频线程启动、主循环和退出清理。 |
| `app.c` / `app.h` | 共享状态（DAC 会话、音量、退出请求）和音量衰减写入。 |
| `ui.c` / `ui.h` | 主界面、字体、通用按钮与配色、音量弹窗。 |
| `knock_ui.c` / `knock_ui.h` | 木鱼和木槌的绘制、敲击动画、计数与落槌特效。 |
| `settings_ui.c` / `settings_ui.h` | 设置页、Wi‑Fi 与蓝牙入口、关于页和按键测试指示。 |
| `music_ui.c` / `music_ui.h` | TF 卡目录浏览和曲目播放页。 |
| `key_input.c` / `key_input.h` | 实体按键读取、电源键和音量键处理、按键高亮。 |
| `screen_control.c` / `screen_control.h` | 熄屏、亮屏与背光亮度恢复。 |
| `status_bar.c` / `status_bar.h` | 顶部电量状态栏。 |
| `radio_ui.c` / `radio_ui.h` | Wi-Fi 和蓝牙页面。 |
| `audio.c` / `audio.h` | 敲击音效合成、蓝牙静音流与 PCM 线程。 |
| `audio_out.c` / `audio_out.h` | 本机和蓝牙 PCM 输出，蓝牙链路变化时切换路由。 |
| `music.c` / `music.h` | 解码库封装与播放线程。 |
| `version.h` | 应用版本号。 |

界面相关的模块通过 `ui.h` 复用样式、按钮和音量弹窗，`main.c` 不再包含 LVGL 页面代码。

### UI 与音频接口

| 接口 | 行为 |
| --- | --- |
| `fbdev_init()` / `fbdev_is_ready()` / `fbdev_exit()` | 打开 `/dev/fb0`，检查 DISC 双缓冲翻页及同步状态，退出时解除映射和关闭设备。示例使用 360×360、32 位、180° 旋转。 |
| `evdev_set_file()` / `evdev_read()` / `evdev_close()` | 打开触摸节点、读取触点、关闭设备。LVGL 对象和触摸回调由主线程维护。 |
| `knock_ui_create(parent, on_hit)` | 在主界面摆好木鱼、木槌、计数和落槌特效。按下后依次播放抬手、落槌、回弹三段动画，落槌时回调 `on_hit`，界面用它在落点出声。 |
| `knock_audio_open(card, device)` | SDK 建立 DAC 会话后，用 tinyalsa 打开双声道、48 kHz、`S32_LE` 的本地 PCM，启动音频线程。 |
| `knock_audio_play()` | 提交一个敲击音效请求，立即返回。正在播放时最多保留一次待播请求，连续点击仍逐次计数。返回 `0` 表示已接受，`-1` 表示已检测到播放错误。 |
| `knock_audio_test()` | 提交一次音效并等待其播放结束，供命令行单独验证音频。 |
| `knock_audio_close()` | 取消待播请求，等当前短音效结束，回收音频线程并关闭 PCM。返回 `-1` 表示播放线程报错。 |

音效在进程内合成，单次提交 3,840 帧，约 80 ms。木鱼通过 [硬件 SDK](disc_hardware_sdk.md) 配置 DAC 和播放路由。点击主界面的齿轮打开设置，使用 `−` 和 `+` 调节音量和亮度。每次调整 10 个百分点。音量启动时为 60%，调到 0% 后敲击只计数。亮度在打开设置时读取系统当前值，设置页的调节范围为 10% 到 100%。

设置项统一按列表排列，从上到下为 `Volume`、`Brightness`、`Key test`、`Wi-Fi`、`Bluetooth`、`About`、`Power off`。列表内容超过一屏时可以上下滑动，点击 `Back` 返回敲击界面。`About` 行右侧显示应用版本号，取自 `version.h` 的 `WOODEN_FISH_VERSION`；点开关于页后同时显示固件版本（读自 `/etc/product_version/version.in` 的 `MAIN_OS_VER`）。`Power off` 打开确认弹窗，确认后正常关机。

屏幕是半径 180 的圆屏，状态条做成顶部居中的小胶囊，整体落在可见圆内，不再按整宽绘制。它显示电量图标和百分比，每 3 秒从 `/sys/class/power_supply/cw221X-bat` 读取一次。该电量计没有 `status` 节点，`current_now` 大于 0 即视为正在充电：此时图标变成绿色并显示闪电符号。电量低于 15% 时图标变红，读不到电量时显示 `--`。状态条挂在 LVGL 顶层，敲击页、设置页、曲目页和无线页都能看到，且不拦截触摸。应用退出时先关闭 PCM，再释放 DAC。

音量只有一份：启动时写入 DAC，硬件音量键、设置页的 `−` 和 `+`、敲击音效和曲目播放都读写同一个百分比，曲目换采样率后按当前值重新写入衰减。运行期间按音量加、音量减键，屏幕中央弹出音量提示，显示数字和进度条约 1.4 秒后消失，在敲击页、设置页和曲目页都能看到。`--no-audio` 模式下不响应音量键。

设置页的 `Key test` 显示电源、播放、音量减和音量加四个实体按键。收到按键事件后，对应指示块高亮。短按至少显示约 180 毫秒，长按在驱动上报松开后恢复。按键设备在应用启动时打开并一直持有，因此离开设置页后音量键仍然有效。

电源键控制屏幕亮灭。按一下先休眠触摸，再关闭背光和 LCD；再按一下先点亮屏幕，再唤醒触摸，亮度取熄屏前的值。熄屏期间音频继续播放，敲击和触摸不响应。应用退出时会自动点亮屏幕，再交还原厂界面。

### 无线设置

从 DISC 主界面启动木鱼，打开「设置」。`Wi-Fi` 和 `Bluetooth` 都是设置页里的独立入口，点开后进入对应的无线页。两个页面都参考 DISC R2R 设置页，顶部提供返回、开关和刷新按钮，下方为可滚动的搜索结果。进入页面自动搜索。点选列表项发起连接，再点已连接的项目可断开。

蓝牙页在开关打开期间保留服务、开关、列表和连接状态：返回设置页不会关闭蓝牙，再次进入直接复用，不会重新启动 `disc-demo.sh`；关闭开关或退出应用时才释放服务。Wi‑Fi 页返回时释放服务。两个页面共用同一套无线脚本，蓝牙开着时打开 Wi‑Fi 会先结束蓝牙服务。列表里标记为 `Paired` 的设备点选后直接连接，只有未配对设备才进入配对流程。

| 按钮 | 功能与验证方法 |
| --- | --- |
| `Wi-Fi` | 选择开放网络或 WPA/WPA2 Personal 网络。加密网络用屏幕键盘输入密码，点键盘下方的 `Connect` 提交。连接成功后显示 DHCP 获取的 IPv4 地址。密码用于当前会话，临时配置位于 `/tmp`。 |
| `Bluetooth` | 让耳机或音箱进入配对模式，刷新后点选设备。示例使用固件的 BlueZ 和 BlueALSA，支持可免输入 PIN 配对的设备。首次点选会配对并连接，已配对设备可直接连接。连接后敲击音效和 TF 卡曲目都从耳机或音箱出声，示例通过固件的 alsa-lib 打开 `bluealsa:` PCM，链路断开时自动退回本机模拟输出。蓝牙输出期间会持续写一条静音流来保持 A2DP，敲击音直接混进这条流；稳定后约有 150 毫秒缓冲延迟，刚连上后的第一次敲击要等流建立，可能延迟一两秒。音量由耳机或音箱控制。 |
| `Power off` | 点 `Cancel` 回到设置页。再次打开确认弹窗并选择 `Power off` 后，木鱼停止测试并释放显示、输入、PCM 和 DAC，随后通过 `/sbin/poweroff` 请求系统正常关机。原厂播放器负责的 USB 插电充电重启流程仅由原厂界面触发。 |

板上验收时，用开放热点和 WPA2 热点检查搜索、连接、错误密码重试与断开。用蓝牙耳机检查搜索、首次配对、断开和重连，并播放曲目确认耳机出声，断开耳机后确认回到本机输出。蓝牙打开后返回设置页再进入，确认列表和连接状态还在、脚本没有重启；退出木鱼后检查原厂 Wi‑Fi 和蓝牙能正常使用。关机测试应分别验证取消和确认，确认后观察设备是否真正断电。

### TF 卡曲目播放

1. 在 TF 卡上放入 WAV、FLAC 或 MP3 文件，启动木鱼并点击 `Music`。
2. 从 TF 卡根目录选文件夹，或用 `Up` 返回上级。目录较长时用左右箭头翻页，点击曲目即可播放，点击另一首即可切歌。
3. 点击 `Stop` 停止播放，点击 `Back` 返回木鱼并恢复敲击音效。曲目和敲击音效共用同一份音量，播放时按音量键即可调节。

曲目播放复用固件的 `/usr/lib/libfiio_decoder.so` 及其运行依赖，要求新版解码库。遇到 `FiiO decoder unavailable` 时检查固件的解码库版本和依赖。打包仅需编译时的 `fiio_decoder.h`，独立构建可用 `FIIO_DECODER` 指定其目录。

### 进入应用与回到飞傲界面

在 SDK 根目录执行 `make -C examples/wooden_fish package`，将生成的 `examples/wooden_fish/build/tfcard/` 里的 `apps` 目录复制到 TF 卡根目录。在已更新 `mq_ui`、主界面配置和 `fiio_init.sh` 的 DISC 上，插卡后应用目录为 `/tmp/sdcard/apps/wooden_fish/`。

```text
TF 卡根目录/
└── apps/
    └── wooden_fish/
        ├── app.json
        ├── disc-demo.sh
        ├── icon.png
        ├── libdisc_hw.so.1
        └── wooden_fish
```

`examples/wooden_fish/app.json` 是应用清单。`schema_version` 必须为 `1`，`executable` 填写同目录下的可执行文件名，支持英文字母、数字、点、下划线和连字符。主界面使用 `name` 显示名称，省略时使用可执行文件名。可选的 `icon` 指定同目录下的 PNG 文件名，图片宽高各不超过 180 像素，文件最大 256 KiB。图标缺失或无效时使用默认图标。`"audio_mode": "self"` 声明应用自行管理音频。TF 卡需允许执行文件，程序以系统权限运行。

1. 在「文件浏览」中打开 TF 卡上的应用目录，例如 `apps/wooden_fish/`。点选 `app.json` 并确认安装。UI 校验清单和可执行文件后，将安装信息保存到 `/usr/data/fiio/third_party_apps.json`。重新安装同一路径的应用会更新安装信息。
2. 返回主界面，滑到「敲木鱼」并点击。UI 校验应用路径后向 `/run/fiio-apps/launch` 写入启动请求。应用文件保留在 TF 卡上，启动时需要插卡。
3. `fiio_init.sh` 确认 TF 卡已挂载且目标文件可执行，然后停止 `mq_ui`、`mq_player` 和原厂相关后台服务。木鱼通过 `"power_manage": "y"` 启用充电托管，支持该字段的固件会等待 `mq_player --app-power` 就绪，再启动应用。木鱼自己管理音频，省略 `audio_mode` 的应用则由 `mq_player --run-third-party-audio-app` 配置并持有 DAC。脚本继续喂硬件看门狗。充电保护、关闭托管和串口检查方式见[第三方应用充电](disc_hardware_sdk.md#第三方应用充电)。
4. 应用正常退出、异常退出或无法启动时，`fiio_init.sh` 回收电源服务，再启动 `mq_ui` 和 `mq_player` 恢复原厂界面。

主界面为每个已安装应用显示单独入口，安装记录在重启后保留。进入「设置 → 应用管理」，点击应用并确认即可卸载，TF 卡上的文件会保留。旧版安装记录仍可使用，重新安装新版 `app.json` 可更新名称、图标和音频模式。

目前已经跑通了敲木鱼示例。
