#include "cpuemu.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define CODE_BASE  0x10000000ULL
#define CODE_SIZE  0x2000
#define STACK_BASE 0x20000000ULL
#define STACK_SIZE 0x10000
#define DATA_BASE  0x30000000ULL
#define DATA_SIZE  0x10000

#define FLAG_CF 0x001ULL
#define FLAG_PF 0x004ULL
#define FLAG_ZF 0x040ULL
#define FLAG_SF 0x080ULL
#define FLAG_DF 0x400ULL
#define FLAG_OF 0x800ULL

typedef struct mem_ctx
{
    unsigned char code[CODE_SIZE];
    unsigned char stack[STACK_SIZE];
    unsigned char data[DATA_SIZE];
    unsigned long long reads;
    unsigned long long writes;
} mem_ctx;

typedef struct step_ctx
{
    uint64_t rips[16];
    uint8_t lengths[16];
    int count;
} step_ctx;

typedef struct exception_hook_ctx
{
    int calls;
    int vector;
    uint64_t error_code;
    uint64_t saved_rip;
    int has_error_code;
} exception_hook_ctx;

static mem_ctx g_mem;
static int failures = 0;
static int checks = 0;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bool read_fn(void* user, uint64_t address, void* buffer, size_t length)
{
    (void)user;
    g_mem.reads++;
    if (address >= CODE_BASE && address + length <= CODE_BASE + CODE_SIZE)
    {
        memcpy(buffer, g_mem.code + (size_t)(address - CODE_BASE), length);
        return true;
    }
    if (address >= STACK_BASE && address + length <= STACK_BASE + STACK_SIZE)
    {
        memcpy(buffer, g_mem.stack + (size_t)(address - STACK_BASE), length);
        return true;
    }
    if (address >= DATA_BASE && address + length <= DATA_BASE + DATA_SIZE)
    {
        memcpy(buffer, g_mem.data + (size_t)(address - DATA_BASE), length);
        return true;
    }
    return false;
}

static bool write_fn(void* user, uint64_t address, const void* buffer, size_t length)
{
    (void)user;
    g_mem.writes++;
    if (address >= STACK_BASE && address + length <= STACK_BASE + STACK_SIZE)
    {
        memcpy(g_mem.stack + (size_t)(address - STACK_BASE), buffer, length);
        return true;
    }
    if (address >= DATA_BASE && address + length <= DATA_BASE + DATA_SIZE)
    {
        memcpy(g_mem.data + (size_t)(address - DATA_BASE), buffer, length);
        return true;
    }
    return false;
}

static void reset_mem(void)
{
    memset(&g_mem, 0, sizeof(g_mem));
}

static void init_default(cpuemu_cpu_state* state)
{
    memset(state, 0, sizeof(*state));
    state->rip = CODE_BASE;
    state->rflags = 0x202;
    state->gpr[4] = STACK_BASE + STACK_SIZE / 2;
    state->gpr[6] = DATA_BASE + 0x2000;
    state->gpr[7] = DATA_BASE;
}

static cpuemu_run_result2 run_prog_stop(const unsigned char* code, size_t len, cpuemu_cpu_state* init, uint64_t stop)
{
    memset(g_mem.code, 0, CODE_SIZE);
    memcpy(g_mem.code, code, len);
    init->rip = CODE_BASE;
    return cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, init, stop, 1000);
}

static cpuemu_run_result2 run_prog(const unsigned char* code, size_t len, cpuemu_cpu_state* init)
{
    return run_prog_stop(code, len, init, CODE_BASE + len);
}

static uint64_t shld64(uint64_t a, uint64_t b, unsigned count)
{
    count &= 63;
    if (count == 0)
    {
        return a;
    }
    return (a << count) | (b >> (64 - count));
}

static uint64_t shrd64(uint64_t a, uint64_t b, unsigned count)
{
    count &= 63;
    if (count == 0)
    {
        return a;
    }
    return (a >> count) | (b << (64 - count));
}

static uint32_t crc32c_byte(uint32_t crc, unsigned char byte)
{
    int bit;
    crc ^= byte;
    for (bit = 0; bit < 8; bit++)
    {
        crc = (crc & 1) ? ((crc >> 1) ^ 0x82F63B78u) : (crc >> 1);
    }
    return crc;
}

static void test_bt_ops(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* bts rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0;
    init.gpr[1] = 5;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xAB, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x20ULL);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);

    /* btr rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x20;
    init.gpr[1] = 5;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xB3, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* btc rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x20;
    init.gpr[1] = 5;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBB, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* bt rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x20;
    init.gpr[1] = 5;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xA3, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x20);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* bts [rdi], rcx with rcx = 1 */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 1;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xAB, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0] == 0x02);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);

    /* bt [rdi], rcx */
    init.gpr[1] = 1;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xA3, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* btr [rdi], rcx */
    init.gpr[1] = 1;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xB3, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0] == 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* btc [rdi], rcx */
    init.gpr[1] = 1;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBB, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0] == 0x02);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);

    /* imm forms: bts/bt/btr/btc rax, 3 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBA, 0xE8, 0x03 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 8);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);

    init.gpr[0] = 8;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBA, 0xE0, 0x03 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    init.gpr[0] = 8;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBA, 0xF0, 0x03 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    init.gpr[0] = 0;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBA, 0xF8, 0x03 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 8);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);

    /* bts eax, ecx (32-bit form) */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0;
    init.gpr[1] = 31;
    {
        const unsigned char code[] = { 0x0F, 0xAB, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x80000000ULL);

    /* [rdi] gpr: rax = DATA_BASE */
    reset_mem();
    init_default(&init);
    init.gpr[0] = DATA_BASE;
    init.gpr[1] = 3;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xAB, 0x08 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0] == 0x08);
}

