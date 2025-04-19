CC := i386-elf-gcc
ASMBLR := nasm
CFLAGS := -ffreestanding -std=gnu17 -O2 -Wall -Wextra
TARGET := ./bin/kernel.elf
SRC_DIR := src/
BIN_DIR := ./bin/objs/

SRCS := $(wildcard $(SRC_DIR)*.c $(SRC_DIR)*/*.c $(SRC_DIR)*/*/*.c $(SRC_DIR)*/*/*/*.c)
ASM_SRCS := $(wildcard $(SRC_DIR)*/*.asm)

OBJS := $(patsubst %.c, %.o, $(SRCS))
OBJS += $(patsubst %.asm, %.s.o, $(ASM_SRCS))
OBJ_NAMES := $(patsubst %, $(BIN_DIR)%, $(notdir $(OBJS)))

all: clean build install run

build: $(TARGET)
$(TARGET): $(OBJS)
	$(CC) -T link.ld -o $@ -ffreestanding -O2 -nostdlib -lgcc $(OBJ_NAMES)

%.s.o: %.asm
	$(ASMBLR) -f elf -o $(BIN_DIR)$(notdir $@) $^

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $(BIN_DIR)$(notdir $@)

install:
	cp $(TARGET) iso/boot/kernel.elf
	grub-mkrescue -o lame32.iso iso

run:
	qemu-system-i386 -cdrom lame32.iso
run64:
	qemu-system-x86_64 -cdrom lame32.iso

clean:
	rm -rf ./bin/kernel.elf $(BIN_DIR)*.o
	
.PHONY: all clean
