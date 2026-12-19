#include "drivers/cdrom/ahci.h"
#include "libk/kprintf.h"
#include "i386/mmu/vmm.h"
#include "i386/pit.h"
#include <stddef.h>

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA 0xCFC
#define AHCI_MMIO_VIRTUAL 0xC0000000
#define AHCI_MMIO_PAGES 3
#define AHCI_PAGE_CACHE_DISABLE 0x10
#define AHCI_PAGE_WRITE_THROUGH 0x08
#define AHCI_PORT_COUNT 32
#define AHCI_OPTICAL_SIGNATURE 0xEB140101
#define AHCI_SECTOR_SIZE 2048
#define AHCI_TIMEOUT_MS 5000

#define PORT_CMD_ST (1u << 0)
#define PORT_CMD_FRE (1u << 4)
#define PORT_CMD_FR (1u << 14)
#define PORT_CMD_CR (1u << 15)
#define PORT_IS_ERRORS 0x79000000u

typedef struct
{
    volatile u32int clb, clbu, fb, fbu;
    volatile u32int is, ie, cmd, reserved0;
    volatile u32int tfd, sig, ssts, sctl, serr, sact, ci, sntf;
    volatile u32int fbs;
    u32int reserved1[11];
    u32int vendor[4];
} ahci_port_t;

typedef struct
{
    volatile u32int cap, ghc, is, pi, vs, ccc_ctl, ccc_ports;
    volatile u32int em_loc, em_ctl, cap2, bohc;
    u8int reserved[0x100 - 0x2C];
    ahci_port_t ports[AHCI_PORT_COUNT];
} ahci_hba_t;

typedef struct
{
    u16int flags;
    u16int prdt_length;
    volatile u32int transferred;
    u32int table_address, table_address_upper;
    u32int reserved[4];
} ahci_command_header_t;

typedef struct
{
    u8int fis[64];
    u8int packet[16];
    u8int reserved[48];
    u32int data_address, data_address_upper, reserved2, byte_count;
} ahci_command_table_t;

_Static_assert( sizeof(ahci_port_t) == 0x80, "Unexpected AHCI port layout" );
_Static_assert( offsetof(ahci_hba_t, ports) == 0x100, "Unexpected AHCI HBA layout" );
_Static_assert( sizeof(ahci_command_header_t) == 32, "Unexpected AHCI command header layout" );
_Static_assert( offsetof(ahci_command_table_t, data_address) == 0x80, "Unexpected AHCI command table layout" );

static u8int command_list_page[4096] __attribute__((aligned(4096)));
static u8int command_table_page[4096] __attribute__((aligned(4096)));
static u8int data_page[4096] __attribute__((aligned(4096)));
static ahci_port_t* optical_port;
static block_device_t optical_device;
static u32int command_table_physical;
static u32int data_physical;
static volatile u32int command_lock;
static bool optical_online;

static u32int pci_read32( u8int bus, u8int device, u8int function, u8int offset )
{
    u32int address = 0x80000000u | ((u32int)bus << 16) | ((u32int)device << 11) | ((u32int)function << 8) | (offset & 0xFC);
    u32int value;

    __asm__ volatile( "outl %0, %w1" : : "a"(address), "d"((u16int)PCI_CONFIG_ADDRESS) );
    __asm__ volatile( "inl %w1, %0" : "=a"(value) : "d"((u16int)PCI_CONFIG_DATA) );
    return value;
}

static void pci_enable_ahci( u8int bus, u8int device, u8int function )
{
    u32int address = 0x80000000u | ((u32int)bus << 16) | ((u32int)device << 11) | ((u32int)function << 8) | 0x04;
    __asm__ volatile( "outl %0, %w1" : : "a"(address), "d"((u16int)PCI_CONFIG_ADDRESS) );
    
    u16int command = inportw( PCI_CONFIG_DATA );
    outportw( PCI_CONFIG_DATA, command | 0x0006 );
}

static bool wait_clear( volatile u32int* value, u32int mask, u32int timeout )
{
    u32int start = pit_currentTicks();
    while( *value & mask )
    {
        if( pit_currentTicks() - start >= timeout )
            return false;

        __asm__ volatile( "pause" );
    }

    return true;
}

static bool stop_port( ahci_port_t* port )
{
    port->cmd &= ~PORT_CMD_ST;
    if( !wait_clear( &port->cmd, PORT_CMD_CR, AHCI_TIMEOUT_MS ) )
        return false;

    port->cmd &= ~PORT_CMD_FRE;
    return wait_clear( &port->cmd, PORT_CMD_FR, AHCI_TIMEOUT_MS );
}

