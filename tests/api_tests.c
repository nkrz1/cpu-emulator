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
    unsigned long long write_count;
    unsigned long long stack_read_count;
} mem_ctx;

typedef struct step_ctx
{
    uint64_t rips[64];
    uint8_t lengths[64];
    uint32_t types[64];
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

static int failures = 0;
static int checks = 0;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static mem_ctx g_mem;
static step_ctx g_steps;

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
        g_mem.stack_read_count++;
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
    if (address >= STACK_BASE && address + length <= STACK_BASE + STACK_SIZE)
    {
        memcpy(g_mem.stack + (size_t)(address - STACK_BASE), buffer, length);
        g_mem.write_count++;
        return true;
    }
    if (address < sizeof(g_mem.low) && address + length <= sizeof(g_mem.low))
    {
        memcpy(g_mem.low + (size_t)address, buffer, length);
        return true;
    }
    return false;
}

static void step_fn(void* user, uint64_t rip, const uint8_t* bytes, uint8_t length, uint32_t type)
{
    step_ctx* ctx = (step_ctx*)user;
    (void)bytes;
    if (ctx->count < 64)
    {
        ctx->rips[ctx->count] = rip;
        ctx->lengths[ctx->count] = length;
        ctx->types[ctx->count] = type;
    }
    ctx->count++;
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
    memset(&g_steps, 0, sizeof(g_steps));
    if (length > 0)
    {
        memcpy(g_mem.code, code, length);
    }
}

static void test_stop_address(void)
{
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 1);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK(res.cpu.rip == CODE_BASE + 5);
}

static void test_initial_state(void)
{
    const unsigned char code[] = { 0x48, 0x89, 0xC8, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.gpr[1] = 0x1234;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 1);
    CHECK(res.cpu.gpr[0] == 0x1234);
}

static void test_budget(void)
{
    const unsigned char code[] = { 0xEB, 0xFE };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, 0, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_BUDGET);
    CHECK(res.executed == 100);
}

static void test_memory_callbacks(void)
{
    const unsigned char code[] = {
        0x48, 0xC7, 0xC0, 0x42, 0x00, 0x00, 0x00,
        0x48, 0x89, 0x44, 0x24, 0xF8,
        0x48, 0x31, 0xC0,
        0x48, 0x8B, 0x44, 0x24, 0xF8,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t slot;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    slot = (init.gpr[4] - 8) - STACK_BASE;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 20, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 4);
    CHECK(res.cpu.gpr[0] == 0x42);
    CHECK(g_mem.write_count > 0);
    CHECK(g_mem.stack_read_count > 0);
    CHECK(g_mem.stack[slot] == 0x42);
    CHECK(g_mem.stack[slot + 7] == 0x00);
}

static void test_write_failure(void)
{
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
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 6);
}

static void test_page_fault_read(void)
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
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_hlt_general_protection(void)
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

static void test_exception_handler_x64(void)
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
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.rip == CODE_BASE + 13);
    CHECK(res.cpu.gpr[4] == base - 16);
    CHECK(res.cpu.exception_handler == CODE_BASE + 8);
    {
        uint64_t saved_rip = 0, saved_flags = 0;
        read_fn(NULL, base - 16, &saved_rip, 8);
        read_fn(NULL, base - 8, &saved_flags, 8);
        CHECK(saved_rip == CODE_BASE + 5);
        CHECK(saved_flags == 0x202);
    }
}

static void test_exception_handler_x32(void)
{
    /* mov ecx,0; div ecx; ret; handler: mov eax,99 */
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
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.gpr[4] == base - 8);
    {
        uint32_t saved_rip = 0, saved_flags = 0;
        read_fn(NULL, base - 8, &saved_rip, 4);
        read_fn(NULL, base - 4, &saved_flags, 4);
        CHECK(saved_rip == (uint32_t)(CODE_BASE + 5));
        CHECK(saved_flags == 0x202);
    }
}

static void test_gp_handler_error_code(void)
{
    /* hlt; ret; handler: nop: #GP pushes an error code (0) */
    const unsigned char code[] = {
        0xF4,
        0xC3,
        0x90
    };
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
    {
        uint64_t saved_rip = 0, saved_flags = 0, error_code = 7;
        read_fn(NULL, base - 8, &saved_flags, 8);
        read_fn(NULL, base - 16, &saved_rip, 8);
        read_fn(NULL, base - 24, &error_code, 8);
        CHECK(saved_rip == CODE_BASE);
        CHECK(saved_flags == 0x202);
        CHECK(error_code == 0);
    }
}

