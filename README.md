# SNOWSKY DISC 第三方应用 SDK

在 SNOWSKY DISC 上开发和安装第三方应用的参考资料。硬件库以二进制形式提供，示例、界面依赖和接口文档随包提供源码。

## 目录

```
include/disc_hw.h          硬件接口头文件
lib/libdisc_hw.so.1        应用链接的动态库(MIPS32 rel2)
lib/libdisc_hw.so          链接用软链
examples/disc_hw_demo.c    最小示例,只用 SDK 接口
examples/wooden_fish/      敲木鱼完整示例源码,可直接编译
apps/wooden_fish/          敲木鱼成品包,可直接装到 TF 卡
third_party/lvgl/          LVGL 8.4:include 头、lib 预编译库、source 源码
third_party/freetype/      FreeType 头与静态库
third_party/lv_drivers/    示例使用的 fbdev、evdev 驱动
third_party/tinyalsa/      tinyalsa 头与运行库
third_party/fiio_decoder/  解码库头文件
docs/                      接口文档与示例说明
```

## 直接安装示例

1. 把 `apps/wooden_fish` 整个目录复制到 TF 卡根目录的 `apps/` 下。
2. 插卡开机，在主界面进入「文件浏览」，打开 `apps/wooden_fish/`，点选 `app.json` 确认安装。
3. 返回主界面，滑到「敲木鱼」点击启动。点 `Exit` 退出并回到原厂界面。

安装记录保存在设备的 `/usr/data/fiio/third_party_apps.json`，应用文件保留在 TF 卡上。卸载在「设置 → 应用管理」中进行，只移除记录，不删卡上的文件。

## 接入开发

应用启动后独占显示、触摸和音频，退出后由固件恢复原厂进程。

- 头文件：`include/disc_hw.h`，自包含，只需标准 C 头。
- 链接：`mips-linux-gnu-gcc app.c -Iinclude -Llib -ldisc_hw`。
- 库的目标平台为 MIPS 32 位 rel2，`SONAME` 为 `libdisc_hw.so.1`，运行期依赖 `libtinyalsa.so.1` 与 `libc.so.6`。
- 发布应用时把 `libdisc_hw.so.1` 放在可执行文件同目录，并在链接时加 `-Wl,-rpath,'$ORIGIN'`。
- 应用清单 `app.json` 的 `schema_version` 固定为 `1`，`executable` 为同目录下的可执行文件名。自行管理 DAC 和 PCM 的应用声明 `"audio_mode": "self"`；省略该字段时由固件的 `mq_player` 代为配置并持有 DAC。

接口用途、设备节点、ioctl 编码和会话顺序见 [docs/disc_hardware_sdk.md](docs/disc_hardware_sdk.md)。示例的命令行参数、上板验证方法和安装流程见 [docs/wooden_fish.md](docs/wooden_fish.md)。

## 工具链

编译示例和重建 LVGL 需要 MIPS 交叉工具链，本包不提供，需自行准备：

- 目标：`mips-linux-gnu`，MIPS32 rel2，小端
- 版本：GCC 7.2 + glibc 2.29（示例验证所用组合）
- 获取：芯片厂商提供的 SDK，或联系维护者
- 用法：把 `bin/mips-linux-gnu-` 的绝对路径传给 `CROSS_COMPILE`

在 `examples/wooden_fish` 下编译后，按以下方式核对工具链与产物：

```sh
/path/to/bin/mips-linux-gnu-gcc --version
file build/wooden_fish
/path/to/bin/mips-linux-gnu-readelf -V build/wooden_fish | grep GLIBC
```

`file` 应显示 `MIPS32 rel2`；`readelf -V` 里不应出现高于目标固件的 glibc 版本，否则设备上会报 `GLIBC_x.xx not found`。其他版本的 GCC 未在 DISC 上验证，不建议替换。

## 编译示例

`examples/wooden_fish` 已把依赖收进 `third_party`，可在本目录内直接编译，只需自备交叉工具链：

```sh
cd examples/wooden_fish
make CROSS_COMPILE=/path/to/mips-gcc720-glibc229/bin/mips-linux-gnu-
make package
```

`make` 生成 `build/wooden_fish`，`make package` 生成 TF 卡目录 `build/tfcard/apps/wooden_fish/`。交叉工具链需与固件一致，验证使用 GCC 7.2、glibc 2.29 的 MIPS 版本；`CROSS_COMPILE` 指向前缀，末尾带 `-`。

命令中的 `/path/to/mips-gcc720-glibc229/bin/mips-linux-gnu-` 是占位符，必须换成自己的工具链路径。路径不对时会报 `mips-linux-gnu-gcc：命令未找到`（make 返回 127）。先确认前缀可用：

```sh
mips-linux-gnu-gcc --version
```

如果工具链不在 PATH 中，用 `which mips-linux-gnu-gcc` 或目录查找定位，再把 `bin/mips-linux-gnu-` 之前的绝对路径填进 `CROSS_COMPILE`。

依赖路径都可以覆盖：`LVGL`、`FREETYPE`、`LV_DRIVERS`、`TINYALSA`、`DISC_HW`、`FIIO_DECODER`。

## 修改和重建 LVGL

`third_party/lvgl/include` 是应用编译用的头，`third_party/lvgl/source` 是同一套 LVGL 8.4 源码（含 DISC 的本地修改）。配置在 `source/src/lv_conf.h`，当前启用了 FreeType、PNG、BMP、SJPG、GIF 和 stdio 文件系统。

```sh
cd third_party/lvgl
make CROSS_COMPILE=/path/to/mips-linux-gnu-          # 生成 build/liblvgl.a
make OUT=lib/liblvgl.a CROSS_COMPILE=/path/to/mips-linux-gnu-
```

第二条会把重建结果覆盖示例使用的 `lib/liblvgl.a`。改过 `lv_conf.h` 后需要同步 `include/lvgl/src/lv_conf.h`，两者不一致会出现声明和实现不匹配。只用预编译库、不改配置的用户不需要执行这些命令。

## 许可

| 组件 | 许可 | 位置 |
| --- | --- | --- |
| LVGL | MIT | `third_party/lvgl/LICENSE` |
| lv_drivers | MIT | `third_party/lv_drivers/LICENSE` |
| FreeType | FTL 或 GPLv2 | `third_party/freetype/LICENSE.TXT`、`FTL.TXT` |
| tinyalsa | BSD | `third_party/tinyalsa/NOTICE` |

FreeType 按 FTL 使用，可静态链接到闭源应用，分发时需保留版权声明；如改用 GPLv2 分支，则需遵守 GPL 的传染性要求。`libdisc_hw.so.1` 为二进制交付，接口见头文件，不提供源码。

## 注意

- 应用以系统权限运行，可访问设备节点，请只安装可信来源的程序。
- 不同机型的外设差异较大，接口按双 CS43131 的 SNOWSKY DISC 验证，其他机型需自行确认。
- 应用退出后固件会重启原厂界面与播放进程，退出前请先关闭 PCM，再释放 DAC 会话。