static bool restart_port( ahci_port_t* port )
{
    if( !stop_port( port ) )
        return false;

    port->serr = 0xFFFFFFFF;
    port->is = 0xFFFFFFFF;
    port->cmd |= PORT_CMD_FRE;
    port->cmd |= PORT_CMD_ST;
    return true;
}

static bool ahci_read_sector( void* context, u32int lba, u8int* buffer )
{
    ahci_port_t* port = (ahci_port_t*)context;
    while( __sync_lock_test_and_set( &command_lock, 1 ) )
        __asm__ volatile( "pause" );

    bool success = false;
    if( !optical_online || !port || !buffer )
        goto done;

    for( u32int attempt = 0; attempt < 3; attempt++ )
    {
        if( !wait_clear( &port->tfd, 0x88, AHCI_TIMEOUT_MS ) )
            break;

        ahci_command_header_t* header = (ahci_command_header_t*)command_list_page;
        ahci_command_table_t* table = (ahci_command_table_t*)command_table_page;
        memset( command_list_page, 0, 1024 );
        memset( command_table_page, 0, sizeof(*table) );
        header->flags = 5 | (1 << 5);
        header->prdt_length = 1;
        header->table_address = command_table_physical;
        table->data_address = data_physical;
        table->byte_count = AHCI_SECTOR_SIZE - 1;
        table->fis[0] = 0x27;
        table->fis[1] = 0x80;
        table->fis[2] = 0xA0;
        table->fis[3] = 1;
        table->fis[5] = AHCI_SECTOR_SIZE & 0xFF;
        table->fis[6] = AHCI_SECTOR_SIZE >> 8;
        table->packet[0] = 0x28;
        table->packet[2] = (u8int)(lba >> 24);
        table->packet[3] = (u8int)(lba >> 16);
        table->packet[4] = (u8int)(lba >> 8);
        table->packet[5] = (u8int)lba;
        table->packet[8] = 1;

        port->serr = 0xFFFFFFFF;
        port->is = 0xFFFFFFFF;
        __asm__ volatile( "" : : : "memory" );
        port->ci = 1;

        u32int start = pit_currentTicks();
        while( (port->ci & 1) && !(port->is & PORT_IS_ERRORS) &&
            pit_currentTicks() - start < AHCI_TIMEOUT_MS )
            __asm__ volatile( "pause" );

        if( (port->ci & 1) && !(port->is & PORT_IS_ERRORS) )
        {
            optical_online = false;
            if( !stop_port( port ) )
                kprintf( "[ERROR] AHCI: Could not stop a timed-out port.\n" );
            
            kprintf( "[ERROR] AHCI: Optical command timed out; device disabled.\n" );
            goto done;
        }

        __asm__ volatile( "" : : : "memory" );
        if( !(port->is & PORT_IS_ERRORS) && !(port->tfd & 1) && header->transferred == AHCI_SECTOR_SIZE )
        {
            memcpy( buffer, data_page, AHCI_SECTOR_SIZE );
            success = true;
            break;
        }

        if( !restart_port( port ) )
        {
            optical_online = false;
            kprintf( "[ERROR] AHCI: Could not recover the optical port.\n" );
            goto done;
        }
    }

    if( !success )
        kprintf( "[ERROR] AHCI: Could not read optical sector %u.\n", lba );

done:
    __sync_lock_release( &command_lock );
    return success;
}

static bool ahci_take_ownership( ahci_hba_t* hba )
{
    if( !(hba->cap2 & 1) )
        return true;

    hba->bohc = (hba->bohc & ~(1u << 3)) | (1u << 1);
    if( wait_clear( &hba->bohc, 1 | (1u << 4), 2000 ) )
        return true;

    if( (hba->bohc & (1u << 4)) && wait_clear( &hba->bohc, 1 | (1u << 4), 25000 ) )
        return true;

    kprintf( "[ERROR] AHCI: Firmware did not release the controller.\n" );
    return false;
}