static void test_xmm_ymm_state(void)
{
    /* mov rax,0x1122334455667788; movq xmm0,rax; ret */
    const unsigned char code[] = {
        0x48, 0xB8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
        0x66, 0x48, 0x0F, 0x6E, 0xC0,
        0xC3
    };
    /* movq rax,xmm1; ret */
    const unsigned char code_read[] = { 0x66, 0x48, 0x0F, 0x7E, 0xC8, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.xmm[3][5] = 0xAA;
    init.ymm_hi[3][7] = 0xBB;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 15, 100);
    CHECK(res.ok == 1);
    CHECK(res.cpu.xmm[0][0] == 0x88);
    CHECK(res.cpu.xmm[0][1] == 0x77);
    CHECK(res.cpu.xmm[0][7] == 0x11);
    CHECK(res.cpu.xmm[3][5] == 0xAA);
    CHECK(res.cpu.ymm_hi[3][7] == 0xBB);

    reset_ctx(code_read, sizeof(code_read));
    init_state(&init);
    init.xmm[1][0] = 0x88;
    init.xmm[1][1] = 0x77;
    init.xmm[1][2] = 0x66;
    init.xmm[1][3] = 0x55;
    init.xmm[1][4] = 0x44;
    init.xmm[1][5] = 0x33;
    init.xmm[1][6] = 0x22;
    init.xmm[1][7] = 0x11;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x1122334455667788ULL);
    CHECK(res.cpu.mode == CPUEMU_MODE_X64);
}

static void test_step_hook(void)
{
    const unsigned char code[] = {
        0xB8, 0x2A, 0x00, 0x00, 0x00,
        0xB9, 0x07, 0x00, 0x00, 0x00,
        0x90,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, step_fn, &g_steps, &init, CODE_BASE + 11, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 3);
    CHECK(g_steps.count == 3);
    CHECK(g_steps.rips[0] == CODE_BASE);
    CHECK(g_steps.rips[1] == CODE_BASE + 5);
    CHECK(g_steps.rips[2] == CODE_BASE + 10);
    CHECK(g_steps.lengths[0] == 5);
    CHECK(g_steps.lengths[1] == 5);
    CHECK(g_steps.lengths[2] == 1);
}

static void test_ud2_exception(void)
{
    const unsigned char code[] = { 0x0F, 0x0B };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 10, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_INVALID_OPCODE);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_ud2_exception_x32(void)
{
    const unsigned char code[] = { 0x0F, 0x0B };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 10, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 6);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_invalid_opcode_exception(void)
{
    /* 82 C0 05 (add al,5) is not valid in x64 mode */
    const unsigned char code[] = { 0x82, 0xC0, 0x05 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_INVALID_OPCODE);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_divide_error_x64(void)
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
}

static void test_divide_error_x32(void)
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
}

static void test_divide_overflow_x64(void)
{
    /* mov rax,0; mov rdx,1; mov rcx,1; div rcx; ret: quotient 2^64 does not fit */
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

static void test_idiv_overflow_x64(void)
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

static void test_idiv_overflow_x32(void)
{
    /* mov eax,0x80000000; cdq; mov ecx,-1; idiv ecx; ret: quotient 0x80000000 does not fit */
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

static void test_int3_exception(void)
{
    /* mov eax,42; int3; ret: saved rip points after int3 */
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

static void test_int_n_exception(void)
{
    /* int 0x80; ret: saved rip points after the instruction */
    const unsigned char code_x64[] = { 0xCD, 0x80, 0xC3 };
    /* int 0x2E in x32 mode */
    const unsigned char code_x32[] = { 0xCD, 0x2E, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code_x64, sizeof(code_x64));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0x80);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE + 2);

    reset_ctx(code_x32, sizeof(code_x32));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0x2E);
    CHECK(res.cpu.rip == CODE_BASE + 2);
}

static void test_run_code_exception(void)
{
    /* mov ecx,0; div ecx; ret */
    const unsigned char code_div[] = { 0xB9, 0x00, 0x00, 0x00, 0x00, 0xF7, 0xF1, 0xC3 };
    /* int3; ret */
    const unsigned char code_int3[] = { 0xCC, 0xC3 };
    cpuemu_run_result r;

    r = cpuemu_run_code_ex(code_div, sizeof(code_div), 0, 100, 0, 0, 0, 0, CPUEMU_MODE_X32);
    CHECK(r.ok == 0);
    CHECK(r.rip == 0x10000005ULL);
    CHECK(r.exception_vector == 0);
    CHECK(r.exception_error_code == 0);
    CHECK(r.executed == 1);

    r = cpuemu_run_code_ex(code_int3, sizeof(code_int3), 0, 100, 0, 0, 0, 0, CPUEMU_MODE_X64);
    CHECK(r.ok == 0);
    CHECK(r.rip == 0x10000001ULL);
    CHECK(r.exception_vector == 3);
    CHECK(r.exception_error_code == 0);
    CHECK(r.executed == 0);
}

static void test_run_code_executed(void)
{
    /* mov eax,42; ret */
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_run_result r;

    r = cpuemu_run_code(code, sizeof(code), 0, 100, 0, 0, 0, 0);
    CHECK(r.ok == 1);
    CHECK(r.rax == 42);
    CHECK(r.executed == 2);
    CHECK(r.exception_vector == CPUEMU_EXCEPTION_NONE);
}