static void test_bit_scan_count(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* bsf rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x100;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBC, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 8);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);

    /* bsf with zero source keeps destination and sets ZF */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xDEAD;
    init.gpr[1] = 0;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBC, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xDEADULL);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);

    /* bsr rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x18;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBD, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 4);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);

    /* tzcnt rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x100;
    {
        const unsigned char code[] = { 0xF3, 0x48, 0x0F, 0xBC, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 8);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0;
    {
        const unsigned char code[] = { 0xF3, 0x48, 0x0F, 0xBC, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 64);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* lzcnt rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 1;
    {
        const unsigned char code[] = { 0xF3, 0x48, 0x0F, 0xBD, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 63);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0;
    {
        const unsigned char code[] = { 0xF3, 0x48, 0x0F, 0xBD, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 64);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* popcnt rax, rcx and eax, ecx */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 0xF0F0;
    {
        const unsigned char code[] = { 0xF3, 0x48, 0x0F, 0xB8, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 8);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0xFFFFFFFF;
    {
        const unsigned char code[] = { 0xF3, 0x0F, 0xB8, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 32);

    /* bsf from memory */
    reset_mem();
    init_default(&init);
    g_mem.data[0] = 0x10;
    {
        const unsigned char code[] = { 0x0F, 0xBC, 0x07 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 4);
}

static void test_xadd_cmpxchg(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* xadd rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 5;
    init.gpr[1] = 3;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xC1, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 8);
    CHECK(res.cpu.gpr[1] == 5);

    /* xadd al, cl */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xFE;
    init.gpr[1] = 2;
    {
        const unsigned char code[] = { 0x0F, 0xC0, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0x00);
    CHECK((res.cpu.gpr[1] & 0xFF) == 0xFE);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* xadd [rdi], rcx */
    reset_mem();
    init_default(&init);
    memcpy(g_mem.data, "\x10\x00\x00\x00\x00\x00\x00\x00", 8);
    init.gpr[1] = 0x22;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xC1, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[1] == 0x10);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data, 8);
        CHECK(value == 0x32);
    }

    /* cmpxchg [rdi], rcx: equal -> store, ZF=1 */
    reset_mem();
    init_default(&init);
    memcpy(g_mem.data, "\x05\x00\x00\x00\x00\x00\x00\x00", 8);
    init.gpr[0] = 5;
    init.gpr[1] = 9;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xB1, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data, 8);
        CHECK(value == 9);
    }

    /* cmpxchg [rdi], rcx: different -> load accumulator, ZF=0 */
    reset_mem();
    init_default(&init);
    memcpy(g_mem.data, "\x05\x00\x00\x00\x00\x00\x00\x00", 8);
    init.gpr[0] = 4;
    init.gpr[1] = 9;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xB1, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);
    CHECK(res.cpu.gpr[0] == 5);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data, 8);
        CHECK(value == 5);
    }

    /* cmpxchg8b [rdi]: equal */
    reset_mem();
    init_default(&init);
    {
        uint64_t value = 0x1122334455667788ULL;
        memcpy(g_mem.data, &value, 8);
    }
    init.gpr[0] = 0x55667788ULL;
    init.gpr[2] = 0x11223344ULL;
    init.gpr[3] = 0xEEFF0011ULL;
    init.gpr[1] = 0xAABBCCDDULL;
    memset(&init.gpr[8], 0, sizeof(init.gpr[8]));
    {
        const unsigned char code[] = { 0x0F, 0xC7, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data, 8);
        CHECK(value == 0xAABBCCDDEEFF0011ULL);
    }

    /* cmpxchg8b [rdi]: not equal -> load into edx:eax */
    reset_mem();
    init_default(&init);
    {
        uint64_t value = 0x1122334455667788ULL;
        memcpy(g_mem.data, &value, 8);
    }
    init.gpr[0] = 0;
    init.gpr[2] = 0;
    init.gpr[3] = 1;
    init.gpr[1] = 2;
    {
        const unsigned char code[] = { 0x0F, 0xC7, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);
    CHECK(res.cpu.gpr[0] == 0x55667788ULL);
    CHECK(res.cpu.gpr[2] == 0x11223344ULL);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data, 8);
        CHECK(value == 0x1122334455667788ULL);
    }

    /* cmpxchg16b [rdi]: equal */
    reset_mem();
    init_default(&init);
    {
        uint64_t value = 0x445566778899AABBULL;
        memcpy(g_mem.data, &value, 8);
        value = 0x1122334455667788ULL;
        memcpy(g_mem.data + 8, &value, 8);
    }
    init.gpr[0] = 0x445566778899AABBULL;
    init.gpr[2] = 0x1122334455667788ULL;
    init.gpr[3] = 0x0102030405060708ULL;
    init.gpr[1] = 0x1112131415161718ULL;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xC7, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);
    {
        uint64_t low = 0, high = 0;
        memcpy(&low, g_mem.data, 8);
        memcpy(&high, g_mem.data + 8, 8);
        CHECK(low == 0x0102030405060708ULL);
        CHECK(high == 0x1112131415161718ULL);
    }

    /* cmpxchg16b [rdi]: not equal */
    reset_mem();
    init_default(&init);
    {
        uint64_t value = 0x445566778899AABBULL;
        memcpy(g_mem.data, &value, 8);
        value = 0x1122334455667788ULL;
        memcpy(g_mem.data + 8, &value, 8);
    }
    init.gpr[0] = 0;
    init.gpr[2] = 0;
    init.gpr[3] = 1;
    init.gpr[1] = 2;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xC7, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);
    CHECK(res.cpu.gpr[0] == 0x445566778899AABBULL);
    CHECK(res.cpu.gpr[2] == 0x1122334455667788ULL);
}

static void test_shld_shrd(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* shld rax, rcx, cl */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x0123456789ABCDEFULL;
    init.gpr[1] = 0x8000000000000001ULL;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xA5, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == shld64(0x0123456789ABCDEFULL, 0x8000000000000001ULL, 1));
    CHECK((res.cpu.rflags & FLAG_CF) == 0);

    /* shrd rax, rcx, cl */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x0123456789ABCDEFULL;
    init.gpr[1] = 1;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xAD, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == shrd64(0x0123456789ABCDEFULL, 1, 1));
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* shld rax, rcx, 4 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x0123456789ABCDEFULL;
    init.gpr[1] = 0x800000000000000FULL;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xA4, 0xC8, 0x04 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == shld64(0x0123456789ABCDEFULL, 0x800000000000000FULL, 4));

    /* shrd rax, rcx, 4 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x0123456789ABCDEFULL;
    init.gpr[1] = 0xF000000000000001ULL;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xAC, 0xC8, 0x04 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == shrd64(0x0123456789ABCDEFULL, 0xF000000000000001ULL, 4));

    /* shld with memory operand: shld [rdi], rcx, 4 */
    reset_mem();
    init_default(&init);
    {
        uint64_t value = 0x0123456789ABCDEFULL;
        memcpy(g_mem.data, &value, 8);
    }
    init.gpr[1] = 0x800000000000000FULL;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xA4, 0x0F, 0x04 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data, 8);
        CHECK(value == shld64(0x0123456789ABCDEFULL, 0x800000000000000FULL, 4));
    }

    /* shrd [rdi], rcx, cl */
    reset_mem();
    init_default(&init);
    {
        uint64_t value = 0x0123456789ABCDEFULL;
        memcpy(g_mem.data, &value, 8);
    }
    init.gpr[1] = 0x11;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xAD, 0x0F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data, 8);
        CHECK(value == shrd64(0x0123456789ABCDEFULL, 0x11, 0x11));
    }
}

static void test_crc32(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint32_t expected = 0;
    const char* text = "123456789";
    int i;
    const unsigned char code[] = {
        0x31, 0xC0,                         /* xor eax,eax */
        0xF2, 0x0F, 0x38, 0xF1, 0x07,       /* crc32 eax,[rdi] */
        0xF2, 0x0F, 0x38, 0xF1, 0x47, 0x04, /* crc32 eax,[rdi+4] */
        0xF2, 0x0F, 0x38, 0xF0, 0x47, 0x08, /* crc32 eax,byte [rdi+8] */
        0x90
    };

    for (i = 0; i < 9; i++)
    {
        expected = crc32c_byte(expected, (unsigned char)text[i]);
    }

    reset_mem();
    init_default(&init);
    memcpy(g_mem.data, text, 9);
    res = run_prog(code, sizeof(code), &init);
    CHECK(res.ok == 1);
    CHECK((uint32_t)res.cpu.gpr[0] == expected);
    (void)crc32c_byte;
}

