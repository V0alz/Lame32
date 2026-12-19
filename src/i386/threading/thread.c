#include "i386/threading/thread.h"
#include "libk/kheap.h"
#include "i386/common.h"
#include "i386/kernel/gdt.h"
#include <stddef.h>

#define THREAD_STACK_SIZE 8192
#define KERNEL_CODE_SELECTOR 0x08
#define KERNEL_DATA_SELECTOR 0x10
#define EFLAGS_INTERRUPT_ENABLE 0x200

typedef enum
{
    THREAD_READY,
    THREAD_RUNNING,
    THREAD_DEAD
} thread_state_t;

typedef struct thread
{
    registers_t* context;
    void* stack;
    thread_entry_t entry;
    void* argument;
    thread_state_t state;
    bool bootstrap;
    bool user;
    page_directory_t* page_directory;
    struct thread* next;
} thread_t;

static thread_t* thread_list;
static thread_t* current_thread;
static thread_t* recycled_threads;
static bool scheduler_initialized;
static page_directory_t* kernel_page_directory;

_Static_assert( offsetof( registers_t, eip ) == 56, "Unexpected IRQ context layout" );
_Static_assert( offsetof( registers_t, esp ) == 68, "Unexpected kernel IRQ frame size" );
_Static_assert( sizeof(registers_t) == 76, "Unexpected user IRQ frame size" );

static u32int interrupt_save( void )
{
    u32int flags;
    __asm__ volatile( "pushfl; popl %0; cli" : "=r"(flags) : : "memory" );
    return flags;
}

static void interrupt_restore( u32int flags )
{
    if( flags & EFLAGS_INTERRUPT_ENABLE )
        __asm__ volatile( "sti" : : : "memory" );
}

static void thread_reap_dead( void )
{
    thread_t** link = &thread_list;
    while( *link )
    {
        thread_t* thread = *link;
        if( thread != current_thread && thread->state == THREAD_DEAD && !thread->bootstrap )
        {
            *link = thread->next;
            thread->next = recycled_threads;
            recycled_threads = thread;
        }
        else
            link = &thread->next;
    }
}

static thread_t* thread_next_ready( thread_t* after )
{
    thread_t* thread = after->next ? after->next : thread_list;
    while( thread && thread != after )
    {
        if( thread->state == THREAD_READY )
            return thread;

        thread = thread->next ? thread->next : thread_list;
    }

    return after->state == THREAD_READY ? after : 0;
}

static void thread_bootstrap( void )
{
    thread_t* thread = current_thread;
    thread->entry( thread->argument );
    thread_exit();
}

static void thread_unexpected_return( void )
{
    thread_exit();
}

bool threading_init( void )
{
    u32int flags = interrupt_save();
    if( scheduler_initialized )
    {
        interrupt_restore( flags );
        return false;
    }

    thread_t* bootstrap = (thread_t*)kmalloc( sizeof(thread_t) );
    if( !bootstrap )
    {
        interrupt_restore( flags );
        return false;
    }

    memset( (u8int*)bootstrap, 0, sizeof(thread_t) );
    bootstrap->state = THREAD_RUNNING;
    bootstrap->bootstrap = true;
    kernel_page_directory = vmm_current_directory();
    bootstrap->page_directory = kernel_page_directory;
    thread_list = bootstrap;
    current_thread = bootstrap;
    scheduler_initialized = true;

    interrupt_restore( flags );
    return true;
}