static void test_high_byte_registers(void)
{
    /* movzx eax, dh; ret (no REX in x64: dh is bits 8..15 of rdx) */
    const unsigned char code_dh[] = { 0x0F, 0xB6, 0xC6, 0xC3 };
    /* 40 0F B6 C6: with REX, r/m 6 is sil (low byte of rsi) */
    const unsigned char code_sil[] = { 0x40, 0x0F, 0xB6, 0xC6, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code_dh, sizeof(code_dh));
    init_state(&init);
    init.gpr[2] = 0x12345678ULL;
    init.gpr[6] = 0x55555555ULL;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x56);

    reset_ctx(code_sil, sizeof(code_sil));
    init_state(&init);
    init.gpr[2] = 0x12345678ULL;
    init.gpr[6] = 0x55555555ULL;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 4, 100);
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0x55);
}

static void test_inc_sets_of(void)
{
    /* x32: mov eax,0x7fffffff; inc eax; seto cl; movzx eax,cl; ret */
    const unsigned char code[] = {
        0xB8, 0xFF, 0xFF, 0xFF, 0x7F,
        0x40,
        0x0F, 0x90, 0xC1,
        0x0F, 0xB6, 0xC1,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 12, 100);
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 1);
}

static void test_start_at_stop(void)
{
    const unsigned char code[] = { 0x90, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.rip = CODE_BASE + 1;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE + 1);
}

static void test_zero_budget(void)
{
    const unsigned char code[] = { 0x90, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 0);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_BUDGET);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_null_rip(void)
{
    const unsigned char code[] = { 0x90, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.rip = 0;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 1, 10);

    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_NULL_RIP);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == 0);
}

static void test_x32_inc_dec(void)
{
    /* 40 inc eax; 40 inc eax; 48 dec eax; c3 ret */
    const unsigned char code[] = { 0x40, 0x40, 0x48, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[0] = 41;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 42);
}

static void test_x32_push_pop(void)
{
    /* mov eax, 42; push eax; xor eax, eax; pop eax; ret */
    const unsigned char code[] = {
        0xB8, 0x2A, 0x00, 0x00, 0x00,
        0x50,
        0x31, 0xC0,
        0x58,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t slot;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    slot = (init.gpr[4] - 4) - STACK_BASE;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 9, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 4);
    CHECK(res.cpu.gpr[0] == 0x2A);
    CHECK(res.cpu.gpr[4] == init.gpr[4]);
    CHECK(g_mem.stack[slot] == 0x2A);
    CHECK(g_mem.stack[slot + 3] == 0x00);
}

static void test_x32_call_ret(void)
{
    /* call +6; nop; nop (stop); nop*4; mov eax, 7; ret */
    const unsigned char code[] = {
        0xE8, 0x06, 0x00, 0x00, 0x00,
        0x90,
        0x90,
        0x90, 0x90, 0x90, 0x90,
        0xB8, 0x07, 0x00, 0x00, 0x00,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 4);
    CHECK(res.cpu.gpr[0] == 7);
    CHECK(res.cpu.gpr[4] == init.gpr[4]);
    CHECK(res.cpu.rip == CODE_BASE + 6);
}