static void test_setcc_cmovcc(void)
{
    static const unsigned char setcc_modrm[] = { 0xC0, 0xC3, 0xC1, 0xC2 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* cmp ecx, edx; sete al; setne bl; setl cl; setg dl */
    {
        const unsigned char code[] = {
            0x39, 0xD1,
            0x0F, 0x94, 0xC0,
            0x0F, 0x95, 0xC3,
            0x0F, 0x9C, 0xC1,
            0x0F, 0x9F, 0xC2
        };
        reset_mem();
        init_default(&init);
        init.gpr[1] = 5;
        init.gpr[2] = 5;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK((res.cpu.gpr[0] & 0xFF) == 1);
        CHECK((res.cpu.gpr[3] & 0xFF) == 0);
        CHECK((res.cpu.gpr[1] & 0xFF) == 0);
        CHECK((res.cpu.gpr[2] & 0xFF) == 0);

        reset_mem();
        init_default(&init);
        init.gpr[1] = 3;
        init.gpr[2] = 5;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK((res.cpu.gpr[0] & 0xFF) == 0);
        CHECK((res.cpu.gpr[3] & 0xFF) == 1);
        CHECK((res.cpu.gpr[1] & 0xFF) == 1);
        CHECK((res.cpu.gpr[2] & 0xFF) == 0);
    }

    /* setcc to r8b..r11b and al with CF/OF set via stc + cmp */
    {
        const unsigned char code[] = {
            0xF9,                   /* stc: CF=1 */
            0x0F, 0x92, 0xC0,       /* setb al */
            0x41, 0x0F, 0x92, 0xC0, /* setb r8b */
            0x41, 0x0F, 0x93, 0xC1, /* setae r9b */
            0x41, 0x0F, 0x90, 0xC2, /* seto r10b */
            0x41, 0x0F, 0x91, 0xC3  /* setno r11b */
        };
        reset_mem();
        init_default(&init);
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK((res.cpu.gpr[0] & 0xFF) == 1);
        CHECK((res.cpu.gpr[8] & 0xFF) == 1);
        CHECK((res.cpu.gpr[9] & 0xFF) == 0);
        CHECK((res.cpu.gpr[10] & 0xFF) == 0);
        CHECK((res.cpu.gpr[11] & 0xFF) == 1);
    }

    /* setcc to memory */
    {
        const unsigned char code[] = {
            0x39, 0xD1,             /* cmp ecx, edx */
            0x0F, 0x97, 0x07        /* seta byte [rdi] */
        };
        reset_mem();
        init_default(&init);
        init.gpr[1] = 5;
        init.gpr[2] = 5;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(g_mem.data[0] == 0);

        init.gpr[1] = 6;
        init.gpr[2] = 5;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(g_mem.data[0] == 1);
    }

    /* cmovcc reg: mov eax,1; cmp rax,rcx; cmovl rax,rdx (taken when 1 < 2) */
    {
        const unsigned char code[] = {
            0xB8, 0x01, 0x00, 0x00, 0x00,
            0x48, 0x39, 0xC8,
            0x48, 0x0F, 0x4C, 0xC2
        };
        reset_mem();
        init_default(&init);
        init.gpr[1] = 2;
        init.gpr[2] = 3;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 3);

        reset_mem();
        init_default(&init);
        init.gpr[1] = 0;
        init.gpr[2] = 3;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 1);
    }

    /* cmovcc with memory source */
    {
        const unsigned char code[] = {
            0xB8, 0x01, 0x00, 0x00, 0x00,
            0x48, 0x39, 0xC8,
            0x48, 0x0F, 0x44, 0x07 /* cmove rax,[rdi] */
        };
        reset_mem();
        init_default(&init);
        {
            uint64_t value = 0x1234;
            memcpy(g_mem.data, &value, 8);
        }
        init.gpr[1] = 1;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 0x1234);

        init.gpr[1] = 2;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 1);
    }

    (void)setcc_modrm;
}

static void test_strings(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* movsb */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    g_mem.data[0x100] = 0xAA;
    {
        const unsigned char code[] = { 0xA4 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    CHECK(g_mem.data[0x200] == 0xAA);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x101);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x201);

    /* movsw */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    g_mem.data[0x100] = 0x11;
    g_mem.data[0x101] = 0x22;
    {
        const unsigned char code[] = { 0x66, 0xA5 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0x200] == 0x11);
    CHECK(g_mem.data[0x201] == 0x22);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x102);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x202);

    /* movsd (32-bit) */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    {
        uint32_t value = 0x11223344;
        memcpy(g_mem.data + 0x100, &value, 4);
    }
    {
        const unsigned char code[] = { 0xA5 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    {
        uint32_t value = 0;
        memcpy(&value, g_mem.data + 0x200, 4);
        CHECK(value == 0x11223344);
    }
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x104);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x204);

    /* movsq */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    {
        uint64_t value = 0x1122334455667788ULL;
        memcpy(g_mem.data + 0x100, &value, 8);
    }
    {
        const unsigned char code[] = { 0x48, 0xA5 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data + 0x200, 8);
        CHECK(value == 0x1122334455667788ULL);
    }
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x108);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x208);

    /* std; movsb backward */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x102;
    init.gpr[7] = DATA_BASE + 0x202;
    g_mem.data[0x102] = 0xCC;
    {
        const unsigned char code[] = { 0xFD, 0xA4 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0x202] == 0xCC);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x101);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x201);
    CHECK((res.cpu.rflags & FLAG_DF) != 0);

    /* cld clears DF, std sets it */
    reset_mem();
    init_default(&init);
    init.rflags = 0x202 | FLAG_DF;
    {
        const unsigned char code[] = { 0xFC };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_DF) == 0);

    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0xFD };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_DF) != 0);

    /* stosb / stosw / stosd / stosq */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + 0x300;
    init.gpr[0] = 0x5A;
    {
        const unsigned char code[] = { 0xAA };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0x300] == 0x5A);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x301);

    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + 0x300;
    init.gpr[0] = 0x11223344;
    {
        const unsigned char code[] = { 0xAB };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    {
        uint32_t value = 0;
        memcpy(&value, g_mem.data + 0x300, 4);
        CHECK(value == 0x11223344);
    }

    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + 0x300;
    init.gpr[0] = 0xAABB;
    {
        const unsigned char code[] = { 0x66, 0xAB };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0x300] == 0xBB);
    CHECK(g_mem.data[0x301] == 0xAA);

    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + 0x300;
    init.gpr[0] = 0x1122334455667788ULL;
    {
        const unsigned char code[] = { 0x48, 0xAB };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.data + 0x300, 8);
        CHECK(value == 0x1122334455667788ULL);
    }
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x308);

    /* lodsb / lodsd / lodsq */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[0] = 0xFFFFFFFFFFFFFF00ULL;
    g_mem.data[0x100] = 0x77;
    {
        const unsigned char code[] = { 0xAC };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0x77);
    CHECK((res.cpu.gpr[0] & ~0xFFULL) == 0xFFFFFFFFFFFFFF00ULL);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x101);

    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    {
        uint32_t value = 0xDEADBEEF;
        memcpy(g_mem.data + 0x100, &value, 4);
    }
    {
        const unsigned char code[] = { 0xAD };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xDEADBEEFULL);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x104);

    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    {
        uint64_t value = 0x0123456789ABCDEFULL;
        memcpy(g_mem.data + 0x100, &value, 8);
    }
    {
        const unsigned char code[] = { 0x48, 0xAD };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x0123456789ABCDEFULL);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x108);

    /* scasb equal and not equal */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + 0x100;
    init.gpr[0] = 0x55;
    g_mem.data[0x100] = 0x55;
    {
        const unsigned char code[] = { 0xAE };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x101);

    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + 0x100;
    init.gpr[0] = 0x10;
    g_mem.data[0x100] = 0x20;
    {
        const unsigned char code[] = { 0xAE };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* cmpsb equal and different */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    g_mem.data[0x100] = 0x33;
    g_mem.data[0x200] = 0x33;
    {
        const unsigned char code[] = { 0xA6 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x101);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x201);

    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    g_mem.data[0x100] = 0x10;
    g_mem.data[0x200] = 0x20;
    {
        const unsigned char code[] = { 0xA6 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    /* rep movsb */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 5;
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x300;
    memcpy(g_mem.data + 0x100, "\x01\x02\x03\x04\x05", 5);
    {
        const unsigned char code[] = { 0xF3, 0xA4 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    CHECK(memcmp(g_mem.data + 0x300, "\x01\x02\x03\x04\x05", 5) == 0);
    CHECK(res.cpu.gpr[1] == 0);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x105);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x305);

    /* rep movsq */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 2;
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x300;
    {
        int i;
        for (i = 0; i < 16; i++)
        {
            g_mem.data[0x100 + i] = (unsigned char)(0x40 + i);
        }
    }
    {
        const unsigned char code[] = { 0xF3, 0x48, 0xA5 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(memcmp(g_mem.data + 0x300, g_mem.data + 0x100, 16) == 0);
    CHECK(res.cpu.gpr[1] == 0);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x110);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x310);

    /* rep stosb */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 4;
    init.gpr[7] = DATA_BASE + 0x300;
    init.gpr[0] = 0x77;
    {
        const unsigned char code[] = { 0xF3, 0xAA };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(memcmp(g_mem.data + 0x300, "\x77\x77\x77\x77", 4) == 0);
    CHECK(res.cpu.gpr[1] == 0);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x304);

    /* repe cmpsb stops at first mismatch */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 8;
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    memcpy(g_mem.data + 0x100, "\x01\x02\x03\x04\x05\x06\x07\x08", 8);
    memcpy(g_mem.data + 0x200, "\x01\x02\x03\x09\x05\x06\x07\x08", 8);
    {
        const unsigned char code[] = { 0xF3, 0xA6 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[1] == 4);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x104);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x204);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);

    /* repe cmpsb all equal */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 3;
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    memcpy(g_mem.data + 0x100, "\x01\x02\x03", 3);
    memcpy(g_mem.data + 0x200, "\x01\x02\x03", 3);
    {
        const unsigned char code[] = { 0xF3, 0xA6 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[1] == 0);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x103);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);

    /* repne scasb finds the byte at index 2 */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 8;
    init.gpr[7] = DATA_BASE + 0x100;
    init.gpr[0] = 0x33;
    g_mem.data[0x102] = 0x33;
    {
        const unsigned char code[] = { 0xF2, 0xAE };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[1] == 5);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x103);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);

    /* repne scasb not found */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 4;
    init.gpr[7] = DATA_BASE + 0x100;
    init.gpr[0] = 0x33;
    {
        const unsigned char code[] = { 0xF2, 0xAE };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[1] == 0);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x104);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);

    /* rep movsb backward (DF=1) */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 3;
    init.gpr[6] = DATA_BASE + 0x102;
    init.gpr[7] = DATA_BASE + 0x302;
    memcpy(g_mem.data + 0x100, "\x01\x02\x03", 3);
    {
        const unsigned char code[] = { 0xFD, 0xF3, 0xA4 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(memcmp(g_mem.data + 0x300, "\x01\x02\x03", 3) == 0);
    CHECK(res.cpu.gpr[1] == 0);
    CHECK(res.cpu.gpr[6] == DATA_BASE + 0x0FF);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x2FF);

    /* fs: movsb */
    reset_mem();
    init_default(&init);
    init.fs_base = DATA_BASE + 0x1000;
    init.gpr[6] = 0x10;
    init.gpr[7] = DATA_BASE + 0x200;
    g_mem.data[0x1010] = 0x99;
    {
        const unsigned char code[] = { 0x64, 0xA4 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0x200] == 0x99);
    CHECK(res.cpu.gpr[6] == 0x11);
    CHECK(res.cpu.gpr[7] == DATA_BASE + 0x201);

    /* gs: movsb */
    reset_mem();
    init_default(&init);
    init.gs_base = DATA_BASE + 0x2000;
    init.gpr[6] = 0x10;
    init.gpr[7] = DATA_BASE + 0x200;
    g_mem.data[0x2010] = 0x88;
    {
        const unsigned char code[] = { 0x65, 0xA4 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0x200] == 0x88);

    /* address-size override in 64-bit: 67 movsb uses esi/edi */
    reset_mem();
    init_default(&init);
    init.gpr[6] = DATA_BASE + 0x100;
    init.gpr[7] = DATA_BASE + 0x200;
    g_mem.data[0x100] = 0x42;
    {
        const unsigned char code[] = { 0x67, 0xA4 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0x200] == 0x42);
    CHECK((uint32_t)res.cpu.gpr[6] == (uint32_t)(DATA_BASE + 0x101));
    CHECK((uint32_t)res.cpu.gpr[7] == (uint32_t)(DATA_BASE + 0x201));
    CHECK((res.cpu.gpr[6] >> 32) == 0);
    CHECK((res.cpu.gpr[7] >> 32) == 0);
}

