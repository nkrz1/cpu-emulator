/* Dedicated exception test suite for cpuemu (x64 and x32). */

#include "cpuemu.h"
#include <stdio.h>
#include <string.h>

#define CODE_BASE  0x10000000ULL
#define CODE_SIZE  0x1000
#define STACK_BASE 0x20000000ULL
#define STACK_SIZE 0x10000

typedef struct mem_ctx
{
    unsigned char code[CODE_SIZE];
    unsigned char stack[STACK_SIZE];
    unsigned char low[0x10000];
    int deny_writes;
    uint64_t deny_write_addr;
    uint64_t deny_write_size;
    int deny_low_write_only;
} mem_ctx;

static int failures = 0;
static int checks = 0;
static mem_ctx g_mem;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bool read_fn(void* user, uint64_t address, void* buffer, size_t length)
{
    (void)user;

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

    if (address < sizeof(g_mem.low) && address + length <= sizeof(g_mem.low))
    {
        memcpy(buffer, g_mem.low + (size_t)address, length);
        return true;
    }

    return false;
}

static bool write_fn(void* user, uint64_t address, const void* buffer, size_t length)
{
    (void)user;

    if (g_mem.deny_writes)
    {
        return false;
    }

    if (g_mem.deny_write_size != 0 &&
        address < g_mem.deny_write_addr + g_mem.deny_write_size &&
        address + length > g_mem.deny_write_addr)
    {
        return false;
    }

    if (address >= STACK_BASE && address + length <= STACK_BASE + STACK_SIZE)
    {
        memcpy(g_mem.stack + (size_t)(address - STACK_BASE), buffer, length);
        return true;
    }

    if (address < sizeof(g_mem.low) && address + length <= sizeof(g_mem.low))
    {
        memcpy(g_mem.low + (size_t)address, buffer, length);
        return true;
    }

    return false;
}

static void init_state(cpuemu_cpu_state* state)
{
    memset(state, 0, sizeof(*state));
    state->rip = CODE_BASE;
    state->rflags = 0x202;
    state->gpr[4] = STACK_BASE + STACK_SIZE / 2;
}

static void reset_ctx(const unsigned char* code, size_t length)
{
    memset(&g_mem, 0, sizeof(g_mem));
    if (length > 0)
    {
        memcpy(g_mem.code, code, length);
    }
}

static uint64_t read_u64(uint64_t address)
{
    uint64_t value = 0;
    read_fn(NULL, address, &value, 8);
    return value;
}

static uint32_t read_u32(uint64_t address)
{
    uint32_t value = 0;
    read_fn(NULL, address, &value, 4);
    return value;
}

static void test_normal_run_has_no_exception(void)
{
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK(res.cpu.exception_handler == 0);
}

/* #DE: divide error, vector 0, saved RIP = faulting instruction, no error code. */

static void test_de_x64_zero(void)
{
    /* mov rax,42; mov rcx,0; div rcx; ret */
    const unsigned char code[] = {
        0x48, 0xC7, 0xC0, 0x2A, 0x00, 0x00, 0x00,
        0x48, 0xC7, 0xC1, 0x00, 0x00, 0x00, 0x00,
        0x48, 0xF7, 0xF1,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 17, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_DIVIDE_ERROR);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 2);
    CHECK(res.cpu.rip == CODE_BASE + 14);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK(res.cpu.gpr[1] == 0);
    CHECK(res.cpu.rflags == 0x202);
}

static void test_de_x32_zero(void)
{
    /* mov eax,42; mov ecx,0; div ecx; ret */
    const unsigned char code[] = {
        0xB8, 0x2A, 0x00, 0x00, 0x00,
        0xB9, 0x00, 0x00, 0x00, 0x00,
        0xF7, 0xF1,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 12, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 2);
    CHECK(res.cpu.rip == CODE_BASE + 10);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK(res.cpu.rflags == 0x202);
}

static void test_de_byte_word_zero(void)
{
    /* mov cl,0; div cl; ret */
    const unsigned char code8[] = { 0xB1, 0x00, 0xF6, 0xF1, 0xC3 };
    /* mov cx,0; div cx; ret */
    const unsigned char code16[] = { 0x66, 0xB9, 0x00, 0x00, 0x66, 0xF7, 0xF1, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code8, sizeof(code8));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 4, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 2);

    reset_ctx(code16, sizeof(code16));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 7, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 4);
}