bool thread_create( thread_entry_t entry, void* argument )
{
    if( !entry || !scheduler_initialized )
        return false;

    u32int flags = interrupt_save();
    thread_reap_dead();

    thread_t* thread = recycled_threads;
    if( thread )
        recycled_threads = thread->next;
    else
    {
        thread = (thread_t*)kmalloc( sizeof(thread_t) );
        if( !thread )
        {
            interrupt_restore( flags );
            return false;
        }
        thread->stack = 0;
    }

    void* stack = thread->stack ? thread->stack : kmalloc( THREAD_STACK_SIZE );
    if( !stack )
    {
        thread->next = recycled_threads;
        recycled_threads = thread;
        interrupt_restore( flags );
        return false;
    }

    memset( (u8int*)thread, 0, sizeof(thread_t) );
    thread->stack = stack;
    thread->entry = entry;
    thread->argument = argument;
    thread->state = THREAD_READY;
    thread->page_directory = kernel_page_directory;

    u32int stack_top = ((u32int)stack + THREAD_STACK_SIZE) & ~0x0F;
    u32int frame_size = offsetof( registers_t, esp );
    u32int return_address = stack_top - sizeof(u32int);
    registers_t* context = (registers_t*)(return_address - frame_size);
    memset( (u8int*)context, 0, frame_size );
    *(u32int*)return_address = (u32int)thread_unexpected_return;

    context->gs = KERNEL_DATA_SELECTOR;
    context->fs = KERNEL_DATA_SELECTOR;
    context->es = KERNEL_DATA_SELECTOR;
    context->ds = KERNEL_DATA_SELECTOR;
    context->eip = (u32int)thread_bootstrap;
    context->cs = KERNEL_CODE_SELECTOR;
    context->eflags = EFLAGS_INTERRUPT_ENABLE | 0x02;
    thread->context = context;

    thread_t* tail = thread_list;
    while( tail->next )
        tail = tail->next;
    tail->next = thread;

    interrupt_restore( flags );
    return true;
}

bool thread_create_user( u32int entry, u32int user_stack, page_directory_t* page_directory )
{
    if( !entry || !user_stack || !page_directory || !scheduler_initialized )
        return false;

    u32int flags = interrupt_save();
    thread_reap_dead();

    thread_t* thread = recycled_threads;
    if( thread )
        recycled_threads = thread->next;
    else
    {
        thread = (thread_t*)kmalloc( sizeof(thread_t) );
        if( !thread )
        {
            interrupt_restore( flags );
            return false;
        }
        thread->stack = 0;
    }

    void* kernel_stack = thread->stack ? thread->stack : kmalloc( THREAD_STACK_SIZE );
    if( !kernel_stack )
    {
        thread->next = recycled_threads;
        recycled_threads = thread;
        interrupt_restore( flags );
        return false;
    }

    memset( (u8int*)thread, 0, sizeof(thread_t) );
    thread->stack = kernel_stack;
    thread->state = THREAD_READY;
    thread->user = true;
    thread->page_directory = page_directory;

    u32int stack_top = ((u32int)kernel_stack + THREAD_STACK_SIZE) & ~0x0F;
    registers_t* context = (registers_t*)(stack_top - sizeof(registers_t));
    memset( (u8int*)context, 0, sizeof(registers_t) );
    context->gs = USER_DS;
    context->fs = USER_DS;
    context->es = USER_DS;
    context->ds = USER_DS;
    context->eip = entry;
    context->cs = USER_CS;
    context->eflags = EFLAGS_INTERRUPT_ENABLE | 0x02;
    context->esp = user_stack;
    context->ss = USER_DS;
    thread->context = context;

    thread_t* tail = thread_list;
    while( tail->next )
        tail = tail->next;
    tail->next = thread;

    interrupt_restore( flags );
    return true;
}

void thread_exit( void )
{
    if( !current_thread )
    {
        __asm__ volatile( "cli" );
        for( ;; )
            __asm__ volatile( "hlt" );
    }

    u32int flags = interrupt_save();
    current_thread->state = THREAD_DEAD;
    interrupt_restore( flags | EFLAGS_INTERRUPT_ENABLE );

    for( ;; )
        __asm__ volatile( "hlt" );
}

registers_t* thread_schedule( registers_t* context )
{
    if( !scheduler_initialized || !context || !current_thread )
        return context;

    thread_t* previous = current_thread;
    previous->context = context;
    if( previous->state == THREAD_RUNNING )
        previous->state = THREAD_READY;

    thread_t* next = thread_next_ready( previous );
    if( !next )
        return context;

    next->state = THREAD_RUNNING;
    current_thread = next;
    if( next->page_directory && next->page_directory != vmm_current_directory() )
        vmm_switch_page_directory( next->page_directory );
    if( next->user )
        gdt_set_kernel_stack( (u32int)next->stack + THREAD_STACK_SIZE );
    return next->context;
}