static void test_x32_absolute_address(void)
{
    /* mov eax, [0x20000100]; ret */
    const unsigned char code[] = { 0x8B, 0x05, 0x00, 0x01, 0x00, 0x20, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    g_mem.stack[0x100] = 0x44;
    g_mem.stack[0x101] = 0x33;
    g_mem.stack[0x102] = 0x22;
    g_mem.stack[0x103] = 0x11;
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    CHECK(res.cpu.gpr[0] == 0x11223344);
}

static void test_x32_moffs(void)
{
    /* mov eax, [0x20000100]; ret */
    const unsigned char code[] = { 0xA1, 0x00, 0x01, 0x00, 0x20, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    g_mem.stack[0x100] = 0x78;
    g_mem.stack[0x101] = 0x56;
    g_mem.stack[0x102] = 0x34;
    g_mem.stack[0x103] = 0x12;
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    CHECK(res.cpu.gpr[0] == 0x12345678);
}

static void test_x32_addr16(void)
{
    /* 67 8B 07: mov eax, [bx] with 16-bit addressing; 67 8D 40 04: lea eax, [bx+si+4] */
    const unsigned char code[] = {
        0x67, 0x8B, 0x07,
        0x67, 0x8D, 0x40, 0x04,
        0x67, 0xA1, 0x00, 0x01,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    g_mem.low[0x0100] = 0xEF;
    g_mem.low[0x0101] = 0xBE;
    g_mem.low[0x0102] = 0xAD;
    g_mem.low[0x0103] = 0xDE;
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[3] = 0x0100; /* bx */

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    CHECK(res.cpu.gpr[0] == 0xDEADBEEF);

    /* lea eax, [bx+si+4] wraps at 16 bits: (0xFFF0 + 0x10 + 4) & 0xFFFF == 4 */
    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[3] = 0xFFF0;
    init.gpr[6] = 0x0010;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 7, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 4);

    /* 16-bit moffs: mov eax, [0x0100] */
    reset_ctx(code, sizeof(code));
    g_mem.low[0x0100] = 0xEF;
    g_mem.low[0x0101] = 0xBE;
    g_mem.low[0x0102] = 0xAD;
    g_mem.low[0x0103] = 0xDE;
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 11, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 0xDEADBEEF);
}

static void test_x32_arpl(void)
{
    /* 63 D8 = arpl ax, bx; ax=0x0001, bx=0x0003 -> ax=0x0003, ZF=1 */
    const unsigned char code[] = { 0x63, 0xD8, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[0] = 0x0001; /* ax (dst) */
    init.gpr[3] = 0x0003; /* bx (src) */
    init.rflags = 0;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    CHECK(res.cpu.gpr[0] == 0x0003);
    CHECK((res.cpu.rflags & 0x40) != 0);
}

static void test_x32_pusha_popa(void)
{
    /* mov eax, 1; mov ecx, 2; mov edx, 3; pushad; xor eax,eax; xor ecx,ecx; xor edx,edx; popad; ret */
    const unsigned char code[] = {
        0xB8, 0x01, 0x00, 0x00, 0x00,
        0xB9, 0x02, 0x00, 0x00, 0x00,
        0xBA, 0x03, 0x00, 0x00, 0x00,
        0x60,
        0x31, 0xC0,
        0x31, 0xC9,
        0x31, 0xD2,
        0x61,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 23, 100);

    CHECK(res.ok == 1);
    CHECK(res.executed == 8);
    CHECK(res.cpu.gpr[0] == 1);
    CHECK(res.cpu.gpr[1] == 2);
    CHECK(res.cpu.gpr[2] == 3);
    CHECK(res.cpu.gpr[4] == init.gpr[4]);
}

static void test_x32_operand16(void)
{
    /* mov ax, 0x1234; ret */
    const unsigned char code[] = { 0x66, 0xB8, 0x34, 0x12, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.gpr[0] = 0xFFFFFFFF;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 4, 100);

    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 0xFFFF1234);
}

static void test_x32_run_code_ex(void)
{
    /* mov eax, 42; inc eax; ret */
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x40, 0xC3 };
    cpuemu_run_result res;

    res = cpuemu_run_code_ex(code, sizeof(code), 0, 100, 0, 0, 0, 0, CPUEMU_MODE_X32);

    CHECK(res.ok == 1);
    CHECK(res.rax == 43);
    CHECK(res.rip == 0xDEADBEEFULL);
}

static void test_adc_reg_forms(void)
{
    /* stc; mov eax,1; mov ecx,2; adc rax,rcx (0x11); mov al,10; mov dl,5; stc; adc al,dl (0x10);
       movzx eax,al; mov cl,1; stc; adc cl,al (0x12); movzx eax,cl; stc; mov edx,10; adc edx,eax (0x13); mov eax,edx; ret */
    const unsigned char code[] = {
        0xF9,
        0xB8, 0x01, 0x00, 0x00, 0x00,
        0xB9, 0x02, 0x00, 0x00, 0x00,
        0x48, 0x11, 0xC8,
        0xB0, 0x0A,
        0xB2, 0x05,
        0xF9,
        0x10, 0xD0,
        0x0F, 0xB6, 0xC0,
        0xB1, 0x01,
        0xF9,
        0x12, 0xC8,
        0x0F, 0xB6, 0xC1,
        0xF9,
        0xBA, 0x0A, 0x00, 0x00, 0x00,
        0x13, 0xD0,
        0x89, 0xD0,
        0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + sizeof(code) - 1, 100);

    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 17);
    CHECK(res.cpu.gpr[0] == 29);
}

static void test_sbb_imm_forms(void)
{
    /* stc; sbb rax,3 (0x1D); ret */
    const unsigned char code[] = { 0xF9, 0x48, 0x1D, 0x03, 0x00, 0x00, 0x00, 0xC3 };
    /* stc; mov al,10; stc; sbb al,2 (0x1C); movzx eax,al; ret */
    const unsigned char code_al[] = { 0xF9, 0xB0, 0x0A, 0xF9, 0x1C, 0x02, 0x0F, 0xB6, 0xC0, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.gpr[0] = 10;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 7, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 6);

    reset_ctx(code_al, sizeof(code_al));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 9, 100);
    CHECK(res.ok == 1);
    CHECK(res.cpu.gpr[0] == 7);
}

static void test_x32_82_alias(void)
{
    /* mov al,10; 82 C0 05 (add al,5); ret */
    const unsigned char code[] = { 0xB0, 0x0A, 0x82, 0xC0, 0x05, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 15);

    /* 0x82 is not valid in x64 mode: #UD at CODE_BASE+2 after mov al,10 */
    reset_ctx(code, sizeof(code));
    init_state(&init);
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 5, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_INVALID_OPCODE);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(res.cpu.rip == CODE_BASE + 2);
}