static void test_de_u64_overflow(void)
{
    /* mov rax,0; mov rdx,1; mov rcx,1; div rcx; ret */
    const unsigned char code[] = {
        0x48, 0xC7, 0xC0, 0x00, 0x00, 0x00, 0x00,
        0x48, 0xC7, 0xC2, 0x01, 0x00, 0x00, 0x00,
        0x48, 0xC7, 0xC1, 0x01, 0x00, 0x00, 0x00,
        0x48, 0xF7, 0xF1,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 24, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 3);
    CHECK(res.cpu.rip == CODE_BASE + 21);
    CHECK(res.cpu.gpr[0] == 0);
    CHECK(res.cpu.gpr[2] == 1);
}

static void test_de_u32_overflow_x32(void)
{
    /* mov eax,0; mov edx,1; mov ecx,1; div ecx; ret */
    const unsigned char code[] = {
        0xB8, 0x00, 0x00, 0x00, 0x00,
        0xBA, 0x01, 0x00, 0x00, 0x00,
        0xB9, 0x01, 0x00, 0x00, 0x00,
        0xF7, 0xF1,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 17, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 3);
    CHECK(res.cpu.rip == CODE_BASE + 15);
    CHECK(res.cpu.gpr[0] == 0);
    CHECK(res.cpu.gpr[2] == 1);
}

static void test_de_idiv64_overflow(void)
{
    /* mov rax,INT64_MIN; mov rcx,-1; cqo; idiv rcx; ret */
    const unsigned char code[] = {
        0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
        0x48, 0xC7, 0xC1, 0xFF, 0xFF, 0xFF, 0xFF,
        0x48, 0x99,
        0x48, 0xF7, 0xF9,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 22, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 3);
    CHECK(res.cpu.rip == CODE_BASE + 19);
    CHECK(res.cpu.gpr[0] == 0x8000000000000000ULL);
    CHECK(res.cpu.gpr[2] == 0xFFFFFFFFFFFFFFFFULL);
}

static void test_de_idiv32_overflow_x32(void)
{
    /* mov eax,0x80000000; cdq; mov ecx,-1; idiv ecx; ret */
    const unsigned char code[] = {
        0xB8, 0x00, 0x00, 0x00, 0x80,
        0x99,
        0xB9, 0xFF, 0xFF, 0xFF, 0xFF,
        0xF7, 0xF9,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 13, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 3);
    CHECK(res.cpu.rip == CODE_BASE + 11);
    CHECK(res.cpu.gpr[0] == 0x80000000ULL);
}

/* #BP: int3, vector 3, saved RIP after the instruction, no error code. */

static void test_bp_x64(void)
{
    /* mov eax,42; int3; ret */
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xCC, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_BREAKPOINT);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 6);
    CHECK(res.cpu.gpr[0] == 42);
}

static void test_bp_x32(void)
{
    /* mov eax,1; int3; ret */
    const unsigned char code[] = { 0xB8, 0x01, 0x00, 0x00, 0x00, 0xCC, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 3);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 6);
    CHECK(res.cpu.gpr[0] == 1);
}

/* #UD: invalid opcode, vector 6, saved RIP at the instruction, no error code. */

static void test_ud2_x64(void)
{
    const unsigned char code[] = { 0x0F, 0x0B, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_INVALID_OPCODE);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_ud2_x32(void)
{
    const unsigned char code[] = { 0x0F, 0x0B, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 6);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_ud_after_mov(void)
{
    /* mov eax,1; ud2 */
    const unsigned char code[] = { 0xB8, 0x01, 0x00, 0x00, 0x00, 0x0F, 0x0B };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 7, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 6);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 5);
    CHECK(res.cpu.gpr[0] == 1);
}

static void test_invalid_opcode_x64(void)
{
    /* 0x82 is an invalid opcode in 64-bit mode; mov al,10 first */
    const unsigned char code[] = { 0xB0, 0x0A, 0x82, 0xC0, 0x05, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_INVALID_OPCODE);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 2);
    CHECK(res.cpu.gpr[0] == 0x0A);
}

/* int n: vector n, saved RIP after the instruction, no error code. */

static void test_int_n_x64(void)
{
    const unsigned char code[] = { 0xCD, 0x80, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0x80);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE + 2);
}

