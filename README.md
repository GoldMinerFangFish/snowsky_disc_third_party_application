# SNOWSKY DISC 第三方应用 SDK

[English](README.en.md) | 中文

在 SNOWSKY DISC 上开发和安装第三方应用的参考资料。硬件库以二进制形式提供，示例、界面依赖和接口文档随包提供源码。

## 目录

```
include/disc_hw.h          硬件接口头文件
lib/libdisc_hw.so.1        应用链接的动态库(MIPS32 rel2)
lib/libdisc_hw.so          链接用软链
examples/disc_hw_demo.c    最小示例,只用 SDK 接口
examples/wooden_fish/      敲木鱼完整示例源码,可直接编译
apps/wooden_fish/          敲木鱼成品包,可直接装到 TF 卡
toolchain/                 随包的 MIPS 交叉工具链,解压即用
third_party/lvgl/          LVGL 8.4:include 头、lib 预编译库、source 源码
third_party/freetype/      FreeType 2.10.2:include 头、lib 静态库、source 源码
third_party/lv_drivers/    示例使用的 fbdev、evdev 驱动
third_party/tinyalsa/      tinyalsa 头与运行库
third_party/fiio_decoder/  解码库头文件
docs/                      接口文档与示例说明
```

## 直接安装示例

1. 把 `apps/wooden_fish` 整个目录复制到 TF 卡根目录的 `apps/` 下。
2. 插卡开机，在主界面进入「文件浏览」，打开 `apps/wooden_fish/`，点选 `app.json` 确认安装。
3. 返回主界面，滑到「敲木鱼」点击启动。点 `Exit` 退出并回到原厂界面。

木鱼先显示界面，再在后台准备音频。显示 `Starting audio...` 时，敲击只计数。

安装记录保存在设备的 `/usr/data/fiio/third_party_apps.json`，应用文件保留在 TF 卡上。卸载在「设置 → 应用管理」中进行，只移除记录，不删卡上的文件。

## 接入开发

应用启动后独占显示、触摸和音频，退出后由固件恢复原厂进程。

- 头文件：`include/disc_hw.h`，自包含，只需标准 C 头。
- 链接：`toolchain/bin/mips-linux-gnu-gcc app.c -Iinclude -Llib -ldisc_hw`。
- 库的目标平台为 MIPS 32 位 rel2，`SONAME` 为 `libdisc_hw.so.1`，运行期依赖 `libtinyalsa.so.1` 与 `libc.so.6`。
- 发布应用时把 `libdisc_hw.so.1` 放在可执行文件同目录，并在链接时加 `-Wl,-rpath,'$ORIGIN'`。
- 应用清单 `app.json` 的 `schema_version` 固定为 `1`，`executable` 为同目录下的可执行文件名。省略 `audio_mode` 时默认使用 `"self"`，由应用管理 DAC 和 PCM。填写 `"audio_mode": "managed"` 时，由固件配置并持有 DAC。
- 支持 `power_manage` 的固件会在字段省略或为 `"y"` 时托管充电。应用需要自行管理充电和 USB 供电角色时，可在 `app.json` 中填写 `"power_manage": "n"`。

接口用途、设备节点、ioctl 编码和会话顺序见 [docs/disc_hardware_sdk.md](docs/disc_hardware_sdk.md)。示例的命令行参数、上板验证方法和安装流程见 [docs/wooden_fish.md](docs/wooden_fish.md)。

## 工具链

包里自带一份 `toolchain/`，解压即可用，不必另装交叉编译器，也不依赖芯片厂商的 SDK：

- 入口是 `toolchain/bin/mips-linux-gnu-gcc`，自动带上 `--sysroot`、`-EL -march=mips32r2 -mhard-float -mfp64`。
- 目标平台为 MIPS32 rel2、小端、O32、硬浮点 64 位 FPU，与设备固件一致。
- 前端只有 C，不含 C++ 和 LTO；产物按原厂习惯保持非 PIE。
- 整个目录可以随意搬家，也可以单独拷到别的机器上使用。

工具链里的编译器是二进制，要求宿主 glibc 不低于 2.28（Debian 10、Ubuntu 18.04、Deepin 20 之后的版本都满足）。包里只保留动态链接所需的库，不支持 `-static`。

`examples/wooden_fish`、`third_party/lvgl`、`third_party/freetype` 的 `Makefile` 都会优先用这份工具链。想换成自己的一套，传 `CROSS_COMPILE=/path/to/bin/mips-linux-gnu-` 即可。

编完可以这样核对产物：

```sh
file build/wooden_fish
toolchain/bin/mips-linux-gnu-readelf -V build/wooden_fish | grep GLIBC
```

`file` 应显示 `MIPS32 rel2`，`readelf -V` 里不应出现高于设备固件的 glibc 版本，否则设备上会报 `GLIBC_x.xx not found`。当前用的最高版本是 `GLIBC_2.28`，固件为 2.29。

## 编译示例