static void test_loop_and_branches(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* loop: mov ecx,3; mov eax,0; L: inc eax; loop L */
    {
        const unsigned char code[] = {
            0xB9, 0x03, 0x00, 0x00, 0x00,
            0xB8, 0x00, 0x00, 0x00, 0x00,
            0xFF, 0xC0,
            0xE2, 0xFC
        };
        reset_mem();
        init_default(&init);
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 3);
        CHECK(res.cpu.gpr[1] == 0);
        CHECK(res.executed == 8);
    }

    /* loop with rcx=0: wraps to -1 (nonzero), so it jumps */
    {
        const unsigned char code[] = {
            0xE2, 0x07,
            0xB8, 0x01, 0x00, 0x00, 0x00,
            0xEB, 0x05,
            0xB8, 0x07, 0x00, 0x00, 0x00
        };
        reset_mem();
        init_default(&init);
        init.gpr[1] = 0;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 7);
        CHECK(res.cpu.gpr[1] == 0xFFFFFFFFFFFFFFFFULL);
    }

    /* loope: stops when ZF=0 */
    {
        const unsigned char code[] = {
            0xB9, 0x04, 0x00, 0x00, 0x00,
            0xB8, 0x00, 0x00, 0x00, 0x00,
            0xFF, 0xC0,
            0x83, 0xF8, 0x02,
            0xE1, 0xF9
        };
        reset_mem();
        init_default(&init);
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 1);
        CHECK(res.cpu.gpr[1] == 3);
        CHECK(res.executed == 5);
    }

    /* loopne: stops when ZF=1 */
    {
        const unsigned char code[] = {
            0xB9, 0x04, 0x00, 0x00, 0x00,
            0xB8, 0x00, 0x00, 0x00, 0x00,
            0xFF, 0xC0,
            0x83, 0xF8, 0x02,
            0xE0, 0xF9
        };
        reset_mem();
        init_default(&init);
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 2);
        CHECK(res.cpu.gpr[1] == 2);
        CHECK(res.executed == 8);
    }

    /* jrcxz taken / not taken */
    {
        const unsigned char code[] = {
            0xE3, 0x07,
            0xB8, 0x01, 0x00, 0x00, 0x00,
            0xEB, 0x05,
            0xB8, 0x07, 0x00, 0x00, 0x00
        };
        reset_mem();
        init_default(&init);
        init.gpr[1] = 0;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 7);
        CHECK(res.executed == 2);

        reset_mem();
        init_default(&init);
        init.gpr[1] = 1;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 1);
    }

    /* jecxz in 64-bit tests ecx only */
    {
        const unsigned char code[] = {
            0x67, 0xE3, 0x07,
            0xB8, 0x01, 0x00, 0x00, 0x00,
            0xEB, 0x05,
            0xB8, 0x07, 0x00, 0x00, 0x00
        };
        reset_mem();
        init_default(&init);
        init.gpr[1] = 0x100000000ULL;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 7);

        init.gpr[1] = 1;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 1);
    }

    /* jcxz in 32-bit mode with address-size override */
    {
        const unsigned char code[] = {
            0x67, 0xE3, 0x07,
            0xB8, 0x01, 0x00, 0x00, 0x00,
            0xEB, 0x05,
            0xB8, 0x07, 0x00, 0x00, 0x00
        };
        reset_mem();
        init_default(&init);
        init.mode = CPUEMU_MODE_X32;
        init.gpr[1] = 0x10000;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 7);

        init.gpr[1] = 1;
        res = run_prog(code, sizeof(code), &init);
        CHECK(res.ok == 1);
        CHECK(res.cpu.gpr[0] == 1);
    }

    /* forward jcc table: cmp ecx,edx with ecx=3, edx=5 */
    {
        static const struct { unsigned char opcode; int taken; } cases[] = {
            { 0x70, 0 }, /* jo */
            { 0x71, 1 }, /* jno */
            { 0x72, 1 }, /* jb */
            { 0x73, 0 }, /* jae */
            { 0x74, 0 }, /* je */
            { 0x75, 1 }, /* jne */
            { 0x76, 1 }, /* jbe */
            { 0x77, 0 }, /* ja */
            { 0x78, 1 }, /* js */
            { 0x79, 0 }, /* jns */
            { 0x7A, 0 }, /* jp */
            { 0x7B, 1 }, /* jnp */
            { 0x7C, 1 }, /* jl */
            { 0x7D, 0 }, /* jge */
            { 0x7E, 1 }, /* jle */
            { 0x7F, 0 }  /* jg */
        };
        size_t i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        {
            unsigned char code[] = {
                0xB8, 0x00, 0x00, 0x00, 0x00,
                0xB9, 0x03, 0x00, 0x00, 0x00,
                0xBA, 0x05, 0x00, 0x00, 0x00,
                0x39, 0xD1,
                0x00, 0x07,
                0xB8, 0x01, 0x00, 0x00, 0x00,
                0xEB, 0x05,
                0xB8, 0x02, 0x00, 0x00, 0x00
            };
            code[17] = cases[i].opcode;
            reset_mem();
            init_default(&init);
            res = run_prog(code, sizeof(code), &init);
            CHECK(res.ok == 1);
            CHECK(res.cpu.gpr[0] == (cases[i].taken ? 2ULL : 1ULL));
        }
    }
}