static void test_int_n_x32(void)
{
    const unsigned char code[] = { 0xCD, 0x2E, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0x2E);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE + 2);
}

/* #GP: hlt, vector 13, error code 0, saved RIP at the instruction. */

static void test_gp_hlt_x64(void)
{
    const unsigned char code[] = { 0xF4, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_GENERAL_PROTECTION);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_gp_hlt_x32(void)
{
    const unsigned char code[] = { 0xF4, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 13);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

/* #PF: refused memory access, vector 14, reason stays CPUEMU_STOP_MEMORY. */

static void test_pf_write(void)
{
    /* mov [rsp-8],rax with all writes refused */
    const unsigned char code[] = { 0x48, 0x89, 0x44, 0x24, 0xF8, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    g_mem.deny_writes = 1;
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.fault_is_write == 1);
    CHECK(res.fault_address == init.gpr[4] - 8);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 6);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_pf_read(void)
{
    /* mov rax,[rax]; ret with an address that read_fn refuses */
    const unsigned char code[] = { 0x48, 0x8B, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.gpr[0] = 0x12345678ULL;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.fault_is_write == 0);
    CHECK(res.fault_address == 0x12345678ULL);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 4);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_pf_fetch(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(NULL, 0);
    init_state(&init);
    init.rip = 0x30000000ULL;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 10);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.fault_is_write == 0);
    CHECK(res.fault_address == 0x30000000ULL);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 4);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == 0x30000000ULL);
}

/* Exception delivery: handler pushes rflags, saved rip, error code (if any). */

static void test_handler_x64_de(void)
{
    /* mov ecx,0; div ecx; ret; handler: mov eax,99 */
    const unsigned char code[] = {
        0xB9, 0x00, 0x00, 0x00, 0x00,
        0xF7, 0xF1,
        0xC3,
        0xB8, 0x63, 0x00, 0x00, 0x00
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.exception_handler = CODE_BASE + 8;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 13, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.rip == CODE_BASE + 13);
    CHECK(res.cpu.gpr[4] == base - 16);
    CHECK(read_u64(base - 8) == 0x202);
    CHECK(read_u64(base - 16) == CODE_BASE + 5);
}

static void test_handler_x32_de(void)
{
    /* mov ecx,0; div ecx; ret; handler at +7: mov eax,99 */
    const unsigned char code[] = {
        0xB9, 0x00, 0x00, 0x00, 0x00,
        0xF7, 0xF1,
        0xB8, 0x63, 0x00, 0x00, 0x00,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.exception_handler = CODE_BASE + 7;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 12, 100);

    CHECK(res.ok == 1);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.rip == CODE_BASE + 12);
    CHECK(res.cpu.gpr[4] == base - 8);
    CHECK(read_u32(base - 4) == 0x202);
    CHECK(read_u32(base - 8) == (uint32_t)(CODE_BASE + 5));
}

static void test_handler_x64_gp_error_code(void)
{
    /* hlt; ret; handler: nop */
    const unsigned char code[] = { 0xF4, 0xC3, 0x90 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.exception_handler = CODE_BASE + 2;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(res.cpu.rip == CODE_BASE + 3);
    CHECK(res.cpu.gpr[4] == base - 24);
    CHECK(read_u64(base - 8) == 0x202);
    CHECK(read_u64(base - 16) == CODE_BASE);
    CHECK(read_u64(base - 24) == 0);
}

static void test_handler_x64_pf_write_error_code(void)
{
    /* mov rax,0x40000000; mov [rax],rbx; handler: mov eax,99 */
    const unsigned char code[] = {
        0x48, 0xB8, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00,
        0x48, 0x89, 0x18,
        0xB8, 0x63, 0x00, 0x00, 0x00
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    g_mem.deny_write_addr = 0x40000000ULL;
    g_mem.deny_write_size = 8;
    init_state(&init);
    init.exception_handler = CODE_BASE + 13;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 18, 100);

    CHECK(res.ok == 1);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.rip == CODE_BASE + 18);
    CHECK(res.cpu.gpr[4] == base - 24);
    CHECK(read_u64(base - 8) == 0x202);
    CHECK(read_u64(base - 16) == CODE_BASE + 10);
    CHECK(read_u64(base - 24) == 6);
}

/* cli/sti are privileged: #GP(0), vector 13, error code 0, saved rip at instruction. */