LVGL 和 FreeType 已经用同一套工具链编成静态库放在 `third_party/*/lib`，所以只需要编应用自己的代码：

```sh
cd examples/wooden_fish
make
make package
```

`make` 生成 `build/wooden_fish`，`make package` 生成 TF 卡目录 `build/tfcard/apps/wooden_fish/`，拷贝到卡上即可安装。

链接固定带 `-no-pie -Wl,--dynamic-linker=/lib/ld-linux-mipsn8.so.1`，对应固件的 nan2008 加载器；需要改的话在 `Makefile` 里覆盖 `DYNAMIC_LINKER`。

依赖路径都可以覆盖：`LVGL`、`FREETYPE`、`LV_DRIVERS`、`TINYALSA`、`DISC_HW`、`FIIO_DECODER`。

## Windows 用户

`toolchain/` 里是 Linux x86_64 二进制，Windows 原生环境跑不起来，Git Bash、MSYS2、Cygwin 都不行。走 WSL2：

```powershell
wsl --install -d Ubuntu
```

进 WSL 后只缺一个 `make`：

```sh
sudo apt install -y make
make -C examples/wooden_fish package
```

SDK 放在 WSL 自己的文件系统里（比如 `~/disc_mod`），不要放 `/mnt/c` 下。跨文件系统编译慢很多，权限位也不保留，`install -m 0755` 会退化成普通拷贝。产物从资源管理器打开 `\\wsl$\Ubuntu\home\<用户名>\disc_mod\examples\wooden_fish\build\tfcard\` 取出来即可。

发行版用 Ubuntu 20.04 或 Debian 10 及以后，宿主 glibc 才够 2.28。重建 FreeType、LVGL 时再补 `sudo apt install cmake`，只编应用不需要。

已经有 Docker 的话可以不装 WSL，直接借 Debian 10 的 glibc 2.28：

```powershell
docker run --rm -v ${PWD}:/work -w /work/examples/wooden_fish debian:buster make package
```

## 修改和重建依赖

只在要改第三方库本身时才用得上，日常编应用不需要。

LVGL 的头在 `third_party/lvgl/include`，源码在 `third_party/lvgl/source`，同一套 8.4（含 DISC 的本地修改）。配置在 `source/src/lv_conf.h`，当前启用了 FreeType、PNG、BMP、SJPG、GIF 和 stdio 文件系统。

```sh
cd third_party/lvgl
make OUT=lib/liblvgl.a
```

改过 `lv_conf.h` 后要同步 `include/lvgl/src/lv_conf.h`，两者不一致会出现声明和实现不匹配。

FreeType 2.10.2 的源码在 `third_party/freetype/source`，重建走 CMake，配置照搬原厂：静态库，不用 PNG、ZLIB、HARFBUZZ。

```sh
cd third_party/freetype
make
```

重建依赖需要宿主装 `cmake`，只用预编译库的用户不用管。

## 许可

本仓库自有部分，包括 `examples/`、`include/disc_hw.h`、`third_party/fiio_decoder/include/fiio_decoder.h`、`apps/`、`docs/` 以及 `third_party/lvgl` 中的 DISC 本地修改，采用 MIT 许可，全文见 `LICENSE`，适用范围见 `NOTICE`。

| 组件 | 许可 | 位置 |
| --- | --- | --- |
| 本项目自有部分 | MIT | `LICENSE`、`NOTICE` |
| `libdisc_hw.so.1` | 可随 SNOWSKY DISC 应用原样再分发 | `NOTICE` |
| LVGL | MIT | `third_party/lvgl/LICENSE` |
| lv_drivers | MIT | `third_party/lv_drivers/LICENSE` |
| FreeType | FTL 或 GPLv2 | `third_party/freetype/LICENSE.TXT`、`FTL.TXT` |
| tinyalsa | BSD | `third_party/tinyalsa/NOTICE` |
| GCC、binutils | GPLv3 / LGPLv3 | `toolchain/` |
| glibc | LGPLv2.1 | `toolchain/usr/mipsel-linux-gnu/lib` |

FreeType 按 FTL 使用，可静态链接到闭源应用，分发时需保留版权声明；如改用 GPLv2 分支，则需遵守 GPL 的传染性要求。`libdisc_hw.so.1` 为二进制交付，接口见头文件，不提供源码；允许随 SNOWSKY DISC 的应用原样再分发，按现状提供、不附带任何担保。

`toolchain/` 里的 GCC、binutils 和 glibc 取自 Debian buster 的交叉包（`gcc-mipsel-linux-gnu`、`binutils-mipsel-linux-gnu`、`libc6-mipsel-cross`），按各自条款分发，对应源码可在 Debian 源里按包名取到。

## 注意

- 应用以系统权限运行，可访问设备节点，请只安装可信来源的程序。
- 不同机型的外设差异较大，接口按双 CS43131 的 SNOWSKY DISC 验证，其他机型需自行确认。
- 应用退出后固件会重启原厂界面与播放进程，退出前请先关闭 PCM，再释放 DAC 会话。
