CROSS_COMPILE ?= mips-linux-gnu-
CC := $(CROSS_COMPILE)gcc
AR := $(CROSS_COMPILE)ar

SRC_DIR ?= source
OUT ?= build/liblvgl.a
OBJ_DIR := build/obj

CPPFLAGS += -I$(SRC_DIR) -I$(SRC_DIR)/src
CPPFLAGS += -I../freetype/include/freetype2
CFLAGS += -O2 -Wall -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE

SOURCES := $(shell find $(SRC_DIR)/src -name '*.c')
OBJECTS := $(addprefix $(OBJ_DIR)/,$(SOURCES:$(SRC_DIR)/src/%.c=%.o))

.PHONY: all clean

all: $(OUT)

$(OUT): $(OBJECTS)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^

$(OBJ_DIR)/%.o: $(SRC_DIR)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

clean:
	rm -rf build
