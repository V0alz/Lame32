export PATH="$PATH:/usr/local/i386elfgcc/bin"

nasm -f elf -o bin/objs/boot/boot.o src/boot/boot.asm
## c23

BINDIR=bin/objs/libk
SRCDIR=src/libk
i386-elf-gcc -c $SRCDIR/kheap.c -o $BINDIR/kheap.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra
i386-elf-gcc -c $SRCDIR/vsprintf.c -o $BINDIR/vsprintf.o -ffreestanding -std=gnu99 -O2
i386-elf-gcc -c $SRCDIR/kprintf.c -o $BINDIR/kprintf.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra

BINDIR=bin/objs/driver
SRCDIR=src/driver
i386-elf-gcc -c $SRCDIR/vga/vga.c -o $BINDIR/vga.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra
i386-elf-gcc -c $SRCDIR/kb/kb.c -o $BINDIR/kb.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 

BINDIR=bin/objs/mmu
SRCDIR=src/mmu
i386-elf-gcc -c $SRCDIR/pmm.c -o $BINDIR/pmm.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra
i386-elf-gcc -c $SRCDIR/vmm.c -o $BINDIR/vmm.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 

BINDIR=bin/objs/cpu
SRCDIR=src/cpu
nasm -f elf -o bin/objs/cpu/gdt.asm.o src/cpu/gdt.asm
nasm -f elf -o bin/objs/cpu/interrupt.o src/cpu/interrupt.asm
i386-elf-gcc -c src/cpu/gdt.c -o $BINDIR/gdt.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 
i386-elf-gcc -c src/cpu/isr.c -o $BINDIR/isr.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 

BINDIR=bin/objs
SRCDIR=(pit.c)
i386-elf-gcc -c src/common.c -o $BINDIR/common.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 
i386-elf-gcc -c src/pit.c -o $BINDIR/pit.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 
i386-elf-gcc -c src/elf.c -o $BINDIR/elf.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 
i386-elf-gcc -c src/panic.c -o $BINDIR/panic.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 

i386-elf-gcc -c src/kernel.c -o $BINDIR/kernel.o -ffreestanding -std=gnu99 -O2 -Wall -Wextra 

i386-elf-gcc -T link.ld -o bin/kernel.elf -ffreestanding -O2 -nostdlib -lgcc bin/objs/boot/boot.o bin/objs/cpu/gdt.o bin/objs/cpu/gdt.asm.o bin/objs/cpu/interrupt.o bin/objs/cpu/isr.o bin/objs/pit.o bin/objs/driver/vga.o bin/objs/common.o bin/objs/libk/kheap.o bin/objs/libk/vsprintf.o bin/objs/libk/kprintf.o bin/objs/driver/kb.o bin/objs/panic.o bin/objs/elf.o bin/objs/mmu/pmm.o bin/objs/mmu/vmm.o bin/objs/kernel.o

cp bin/kernel.elf iso/boot/kernel.elf
grub-mkrescue -o lame32.iso iso