static bool ahci_configure_port( ahci_port_t* port )
{
    u32int list_physical;
    if( !vmm_get_mapping( (u32int)command_list_page, &list_physical ) ||
        !vmm_get_mapping( (u32int)command_table_page, &command_table_physical ) ||
        !vmm_get_mapping( (u32int)data_page, &data_physical ) )
    {
        kprintf( "[ERROR] AHCI: DMA buffers are not mapped.\n" );
        return false;
    }

    if( !stop_port( port ) )
    {
        kprintf( "[ERROR] AHCI: Could not stop the optical port.\n" );
        return false;
    }

    memset( command_list_page, 0, sizeof(command_list_page) );
    memset( command_table_page, 0, sizeof(command_table_page) );
    memset( data_page, 0, sizeof(data_page) );
    
    port->ie = 0;
    port->clb = list_physical;
    port->clbu = 0;
    port->fb = list_physical + 1024;
    port->fbu = 0;
    port->serr = 0xFFFFFFFF;
    port->is = 0xFFFFFFFF;
    port->cmd |= PORT_CMD_FRE;
    port->cmd |= PORT_CMD_ST;
    optical_port = port;
    optical_online = true;
    optical_device.sector_size = AHCI_SECTOR_SIZE;
    optical_device.context = port;
    optical_device.read_sector = ahci_read_sector;

    return true;
}

static bool ahci_probe_controller( u8int bus, u8int device, u8int function )
{
    u32int bar = pci_read32( bus, device, function, 0x24 );
    if( !bar || (bar & 0x07) )
    {
        kprintf( "[WARN] AHCI: Unsupported controller BAR.\n" );
        return false;
    }

    u32int physical = bar & ~0x0Fu;
    u32int page = physical & PAGE_MASK;
    if( page > 0xFFFFFFFFu - (AHCI_MMIO_PAGES - 1) * 4096 )
        return false;

    for( u32int i = 0; i < AHCI_MMIO_PAGES; i++ )
        if( vmm_get_mapping( AHCI_MMIO_VIRTUAL + i * 4096, 0 ) )
        {
            kprintf( "[ERROR] AHCI: MMIO virtual address is already in use.\n" );
            return false;
        }

    pci_enable_ahci( bus, device, function );
    for( u32int i = 0; i < AHCI_MMIO_PAGES; i++ )
        vmm_map( AHCI_MMIO_VIRTUAL + i * 4096, page + i * 4096, PAGE_PRESENT | PAGE_WRITE | AHCI_PAGE_CACHE_DISABLE | AHCI_PAGE_WRITE_THROUGH );

    ahci_hba_t* hba = (ahci_hba_t*)(AHCI_MMIO_VIRTUAL + (physical & 0xFFF));
    if( ahci_take_ownership( hba ) )
    {
        hba->ghc |= 1u << 31;
        if( !(hba->ghc & (1u << 31)) )
            kprintf( "[ERROR] AHCI: Could not enable the controller.\n" );
        else
        {
            for( u32int i = 0; i < AHCI_PORT_COUNT; i++ )
            {
                if( !(hba->pi & (1u << i)) )
                    continue;

                ahci_port_t* port = &hba->ports[i];
                if( (port->ssts & 0x0F) != 3 || ((port->ssts >> 8) & 0x0F) == 0 ||
                    port->sig != AHCI_OPTICAL_SIGNATURE )
                    continue;

                if( ahci_configure_port( port ) )
                {
                    kprintf( "[INFO] AHCI: SATA optical drive on %u:%u.%u port %u.\n",
                        bus, device, function, i );

                    return true;
                }
            }
        }
    }

    for( u32int i = 0; i < AHCI_MMIO_PAGES; i++ )
        vmm_unmap( AHCI_MMIO_VIRTUAL + i * 4096 );

    return false;
}

block_device_t* ahci_optical_init( void )
{
    if( optical_port )
        return &optical_device;

    for( u32int bus = 0; bus < 256; bus++ )
        for( u32int device = 0; device < 32; device++ )
        {
            if( (pci_read32( bus, device, 0, 0 ) & 0xFFFF) == 0xFFFF )
                continue;

            u32int functions = (pci_read32( bus, device, 0, 0x0C ) & 0x00800000) ? 8 : 1;
            for( u32int function = 0; function < functions; function++ )
            {
                if( (pci_read32( bus, device, function, 0 ) & 0xFFFF) == 0xFFFF )
                    continue;
                    
                u32int class = pci_read32( bus, device, function, 0x08 );
                if( (class >> 8) == 0x010601 && ahci_probe_controller( bus, device, function ) )
                    return &optical_device;
            }
        }
    kprintf( "[INFO] AHCI: No supported SATA optical drive found.\n" );
    return 0;
}