static void test_gp_cli_x64(void)
{
    const unsigned char code[] = { 0xFA, 0xFB, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_GENERAL_PROTECTION);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
    CHECK((res.cpu.rflags & 0x200) != 0);
}

static void test_gp_sti_x32(void)
{
    const unsigned char code[] = { 0xFB, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.rflags = 0x2;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 13);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
    CHECK((res.cpu.rflags & 0x200) == 0);
}

static void test_handler_x64_cli_error_code(void)
{
    /* cli; ret; handler: nop; #GP pushes an error code (0) */
    const unsigned char code[] = { 0xFA, 0xC3, 0x90 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.exception_handler = CODE_BASE + 2;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[4] == base - 24);
    CHECK(read_u64(base - 8) == 0x202);
    CHECK(read_u64(base - 16) == CODE_BASE);
    CHECK(read_u64(base - 24) == 0);
}

/* INTO (0xCE): #OF (vector 4, no error code) as a trap when OF=1. */

static void test_of_into_not_taken_x64(void)
{
    /* into; mov eax,42; ret */
    const unsigned char code[] = { 0xCE, 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 42);
}

static void test_of_into_x64(void)
{
    /* into; mov eax,42; ret with OF=1 */
    const unsigned char code[] = { 0xCE, 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.rflags = 0x202 | 0x800;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_OVERFLOW);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE + 1);
    CHECK(res.cpu.gpr[0] == 0);
}

static void test_of_into_x32(void)
{
    const unsigned char code[] = { 0xCE, 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.rflags = 0x202 | 0x800;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 4);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE + 1);
}

static void test_handler_x64_of_into(void)
{
    /* into; handler at +1: mov eax,99 */
    const unsigned char code[] = { 0xCE, 0xB8, 0x63, 0x00, 0x00, 0x00 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.rflags = 0x202 | 0x800;
    init.exception_handler = CODE_BASE + 1;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 1);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.gpr[4] == base - 16);
    CHECK(read_u64(base - 8) == (0x202ULL | 0x800ULL));
    CHECK(read_u64(base - 16) == CODE_BASE + 1);
}

/* cpuemu_run_code / cpuemu_run_code_ex report exceptions without a handler. */

static void test_run_code_exceptions(void)
{
    /* mov ecx,0; div ecx; ret */
    const unsigned char code_div[] = { 0xB9, 0x00, 0x00, 0x00, 0x00, 0xF7, 0xF1, 0xC3 };
    /* int3; ret */
    const unsigned char code_int3[] = { 0xCC, 0xC3 };
    /* ud2; ret */
    const unsigned char code_ud2[] = { 0x0F, 0x0B, 0xC3 };
    /* hlt; ret */
    const unsigned char code_hlt[] = { 0xF4, 0xC3 };
    cpuemu_run_result r;

    r = cpuemu_run_code_ex(code_div, sizeof(code_div), 0, 100, 0, 0, 0, 0, CPUEMU_MODE_X32);
    CHECK(r.ok == 0);
    CHECK(r.rip == 0x10000005ULL);
    CHECK(r.exception_vector == 0);
    CHECK(r.exception_error_code == 0);
    CHECK(r.executed == 1);

    r = cpuemu_run_code_ex(code_int3, sizeof(code_int3), 0, 100, 0, 0, 0, 0, CPUEMU_MODE_X32);
    CHECK(r.ok == 0);
    CHECK(r.rip == 0x10000001ULL);
    CHECK(r.exception_vector == 3);
    CHECK(r.exception_error_code == 0);
    CHECK(r.executed == 0);

    r = cpuemu_run_code_ex(code_ud2, sizeof(code_ud2), 0, 100, 0, 0, 0, 0, CPUEMU_MODE_X64);
    CHECK(r.ok == 0);
    CHECK(r.rip == 0x10000000ULL);
    CHECK(r.exception_vector == 6);
    CHECK(r.exception_error_code == 0);
    CHECK(r.executed == 0);

    r = cpuemu_run_code(code_hlt, sizeof(code_hlt), 0, 100, 0, 0, 0, 0);
    CHECK(r.ok == 0);
    CHECK(r.rip == 0x10000000ULL);
    CHECK(r.exception_vector == 13);
    CHECK(r.exception_error_code == 0);
    CHECK(r.executed == 0);
}

