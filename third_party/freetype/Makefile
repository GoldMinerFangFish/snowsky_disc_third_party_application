# 用 SDK 自带的交叉工具链把 FreeType 2.10.2 重建成静态库。
# 配置照搬原厂：静态库，不用 PNG、ZLIB、HARFBUZZ，
# 这样重建结果和设备上跑的 lib/libfreetype.a 行为一致。
SDK_ROOT := ../..
TOOLCHAIN := $(SDK_ROOT)/toolchain/bin/mips-linux-gnu-

CROSS_COMPILE ?= $(TOOLCHAIN)
BUILD_DIR ?= build
OUT ?= lib/libfreetype.a

CMAKE_ARGS := -S source -B $(BUILD_DIR)
CMAKE_ARGS += -DCMAKE_SYSTEM_NAME=Linux
CMAKE_ARGS += -DCMAKE_C_COMPILER=$(abspath $(CROSS_COMPILE)gcc)
CMAKE_ARGS += -DCMAKE_BUILD_TYPE=Release
CMAKE_ARGS += -DBUILD_SHARED_LIBS=Off
CMAKE_ARGS += -DCMAKE_DISABLE_FIND_PACKAGE_PNG=TRUE
CMAKE_ARGS += -DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=TRUE
CMAKE_ARGS += -DCMAKE_DISABLE_FIND_PACKAGE_HARFBUZZ=TRUE
CMAKE_ARGS += -DCMAKE_DISABLE_FIND_PACKAGE_BZip2=TRUE
CMAKE_ARGS += -DCMAKE_DISABLE_FIND_PACKAGE_Brotli=TRUE

.PHONY: all clean

all:
	cmake $(CMAKE_ARGS)
	cmake --build $(BUILD_DIR) --target freetype
	@mkdir -p $(dir $(OUT))
	cp $(BUILD_DIR)/libfreetype.a $(OUT)

clean:
	rm -rf $(BUILD_DIR)