static void test_flags_lahf_pushf(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* lahf: SF,ZF,PF,CF set -> AH = 0xC7 */
    reset_mem();
    init_default(&init);
    init.rflags = 0x2C7;
    init.gpr[0] = 0;
    {
        const unsigned char code[] = { 0x9F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF00ULL) == 0xC700ULL);
    CHECK((res.cpu.gpr[0] & 0xFFULL) == 0);

    /* sahf: AH = 0xD5 -> SF,ZF,PF,CF set, AF clear */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xD500;
    {
        const unsigned char code[] = { 0x9E, 0x9C, 0x58 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xD5ULL) == 0xD5ULL);
    CHECK((res.cpu.gpr[0] & 0x10ULL) != 0);
    CHECK((res.cpu.gpr[0] & 0x02ULL) != 0);

    /* stc; cmc -> CF=0 */
    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0xF9, 0xF5, 0x9C, 0x58 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & FLAG_CF) == 0);

    /* clc; cmc -> CF=1 */
    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0xF8, 0xF5, 0x9C, 0x58 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & FLAG_CF) != 0);

    /* popfq sets flags from stack */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x2D5;
    {
        const unsigned char code[] = { 0x50, 0x9D, 0x9C, 0x58 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xD5ULL) == 0xD5ULL);
    CHECK((res.cpu.gpr[0] & 0x02ULL) != 0);

    /* push imm8 / imm32 / reg, pop reg */
    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0x6A, 0x2A, 0x58 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK(res.cpu.gpr[4] == init.gpr[4]);

    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0x68, 0x78, 0x56, 0x34, 0x12, 0x58 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x12345678ULL);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x1122334455667788ULL;
    {
        const unsigned char code[] = { 0x51, 0x5A };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[2] == 0x1122334455667788ULL);
    CHECK(res.cpu.gpr[4] == init.gpr[4]);

    /* push ax / pop bx (16-bit stack access) */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x1111222233334444ULL;
    init.gpr[3] = 0xFFFFFFFFFFFFFFFFULL;
    {
        const unsigned char code[] = { 0x66, 0x50, 0x66, 0x5B };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[3] & 0xFFFFULL) == 0x4444ULL);
    CHECK(res.cpu.gpr[4] == init.gpr[4]);
}