static void test_cli_sti(void)
{
    /* cli; pushfq; pop rax; ret: cli is privileged and raises #GP(0) */
    const unsigned char code_cli[] = { 0xFA, 0x9C, 0x58, 0xC3 };
    /* sti; pushfq; pop rax; ret */
    const unsigned char code_sti[] = { 0xFB, 0x9C, 0x58, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    reset_ctx(code_cli, sizeof(code_cli));
    init_state(&init);

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_GENERAL_PROTECTION);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
    CHECK((res.cpu.rflags & 0x200) != 0);

    reset_ctx(code_sti, sizeof(code_sti));
    init_state(&init);
    init.rflags = 0x2;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 3, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_GENERAL_PROTECTION);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 0);
    CHECK(res.cpu.rip == CODE_BASE);
    CHECK((res.cpu.rflags & 0x200) == 0);
}

static void test_into_exception(void)
{
    /* into; mov eax,42; ret */
    const unsigned char code[] = { 0xCE, 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    /* into; handler at +1: mov eax,99 */
    const unsigned char code_handler[] = { 0xCE, 0xB8, 0x63, 0x00, 0x00, 0x00 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    /* OF=0: into does nothing */
    reset_ctx(code, sizeof(code));
    init_state(&init);
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);
    CHECK(res.ok == 1);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 42);

    /* OF=1, x64: #OF vector 4, saved rip after into */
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

    /* OF=1, x32 */
    reset_ctx(code, sizeof(code));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    init.rflags = 0x202 | 0x800;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 4);
    CHECK(res.exception_error_code == 0);
    CHECK(res.cpu.rip == CODE_BASE + 1);

    /* OF=1 delivered to a handler: frame is rflags + saved rip (no error code) */
    reset_ctx(code_handler, sizeof(code_handler));
    init_state(&init);
    init.rflags = 0x202 | 0x800;
    init.exception_handler = CODE_BASE + 1;
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);
    CHECK(res.ok == 1);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 99);
    CHECK(res.cpu.rip == CODE_BASE + 6);
    CHECK(res.cpu.gpr[4] == init.gpr[4] - 16);
    {
        uint64_t saved_rip = 0, saved_flags = 0;
        read_fn(NULL, init.gpr[4] - 16, &saved_rip, 8);
        read_fn(NULL, init.gpr[4] - 8, &saved_flags, 8);
        CHECK(saved_rip == CODE_BASE + 1);
        CHECK(saved_flags == (0x202ULL | 0x800ULL));
    }
}

static void exception_fn(void* user, int vector, uint64_t error_code, uint64_t saved_rip, int has_error_code)
{
    exception_hook_ctx* ctx = (exception_hook_ctx*)user;

    if (ctx != NULL)
    {
        ctx->calls++;
        ctx->vector = vector;
        ctx->error_code = error_code;
        ctx->saved_rip = saved_rip;
        ctx->has_error_code = has_error_code;
    }
}

