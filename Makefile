NEWLIB_TOOLCHAIN_PREFIX ?= /home/v0alz/x-tools/i386-lame-elf/bin/i386-lame-elf-
CROSS_COMPILE ?= $(if $(wildcard $(NEWLIB_TOOLCHAIN_PREFIX)gcc),$(NEWLIB_TOOLCHAIN_PREFIX),$(if $(wildcard $(HOME)/opt/cross/bin/i686-elf-gcc),$(HOME)/opt/cross/bin/i686-elf-,i686-elf-))
CC := $(CROSS_COMPILE)gcc
USER_CC ?= $(CROSS_COMPILE)gcc
HOSTCC ?= cc
ASMBLR := nasm
CFLAGS := -ffreestanding -std=gnu17 -O2 -Wall -Wextra -Iinclude -Isrc
USER_CFLAGS ?= -m32 -ffreestanding -fno-builtin -fno-pie -fno-stack-protector -std=gnu17 -O2 -Wall -Wextra -Iinclude
USER_LDFLAGS ?= -m32 -nostdlib -Wl,-T,link/user.ld -Wl,-e,_start
USER_LIBS ?= -lc -lm -lgcc
TARGET := bin/kernel.elf
SRC_DIR := src
BIN_DIR := bin/objs
USER_BIN_DIR := bin/user
USER_TARGET := $(USER_BIN_DIR)/init.elf
INITRD_BUILD_DIR := bin/initrd
USER_CRTBEGIN := $(shell $(USER_CC) -print-file-name=crtbegin.o)
USER_CRTEND := $(shell $(USER_CC) -print-file-name=crtend.o)
GRUB_I386_PC_DIR ?= /usr/lib/grub/i386-pc
RAMFS_DIR ?= sys/initrd
INITRD_IMAGE := sys/iso/boot/initrd.img

SRCS := $(wildcard $(SRC_DIR)/*.c $(SRC_DIR)/*/*.c $(SRC_DIR)/*/*/*.c $(SRC_DIR)/*/*/*/*.c)
ASM_SRCS := $(wildcard $(SRC_DIR)/*/*.asm $(SRC_DIR)/*/*/*.asm)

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

userspace: $(USER_TARGET)

$(USER_TARGET): $(USER_BIN_DIR)/crti.o $(USER_CRTBEGIN) $(USER_BIN_DIR)/crt0.o $(USER_BIN_DIR)/init.o $(USER_BIN_DIR)/syscalls.o $(USER_CRTEND) $(USER_BIN_DIR)/crtn.o
	$(USER_CC) $(USER_LDFLAGS) -o $@ $^ -Wl,--start-group $(USER_LIBS) -Wl,--end-group

$(USER_BIN_DIR)/%.o: user/%.c | $(USER_BIN_DIR)
	$(USER_CC) $(USER_CFLAGS) -c $< -o $@

$(USER_BIN_DIR)/syscalls.o: user/syscalls.c | $(USER_BIN_DIR)
	$(USER_CC) $(USER_CFLAGS) -c $< -o $@

$(USER_BIN_DIR)/crt0.o: user/crt0.s | $(USER_BIN_DIR)
	$(USER_CC) $(USER_CFLAGS) -c $< -o $@

$(USER_BIN_DIR)/crti.o: src/i386/crti.s | $(USER_BIN_DIR)
	$(USER_CC) $(USER_CFLAGS) -c $< -o $@

$(USER_BIN_DIR)/crtn.o: src/i386/crtn.s | $(USER_BIN_DIR)
	$(USER_CC) $(USER_CFLAGS) -c $< -o $@

$(USER_BIN_DIR):
	mkdir -p $@

$(BIN_DIR):
	mkdir -p $@

install: build userspace pack-initrd
	@test -d "$(GRUB_I386_PC_DIR)" || { echo "Missing GRUB BIOS modules at $(GRUB_I386_PC_DIR) (install grub-pc-bin)" >&2; exit 1; }
	cp $(TARGET) sys/iso/boot/kernel.elf
	cp sys/boot.inf sys/iso/boot.inf
	grub-mkrescue -o lame32.iso sys/iso

pack-initrd: userspace
	rm -rf "$(INITRD_BUILD_DIR)"
	mkdir -p "$(INITRD_BUILD_DIR)"
	cp -a "$(RAMFS_DIR)/." "$(INITRD_BUILD_DIR)/"
	mkdir -p "$(INITRD_BUILD_DIR)/bin"
	cp $(USER_TARGET) "$(INITRD_BUILD_DIR)/bin/init.elf"
	python3 tools/mkinitrd.py "$(INITRD_BUILD_DIR)" "$(INITRD_IMAGE)"

test-udf:
	mkdir -p $(BIN_DIR)/tests
	$(HOSTCC) -std=gnu17 -O1 -Wall -Wextra -fno-builtin -fno-pie -no-pie \
		-Iinclude -Isrc \
		-Wno-int-to-pointer-cast -Wno-pointer-to-int-cast \
		-Dmemset=lame_memset -Dmemcpy=lame_memcpy -Dstrcmp=lame_strcmp \
		-Dstrlen=lame_strlen -Dstrcpy=lame_strcpy \
		tests/test_udf.c src/fs/udf/udf.c src/drivers/block/block_device.c \
		src/i386/common.c -o $(BIN_DIR)/tests/test_udf
	$(BIN_DIR)/tests/test_udf

test-storage:
	mkdir -p $(BIN_DIR)/tests
	$(HOSTCC) -std=gnu17 -O1 -Wall -Wextra -fno-builtin \
		-Iinclude -Isrc \
		tests/test_storage_init.c src/fs/storage.c src/fs/vfs/vfs.c src/i386/common.c \
		-o $(BIN_DIR)/tests/test_storage_init
	$(BIN_DIR)/tests/test_storage_init

test-optical-qemu: install
	sh tests/test_optical_qemu.sh

run: install
	qemu-system-i386 -fda floppy.img -cdrom lame32.iso -boot d -m 4

runphys: install
	qemu-system-i386 -fda floppy.img -cdrom lame32.iso -boot d -m 4

run64: install
	qemu-system-x86_64 -cdrom lame32.iso

clean:
	rm -rf $(TARGET) $(BIN_DIR) $(USER_BIN_DIR) $(INITRD_BUILD_DIR)

.PHONY: all build userspace install pack-initrd test-udf test-storage test-optical-qemu run run64 clean