static void test_stack_and_control(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* cqo / cdq / cwd */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xFFFFFFFFFFFFFFFBULL;
    {
        const unsigned char code[] = { 0x48, 0x99 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[2] == 0xFFFFFFFFFFFFFFFFULL);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 5;
    {
        const unsigned char code[] = { 0x48, 0x99 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[2] == 0);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x80000000ULL;
    {
        const unsigned char code[] = { 0x99 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[2] == 0xFFFFFFFFULL);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x8000ULL;
    {
        const unsigned char code[] = { 0x66, 0x99 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[2] & 0xFFFFULL) == 0xFFFFULL);

    /* xlat */
    reset_mem();
    init_default(&init);
    init.gpr[3] = DATA_BASE;
    init.gpr[0] = 0xAB03ULL;
    g_mem.data[3] = 0x99;
    {
        const unsigned char code[] = { 0xD7 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xAB99ULL);

    /* arpl in 32-bit mode: ax=1, cx=3 -> ax=3, ZF=1 */
    reset_mem();
    init_default(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[0] = 1;
    init.gpr[1] = 3;
    {
        const unsigned char code[] = { 0x63, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFFFFULL) == 3);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);

    reset_mem();
    init_default(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[0] = 7;
    init.gpr[1] = 3;
    {
        const unsigned char code[] = { 0x63, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFFFFULL) == 7);
    CHECK((res.cpu.rflags & FLAG_ZF) == 0);

    /* pusha / popa in 32-bit mode */
    reset_mem();
    init_default(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[0] = 1;
    init.gpr[1] = 2;
    init.gpr[2] = 3;
    init.gpr[3] = 4;
    init.gpr[4] = STACK_BASE + 0x8000;
    init.gpr[5] = 5;
    init.gpr[6] = 6;
    init.gpr[7] = 7;
    {
        const unsigned char code[] = {
            0x60,
            0xBB, 0x99, 0x99, 0x99, 0x99,
            0x61
        };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 1);
    CHECK(res.cpu.gpr[1] == 2);
    CHECK(res.cpu.gpr[2] == 3);
    CHECK(res.cpu.gpr[3] == 4);
    CHECK(res.cpu.gpr[5] == 5);
    CHECK(res.cpu.gpr[6] == 6);
    CHECK(res.cpu.gpr[7] == 7);
    CHECK(res.cpu.gpr[4] == STACK_BASE + 0x8000ULL);

    /* enter 16,0 ; leave */
    reset_mem();
    init_default(&init);
    init.gpr[4] = STACK_BASE + 0x8000;
    init.gpr[5] = 0x1234;
    {
        const unsigned char code[] = { 0xC8, 0x10, 0x00, 0x00, 0xC9 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[4] == STACK_BASE + 0x8000ULL);
    CHECK(res.cpu.gpr[5] == 0x1234ULL);

    /* enter 8,1: pushes old rbp, frame pointer and allocates 8 bytes */
    reset_mem();
    init_default(&init);
    init.gpr[4] = STACK_BASE + 0x8000;
    init.gpr[5] = STACK_BASE + 0x7000;
    {
        const unsigned char code[] = { 0xC8, 0x08, 0x00, 0x01 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[5] == STACK_BASE + 0x8000ULL - 8);
    CHECK(res.cpu.gpr[4] == STACK_BASE + 0x8000ULL - 8 - 8 - 8);
    {
        uint64_t value = 0;
        memcpy(&value, g_mem.stack + 0x8000 - 16, 8);
        CHECK(value == STACK_BASE + 0x8000ULL - 8);
        memcpy(&value, g_mem.stack + 0x8000 - 8, 8);
        CHECK(value == STACK_BASE + 0x7000ULL);
    }

    /* movsx / movzx / movsxd */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x80;
    {
        const unsigned char code[] = { 0x0F, 0xB6, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x80ULL);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x8001;
    {
        const unsigned char code[] = { 0x0F, 0xB7, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x8001ULL);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x80;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBE, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFFFFFFFFFFFF80ULL);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x80;
    {
        const unsigned char code[] = { 0x0F, 0xBE, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFFFF80ULL);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x8001;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xBF, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFFFFFFFFFF8001ULL);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x80000000ULL;
    {
        const unsigned char code[] = { 0x48, 0x63, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFFFFFF80000000ULL);

    /* xchg forms */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 1;
    init.gpr[2] = 2;
    {
        const unsigned char code[] = { 0x48, 0x92 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 2);
    CHECK(res.cpu.gpr[2] == 1);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 1;
    init.gpr[1] = 2;
    {
        const unsigned char code[] = { 0x48, 0x87, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 2);
    CHECK(res.cpu.gpr[1] == 1);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xAA;
    init.gpr[1] = 0x55;
    {
        const unsigned char code[] = { 0x86, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0x55);
    CHECK((res.cpu.gpr[1] & 0xFF) == 0xAA);

    /* lea with SIB and RIP-relative */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x20;
    init.gpr[7] = DATA_BASE;
    {
        const unsigned char code[] = { 0x48, 0x8D, 0x44, 0x0F, 0x10 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == DATA_BASE + 0x30);

    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0x48, 0x8D, 0x05, 0x00, 0x00, 0x00, 0x00 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == CODE_BASE + 7);

    reset_mem();
    init_default(&init);
    init.gpr[1] = 0x10;
    init.gpr[7] = DATA_BASE;
    {
        const unsigned char code[] = { 0x67, 0x8D, 0x44, 0x0F, 0x10 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((uint32_t)res.cpu.gpr[0] == (uint32_t)(DATA_BASE + 0x20));
}

static void test_operand_sizes(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* add ax, cx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x111111111111FFFFULL;
    init.gpr[1] = 0x2222222222220001ULL;
    {
        const unsigned char code[] = { 0x66, 0x01, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x1111111111110000ULL);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);

    /* add ax, 0x7F (imm8 sign-extended form) */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xFFFFFFFFFFFF0001ULL;
    {
        const unsigned char code[] = { 0x66, 0x83, 0xC0, 0x7F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFFFFFFFFFF0080ULL);

    /* add al, dh (high byte register) */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x22;
    init.gpr[2] = 0x1200;
    {
        const unsigned char code[] = { 0x00, 0xF0 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0x34);

    /* add bh, al */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x22;
    init.gpr[3] = 0x100;
    {
        const unsigned char code[] = { 0x00, 0xC7 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[3] & 0xFF00) == 0x2300);

    /* mov ah, 0x7F; mov al, 0x11 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x1122334455667788ULL;
    {
        const unsigned char code[] = { 0xB4, 0x7F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x1122334455667F88ULL);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x1122334455667788ULL;
    {
        const unsigned char code[] = { 0xB0, 0x11 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x1122334455667711ULL);

    /* add al, sil (REX low byte register) */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x22;
    init.gpr[6] = 0x11;
    {
        const unsigned char code[] = { 0x40, 0x00, 0xF0 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0x33);

    /* mov al, dil */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0;
    init.gpr[7] = DATA_BASE + 0x55;
    {
        const unsigned char code[] = { 0x40, 0x88, 0xF8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0x55);

    /* inc ax: 0xFFFF -> 0, CF stays 1 */
    reset_mem();
    init_default(&init);
    init.rflags = 0x203;
    init.gpr[0] = 0xFFFFFFFFFFFF0000ULL | 0xFFFFULL;
    {
        const unsigned char code[] = { 0x66, 0xFF, 0xC0 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFFFF) == 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);

    /* dec ax */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x10000;
    {
        const unsigned char code[] = { 0x66, 0xFF, 0xC8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFFFF) == 0xFFFF);

    /* not/neg forms */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xFFFFFFFFFFFF1234ULL;
    {
        const unsigned char code[] = { 0x66, 0xF7, 0xD0 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFFFFFFFFFFEDCBULL);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x01;
    {
        const unsigned char code[] = { 0xF6, 0xD8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0xFF);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);
    CHECK((res.cpu.rflags & FLAG_SF) != 0);
    CHECK((res.cpu.rflags & FLAG_OF) == 0);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x80;
    {
        const unsigned char code[] = { 0xF6, 0xD8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFF) == 0x80);
    CHECK((res.cpu.rflags & FLAG_OF) != 0);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);

    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xD0 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFFFFFFFFFFFFFFULL);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0;
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xD8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);
    CHECK((res.cpu.rflags & FLAG_ZF) != 0);

    /* 16-bit and 8-bit memory moves, including AH */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x1122334455667788ULL;
    {
        const unsigned char code[] = { 0x66, 0x89, 0x07, 0x66, 0x8B, 0x1F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0] == 0x88);
    CHECK(g_mem.data[1] == 0x77);
    CHECK(res.cpu.gpr[3] == 0x7788ULL);

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xAA; /* ah = 0 */
    init.gpr[0] = 0xAA00ULL;
    {
        const unsigned char code[] = { 0x88, 0x27, 0x8A, 0x1F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0] == 0xAA);
    CHECK(res.cpu.gpr[3] == 0xAA); /* mov bl,[rdi] */

    reset_mem();
    init_default(&init);
    init.gpr[0] = 0xAA00ULL;
    {
        const unsigned char code[] = { 0x88, 0x27, 0x8A, 0x27 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[0] == 0xAA);
    CHECK((res.cpu.gpr[0] & 0xFF00ULL) == 0xAA00ULL);
}

static void test_mul_div(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* mul rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 6;
    init.gpr[1] = 7;
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xE1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK(res.cpu.gpr[2] == 0);
    CHECK((res.cpu.rflags & FLAG_CF) == 0);
    CHECK((res.cpu.rflags & FLAG_OF) == 0);

    /* mul overflow */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 0x8000000000000000ULL;
    init.gpr[1] = 2;
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xE1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0);
    CHECK(res.cpu.gpr[2] == 1);
    CHECK((res.cpu.rflags & FLAG_CF) != 0);
    CHECK((res.cpu.rflags & FLAG_OF) != 0);

    /* imul rcx: -3 * 5 = -15 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = (uint64_t)(int64_t)-3;
    init.gpr[1] = 5;
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xE9 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == (uint64_t)(int64_t)-15);
    CHECK(res.cpu.gpr[2] == 0xFFFFFFFFFFFFFFFFULL);

    /* imul rax, rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 7;
    init.gpr[1] = (uint64_t)(int64_t)-6;
    {
        const unsigned char code[] = { 0x48, 0x0F, 0xAF, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == (uint64_t)(int64_t)-42);

    /* imul rax, rcx, 5 */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 9;
    {
        const unsigned char code[] = { 0x48, 0x6B, 0xC1, 0x05 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 45);

    /* imul rax, rcx, 0x1234 */
    reset_mem();
    init_default(&init);
    init.gpr[1] = 2;
    {
        const unsigned char code[] = { 0x48, 0x69, 0xC1, 0x34, 0x12, 0x00, 0x00 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x2468);

    /* imul eax, ecx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 11;
    init.gpr[1] = 12;
    {
        const unsigned char code[] = { 0x0F, 0xAF, 0xC1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 132);

    /* div rcx */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 100;
    init.gpr[2] = 0;
    init.gpr[1] = 7;
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xF1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 14);
    CHECK(res.cpu.gpr[2] == 2);

    /* idiv rcx: -100 / 7 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = (uint64_t)(int64_t)-100;
    init.gpr[2] = 0xFFFFFFFFFFFFFFFFULL;
    init.gpr[1] = 7;
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xF9 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == (uint64_t)(int64_t)-14);
    CHECK(res.cpu.gpr[2] == (uint64_t)(int64_t)-2);

    /* div cl: ax=100 / 7 -> al=14, ah=2 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 100;
    init.gpr[1] = 7;
    {
        const unsigned char code[] = { 0xF6, 0xF1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFFFF) == 0x020E);

    /* mul cl: 10 * 20 = 200 */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 10;
    init.gpr[1] = 20;
    {
        const unsigned char code[] = { 0xF6, 0xE1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK((res.cpu.gpr[0] & 0xFFFF) == 200);

    /* div by zero: #DE */
    reset_mem();
    init_default(&init);
    init.gpr[0] = 100;
    init.gpr[1] = 0;
    {
        const unsigned char code[] = { 0x48, 0xF7, 0xF1 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_DIVIDE_ERROR);
}

static void test_sse_misc(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* stmxcsr [rdi] / ldmxcsr [rdi] */
    reset_mem();
    init_default(&init);
    {
        uint32_t mxcsr = 0x1F80;
        memcpy(g_mem.data, &mxcsr, 4);
    }
    {
        const unsigned char code[] = { 0x0F, 0xAE, 0x1F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.executed == 1);

    reset_mem();
    init_default(&init);
    {
        uint32_t mxcsr = 0x1F80;
        memcpy(g_mem.data, &mxcsr, 4);
    }
    {
        const unsigned char code[] = { 0x0F, 0xAE, 0x17 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);

    /* fences, lfence, mfence, sfence, pause */
    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0x0F, 0xAE, 0xE8, 0x0F, 0xAE, 0xF0, 0x0F, 0xAE, 0xF8 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.executed == 3);

    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0xF3, 0x90 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.executed == 1);

    /* prefetch variants and clflush */
    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = {
            0x0F, 0x18, 0x07,
            0x0F, 0x18, 0x0F,
            0x0F, 0x18, 0x17,
            0x0F, 0x18, 0x1F,
            0x0F, 0xAE, 0x3F
        };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.executed == 5);

    /* nop forms */
    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = {
            0x90,
            0x66, 0x90,
            0x0F, 0x1F, 0x00,
            0x0F, 0x1F, 0x40, 0x00,
            0x0F, 0x1F, 0x44, 0x00, 0x00,
            0x2E, 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00,
            0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00
        };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.executed == 8);
}

typedef struct step_capture
{
    int count;
    int first_len;
    int second_len;
    uint64_t first_rip;
    uint64_t second_rip;
} step_capture;

static void step_fn(void* user, uint64_t rip, const uint8_t* bytes, uint8_t length, uint32_t type)
{
    step_capture* ctx = (step_capture*)user;
    (void)bytes;
    (void)type;
    if (ctx->count == 0)
    {
        ctx->first_len = length;
        ctx->first_rip = rip;
    }
    else if (ctx->count == 1)
    {
        ctx->second_len = length;
        ctx->second_rip = rip;
    }
    ctx->count++;
}

static void exception_fn(void* user, int vector, uint64_t error_code, uint64_t saved_rip, int has_error_code)
{
    exception_hook_ctx* ctx = (exception_hook_ctx*)user;
    ctx->calls++;
    ctx->vector = vector;
    ctx->error_code = error_code;
    ctx->saved_rip = saved_rip;
    ctx->has_error_code = has_error_code;
}

static void test_memory_edges(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* unaligned qword store and load */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + 1;
    init.gpr[0] = 0x1122334455667788ULL;
    {
        const unsigned char code[] = { 0x48, 0x89, 0x07, 0x48, 0x8B, 0x1F };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(g_mem.data[1] == 0x88);
    CHECK(g_mem.data[8] == 0x11);
    CHECK(res.cpu.gpr[3] == 0x1122334455667788ULL);
    CHECK(g_mem.reads > 0);
    CHECK(g_mem.writes > 0);

    /* access ending exactly at the region end works */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + DATA_SIZE - 8;
    memcpy(g_mem.data + DATA_SIZE - 8, "\xAA\xBB\xCC\xDD\xEE\xFF\x11\x22", 8);
    {
        const unsigned char code[] = { 0x48, 0x8B, 0x07 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x2211FFEEDDCCBBAAULL);

    /* read crossing the end -> #PF code 4 */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + DATA_SIZE - 4;
    {
        const unsigned char code[] = { 0x48, 0x8B, 0x07 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 4);
    CHECK(res.fault_address == DATA_BASE + DATA_SIZE - 4);
    CHECK(res.fault_is_write == 0);
    CHECK(res.executed == 0);

    /* write crossing the end -> #PF code 6 */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + DATA_SIZE - 4;
    {
        const unsigned char code[] = { 0x48, 0x89, 0x07 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 6);
    CHECK(res.fault_address == DATA_BASE + DATA_SIZE - 4);
    CHECK(res.fault_is_write == 1);

    /* read below the region -> #PF code 4 */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE - 8;
    {
        const unsigned char code[] = { 0x48, 0x8B, 0x07 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 4);
    CHECK(res.fault_address == DATA_BASE - 8);
    CHECK(res.fault_is_write == 0);

    /* write below the region -> #PF code 6 */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE - 8;
    {
        const unsigned char code[] = { 0x48, 0x89, 0x07 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 6);
    CHECK(res.fault_is_write == 1);

    /* push crossing the stack end -> #PF code 6 */
    reset_mem();
    init_default(&init);
    init.gpr[4] = STACK_BASE + STACK_SIZE + 4;
    {
        const unsigned char code[] = { 0x50 };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 6);
    CHECK(res.fault_address == STACK_BASE + STACK_SIZE - 4);
    CHECK(res.fault_is_write == 1);

    /* fetch at the last code byte: the 15-byte fetch crosses the end */
    reset_mem();
    init_default(&init);
    g_mem.code[CODE_SIZE - 1] = 0x90;
    init.rip = CODE_BASE + CODE_SIZE - 1;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + CODE_SIZE, 10);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 4);
    CHECK(res.fault_address == CODE_BASE + CODE_SIZE - 1);
    CHECK(res.fault_is_write == 0);
    CHECK(res.executed == 0);

    /* fetch at the exact end address: stop before executing */
    reset_mem();
    init_default(&init);
    init.rip = CODE_BASE + CODE_SIZE;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + CODE_SIZE, 10);
    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 0);

    /* exception hook on #PF */
    reset_mem();
    init_default(&init);
    init.gpr[7] = DATA_BASE + DATA_SIZE - 4;
    {
        exception_hook_ctx hook;
        const unsigned char code[] = { 0x48, 0x8B, 0x07 };
        memset(&hook, 0, sizeof(hook));
        memset(g_mem.code, 0, CODE_SIZE);
        memcpy(g_mem.code, code, sizeof(code));
        res = cpuemu_run_memory_ex(read_fn, write_fn, NULL, exception_fn, &hook, &init, CODE_BASE + 3, 100);
        CHECK(res.ok == 0);
        CHECK(res.reason == CPUEMU_STOP_MEMORY);
        CHECK(hook.calls == 1);
        CHECK(hook.vector == CPUEMU_EXCEPTION_PAGE_FAULT);
        CHECK(hook.error_code == 4);
        CHECK(hook.saved_rip == CODE_BASE);
        CHECK(hook.has_error_code == 1);
    }

    /* #UD on ud2 */
    reset_mem();
    init_default(&init);
    {
        const unsigned char code[] = { 0x0F, 0x0B };
        res = run_prog(code, sizeof(code), &init);
    }
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_INVALID_OPCODE);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);

    /* step hook: lengths and rips */
    reset_mem();
    init_default(&init);
    {
        step_capture cap;
        const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x90 };
        memset(&cap, 0, sizeof(cap));
        memset(g_mem.code, 0, CODE_SIZE);
        memcpy(g_mem.code, code, sizeof(code));
        res = cpuemu_run_memory(read_fn, write_fn, step_fn, &cap, &init, CODE_BASE + sizeof(code), 100);
        CHECK(res.ok == 1);
        CHECK(res.executed == 2);
        CHECK(cap.count == 2);
        CHECK(cap.first_len == 5);
        CHECK(cap.second_len == 1);
        CHECK(cap.first_rip == CODE_BASE);
        CHECK(cap.second_rip == CODE_BASE + 5);
    }

    /* step() in place */
    reset_mem();
    init_default(&init);
    {
        cpuemu_cpu_state state;
        const unsigned char code[] = { 0x90, 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x90 };
        memset(g_mem.code, 0, CODE_SIZE);
        memcpy(g_mem.code, code, sizeof(code));
        state = init;
        res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 2);
        CHECK(res.ok == 0);
        CHECK(res.reason == CPUEMU_STOP_BUDGET);
        CHECK(res.executed == 2);
        CHECK(state.rip == CODE_BASE + 6);
        CHECK(state.gpr[0] == 42);
        CHECK(res.cpu.rip == CODE_BASE + 6);
        res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 0);
        CHECK(res.executed == 0);
        CHECK(state.rip == CODE_BASE + 6);
    }

    /* run_code / run_code_ex basics */
    {
        const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
        cpuemu_run_result r = cpuemu_run_code(code, sizeof(code), 0, 100, 0, 0, 0, 0);
        CHECK(r.ok == 1);
        CHECK(r.rax == 42);
        CHECK(r.executed == 2);
        CHECK(r.exception_vector == CPUEMU_EXCEPTION_NONE);
        r = cpuemu_run_code_ex(code, sizeof(code), 0, 100, 0, 0, 0, 0, CPUEMU_MODE_X32);
        CHECK(r.ok == 1);
        CHECK(r.rax == 42);
    }
}

static void test_flat_memory_extra(void)
{
    static unsigned char region[0x1000];
    cpuemu_memory mem;
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    const uint64_t base = 0x40000000ULL;

    memset(region, 0, sizeof(region));
    mem.data = region;
    mem.base = base;
    mem.size = sizeof(region);
    mem.writable = 1;

    memset(&init, 0, sizeof(init));
    init.rip = base;
    init.rflags = 0x202;
    init.gpr[4] = base + 0x800;

    /* unaligned store + load inside the flat region */
    {
        const unsigned char code[] = {
            0x48, 0xBB, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
            0x48, 0x89, 0x5E, 0x01,
            0x48, 0x8B, 0x46, 0x01
        };
        memcpy(region, code, sizeof(code));
        init.gpr[6] = base + 0x100;
        res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, base + sizeof(code), 100);
        CHECK(res.ok == 1);
        CHECK(res.executed == 3);
        CHECK(res.cpu.gpr[0] == 0x1122334455667788ULL);
        CHECK(region[0x101] == 0x88);
        CHECK(region[0x108] == 0x11);
    }

    /* read crossing the end of the flat region -> #PF code 4 */
    memset(region, 0, sizeof(region));
    {
        const unsigned char code[] = { 0x48, 0x8B, 0x06 };
        memcpy(region, code, sizeof(code));
        init.rip = base;
        init.gpr[6] = base + sizeof(region) - 4;
        res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, base + sizeof(code), 100);
        CHECK(res.ok == 0);
        CHECK(res.reason == CPUEMU_STOP_MEMORY);
        CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
        CHECK(res.exception_error_code == 4);
        CHECK(res.fault_address == base + sizeof(region) - 4);
        CHECK(res.fault_is_write == 0);
    }

    /* write crossing the end -> #PF code 6 */
    memset(region, 0, sizeof(region));
    {
        const unsigned char code[] = { 0x48, 0x89, 0x06 };
        memcpy(region, code, sizeof(code));
        init.rip = base;
        init.gpr[6] = base + sizeof(region) - 4;
        res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, base + sizeof(code), 100);
        CHECK(res.ok == 0);
        CHECK(res.reason == CPUEMU_STOP_MEMORY);
        CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
        CHECK(res.exception_error_code == 6);
        CHECK(res.fault_address == base + sizeof(region) - 4);
        CHECK(res.fault_is_write == 1);
    }

    /* access below the base -> #PF code 4 */
    memset(region, 0, sizeof(region));
    {
        const unsigned char code[] = { 0x48, 0x8B, 0x06 };
        memcpy(region, code, sizeof(code));
        init.rip = base;
        init.gpr[6] = base - 8;
        res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, base + sizeof(code), 100);
        CHECK(res.ok == 0);
        CHECK(res.reason == CPUEMU_STOP_MEMORY);
        CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
        CHECK(res.exception_error_code == 4);
        CHECK(res.fault_address == base - 8);
    }

    /* fetch near the end of the region crosses it -> #PF code 4 */
    memset(region, 0, sizeof(region));
    {
        const unsigned char code[] = { 0x90 };
        memcpy(region + sizeof(region) - 1, code, sizeof(code));
        init.rip = base + sizeof(region) - 1;
        res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, base + sizeof(region), 100);
        CHECK(res.ok == 0);
        CHECK(res.reason == CPUEMU_STOP_MEMORY);
        CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
        CHECK(res.exception_error_code == 4);
        CHECK(res.fault_address == base + sizeof(region) - 1);
        CHECK(res.executed == 0);
    }

    /* flat_ex exception hook + read-only region write fault */
    memset(region, 0, sizeof(region));
    {
        exception_hook_ctx hook;
        const unsigned char code[] = { 0x48, 0x89, 0x06 };
        memcpy(region, code, sizeof(code));
        memset(&hook, 0, sizeof(hook));
        init.rip = base;
        init.gpr[6] = base + 0x100;
        mem.writable = 0;
        res = cpuemu_run_memory_flat_ex(&mem, NULL, exception_fn, &hook, &init, base + sizeof(code), 100);
        CHECK(res.ok == 0);
        CHECK(res.reason == CPUEMU_STOP_MEMORY);
        CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
        CHECK(res.exception_error_code == 6);
        CHECK(hook.calls == 1);
        CHECK(hook.vector == CPUEMU_EXCEPTION_PAGE_FAULT);
        CHECK(hook.error_code == 6);
        CHECK(hook.saved_rip == base);
        CHECK(hook.has_error_code == 1);
        mem.writable = 1;
    }

    /* XMM/YMM state survives flat run; step hook works */
    memset(region, 0, sizeof(region));
    {
        step_capture cap;
        const unsigned char code[] = { 0x0F, 0x28, 0xC8 }; /* movaps xmm1,xmm0 */
        memcpy(region, code, sizeof(code));
        memset(&init, 0, sizeof(init));
        memset(&cap, 0, sizeof(cap));
        init.rip = base;
        init.rflags = 0x202;
        init.xmm[0][0] = 0x11;
        init.xmm[0][15] = 0x22;
        init.ymm_hi[0][0] = 0x33;
        res = cpuemu_run_memory_flat(&mem, step_fn, &cap, &init, base + sizeof(code), 100);
        CHECK(res.ok == 1);
        CHECK(res.executed == 1);
        CHECK(res.cpu.xmm[1][0] == 0x11);
        CHECK(res.cpu.xmm[1][15] == 0x22);
        CHECK(res.cpu.ymm_hi[0][0] == 0x33);
        CHECK(cap.count == 1);
        CHECK(cap.first_len == 3);
    }
}

int main(void)
{
    test_bt_ops();
    test_bit_scan_count();
    test_xadd_cmpxchg();
    test_shld_shrd();
    test_crc32();
    test_setcc_cmovcc();
    test_strings();
    test_loop_and_branches();
    test_flags_lahf_pushf();
    test_stack_and_control();
    test_operand_sizes();
    test_mul_div();
    test_sse_misc();
    test_memory_edges();
    test_flat_memory_extra();

    printf("%d/%d feature checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
