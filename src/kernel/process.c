#include "kernel/process.h"

#include "fs/vfs/vfs.h"
#include "i386/mmu/pmm.h"
#include "i386/mmu/vmm.h"
#include "i386/threading/thread.h"
#include "libk/kprintf.h"

#define USER_ADDRESS_MIN 0x40000000
#define USER_HEAP_LIMIT  0x70000000
#define USER_STACK_TOP   0xBFFFE000
#define USER_STACK_PAGES 8
#define PAGE_SIZE        0x1000

#define ELF_PT_LOAD 1
#define ELF_PF_X    1
#define ELF_PF_W    2
#define EFLAGS_INTERRUPT_ENABLE 0x200

typedef struct
{
    u8int ident[16];
    u16int type;
    u16int machine;
    u32int version;
    u32int entry;
    u32int program_header_offset;
    u32int section_header_offset;
    u32int flags;
    u16int header_size;
    u16int program_header_size;
    u16int program_header_count;
    u16int section_header_size;
    u16int section_header_count;
    u16int section_name_index;
} __attribute__((packed)) elf32_header_t;

typedef struct
{
    u32int type;
    u32int offset;
    u32int virtual_address;
    u32int physical_address;
    u32int file_size;
    u32int memory_size;
    u32int flags;
    u32int alignment;
} __attribute__((packed)) elf32_program_header_t;

static u32int process_heap_start;
static u32int process_heap_break;

static bool map_user_page( u32int address, u32int flags )
{
    u32int physical_address;
    u32int current_flags;
    if( vmm_get_mapping( address, &physical_address ) )
    {
        vmm_get_mapping_flags( address, &physical_address, &current_flags );
        vmm_map( address, physical_address, current_flags | flags );
        return true;
    }

    physical_address = pmm_alloc_page();
    vmm_map( address, physical_address, flags );
    memset( (u8int*)address, 0, PAGE_SIZE );
    return true;
}

static bool map_user_range( u32int address, u32int length, u32int flags )
{
    if( length == 0 )
        return true;

    u32int end = address + length;
    if( address < USER_ADDRESS_MIN || end < address || end > USER_STACK_TOP )
        return false;

    u32int page = address & ~(PAGE_SIZE - 1);
    u32int last_page = (end - 1) & ~(PAGE_SIZE - 1);
    for( ;; )
    {
        if( !map_user_page( page, flags | PAGE_PRESENT | PAGE_USER ) )
            return false;

        if( page == last_page )
            break;

        page += PAGE_SIZE;
    }

    return true;
}

static bool read_exact( vfs_node_t* node, u32int offset, u32int length, u8int* destination )
{
    u32int completed = 0;
    while( completed < length )
    {
        u32int count = read_fs( node, offset + completed, length - completed, destination + completed );
        if( count == 0 )
            return false;

        completed += count;
    }

    return true;
}

static bool load_elf( vfs_node_t* node, u32int* entry, u32int* heap_start )
{
    elf32_header_t header;
    if( node->length < sizeof(header) || !read_exact( node, 0, sizeof(header), (u8int*)&header ) )
        return false;

    if( header.ident[0] != 0x7F || header.ident[1] != 'E' || header.ident[2] != 'L' || header.ident[3] != 'F' || header.ident[4] != 1 || 
        header.ident[5] != 1 || header.type != 2 || header.machine != 3 || header.header_size != sizeof(header) || 
        header.program_header_size != sizeof(elf32_program_header_t) || header.program_header_count == 0 )
        return false;

    u32int program_headers_size = header.program_header_count * sizeof(elf32_program_header_t);
    if( header.program_header_count > 32 || header.program_header_offset > node->length || program_headers_size > node->length - header.program_header_offset )
        return false;

    u32int max_address = USER_ADDRESS_MIN;
    bool entry_is_executable = false;
    for( u32int i = 0; i < header.program_header_count; i++ )
    {
        elf32_program_header_t program;
        u32int offset = header.program_header_offset + i * sizeof(program);
        if( !read_exact( node, offset, sizeof(program), (u8int*)&program ) )
            return false;

        if( program.type != ELF_PT_LOAD )
            continue;

        if( program.file_size > program.memory_size || program.offset > node->length || program.file_size > node->length - program.offset )
            return false;

        if( program.memory_size == 0 )
            continue;

        u32int end = program.virtual_address + program.memory_size;
        if( program.virtual_address < USER_ADDRESS_MIN || end < program.virtual_address || end > USER_HEAP_LIMIT )
            return false;

        u32int page_flags = (program.flags & ELF_PF_W) ? PAGE_WRITE : 0;
        if( !map_user_range( program.virtual_address, program.memory_size, page_flags ) )
            return false;

        if( program.file_size && !read_exact( node, program.offset, program.file_size, (u8int*)program.virtual_address ) )
            return false;

        memset( (u8int*)(program.virtual_address + program.file_size), 0, program.memory_size - program.file_size );

        if( end > max_address )
            max_address = end;

        if( (program.flags & ELF_PF_X) &&
            header.entry >= program.virtual_address && header.entry < end )
            entry_is_executable = true;
    }

    if( !entry_is_executable )
        return false;

    if( !map_user_range( USER_STACK_TOP - USER_STACK_PAGES * PAGE_SIZE, USER_STACK_PAGES * PAGE_SIZE, PAGE_WRITE ) )
        return false;

    *entry = header.entry;
    *heap_start = (max_address + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    return true;
}

bool process_start_init( const char* path )
{
    vfs_node_t* executable = vfs_lookup( path );
    if( !executable || (executable->flags & 0x07) != FS_FILE )
    {
        kprintf( "[WARN] Process: Could not find user init at %s.\n", path );
        return false;
    }

    page_directory_t* kernel_directory = vmm_current_directory();
    page_directory_t* user_directory = vmm_create_user_directory();
    if( !user_directory )
        return false;

    u32int interrupt_flags;
    __asm__ volatile( "pushfl; popl %0; cli" : "=r"(interrupt_flags) : : "memory" );
    vmm_switch_page_directory( user_directory );

    u32int entry;
    bool loaded = load_elf( executable, &entry, &process_heap_start );
    vmm_switch_page_directory( kernel_directory );
    if( interrupt_flags & EFLAGS_INTERRUPT_ENABLE )
        __asm__ volatile( "sti" : : : "memory" );

    if( !loaded )
    {
        kprintf( "[ERROR] Process: Could not load user init at %s.\n", path );
        return false;
    }

    process_heap_break = process_heap_start;
    if( !thread_create_user( entry, USER_STACK_TOP, user_directory ) )
    {
        kprintf( "[ERROR] Process: Could not create the user init thread.\n" );
        return false;
    }

    kprintf( "[INFO] Process: Started user init at 0x%08X.\n", entry );
    return true;
}

s32int process_set_break( u32int address )
{
    if( address == 0 )
        return process_heap_break;

    if( address < process_heap_start || address > USER_HEAP_LIMIT )
        return -1;

    u32int old_page_end = (process_heap_break + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    u32int new_page_end = (address + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if( address > process_heap_break )
        for( u32int page = old_page_end; page < new_page_end; page += PAGE_SIZE )
            if( !map_user_page( page, PAGE_PRESENT | PAGE_WRITE | PAGE_USER ) )
                return -1;

    process_heap_break = address;
    return (s32int)process_heap_break;
}
