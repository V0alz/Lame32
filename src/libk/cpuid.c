#include "cpuid.h"
#include "kprintf.h"

void cpu_dump_intel();

cpu_info_t cpu;
u8int cpu_manufacturer = 0;

char* intel_type[] = 
{
    "Original OEM",
    "Overdrive",
    "Dual-Capable",
    "Reserved"
};

char* intel_family[] =
{
    "Unk",
    "Unk",
    "Unk",
    "i386",
    "i486",
    "Pentium",
    "Prentium Pro",
    "", "", "", "", "", "", "", "",
    "Pentium 4"
};

char* intel_model_i486[] =
{
    "",
    "DX",
    "SX",
    "487/DX2",
    "SL",
    "SX2",
    "",
    "Write-back enhanced DX2",
    "DX4"
};

char* intel_model_pentium[] =
{
    "",
    "P5",
    "75",
    "",
    "MMX",
    "",
    "",
    "P55C / Mobile",
    "P55C / Mobile",
    "X1000",
    "D1000"
};

void cpuid_detect()
{
    u32int ebx, trash;

    cpuid( 0, trash, ebx, trash, trash );
    cpu.magic = ebx;
    
    switch( cpu.magic )
    {
    case 0x756e6547:
        cpu_dump_intel();
        cpu_manufacturer = 1;
        break;
    case 0x68747541:
        cpu_manufacturer = 2;
        break;
    default:
        cpu_manufacturer = 0;
        break;
    }

    kprintf( "CPU Magic Number: %08X\nCPU Brand: %s\n", cpu.magic, cpuid_get_brand() );
}

void cpu_dump_intel()
{
    u32int eax, ebx, trash;
    cpuid( 1, eax, ebx, trash, trash );
    
    cpu.family = (eax >> 8) & 0x0F;
    cpu.extended_fam = (cpu.family == 15) ? (eax >> 20) & 0xFF : 0;
    cpu.model = (eax >> 4) & 0x0F;
    cpu.type = (eax >> 12) & 0x03;
}

char* cpuid_get_brand()
{
    switch( cpu_manufacturer )
    {
        default:
        case 0:
            return "Unknown";
        case 1:
            return "Intel";
        case 2:
            return "AMD";
    }
}

char* cpuid_get_family()
{
    switch( cpu_manufacturer )
    {
        default:
        case 0:
            return "Unknown";
        case 1:
            return intel_family[cpu.family];
        case 2:
            return "AMD not implemented. Yet.";
    }
}

char* cpuid_get_model()
{
    if( !cpu_manufacturer || cpu_manufacturer >= 2 )
        return "Unknown";

    if( cpu_manufacturer == 1 )
        switch( cpu.family )
        {
            default:
                return "Unknown";
            case 4:
                return intel_model_i486[cpu.model];
            case 5:
                return intel_model_pentium[cpu.model];
        }

    return "";
}

cpu_info_t* cpuid_get()
{
    return &cpu;
}