static void test_exception_hook(void)
{
    /* mov ecx,0; div ecx; ret */
    const unsigned char code_div[] = { 0xB9, 0x00, 0x00, 0x00, 0x00, 0xF7, 0xF1, 0xC3 };
    /* ud2; handler: nop */
    const unsigned char code_ud2[] = { 0x0F, 0x0B, 0x90, 0xC3 };
    /* mov [rsp-8],rax with writes refused */
    const unsigned char code_pf[] = { 0x48, 0x89, 0x44, 0x24, 0xF8, 0xC3 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    exception_hook_ctx hook;

    /* reported #DE */
    reset_ctx(code_div, sizeof(code_div));
    init_state(&init);
    memset(&hook, 0, sizeof(hook));
    res = cpuemu_run_memory_ex(read_fn, write_fn, NULL, exception_fn, &hook, &init, CODE_BASE + 7, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(hook.calls == 1);
    CHECK(hook.vector == 0);
    CHECK(hook.error_code == 0);
    CHECK(hook.saved_rip == CODE_BASE + 5);
    CHECK(hook.has_error_code == 0);

    /* delivered #UD: the hook still sees it once */
    reset_ctx(code_ud2, sizeof(code_ud2));
    init_state(&init);
    init.exception_handler = CODE_BASE + 2;
    memset(&hook, 0, sizeof(hook));
    res = cpuemu_run_memory_ex(read_fn, write_fn, NULL, exception_fn, &hook, &init, CODE_BASE + 3, 100);
    CHECK(res.ok == 1);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_NONE);
    CHECK(res.executed == 2);
    CHECK(res.cpu.rip == CODE_BASE + 3);
    CHECK(hook.calls == 1);
    CHECK(hook.vector == 6);
    CHECK(hook.error_code == 0);
    CHECK(hook.saved_rip == CODE_BASE);
    CHECK(hook.has_error_code == 0);

    /* reported #PF with error code */
    reset_ctx(code_pf, sizeof(code_pf));
    g_mem.deny_writes = 1;
    init_state(&init);
    memset(&hook, 0, sizeof(hook));
    res = cpuemu_run_memory_ex(read_fn, write_fn, NULL, exception_fn, &hook, &init, CODE_BASE + 5, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 6);
    CHECK(hook.calls == 1);
    CHECK(hook.vector == 14);
    CHECK(hook.error_code == 6);
    CHECK(hook.saved_rip == CODE_BASE);
    CHECK(hook.has_error_code == 1);
}

static void test_step_and_save_restore(void)
{
    /* mov eax,42; add eax,1; add eax,1; ret */
    const unsigned char code[] = {
        0xB8, 0x2A, 0x00, 0x00, 0x00,
        0x83, 0xC0, 0x01,
        0x83, 0xC0, 0x01,
        0xC3
    };
    /* mov ecx,0; div ecx; ret */
    const unsigned char code_div[] = { 0xB9, 0x00, 0x00, 0x00, 0x00, 0xF7, 0xF1, 0xC3 };
    /* x32: mov eax,42; add eax,1; ret */
    const unsigned char code_x32[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x83, 0xC0, 0x01, 0xC3 };
    cpuemu_cpu_state state;
    cpuemu_cpu_state saved;
    cpuemu_run_result2 res;

    reset_ctx(code, sizeof(code));
    init_state(&state);
    state.xmm[2][3] = 0x5A;
    state.ymm_hi[2][4] = 0xA5;
    state.exception_handler = 0x1234;

    /* max 0 executes nothing */
    res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 0);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_BUDGET);
    CHECK(res.executed == 0);
    CHECK(state.rip == CODE_BASE);
    CHECK(res.cpu.rip == CODE_BASE);

    /* one instruction */
    res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 1);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_BUDGET);
    CHECK(res.executed == 1);
    CHECK(state.rip == CODE_BASE + 5);
    CHECK(state.gpr[0] == 42);
    CHECK(res.cpu.rip == CODE_BASE + 5);
    CHECK(res.cpu.gpr[0] == 42);
    CHECK(res.cpu.xmm[2][3] == 0x5A);
    CHECK(res.cpu.ymm_hi[2][4] == 0xA5);
    CHECK(res.cpu.mode == CPUEMU_MODE_X64);
    CHECK(res.cpu.exception_handler == 0x1234);
    CHECK(state.xmm[2][3] == 0x5A);
    CHECK(state.ymm_hi[2][4] == 0xA5);

    /* save the state (a struct copy is a full snapshot) */
    memcpy(&saved, &state, sizeof(saved));

    /* two more instructions */
    res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 2);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_BUDGET);
    CHECK(res.executed == 2);
    CHECK(state.rip == CODE_BASE + 11);
    CHECK(state.gpr[0] == 44);

    /* restore the saved snapshot: execution restarts at +5 */
    state = saved;
    CHECK(state.rip == CODE_BASE + 5);
    CHECK(state.gpr[0] == 42);
    CHECK(state.xmm[2][3] == 0x5A);
    CHECK(state.ymm_hi[2][4] == 0xA5);
    res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 1);
    CHECK(res.reason == CPUEMU_STOP_BUDGET);
    CHECK(res.executed == 1);
    CHECK(state.rip == CODE_BASE + 8);
    CHECK(state.gpr[0] == 43);

    /* rip == 0 stops before executing anything */
    init_state(&state);
    state.rip = 0;
    res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 1);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_NULL_RIP);
    CHECK(res.executed == 0);
    CHECK(state.rip == 0);

    /* x32 step keeps the mode */
    reset_ctx(code_x32, sizeof(code_x32));
    init_state(&state);
    state.mode = CPUEMU_MODE_X32;
    res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 1);
    CHECK(res.reason == CPUEMU_STOP_BUDGET);
    CHECK(res.executed == 1);
    CHECK(state.rip == CODE_BASE + 5);
    CHECK(state.gpr[0] == 42);
    CHECK(state.mode == CPUEMU_MODE_X32);
    CHECK(res.cpu.mode == CPUEMU_MODE_X32);

    /* exception during a step is reported and state keeps the faulting rip */
    reset_ctx(code_div, sizeof(code_div));
    init_state(&state);
    res = cpuemu_step(read_fn, write_fn, NULL, &g_mem, &state, 2);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == 0);
    CHECK(res.exception_error_code == 0);
    CHECK(res.executed == 1);
    CHECK(state.rip == CODE_BASE + 5);
}

static void test_movnti(void)
{
    /* mov eax,42; movnti [rsp-8],eax; ret */
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x0F, 0xC3, 0x44, 0x24, 0xF8, 0xC3 };
    /* movnti [rax],ecx with register destination is not valid */
    const unsigned char code_reg[] = { 0x0F, 0xC3, 0xC8 };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t slot;

    reset_ctx(code, sizeof(code));
    init_state(&init);
    slot = (init.gpr[4] - 8) - STACK_BASE;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 10, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(g_mem.stack[slot] == 0x2A);
    CHECK(g_mem.stack[slot + 1] == 0x00);
    CHECK(g_mem.stack[slot + 3] == 0x00);

    reset_ctx(code_reg, sizeof(code_reg));
    init_state(&init);
    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 2, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_INVALID_OPCODE);
    CHECK(res.cpu.rip == CODE_BASE);
}