/* IN/OUT (0xE4-0xE7, 0xEC-0xEF): #GP(0, error code 0), saved RIP at instruction. */

static void test_gp_in_x64(void)
{
    /* in al,0x60; ret */
    const unsigned char code[] = { 0xE4, 0x60, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_GENERAL_PROTECTION);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
    CHECK(res.cpu.gpr[0] == 0);
}

static void test_gp_out_x64(void)
{
    /* out dx,al; ret */
    const unsigned char code[] = { 0xEE, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 13);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_gp_in_x32(void)
{
    /* in eax,dx; ret */
    const unsigned char code[] = { 0xED, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 13);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_gp_out_x32(void)
{
    /* out 0x80,al; ret */
    const unsigned char code[] = { 0xE6, 0x80, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 13);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_handler_x64_in_error_code(void)
{
    /* in eax,0x64 (2 bytes); handler at +2: nop; #GP pushes an error code 0 */
    const unsigned char code[] = { 0xE5, 0x64, 0x90 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.exception_handler = CODE_BASE + 2;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[4] == base - 24);
    CHECK(read_u64(base - 8) == 0x202);
    CHECK(read_u64(base - 16) == CODE_BASE);
    CHECK(read_u64(base - 24) == 0);
}

/* Trap flag (TF): #DB (vector 1, no error code) after the instruction. */

static void test_db_tf_report_x64(void)
{
    /* mov eax,42; nop; ret with TF=1 */
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x90, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.rflags = 0x202 | 0x100;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_DEBUG);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 5);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK((res.cpu.rflags & 0x100) != 0);
}

static void test_db_tf_report_x32(void)
{
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x90, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.rflags = 0x202 | 0x100;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 1);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 5);
    CHECK(res.cpu.gpr[0] == 42);
}

static void test_db_tf_handler_x64(void)
{
    /* mov eax,42 (0..4); nop (5); mov eax,99 (6..10); ret with TF=1; handler at +6 */
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x90, 0xB8, 0x63, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.rflags = 0x202 | 0x100;
    init.exception_handler = CODE_BASE + 6;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 11, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.gpr[4] == base - 16);
    CHECK(res.cpu.rip == CODE_BASE + 11);
    CHECK(read_u64(base - 8) == (0x202ULL | 0x100ULL));
    CHECK(read_u64(base - 16) == CODE_BASE + 5);
    CHECK((res.cpu.rflags & 0x100) == 0);
}

static void test_db_tf_handler_x32(void)
{
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x90, 0xB8, 0x63, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t base;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.rflags = 0x202 | 0x100;
    init.exception_handler = CODE_BASE + 6;
    base = init.gpr[4];

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 11, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.gpr[4] == base - 8);
    CHECK(read_u32(base - 4) == (0x202U | 0x100U));
    CHECK(read_u32(base - 8) == (uint32_t)(CODE_BASE + 5));
    CHECK((res.cpu.rflags & 0x100) == 0);
}

int main(void)
{
    test_normal_run_has_no_exception();
    test_de_x64_zero();
    test_de_x32_zero();
    test_de_byte_word_zero();
    test_de_u64_overflow();
    test_de_u32_overflow_x32();
    test_de_idiv64_overflow();
    test_de_idiv32_overflow_x32();
    test_bp_x64();
    test_bp_x32();
    test_ud2_x64();
    test_ud2_x32();
    test_ud_after_mov();
    test_invalid_opcode_x64();
    test_int_n_x64();
    test_int_n_x32();
    test_gp_hlt_x64();
    test_gp_hlt_x32();
    test_pf_write();
    test_pf_read();
    test_pf_fetch();
    test_handler_x64_de();
    test_handler_x32_de();
    test_handler_x64_gp_error_code();
    test_handler_x64_pf_write_error_code();
    test_gp_cli_x64();
    test_gp_sti_x32();
    test_handler_x64_cli_error_code();
    test_of_into_not_taken_x64();
    test_of_into_x64();
    test_of_into_x32();
    test_handler_x64_of_into();
    test_gp_in_x64();
    test_gp_out_x64();
    test_gp_in_x32();
    test_gp_out_x32();
    test_handler_x64_in_error_code();
    test_db_tf_report_x64();
    test_db_tf_report_x32();
    test_db_tf_handler_x64();
    test_db_tf_handler_x32();
    test_run_code_exceptions();

    printf("%d/%d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
