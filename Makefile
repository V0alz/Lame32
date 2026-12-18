CROSS_COMPILE ?= $(if $(wildcard $(HOME)/opt/cross/bin/i686-elf-gcc),$(HOME)/opt/cross/bin/i686-elf-,i686-elf-)
CC := $(CROSS_COMPILE)gcc
HOSTCC ?= cc
ASMBLR := nasm
CFLAGS := -ffreestanding -std=gnu17 -O2 -Wall -Wextra
TARGET := bin/kernel.elf
SRC_DIR := src
BIN_DIR := bin/objs
GRUB_I386_PC_DIR ?= /usr/lib/grub/i386-pc
RAMFS_DIR ?= sys/initrd
INITRD_IMAGE := sys/iso/boot/initrd.img

SRCS := $(wildcard $(SRC_DIR)/*.c $(SRC_DIR)/*/*.c $(SRC_DIR)/*/*/*.c $(SRC_DIR)/*/*/*/*.c)
ASM_SRCS := $(wildcard $(SRC_DIR)/*/*.asm)

OBJS := $(patsubst $(SRC_DIR)/%.c,$(BIN_DIR)/%.o,$(SRCS))
OBJS += $(patsubst $(SRC_DIR)/%.asm,$(BIN_DIR)/%.s.o,$(ASM_SRCS))

all: run

build: $(TARGET)
$(TARGET): $(OBJS)
	$(CC) -T link.ld -o $@ -ffreestanding -O2 -nostdlib -lgcc $^

$(BIN_DIR)/%.s.o: $(SRC_DIR)/%.asm | $(BIN_DIR)
	mkdir -p $(@D)
	$(ASMBLR) -f elf -o $@ $<

$(BIN_DIR)/%.o: $(SRC_DIR)/%.c | $(BIN_DIR)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN_DIR):
	mkdir -p $@

install: build
	@test -d "$(GRUB_I386_PC_DIR)" || { echo "Missing GRUB BIOS modules at $(GRUB_I386_PC_DIR) (install grub-pc-bin)" >&2; exit 1; }
	cp $(TARGET) sys/iso/boot/kernel.elf
	grub-mkrescue -o lame32.iso sys/iso

pack-initrd:
	python3 tools/mkinitrd.py "$(RAMFS_DIR)" "$(INITRD_IMAGE)"

test-udf:
	mkdir -p $(BIN_DIR)/tests
	$(HOSTCC) -std=gnu17 -O1 -Wall -Wextra -fno-builtin -fno-pie -no-pie \
		-Wno-int-to-pointer-cast -Wno-pointer-to-int-cast \
		-Dmemset=lame_memset -Dmemcpy=lame_memcpy -Dstrcmp=lame_strcmp \
		-Dstrlen=lame_strlen -Dstrcpy=lame_strcpy \
		tests/test_udf.c src/fs/udf/udf.c src/driver/block/block_device.c \
		src/common.c -o $(BIN_DIR)/tests/test_udf
	$(BIN_DIR)/tests/test_udf

run: install
	qemu-system-i386 -fda floppy.img -cdrom lame32.iso -boot d -m 4

runphys: install
	qemu-system-i386 -fda floppy.img -cdrom lame32.iso -boot d -m 4

run64: install
	qemu-system-x86_64 -cdrom lame32.iso

clean:
	rm -rf $(TARGET) $(BIN_DIR)

.PHONY: all build install pack-initrd test-udf run run64 clean
