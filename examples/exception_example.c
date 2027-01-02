#include "cpuemu.h"
#include <stdio.h>
#include <string.h>

#define CODE_BASE  0x10000000ULL
#define STACK_BASE 0x20000000ULL

typedef struct
{
    unsigned char code[ 4096 ];
    unsigned char stack[ 4096 ];
} memory_t;

static bool read_mem(void* user, uint64_t address, void* buffer, size_t length)
{
    memory_t* mem = (memory_t*)user;

    if ( address >= CODE_BASE && address + length <= CODE_BASE + sizeof( mem->code ) )
    {
        memcpy( buffer, mem->code + ( size_t )( address - CODE_BASE ), length );
        return true;
    }

    if ( address >= STACK_BASE && address + length <= STACK_BASE + sizeof( mem->stack ) )
    {
        memcpy( buffer, mem->stack + ( size_t )( address - STACK_BASE ), length );
        return true;
    }

    return false;
}

static bool write_mem(void* user, uint64_t address, const void* buffer, size_t length)
{
    memory_t* mem = (memory_t*)user;

    if ( address >= STACK_BASE && address + length <= STACK_BASE + sizeof( mem->stack ) )
    {
        memcpy( mem->stack + ( size_t )( address - STACK_BASE ), buffer, length );
        return true;
    }

    return false;
}

static void init_state(cpuemu_cpu_state* init)
{
    memset( init, 0, sizeof( *init ) );
    init->rip = CODE_BASE;
    init->rflags = 0x202;
    init->gpr[ 4 ] = STACK_BASE + 1024; /* rsp */
}

int main(void)
{
    memory_t mem;
    cpuemu_cpu_state init;
    cpuemu_run_result2 r;
    int failed = 0;

    /*
     * Part 1: no handler. The emulator reports #DE and stops.
     * mov ecx, 0; div ecx; ret
     */
    {
        const unsigned char code[] = {
            0xB9, 0x00, 0x00, 0x00, 0x00,
            0xF7, 0xF1,
            0xC3
        };

        memset( &mem, 0, sizeof( mem ) );
        memcpy( mem.code, code, sizeof( code ) );
        init_state( &init );

        r = cpuemu_run_memory( read_mem, write_mem, NULL, &mem,
            &init, CODE_BASE + 7, 100 );

        printf( "no handler: ok=%d reason=%d exception=vector=%d error_code=0x%llx rip=0x%llx executed=%llu\n",
            r.ok,
            r.reason,
            r.exception_vector,
            (unsigned long long)r.exception_error_code,
            (unsigned long long)r.cpu.rip,
            (unsigned long long)r.executed );

        if ( r.ok != 0 || r.reason != CPUEMU_STOP_EXCEPTION ||
             r.exception_vector != CPUEMU_EXCEPTION_DIVIDE_ERROR ||
             r.exception_error_code != 0 ||
             r.cpu.rip != CODE_BASE + 5 || r.executed != 1 )
        {
            printf( "no handler: unexpected result\n" );
            failed++;
        }
    }

    /*
     * Part 2: handler set. The emulator pushes rflags and the saved rip,
     * jumps to the handler and continues.
     * code:    mov ecx, 0; div ecx; ret
     * handler: mov eax, 99
     */
    {
        const unsigned char code[] = {
            0xB9, 0x00, 0x00, 0x00, 0x00,
            0xF7, 0xF1,
            0xC3,
            0xB8, 0x63, 0x00, 0x00, 0x00
        };

        memset( &mem, 0, sizeof( mem ) );
        memcpy( mem.code, code, sizeof( code ) );
        init_state( &init );
        init.exception_handler = CODE_BASE + 8;

        r = cpuemu_run_memory( read_mem, write_mem, NULL, &mem,
            &init, CODE_BASE + 13, 100 );

        printf( "with handler: ok=%d reason=%d rax=%llu rsp=0x%llx executed=%llu\n",
            r.ok,
            r.reason,
            (unsigned long long)r.cpu.gpr[ 0 ],
            (unsigned long long)r.cpu.gpr[ 4 ],
            (unsigned long long)r.executed );

        if ( r.ok != 1 || r.reason != CPUEMU_STOP_ADDRESS ||
             r.cpu.gpr[ 0 ] != 99 || r.cpu.gpr[ 4 ] != init.gpr[ 4 ] - 16 )
        {
            printf( "with handler: unexpected result\n" );
            failed++;
        }
    }

    return failed == 0 ? 0 : 1;
}
