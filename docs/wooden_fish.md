# 敲木鱼示例与第三方播放接入

## 第三方播放接入

- TF 卡本地播放沿用 `"audio_mode": "self"`。应用调用飞傲解码库读取曲目，通过硬件 SDK 配置 DAC，再用 tinyalsa 输出 PCM。
- Wi-Fi 流媒体分为应用主动拉取 HTTP(S) 音频流和手机投放。手机投放计划复用原厂 DLNA/QPlay 和 AirPlay 接收链路。
- 蓝牙发射把 DISC 播放的音频送到耳机或音箱，蓝牙接收把手机送来的音频交给 DISC 播放。计划由原厂播放服务管理配对、连接和音频路由，第三方应用通过版本化 IPC 控制。

当前启动器在交接时会停止原厂播放、Wi-Fi 和蓝牙相关服务。联网拉流需要固件保留或重建 Wi-Fi 连接，投放和蓝牙收发需要新增播放服务模式。接口分工和验收项目见 [硬件 SDK 的第三方播放接入方案](disc_hardware_sdk.md#第三方播放接入方案)。

## 敲木鱼示例

`examples/wooden_fish` 面向 SNOWSKY DISC。`wooden_fish` 在一个独立进程中运行。主线程运行 LVGL 并处理触摸，音频线程用 tinyalsa 播放进程内生成的短音效。点击 `Knock` 后计数加一，点击 `Exit` 后退出。退出时计数清零。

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

### UI 与音频接口

| 接口 | 行为 |
| --- | --- |
| `fbdev_init()` / `fbdev_is_ready()` / `fbdev_exit()` | 打开 `/dev/fb0`，检查 DISC 双缓冲翻页及同步状态，退出时解除映射和关闭设备。示例使用 360×360、32 位、180° 旋转。 |
| `evdev_set_file()` / `evdev_read()` / `evdev_close()` | 打开触摸节点、读取触点、关闭设备。LVGL 对象和触摸回调由主线程维护。 |
| `knock_audio_open(card, device)` | SDK 建立 DAC 会话后，用 tinyalsa 打开双声道、48 kHz、`S32_LE` 的本地 PCM，启动音频线程。 |
| `knock_audio_play()` | 提交一个敲击音效请求，立即返回。正在播放时最多保留一次待播请求，连续点击仍逐次计数。返回 `0` 表示已接受，`-1` 表示已检测到播放错误。 |
| `knock_audio_test()` | 提交一次音效并等待其播放结束，供命令行单独验证音频。 |
| `knock_audio_close()` | 取消待播请求，等当前短音效结束，回收音频线程并关闭 PCM。返回 `-1` 表示播放线程报错。 |

音效在进程内合成，单次提交 3,840 帧，约 80 ms。木鱼通过 [硬件 SDK](disc_hardware_sdk.md) 配置 DAC 和播放路由。点击主界面的齿轮打开设置，使用 `−` 和 `+` 调节音量和亮度。每次调整 10 个百分点。音量启动时为 60%，调到 0% 后敲击只计数。亮度在打开设置时读取系统当前值，设置页的调节范围为 10% 到 100%。点击 `Back` 返回敲击界面。应用退出时先关闭 PCM，再释放 DAC。

音量只有一份：启动时写入 DAC，硬件音量键、设置页的 `−` 和 `+`、敲击音效和曲目播放都读写同一个百分比，曲目换采样率后按当前值重新写入衰减。运行期间按音量加、音量减键，屏幕中央弹出音量提示，显示数字和进度条约 1.4 秒后消失，在敲击页、设置页和曲目页都能看到。`--no-audio` 模式下不响应音量键。

设置页的 `Key test` 显示电源、播放、音量减和音量加四个实体按键。收到按键事件后，对应指示块高亮。短按至少显示约 180 毫秒，长按在驱动上报松开后恢复。按键设备在应用启动时打开并一直持有，因此离开设置页后音量键仍然有效。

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
        ├── icon.png
        ├── libdisc_hw.so.1
        └── wooden_fish
```

`examples/wooden_fish/app.json` 是应用清单。`schema_version` 必须为 `1`，`executable` 填写同目录下的可执行文件名，支持英文字母、数字、点、下划线和连字符。主界面使用 `name` 显示名称，省略时使用可执行文件名。可选的 `icon` 指定同目录下的 PNG 文件名，图片宽高各不超过 180 像素，文件最大 256 KiB。图标缺失或无效时使用默认图标。`"audio_mode": "self"` 声明应用自行管理音频。TF 卡需允许执行文件，程序以系统权限运行。

1. 在「文件浏览」中打开 TF 卡上的应用目录，例如 `apps/wooden_fish/`。点选 `app.json` 并确认安装。UI 校验清单和可执行文件后，将安装信息保存到 `/usr/data/fiio/third_party_apps.json`。重新安装同一路径的应用会更新安装信息。
2. 返回主界面，滑到「敲木鱼」并点击。UI 校验应用路径后向 `/run/fiio-apps/launch` 写入启动请求。应用文件保留在 TF 卡上，启动时需要插卡。
3. `fiio_init.sh` 确认 TF 卡已挂载且目标文件可执行，然后停止 `mq_ui`、`mq_player` 和原厂相关后台服务。两个主进程退出后，脚本直接运行自管音频应用。省略 `audio_mode` 的旧应用由 `mq_player --run-third-party-audio-app` 配置并持有 DAC。应用运行期间脚本继续喂硬件看门狗。
4. 点击 `Exit`、应用异常退出或无法启动时，`fiio_init.sh` 重新启动 `mq_ui`、`mq_player`，由两者重新初始化显示、输入和播放。

主界面为每个已安装应用显示单独入口，安装记录在重启后保留。进入「设置 → 应用管理」，点击应用并确认即可卸载，TF 卡上的文件会保留。旧版安装记录仍可使用，重新安装新版 `app.json` 可更新名称、图标和音频模式。

目前已经跑通了敲木鱼示例。