static void test_x32_adc_sbb_movnti(void)
{
    /* stc; mov eax,1; mov ecx,2; adc eax,ecx; ret */
    const unsigned char code_adc[] = {
        0xF9, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xB9, 0x02, 0x00, 0x00, 0x00, 0x11, 0xC8, 0xC3
    };
    /* stc; sbb eax,3; ret */
    const unsigned char code_sbb[] = { 0xF9, 0x1D, 0x03, 0x00, 0x00, 0x00, 0xC3 };
    /* mov eax,0x55667788; movnti [esp-4],eax; mov eax,[esp-4]; ret */
    const unsigned char code_movnti[] = {
        0xB8, 0x88, 0x77, 0x66, 0x55, 0x0F, 0xC3, 0x44, 0x24, 0xFC, 0x8B, 0x44, 0x24, 0xFC, 0xC3
    };
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t slot;

    reset_ctx(code_adc, sizeof(code_adc));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 13, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 4);
    CHECK(res.cpu.gpr[0] == 4);

    reset_ctx(code_sbb, sizeof(code_sbb));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 6, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 2);
    CHECK(res.cpu.gpr[0] == 0xFFFFFFFCULL);

    reset_ctx(code_movnti, sizeof(code_movnti));
    init_state(&init);
    init.mode = CPUEMU_MODE_X32;
    slot = (init.gpr[4] - 4) - STACK_BASE;

    res = cpuemu_run_memory(read_fn, write_fn, NULL, &g_mem, &init, CODE_BASE + 14, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 3);
    CHECK(res.cpu.gpr[0] == 0x55667788);
    CHECK(g_mem.stack[slot] == 0x88);
    CHECK(g_mem.stack[slot + 3] == 0x55);
}

#define FLAT_BASE 0x30000000ULL
#define FLAT_SIZE 0x4000

static unsigned char g_flat[FLAT_SIZE];

static void test_flat_memory_basic(void)
{
    /* mov rax,[rbx]; add rax,rcx; mov [rbx],rax; ret */
    const unsigned char code[] = {
        0x48, 0x8B, 0x03,
        0x48, 0x01, 0xC8,
        0x48, 0x89, 0x03,
        0xC3
    };
    cpuemu_memory mem;
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    uint64_t value;

    memset(g_flat, 0, sizeof(g_flat));
    memcpy(g_flat, code, sizeof(code));
    value = 0x100;
    memcpy(g_flat + 0x1000, &value, 8);

    mem.data = g_flat;
    mem.base = FLAT_BASE;
    mem.size = sizeof(g_flat);
    mem.writable = 1;

    memset(&init, 0, sizeof(init));
    init.rip = FLAT_BASE;
    init.rflags = 0x202;
    init.gpr[3] = FLAT_BASE + 0x1000;
    init.gpr[1] = 0x22;
    init.gpr[4] = FLAT_BASE + 0x3000;
    value = FLAT_BASE + 10;
    memcpy(g_flat + 0x3000, &value, 8);

    res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, FLAT_BASE + 10, 100);
    CHECK(res.ok == 1);
    CHECK(res.reason == CPUEMU_STOP_ADDRESS);
    CHECK(res.executed == 4);
    CHECK(res.cpu.gpr[0] == 0x122);
    CHECK(res.cpu.rip == FLAT_BASE + 10);
    memcpy(&value, g_flat + 0x1000, 8);
    CHECK(value == 0x122);
}

static void test_flat_memory_faults(void)
{
    /* mov rax,[rbx] */
    const unsigned char code_read[] = { 0x48, 0x8B, 0x03 };
    /* mov [rbx],rax */
    const unsigned char code_write[] = { 0x48, 0x89, 0x03 };
    cpuemu_memory mem;
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;

    memset(g_flat, 0, sizeof(g_flat));
    memcpy(g_flat, code_read, sizeof(code_read));
    memcpy(g_flat + 8, code_write, sizeof(code_write));

    mem.data = g_flat;
    mem.base = FLAT_BASE;
    mem.size = sizeof(g_flat);
    mem.writable = 1;

    memset(&init, 0, sizeof(init));
    init.rip = FLAT_BASE;
    init.rflags = 0x202;
    init.gpr[3] = FLAT_BASE + FLAT_SIZE; /* first byte outside the region */

    /* out-of-range read: #PF code 4 */
    res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, FLAT_BASE + 3, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.fault_address == FLAT_BASE + FLAT_SIZE);
    CHECK(res.fault_is_write == 0);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 4);
    CHECK(res.executed == 0);

    /* out-of-range write: #PF code 6 */
    init.rip = FLAT_BASE + 8;
    res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, FLAT_BASE + 11, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.fault_address == FLAT_BASE + FLAT_SIZE);
    CHECK(res.fault_is_write == 1);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_PAGE_FAULT);
    CHECK(res.exception_error_code == 6);

    /* read-only region: read works, write fails with #PF code 6 */
    mem.writable = 0;
    init.rip = FLAT_BASE;
    init.gpr[3] = FLAT_BASE + 0x2000;
    res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, FLAT_BASE + 3, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    init.rip = FLAT_BASE + 8;
    res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, FLAT_BASE + 11, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.fault_is_write == 1);
    CHECK(res.exception_vector == 14);
    CHECK(res.exception_error_code == 6);

    /* fetch outside the region: #PF code 4 */
    mem.writable = 1;
    init.rip = FLAT_BASE + FLAT_SIZE;
    res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, FLAT_BASE + FLAT_SIZE + 1, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.fault_address == FLAT_BASE + FLAT_SIZE);
    CHECK(res.fault_is_write == 0);
    CHECK(res.exception_vector == 14);
    CHECK(res.exception_error_code == 4);

    /* null memory descriptor and empty region */
    res = cpuemu_run_memory_flat(NULL, NULL, NULL, &init, FLAT_BASE, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_FAULT);

    mem.data = NULL;
    mem.size = 0;
    init.rip = FLAT_BASE;
    res = cpuemu_run_memory_flat(&mem, NULL, NULL, &init, FLAT_BASE + 1, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_MEMORY);
    CHECK(res.exception_vector == 14);
    CHECK(res.exception_error_code == 4);
}

static void test_flat_memory_hooks_and_xmm(void)
{
    /* mov ecx,0; div ecx; ret */
    const unsigned char code[] = { 0xB9, 0x00, 0x00, 0x00, 0x00, 0xF7, 0xF1, 0xC3 };
    /* movaps xmm1,xmm0; ret */
    const unsigned char code_xmm[] = { 0x0F, 0x28, 0xC8, 0xC3 };
    cpuemu_memory mem;
    cpuemu_cpu_state init;
    cpuemu_run_result2 res;
    exception_hook_ctx hook;
    step_ctx steps;

    memset(g_flat, 0, sizeof(g_flat));
    memcpy(g_flat, code, sizeof(code));
    mem.data = g_flat;
    mem.base = FLAT_BASE;
    mem.size = sizeof(g_flat);
    mem.writable = 1;

    memset(&init, 0, sizeof(init));
    memset(&hook, 0, sizeof(hook));
    memset(&steps, 0, sizeof(steps));
    init.rip = FLAT_BASE;
    init.rflags = 0x202;
    init.gpr[4] = FLAT_BASE + 0x3000;

    res = cpuemu_run_memory_flat_ex(&mem, NULL, exception_fn, &hook, &init, FLAT_BASE + 7, 100);
    CHECK(res.ok == 0);
    CHECK(res.reason == CPUEMU_STOP_EXCEPTION);
    CHECK(res.exception_vector == CPUEMU_EXCEPTION_DIVIDE_ERROR);
    CHECK(res.executed == 1);
    CHECK(hook.calls == 1);
    CHECK(hook.vector == 0);
    CHECK(hook.error_code == 0);
    CHECK(hook.saved_rip == FLAT_BASE + 5);
    CHECK(hook.has_error_code == 0);
    (void)steps;

    /* step hook on flat memory */
    memcpy(g_flat, code_xmm, sizeof(code_xmm));
    memset(&init, 0, sizeof(init));
    memset(&steps, 0, sizeof(steps));
    init.rip = FLAT_BASE;
    init.rflags = 0x202;
    init.xmm[0][0] = 0x11;
    init.xmm[0][15] = 0xEE;
    res = cpuemu_run_memory_flat(&mem, step_fn, &steps, &init, FLAT_BASE + 3, 100);
    CHECK(res.ok == 1);
    CHECK(res.executed == 1);
    CHECK(steps.count == 1);
    CHECK(steps.rips[0] == FLAT_BASE);
    CHECK(res.cpu.xmm[1][0] == 0x11);
    CHECK(res.cpu.xmm[1][15] == 0xEE);
}

int main(void)
{
    test_stop_address();
    test_initial_state();
    test_budget();
    test_memory_callbacks();
    test_write_failure();
    test_page_fault_read();
    test_hlt_general_protection();
    test_exception_handler_x64();
    test_exception_handler_x32();
    test_gp_handler_error_code();
    test_xmm_ymm_state();
    test_step_hook();
    test_ud2_exception();
    test_ud2_exception_x32();
    test_invalid_opcode_exception();
    test_divide_error_x64();
    test_divide_error_x32();
    test_divide_overflow_x64();
    test_idiv_overflow_x64();
    test_idiv_overflow_x32();
    test_int3_exception();
    test_int_n_exception();
    test_run_code_exception();
    test_run_code_executed();
    test_high_byte_registers();
    test_inc_sets_of();
    test_start_at_stop();
    test_zero_budget();
    test_null_rip();
    test_x32_inc_dec();
    test_x32_push_pop();
    test_x32_call_ret();
    test_x32_absolute_address();
    test_x32_moffs();
    test_x32_addr16();
    test_x32_arpl();
    test_x32_pusha_popa();
    test_x32_operand16();
    test_x32_run_code_ex();
    test_adc_reg_forms();
    test_sbb_imm_forms();
    test_x32_82_alias();
    test_cli_sti();
    test_into_exception();
    test_exception_hook();
    test_step_and_save_restore();
    test_movnti();
    test_x32_adc_sbb_movnti();
    test_flat_memory_basic();
    test_flat_memory_faults();
    test_flat_memory_hooks_and_xmm();

    printf("%d/%d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
