#include "cpuemu.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#define CODE_BASE  0x10000000ULL
#define CODE_SIZE  0x2000
#define STACK_BASE 0x20000000ULL
#define STACK_SIZE 0x10000
#define DATA_BASE  0x30000000ULL
#define DATA_SIZE  0x10000

#define FLAG_CF 0x001ULL
#define FLAG_PF 0x004ULL
#define FLAG_ZF 0x040ULL
#define FLAG_OF 0x800ULL

typedef struct mem_ctx
{
    unsigned char code[CODE_SIZE];
    unsigned char stack[STACK_SIZE];
    unsigned char data[DATA_SIZE];
    unsigned long long reads;
    unsigned long long writes;
} mem_ctx;

static mem_ctx g_mem;
static int failures = 0;
static int checks = 0;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static const unsigned char g_a[16]  = { 0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,0x10 };
static const unsigned char g_b[16]  = { 0x10,0x0F,0x0E,0x0D,0x0C,0x0B,0x0A,0x09,0x08,0x07,0x06,0x05,0x04,0x03,0x02,0x01 };
static const unsigned char g_c[16]  = { 0x80,0x00,0x80,0x00,0x80,0x00,0x80,0x00,0x80,0x00,0x80,0x00,0x80,0x00,0x80,0x00 };
static const unsigned char g_a_hi[16] = { 0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1A,0x1B,0x1C,0x1D,0x1E,0x1F,0x20 };
static const unsigned char g_b_hi[16] = { 0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28,0x29,0x2A,0x2B,0x2C,0x2D,0x2E,0x2F,0x30 };
static const unsigned char g_c_hi[16] = { 0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x3B,0x3C,0x3D,0x3E,0x3F,0x40 };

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
    memcpy(g_mem.data, g_b, 16);
    memcpy(g_mem.data + 16, g_b_hi, 16);
}

static void init_simd(cpuemu_cpu_state* state)
{
    memset(state, 0, sizeof(*state));
    state->rip = CODE_BASE;
    state->rflags = 0x202;
    state->gpr[4] = STACK_BASE + STACK_SIZE / 2;
    state->gpr[7] = DATA_BASE;
    state->gpr[1] = 0x12345678ULL;
    memcpy(state->xmm[0], g_a, 16);
    memcpy(state->xmm[1], g_b, 16);
    memcpy(state->xmm[2], g_c, 16);
    memcpy(state->ymm_hi[0], g_a_hi, 16);
    memcpy(state->ymm_hi[1], g_b_hi, 16);
    memcpy(state->ymm_hi[2], g_c_hi, 16);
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

static cpuemu_run_result2 run_legacy(unsigned char prefix, unsigned char op, int mem, int imm, cpuemu_cpu_state* init)
{
    unsigned char code[8];
    int n = 0;
    if (prefix)
    {
        code[n++] = prefix;
    }
    code[n++] = 0x0F;
    code[n++] = op;
    code[n++] = mem ? 0x07 : 0xC1;
    if (imm >= 0)
    {
        code[n++] = (unsigned char)imm;
    }
    return run_prog(code, (size_t)n, init);
}

static cpuemu_run_result2 run_map(int map, unsigned char op, int mem, int imm, cpuemu_cpu_state* init)
{
    unsigned char code[12];
    int n = 0;
    code[n++] = 0x66;
    code[n++] = 0x0F;
    code[n++] = (unsigned char)map;
    code[n++] = op;
    code[n++] = mem ? 0x07 : 0xC1;
    if (imm >= 0)
    {
        code[n++] = (unsigned char)imm;
    }
    return run_prog(code, (size_t)n, init);
}

static cpuemu_run_result2 run_vex(int map, int pp, int L, int W, int vvvv, unsigned char op, int modrm, int imm, cpuemu_cpu_state* init)
{
    unsigned char code[16];
    int n = 0;
    if (map == 1 && W == 0)
    {
        code[n++] = 0xC5;
        code[n++] = (unsigned char)(0x80 | (((~vvvv) & 0xF) << 3) | (L << 2) | pp);
    }
    else
    {
        code[n++] = 0xC4;
        code[n++] = (unsigned char)(0xE0 | map);
        code[n++] = (unsigned char)((W << 7) | (((~vvvv) & 0xF) << 3) | (L << 2) | pp);
    }
    code[n++] = op;
    code[n++] = (unsigned char)modrm;
    if (imm >= 0)
    {
        code[n++] = (unsigned char)imm;
    }
    return run_prog(code, (size_t)n, init);
}

static void check_bytes(const unsigned char* actual, const unsigned char* expected, int len, int line)
{
    checks++;
    if (memcmp(actual, expected, (size_t)len) != 0)
    {
        int i;
        failures++;
        printf("FAIL %s:%d: bytes mismatch\n  got:", __FILE__, line);
        for (i = 0; i < len; i++) printf(" %02x", actual[i]);
        printf("\n  exp:");
        for (i = 0; i < len; i++) printf(" %02x", expected[i]);
        printf("\n");
    }
}

#define CHECK_XMM(state, reg, exp) check_bytes((state).xmm[(reg)], (exp), 16, __LINE__)
#define CHECK_YMMHI(state, reg, exp) check_bytes((state).ymm_hi[(reg)], (exp), 16, __LINE__)
#define CHECK_DATA(off, exp, len) check_bytes(g_mem.data + (off), (exp), (len), __LINE__)

static void set_f32(unsigned char* dst, float a, float b, float c, float d)
{
    float v[4] = { a, b, c, d };
    memcpy(dst, v, 16);
}

static void set_f64(unsigned char* dst, double a, double b)
{
    double v[2] = { a, b };
    memcpy(dst, v, 16);
}

static void set_f32_hi(unsigned char* dst, float a, float b, float c, float d)
{
    float v[4] = { a, b, c, d };
    memcpy(dst, v, 16);
}

/* Runs a legacy SSE op with reg source and mem source; checks both execute and give the same result. */
static void exec_legacy_pair(unsigned char prefix, unsigned char op, int imm, cpuemu_run_result2* out_reg, cpuemu_run_result2* out_mem)
{
    cpuemu_cpu_state init;
    reset_mem();
    init_simd(&init);
    *out_reg = run_legacy(prefix, op, 0, imm, &init);
    CHECK(out_reg->ok == 1);
    CHECK(out_reg->executed == 1);
    init_simd(&init);
    *out_mem = run_legacy(prefix, op, 1, imm, &init);
    CHECK(out_mem->ok == 1);
    CHECK(out_mem->executed == 1);
}

static void exec_map_pair(int map, unsigned char op, int imm, int compare_xmm, cpuemu_run_result2* out_reg, cpuemu_run_result2* out_mem)
{
    cpuemu_cpu_state init;
    reset_mem();
    init_simd(&init);
    *out_reg = run_map(map, op, 0, imm, &init);
    CHECK(out_reg->ok == 1);
    CHECK(out_reg->executed == 1);
    init_simd(&init);
    *out_mem = run_map(map, op, 1, imm, &init);
    CHECK(out_mem->ok == 1);
    CHECK(out_mem->executed == 1);
    if (compare_xmm)
    {
        check_bytes(out_reg->cpu.xmm[0], out_mem->cpu.xmm[0], 16, __LINE__);
    }
}

static void test_sse_float_arith(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r, m;
    unsigned char pa[16], pb[16], pc[16], exp[16], hi[16];
    float va[4] = { 1.5f, 2.5f, -3.5f, 4.0f };
    float vb[4] = { 0.5f, 4.0f, 2.0f, 0.25f };
    float vc[4] = { 2.5f, 4.0f, 1.0f, 0.5f };
    float vhi[4] = { 10.0f, 20.0f, 30.0f, 40.0f };
    double da[2] = { 1.5, 2.5 };
    double db[2] = { 0.5, 4.0 };
    double dhi[2] = { 10.0, 20.0 };
    int i;

    memcpy(pa, va, 16); memcpy(pb, vb, 16); memcpy(pc, vc, 16); memcpy(hi, vhi, 16);

    /* addps: reg and mem forms */
    reset_mem();
    memcpy(g_mem.data, pb, 16);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x58, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i] + vb[i];
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    m = run_legacy(0, 0x58, 1, -1, &init);
    CHECK(m.ok == 1);
    CHECK_XMM(m.cpu, 0, exp);

    /* subps */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i] - vb[i];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x5C, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* mulps */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i] * vb[i];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x59, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* divps */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i] / vb[i];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x5E, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* minps / maxps */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i] < vb[i] ? va[i] : vb[i];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x5D, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i] > vb[i] ? va[i] : vb[i];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x5F, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* sqrtps */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = sqrtf(vb[i]);
    init_simd(&init); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x51, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* rsqrtps */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = 1.0f / sqrtf(vb[i]);
    init_simd(&init); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x52, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* rcpps */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = 1.0f / vb[i];
    init_simd(&init); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0, 0x53, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* scalar ops preserve upper lanes */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i];
    ((float*)exp)[0] = va[0] + vb[0];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x58, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = va[0] - vb[0];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x5C, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = va[0] * vb[0];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x59, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = va[0] / vb[0];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x5E, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = va[0] < vb[0] ? va[0] : vb[0];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x5D, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = va[0] > vb[0] ? va[0] : vb[0];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x5F, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = sqrtf(vb[0]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x51, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = 1.0f / vb[0];
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x53, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    ((float*)exp)[0] = 1.0f / sqrtf(vb[0]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF3, 0x52, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* packed double ops */
    set_f64(pa, da[0], da[1]);
    set_f64(pb, db[0], db[1]);
    set_f64(exp, da[0] + db[0], da[1] + db[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0x66, 0x58, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] - db[0], da[1] - db[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0x66, 0x5C, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] * db[0], da[1] * db[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0x66, 0x59, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] / db[0], da[1] / db[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0x66, 0x5E, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] < db[0] ? da[0] : db[0], da[1] < db[1] ? da[1] : db[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0x66, 0x5D, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] > db[0] ? da[0] : db[0], da[1] > db[1] ? da[1] : db[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0x66, 0x5F, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    /* sqrtpd */
    set_f64(exp, sqrt(db[0]), sqrt(db[1]));
    init_simd(&init); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0x66, 0x51, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* scalar double ops */
    set_f64(exp, da[0] + db[0], da[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF2, 0x58, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] - db[0], da[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF2, 0x5C, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] * db[0], da[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF2, 0x59, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] / db[0], da[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF2, 0x5E, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] < db[0] ? da[0] : db[0], da[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF2, 0x5D, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, da[0] > db[0] ? da[0] : db[0], da[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF2, 0x5F, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    set_f64(exp, sqrt(db[0]), da[1]);
    init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
    r = run_legacy(0xF2, 0x51, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* logical float ops: andps/andnps/orps/xorps and pd variants */
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] & g_b[i]);
    init_simd(&init);
    r = run_legacy(0, 0x54, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)((~g_a[i] & 0xFF) & g_b[i]);
    init_simd(&init);
    r = run_legacy(0, 0x55, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] | g_b[i]);
    init_simd(&init);
    r = run_legacy(0, 0x56, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] ^ g_b[i]);
    init_simd(&init);
    r = run_legacy(0, 0x57, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] & g_b[i]);
    init_simd(&init);
    r = run_legacy(0x66, 0x54, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)((~g_a[i] & 0xFF) & g_b[i]);
    init_simd(&init);
    r = run_legacy(0x66, 0x55, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] | g_b[i]);
    init_simd(&init);
    r = run_legacy(0x66, 0x56, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] ^ g_b[i]);
    init_simd(&init);
    r = run_legacy(0x66, 0x57, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* mem variants of logical ops */
    reset_mem();
    init_simd(&init);
    r = run_legacy(0, 0x57, 1, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] ^ g_b[i]);
    CHECK_XMM(r.cpu, 0, exp);
    (void)pc; (void)hi; (void)dhi; (void)set_f32; (void)set_f32_hi; (void)m;
}

static void test_sse_compare(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r;

    /* ucomiss/comiss/ucomisd/comisd set CF/PF/ZF */
    {
        unsigned char x0[16], x1[16];
        volatile float zero = 0.0f;
        float nan_value = zero / zero;
        struct { float a; float b; unsigned long long flags; } cases[] = {
            { 1.5f, 0.5f, 0x00 },  /* greater: CF=0 PF=0 ZF=0 */
            { 0.5f, 0.5f, 0x40 },  /* equal: ZF=1 */
            { 0.5f, 1.5f, 0x01 },  /* less: CF=1 */
            { nan_value, 1.0f, 0x45 } /* NaN: CF=PF=ZF=1 */
        };
        size_t i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        {
            set_f32(x0, cases[i].a, 0, 0, 0);
            set_f32(x1, cases[i].b, 0, 0, 0);
            init_simd(&init); memcpy(init.xmm[0], x0, 16); memcpy(init.xmm[1], x1, 16);
            r = run_legacy(0, 0x2F, 0, -1, &init);
            CHECK(r.ok == 1);
            CHECK((r.cpu.rflags & 0x45ULL) == cases[i].flags);
            init_simd(&init); memcpy(init.xmm[0], x0, 16); memcpy(init.xmm[1], x1, 16);
            r = run_legacy(0, 0x2E, 0, -1, &init);
            CHECK(r.ok == 1);
            CHECK((r.cpu.rflags & 0x45ULL) == cases[i].flags);
        }
    }
    {
        unsigned char x0[16], x1[16];
        volatile double zero = 0.0;
        double nan = zero / zero;
        struct { double a; double b; unsigned long long flags; } cases[] = {
            { 1.5, 0.5, 0x00 },
            { 0.5, 0.5, 0x40 },
            { 0.5, 1.5, 0x01 },
            { nan, 1.0, 0x45 }
        };
        size_t i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        {
            set_f64(x0, cases[i].a, 0);
            set_f64(x1, cases[i].b, 0);
            init_simd(&init); memcpy(init.xmm[0], x0, 16); memcpy(init.xmm[1], x1, 16);
            r = run_legacy(0x66, 0x2F, 0, -1, &init);
            CHECK(r.ok == 1);
            CHECK((r.cpu.rflags & 0x45ULL) == cases[i].flags);
            init_simd(&init); memcpy(init.xmm[0], x0, 16); memcpy(init.xmm[1], x1, 16);
            r = run_legacy(0x66, 0x2E, 0, -1, &init);
            CHECK(r.ok == 1);
            CHECK((r.cpu.rflags & 0x45ULL) == cases[i].flags);
        }
    }

    /* comiss against memory */
    {
        unsigned char x0[16], x1[16];
        reset_mem();
        set_f32(x0, 0.5f, 0, 0, 0);
        set_f32(x1, 1.5f, 0, 0, 0);
        memcpy(g_mem.data, x1, 16);
        init_simd(&init); memcpy(init.xmm[0], x0, 16);
        r = run_legacy(0, 0x2F, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK((r.cpu.rflags & 0x45ULL) == 0x01);
    }

    /* cmpps predicates: A vs B lane-wise */
    {
        unsigned char pa[16], pb[16], exp[16];
        float va[4] = { 1.5f, 2.5f, -3.5f, 4.0f };
        float vb[4] = { 0.5f, 4.0f, 2.0f, 0.25f };
        int pred;
        memcpy(pa, va, 16);
        memcpy(pb, vb, 16);
        for (pred = 0; pred <= 7; pred++)
        {
            int lane;
            for (lane = 0; lane < 4; lane++)
            {
                int res = 0;
                switch (pred)
                {
                case 0: res = va[lane] == vb[lane]; break;
                case 1: res = va[lane] < vb[lane]; break;
                case 2: res = va[lane] <= vb[lane]; break;
                case 3: res = 0; break; /* unordered: no NaNs */
                case 4: res = va[lane] != vb[lane]; break;
                case 5: res = !(va[lane] < vb[lane]); break;
                case 6: res = !(va[lane] <= vb[lane]); break;
                case 7: res = 1; break; /* ordered */
                }
                memset(exp + lane * 4, res ? 0xFF : 0x00, 4);
            }
            init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
            r = run_legacy(0, 0xC2, 0, pred, &init);
            CHECK(r.ok == 1);
            CHECK_XMM(r.cpu, 0, exp);
            reset_mem();
            memcpy(g_mem.data, pb, 16);
            init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
            r = run_legacy(0, 0xC2, 1, pred, &init);
            CHECK(r.ok == 1);
            CHECK_XMM(r.cpu, 0, exp);
        }
    }

    /* cmppd predicate 0 and 1 */
    {
        unsigned char pa[16], pb[16], exp[16];
        set_f64(pa, 1.5, 2.5);
        set_f64(pb, 1.5, 4.0);
        init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
        r = run_legacy(0x66, 0xC2, 0, 0, &init);
        CHECK(r.ok == 1);
        memset(exp, 0xFF, 8);
        memset(exp + 8, 0, 8);
        CHECK_XMM(r.cpu, 0, exp);
        init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
        r = run_legacy(0x66, 0xC2, 0, 1, &init);
        CHECK(r.ok == 1);
        memset(exp, 0, 8);
        memset(exp + 8, 0xFF, 8);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* cmpss / cmpsd predicate 0: upper lanes preserved */
    {
        unsigned char pa[16], pb[16], exp[16];
        float va[4] = { 1.5f, 2.5f, 3.5f, 4.5f };
        float vb[4] = { 1.5f, 4.0f, 5.0f, 6.0f };
        memcpy(pa, va, 16);
        memcpy(pb, vb, 16);
        memcpy(exp, pa, 16);
        memset(exp, 0xFF, 4);
        init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
        r = run_legacy(0xF3, 0xC2, 0, 0, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
        memcpy(exp, pa, 16);
        memset(exp, 0, 4);
        init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
        r = run_legacy(0xF3, 0xC2, 0, 1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
        /* cmpsd equal */
        {
            double da[2] = { 2.5, 7.5 };
            double db[2] = { 2.5, 8.5 };
            set_f64(pa, da[0], da[1]);
            set_f64(pb, db[0], db[1]);
            set_f64(exp, da[0], da[1]);
            memset(exp, 0xFF, 8);
            init_simd(&init); memcpy(init.xmm[0], pa, 16); memcpy(init.xmm[1], pb, 16);
            r = run_legacy(0xF2, 0xC2, 0, 0, &init);
            CHECK(r.ok == 1);
            CHECK_XMM(r.cpu, 0, exp);
        }
    }
}

static void test_sse_shuffles(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r;

    /* shufps 0x1B: {A3,A2,B1,B0} */
    {
        unsigned char exp[16];
        memcpy(exp + 0, g_a + 12, 4);
        memcpy(exp + 4, g_a + 8, 4);
        memcpy(exp + 8, g_b + 4, 4);
        memcpy(exp + 12, g_b + 0, 4);
        init_simd(&init);
        r = run_legacy(0, 0xC6, 0, 0x1B, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
        reset_mem();
        init_simd(&init);
        r = run_legacy(0, 0xC6, 1, 0x1B, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* shufpd 0x01: {A1,B0} */
    {
        unsigned char exp[16];
        memcpy(exp, g_a + 8, 8);
        memcpy(exp + 8, g_b, 8);
        init_simd(&init);
        r = run_legacy(0x66, 0xC6, 0, 0x01, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* unpcklps/unpckhps/unpcklpd/unpckhpd */
    {
        unsigned char exp[16];
        memcpy(exp + 0, g_a, 4); memcpy(exp + 4, g_b, 4);
        memcpy(exp + 8, g_a + 4, 4); memcpy(exp + 12, g_b + 4, 4);
        init_simd(&init);
        r = run_legacy(0, 0x14, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        memcpy(exp + 0, g_a + 8, 4); memcpy(exp + 4, g_b + 8, 4);
        memcpy(exp + 8, g_a + 12, 4); memcpy(exp + 12, g_b + 12, 4);
        init_simd(&init);
        r = run_legacy(0, 0x15, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        /* legacy 66 0F 14/15 (unpcklpd/hpd) */
        memcpy(exp + 0, g_a, 8); memcpy(exp + 8, g_b, 8);
        init_simd(&init);
        r = run_legacy(0x66, 0x14, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
        memcpy(exp + 0, g_a + 8, 8); memcpy(exp + 8, g_b + 8, 8);
        init_simd(&init);
        r = run_legacy(0x66, 0x15, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* movmskps / movmskpd */
    {
        unsigned char pa[16];
        set_f32(pa, -1.0f, 1.0f, -2.0f, 2.0f);
        reset_mem(); init_simd(&init); memcpy(init.xmm[0], pa, 16);
        r = run_prog((const unsigned char[]){ 0x0F, 0x50, 0xC0 }, 3, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[0] == 0x5);
        set_f64(pa, -1.5, 2.5);
        reset_mem(); init_simd(&init); memcpy(init.xmm[0], pa, 16);
        r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x50, 0xC0 }, 4, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[0] == 0x1);
    }

    /* movlps / movhps with memory */
    {
        unsigned char exp[16];
        reset_mem();
        memcpy(exp, g_b, 8);
        memcpy(exp + 8, g_a + 8, 8);
        init_simd(&init);
        r = run_legacy(0, 0x12, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        memcpy(exp, g_a, 8);
        memcpy(exp + 8, g_b, 8);
        init_simd(&init);
        r = run_legacy(0, 0x16, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* movlhps / movhlps (register forms) */
    {
        unsigned char exp[16];
        memcpy(exp, g_a, 8);
        memcpy(exp + 8, g_b, 8);
        init_simd(&init);
        r = run_legacy(0, 0x16, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        memcpy(exp, g_b + 8, 8);
        memcpy(exp + 8, g_a + 8, 8);
        init_simd(&init);
        r = run_legacy(0, 0x12, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }
}

static void test_sse_moves(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r;

    /* load forms: movups/movaps/movupd/movapd/movdqa/movdqu from [rdi] */
    {
        static const struct { unsigned char prefix; unsigned char op; } loads[] = {
            { 0, 0x10 }, { 0, 0x28 }, { 0x66, 0x10 }, { 0x66, 0x28 },
            { 0x66, 0x6F }, { 0xF3, 0x6F }
        };
        size_t i;
        for (i = 0; i < sizeof(loads) / sizeof(loads[0]); i++)
        {
            reset_mem();
            init_simd(&init);
            r = run_legacy(loads[i].prefix, loads[i].op, 1, -1, &init);
            CHECK(r.ok == 1);
            CHECK(r.executed == 1);
            CHECK_XMM(r.cpu, 0, g_b);
            CHECK_YMMHI(r.cpu, 0, g_a_hi);
            CHECK(g_mem.reads > 0);
        }
    }

    /* store forms from xmm0 to [rdi] */
    {
        static const struct { unsigned char prefix; unsigned char op; } stores[] = {
            { 0, 0x11 }, { 0, 0x29 }, { 0x66, 0x11 }, { 0x66, 0x29 },
            { 0x66, 0x7F }, { 0xF3, 0x7F }
        };
        size_t i;
        for (i = 0; i < sizeof(stores) / sizeof(stores[0]); i++)
        {
            reset_mem();
            init_simd(&init);
            r = run_legacy(stores[i].prefix, stores[i].op, 1, -1, &init);
            CHECK(r.ok == 1);
            CHECK(r.executed == 1);
            CHECK_DATA(0, g_a, 16);
            CHECK(g_mem.writes > 0);
        }
    }

    /* register moves: movaps/movups/movdqa/movdqu reg,reg */
    {
        static const struct { unsigned char prefix; unsigned char op; } regs[] = {
            { 0, 0x28 }, { 0, 0x10 }, { 0x66, 0x28 }, { 0x66, 0x10 },
            { 0x66, 0x6F }, { 0xF3, 0x6F }
        };
        size_t i;
        for (i = 0; i < sizeof(regs) / sizeof(regs[0]); i++)
        {
            reset_mem();
            init_simd(&init);
            r = run_legacy(regs[i].prefix, regs[i].op, 0, -1, &init);
            CHECK(r.ok == 1);
            CHECK(r.executed == 1);
            CHECK_XMM(r.cpu, 0, g_b);
        }
    }

    /* movss/movsd load, store and reg forms */
    {
        unsigned char exp[16];
        // movss xmm0, [rdi]: low 4 bytes = data, upper 12 bytes cleared
        memset(exp, 0, 16);
        memcpy(exp, g_b, 4);
        reset_mem();
        init_simd(&init);
        r = run_legacy(0xF3, 0x10, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        // movss xmm0, xmm1: low 4 bytes from source, upper 12 bytes of destination preserved
        memcpy(exp, g_a, 16);
        memcpy(exp, g_b, 4);
        init_simd(&init);
        r = run_legacy(0xF3, 0x10, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        // movss [rdi], xmm0: only 4 bytes written
        reset_mem();
        init_simd(&init);
        r = run_legacy(0xF3, 0x11, 1, -1, &init);
        CHECK(r.ok == 1);
        memcpy(exp, g_b, 16);
        memcpy(exp, g_a, 4);
        CHECK_DATA(0, exp, 16);

        // movsd load / store: memory load clears upper 8 bytes
        memset(exp, 0, 16);
        memcpy(exp, g_b, 8);
        reset_mem();
        init_simd(&init);
        r = run_legacy(0xF2, 0x10, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        // movsd xmm0, xmm1: low 8 bytes from source, upper 8 bytes of destination preserved
        memcpy(exp, g_a, 16);
        memcpy(exp, g_b, 8);
        init_simd(&init);
        r = run_legacy(0xF2, 0x10, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        reset_mem();
        init_simd(&init);
        r = run_legacy(0xF2, 0x11, 1, -1, &init);
        CHECK(r.ok == 1);
        memcpy(exp, g_b, 16);
        memcpy(exp, g_a, 8);
        CHECK_DATA(0, exp, 16);
    }

    /* movd / movq between XMM and GPR/memory */
    {
        unsigned char exp[16];
        // 66 0F 6E C1: movd xmm0, ecx
        reset_mem();
        init_simd(&init);
        init.gpr[1] = 0x11223344ULL;
        memset(exp, 0, 16);
        memcpy(exp, &init.gpr[1], 4);
        r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x6E, 0xC1 }, 4, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        // 66 48 0F 6E C1: movq xmm0, rcx
        reset_mem();
        init_simd(&init);
        init.gpr[1] = 0x1122334455667788ULL;
        memset(exp, 0, 16);
        memcpy(exp, &init.gpr[1], 8);
        r = run_prog((const unsigned char[]){ 0x66, 0x48, 0x0F, 0x6E, 0xC1 }, 5, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        // 66 0F 6E 07: movd xmm0, [rdi]
        reset_mem();
        init_simd(&init);
        r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x6E, 0x07 }, 4, &init);
        CHECK(r.ok == 1);
        /* movd xmm0, [rdi]: 4 bytes, upper 12 bytes cleared */
        memset(exp, 0, 16);
        memcpy(exp, g_b, 4);
        CHECK_XMM(r.cpu, 0, exp);

        // F3 0F 7E C1: movq xmm0, xmm1 (upper 8 bytes cleared)
        reset_mem();
        init_simd(&init);
        r = run_prog((const unsigned char[]){ 0xF3, 0x0F, 0x7E, 0xC1 }, 4, &init);
        CHECK(r.ok == 1);
        memset(exp, 0, 16);
        memcpy(exp, g_b, 8);
        CHECK_XMM(r.cpu, 0, exp);

        // 66 0F 7E C1: movd ecx, xmm0
        reset_mem();
        init_simd(&init);
        r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x7E, 0xC1 }, 4, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[1] == 0x04030201ULL);

        // 66 48 0F 7E C1: movq rcx, xmm0
        reset_mem();
        init_simd(&init);
        r = run_prog((const unsigned char[]){ 0x66, 0x48, 0x0F, 0x7E, 0xC1 }, 5, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[1] == 0x0807060504030201ULL);

        // 66 0F 7E 07: movd [rdi], xmm0
        reset_mem();
        init_simd(&init);
        r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x7E, 0x07 }, 4, &init);
        CHECK(r.ok == 1);
        memcpy(exp, g_b, 16);
        memcpy(exp, g_a, 4);
        CHECK_DATA(0, exp, 16);

        // F3 0F 7E 07: movq xmm0, [rdi]
        reset_mem();
        init_simd(&init);
        r = run_prog((const unsigned char[]){ 0xF3, 0x0F, 0x7E, 0x07 }, 4, &init);
        CHECK(r.ok == 1);
        memset(exp, 0, 16);
        memcpy(exp, g_b, 8);
        CHECK_XMM(r.cpu, 0, exp);
    }
}

static void test_sse_cvts(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r;
    unsigned char pa[16], pb[16], exp[16];

    /* cvtsi2ss / cvtsi2sd (32 and 64 bit) */
    reset_mem();
    init_simd(&init);
    init.gpr[1] = 5;
    memcpy(exp, g_a, 16);
    { float f = 5.0f; memcpy(exp, &f, 4); }
    r = run_prog((const unsigned char[]){ 0xF3, 0x0F, 0x2A, 0xC1 }, 4, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    reset_mem();
    init_simd(&init);
    init.gpr[1] = (uint64_t)(int64_t)-7;
    memcpy(exp, g_a, 16);
    { float f = -7.0f; memcpy(exp, &f, 4); }
    r = run_prog((const unsigned char[]){ 0xF3, 0x48, 0x0F, 0x2A, 0xC1 }, 5, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    reset_mem();
    init_simd(&init);
    init.gpr[1] = 3;
    memcpy(exp, g_a, 16);
    { double d = 3.0; memcpy(exp, &d, 8); }
    r = run_prog((const unsigned char[]){ 0xF2, 0x0F, 0x2A, 0xC1 }, 4, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    reset_mem();
    init_simd(&init);
    init.gpr[1] = 9;
    memcpy(exp, g_a, 16);
    { double d = 9.0; memcpy(exp, &d, 8); }
    r = run_prog((const unsigned char[]){ 0xF2, 0x48, 0x0F, 0x2A, 0xC1 }, 5, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* cvttss2si / cvttsd2si / cvtss2si / cvtsd2si */
    reset_mem();
    init_simd(&init);
    set_f32(pa, -3.75f, 0, 0, 0);
    memcpy(init.xmm[1], pa, 16);
    r = run_prog((const unsigned char[]){ 0xF3, 0x0F, 0x2C, 0xC1 }, 4, &init);
    CHECK(r.ok == 1);
    CHECK(r.cpu.gpr[0] == (uint64_t)(int64_t)-3);

    reset_mem();
    init_simd(&init);
    set_f32(pa, 6.0f, 0, 0, 0);
    memcpy(init.xmm[1], pa, 16);
    r = run_prog((const unsigned char[]){ 0xF3, 0x48, 0x0F, 0x2C, 0xC1 }, 5, &init);
    CHECK(r.ok == 1);
    CHECK(r.cpu.gpr[0] == 6);

    reset_mem();
    init_simd(&init);
    set_f64(pa, -4.9, 0);
    memcpy(init.xmm[1], pa, 16);
    r = run_prog((const unsigned char[]){ 0xF2, 0x48, 0x0F, 0x2C, 0xC1 }, 5, &init);
    CHECK(r.ok == 1);
    CHECK(r.cpu.gpr[0] == (uint64_t)(int64_t)-4);

    reset_mem();
    init_simd(&init);
    set_f32(pa, 7.0f, 0, 0, 0);
    memcpy(init.xmm[1], pa, 16);
    r = run_prog((const unsigned char[]){ 0xF3, 0x0F, 0x2D, 0xC1 }, 4, &init);
    CHECK(r.ok == 1);
    CHECK(r.cpu.gpr[0] == 7);

    reset_mem();
    init_simd(&init);
    set_f64(pa, 8.0, 0);
    memcpy(init.xmm[1], pa, 16);
    r = run_prog((const unsigned char[]){ 0xF2, 0x0F, 0x2D, 0xC1 }, 4, &init);
    CHECK(r.ok == 1);
    CHECK(r.cpu.gpr[0] == 8);

    /* cvtdq2ps */
    reset_mem();
    init_simd(&init);
    {
        int32_t ints[4] = { 1, -2, 3, -4 };
        float fs[4] = { 1.0f, -2.0f, 3.0f, -4.0f };
        memcpy(init.xmm[1], ints, 16);
        memcpy(exp, fs, 16);
        r = run_prog((const unsigned char[]){ 0x0F, 0x5B, 0xC1 }, 3, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* cvttps2dq and cvtps2dq */
    reset_mem();
    init_simd(&init);
    {
        float in[4] = { 1.75f, -2.75f, 0.0f, 100.25f };
        int32_t out[4] = { 1, -2, 0, 100 };
        memcpy(init.xmm[1], in, 16);
        memcpy(exp, out, 16);
        r = run_legacy(0xF3, 0x5B, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
        init_simd(&init);
        memcpy(init.xmm[1], in, 16);
        r = run_legacy(0x66, 0x5B, 0, -1, &init);
        CHECK(r.ok == 1);
    }

    /* cvtps2pd / cvtpd2ps / cvtss2sd / cvtsd2ss */
    reset_mem();
    init_simd(&init);
    {
        float in[4] = { 0.5f, 4.0f, 2.0f, 8.0f };
        double out[2] = { 0.5, 4.0 };
        memcpy(init.xmm[1], in, 16);
        memcpy(exp, out, 16);
        r = run_legacy(0, 0x5A, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        double din[2] = { 0.5, 4.0 };
        float fout[2] = { 0.5f, 4.0f };
        memcpy(init.xmm[1], din, 16);
        memset(exp, 0, 16);
        memcpy(exp, fout, 8);
        init_simd(&init);
        memcpy(init.xmm[1], din, 16);
        r = run_legacy(0x66, 0x5A, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        set_f32(pb, 2.5f, 0, 0, 0);
        memcpy(exp, g_a, 16);
        { double d = 2.5; memcpy(exp, &d, 8); }
        init_simd(&init);
        memcpy(init.xmm[1], pb, 16);
        r = run_legacy(0xF3, 0x5A, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        set_f64(pb, 2.5, 0);
        memcpy(exp, g_a, 16);
        { float f = 2.5f; memcpy(exp, &f, 4); }
        init_simd(&init);
        memcpy(init.xmm[1], pb, 16);
        r = run_legacy(0xF2, 0x5A, 0, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* memory source variants for conversions */
    {
        reset_mem();
        memcpy(g_mem.data, "\x05\x00\x00\x00", 4);
        init_simd(&init);
        memcpy(exp, g_a, 16);
        { float f = 5.0f; memcpy(exp, &f, 4); }
        r = run_legacy(0xF3, 0x2A, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);

        reset_mem();
        {
            float in[4] = { 1.0f, -2.0f, 3.0f, -4.0f };
            memcpy(g_mem.data, in, 16);
        }
        init_simd(&init);
        {
            int32_t out[4] = { 1, -2, 3, -4 };
            memcpy(exp, out, 16);
        }
        r = run_legacy(0xF3, 0x5B, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, exp);
    }
}

static void test_sse2_int_ops(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r, m;
    unsigned char exp[16];
    int i;

    /* binary ops: reg and mem forms must agree */
    {
        static const unsigned char ops[] = {
            0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67,
            0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D,
            0x74, 0x75, 0x76,
            0xD1, 0xD2, 0xD3, 0xD4, 0xD5,
            0xDA, 0xDB, 0xDE, 0xDF, 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5,
            0xEA, 0xEB, 0xEE, 0xEF,
            0xF1, 0xF2, 0xF3, 0xF4, 0xF6,
            0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE
        };
        size_t k;
        for (k = 0; k < sizeof(ops); k++)
        {
            exec_legacy_pair(0x66, ops[k], -1, &r, &m);
            check_bytes(r.cpu.xmm[0], m.cpu.xmm[0], 16, __LINE__);
        }
    }

    /* expected results for key ops */
    for (i = 0; i < 16; i++) exp[i] = 0x11;
    init_simd(&init);
    r = run_legacy(0x66, 0xFC, 0, -1, &init); /* paddb */
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    init_simd(&init);
    r = run_legacy(0x66, 0xFE, 0, -1, &init); /* paddd */
    CHECK(r.ok == 1);
    {
        uint32_t a[4], b[4], o[4];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 4; i++) o[i] = a[i] + b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    init_simd(&init);
    r = run_legacy(0x66, 0xFA, 0, -1, &init); /* psubd */
    CHECK(r.ok == 1);
    {
        uint32_t a[4], b[4], o[4];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 4; i++) o[i] = a[i] - b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    init_simd(&init);
    r = run_legacy(0x66, 0xD4, 0, -1, &init); /* paddq */
    CHECK(r.ok == 1);
    {
        uint64_t a[2], b[2], o[2];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 2; i++) o[i] = a[i] + b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    init_simd(&init);
    r = run_legacy(0x66, 0xFB, 0, -1, &init); /* psubq */
    CHECK(r.ok == 1);
    {
        uint64_t a[2], b[2], o[2];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 2; i++) o[i] = a[i] - b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    init_simd(&init);
    r = run_legacy(0x66, 0xDB, 0, -1, &init); /* pand */
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] & g_b[i]);
    CHECK_XMM(r.cpu, 0, exp);

    init_simd(&init);
    r = run_legacy(0x66, 0xEF, 0, -1, &init); /* pxor */
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] ^ g_b[i]);
    CHECK_XMM(r.cpu, 0, exp);

    init_simd(&init);
    r = run_legacy(0x66, 0xEB, 0, -1, &init); /* por */
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_a[i] | g_b[i]);
    CHECK_XMM(r.cpu, 0, exp);

    init_simd(&init);
    r = run_legacy(0x66, 0xDF, 0, -1, &init); /* pandn */
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)((~g_a[i] & 0xFF) & g_b[i]);
    CHECK_XMM(r.cpu, 0, exp);

    init_simd(&init);
    r = run_legacy(0x66, 0x74, 0, -1, &init); /* pcmpeqb A==B: none */
    CHECK(r.ok == 1);
    memset(exp, 0, 16);
    CHECK_XMM(r.cpu, 0, exp);

    /* pcmpeqb xmm0, xmm0: all ones */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x74, 0xC0 }, 4, &init);
    CHECK(r.ok == 1);
    memset(exp, 0xFF, 16);
    CHECK_XMM(r.cpu, 0, exp);

    /* pcmpeqw / pcmpeqd self */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x75, 0xC0 }, 4, &init);
    CHECK(r.ok == 1);
    memset(exp, 0xFF, 16);
    CHECK_XMM(r.cpu, 0, exp);
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x76, 0xC0 }, 4, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* pcmpgtb/w/d: A vs B signed */
    init_simd(&init);
    r = run_legacy(0x66, 0x64, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int8_t a[16], b[16];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 16; i++) exp[i] = a[i] > b[i] ? 0xFF : 0x00;
        CHECK_XMM(r.cpu, 0, exp);
    }
    init_simd(&init);
    r = run_legacy(0x66, 0x65, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int16_t a[8], b[8];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++)
        {
            int16_t v = a[i] > b[i] ? -1 : 0;
            memcpy(exp + i * 2, &v, 2);
        }
        CHECK_XMM(r.cpu, 0, exp);
    }
    init_simd(&init);
    r = run_legacy(0x66, 0x66, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int32_t a[4], b[4];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 4; i++)
        {
            int32_t v = a[i] > b[i] ? -1 : 0;
            memcpy(exp + i * 4, &v, 4);
        }
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pmullw */
    init_simd(&init);
    r = run_legacy(0x66, 0xD5, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint16_t a[8], b[8], o[8];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++) o[i] = (uint16_t)(a[i] * b[i]);
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pmuludq */
    init_simd(&init);
    r = run_legacy(0x66, 0xF4, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint32_t a[4], b[4];
        uint64_t o[2];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        o[0] = (uint64_t)a[0] * b[0];
        o[1] = (uint64_t)a[2] * b[2];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pminub / pmaxub */
    init_simd(&init);
    r = run_legacy(0x66, 0xDA, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = g_a[i] < g_b[i] ? g_a[i] : g_b[i];
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0xDE, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = g_a[i] > g_b[i] ? g_a[i] : g_b[i];
    CHECK_XMM(r.cpu, 0, exp);

    /* pminw / pmaxw (signed) */
    init_simd(&init);
    r = run_legacy(0x66, 0xEA, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int16_t a[8], b[8], o[8];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++) o[i] = a[i] < b[i] ? a[i] : b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    init_simd(&init);
    r = run_legacy(0x66, 0xEE, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int16_t a[8], b[8], o[8];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++) o[i] = a[i] > b[i] ? a[i] : b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pavgb / pavgw */
    init_simd(&init);
    r = run_legacy(0x66, 0xE0, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)((g_a[i] + g_b[i] + 1) >> 1);
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0xE3, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint16_t a[8], b[8], o[8];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++) o[i] = (uint16_t)((a[i] + b[i] + 1) >> 1);
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* psadbw: sum of absolute byte differences per 8-byte block */
    init_simd(&init);
    r = run_legacy(0x66, 0xF6, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint64_t sums[2] = { 0, 0 };
        for (i = 0; i < 8; i++)
        {
            int d = (int)g_a[i] - (int)g_b[i];
            sums[0] += (uint64_t)(d < 0 ? -d : d);
            d = (int)g_a[8 + i] - (int)g_b[8 + i];
            sums[1] += (uint64_t)(d < 0 ? -d : d);
        }
        memcpy(exp, sums, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* packsswb / packuswb / packssdw */
    init_simd(&init);
    r = run_legacy(0x66, 0x63, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int16_t a[8], b[8];
        int8_t o[16];
        int k;
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (k = 0; k < 8; k++)
        {
            int v = a[k] > 127 ? 127 : (a[k] < -128 ? -128 : a[k]);
            o[k] = (int8_t)v;
            v = b[k] > 127 ? 127 : (b[k] < -128 ? -128 : b[k]);
            o[8 + k] = (int8_t)v;
        }
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    init_simd(&init);
    r = run_legacy(0x66, 0x67, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int16_t a[8], b[8];
        uint8_t o[16];
        int k;
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (k = 0; k < 8; k++)
        {
            int v = a[k] < 0 ? 0 : (a[k] > 255 ? 255 : a[k]);
            o[k] = (uint8_t)v;
            v = b[k] < 0 ? 0 : (b[k] > 255 ? 255 : b[k]);
            o[8 + k] = (uint8_t)v;
        }
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    init_simd(&init);
    r = run_legacy(0x66, 0x6B, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int32_t a[4], b[4];
        int16_t o[8];
        int k;
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (k = 0; k < 4; k++)
        {
            int v = a[k] > 32767 ? 32767 : (a[k] < -32768 ? -32768 : a[k]);
            o[k] = (int16_t)v;
            v = b[k] > 32767 ? 32767 : (b[k] < -32768 ? -32768 : b[k]);
            o[4 + k] = (int16_t)v;
        }
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* punpcklbw/lwd/ldq/lqdq */
    init_simd(&init);
    r = run_legacy(0x66, 0x60, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 8; i++) { exp[2 * i] = g_a[i]; exp[2 * i + 1] = g_b[i]; }
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0x68, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 8; i++) { exp[2 * i] = g_a[8 + i]; exp[2 * i + 1] = g_b[8 + i]; }
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0x61, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 4; i++)
    {
        memcpy(exp + 4 * i, g_a + 2 * i, 2);
        memcpy(exp + 4 * i + 2, g_b + 2 * i, 2);
    }
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0x69, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 4; i++)
    {
        memcpy(exp + 4 * i, g_a + 8 + 2 * i, 2);
        memcpy(exp + 4 * i + 2, g_b + 8 + 2 * i, 2);
    }
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0x62, 0, -1, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_a, 4); memcpy(exp + 4, g_b, 4);
    memcpy(exp + 8, g_a + 4, 4); memcpy(exp + 12, g_b + 4, 4);
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0x6A, 0, -1, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_a + 8, 4); memcpy(exp + 4, g_b + 8, 4);
    memcpy(exp + 8, g_a + 12, 4); memcpy(exp + 12, g_b + 12, 4);
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0x6C, 0, -1, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_a, 8); memcpy(exp + 8, g_b, 8);
    CHECK_XMM(r.cpu, 0, exp);
    init_simd(&init);
    r = run_legacy(0x66, 0x6D, 0, -1, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_a + 8, 8); memcpy(exp + 8, g_b + 8, 8);
    CHECK_XMM(r.cpu, 0, exp);

    /* pshufd xmm0, xmm1, 0x1B (reverse dwords of B) */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x70, 0xC1, 0x1B }, 5, &init);
    CHECK(r.ok == 1);
    memcpy(exp + 0, g_b + 12, 4);
    memcpy(exp + 4, g_b + 8, 4);
    memcpy(exp + 8, g_b + 4, 4);
    memcpy(exp + 12, g_b + 0, 4);
    CHECK_XMM(r.cpu, 0, exp);

    /* pshufhw xmm0, xmm1, 0x1B (shuffle high words, low words copied) */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0xF3, 0x0F, 0x70, 0xC1, 0x1B }, 5, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_b, 8);
    {
        unsigned char hi[8];
        memcpy(hi + 0, g_b + 14, 2);
        memcpy(hi + 2, g_b + 12, 2);
        memcpy(hi + 4, g_b + 10, 2);
        memcpy(hi + 6, g_b + 8, 2);
        memcpy(exp + 8, hi, 8);
    }
    CHECK_XMM(r.cpu, 0, exp);

    /* pshuflw xmm0, xmm1, 0x1B (shuffle low words, high words copied) */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0xF2, 0x0F, 0x70, 0xC1, 0x1B }, 5, &init);
    CHECK(r.ok == 1);
    memcpy(exp + 8, g_b + 8, 8);
    {
        unsigned char lo[8];
        memcpy(lo + 0, g_b + 6, 2);
        memcpy(lo + 2, g_b + 4, 2);
        memcpy(lo + 4, g_b + 2, 2);
        memcpy(lo + 6, g_b + 0, 2);
        memcpy(exp, lo, 8);
    }
    CHECK_XMM(r.cpu, 0, exp);

    /* psllw/psrlw/psraw xmm0, 3 (immediate forms, 71 /6 /2 /4) */
    reset_mem();
    init_simd(&init);
    memcpy(init.xmm[0], g_a, 16);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x71, 0xF0, 0x03 }, 5, &init);
    CHECK(r.ok == 1);
    {
        uint16_t a[8];
        memcpy(a, g_a, 16);
        for (i = 0; i < 8; i++) a[i] = (uint16_t)(a[i] << 3);
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x71, 0xD0, 0x02 }, 5, &init); /* psrlw xmm0,2 */
    CHECK(r.ok == 1);
    {
        uint16_t a[8];
        memcpy(a, g_a, 16);
        for (i = 0; i < 8; i++) a[i] = (uint16_t)(a[i] >> 2);
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x71, 0xE0, 0x02 }, 5, &init); /* psraw xmm0,2 */
    CHECK(r.ok == 1);
    {
        int16_t a[8];
        memcpy(a, g_a, 16);
        for (i = 0; i < 8; i++) a[i] = (int16_t)(a[i] >> 2);
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    /* pslld / psrld / psrad xmm0, imm (72) */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x72, 0xF0, 0x04 }, 5, &init);
    CHECK(r.ok == 1);
    {
        uint32_t a[4];
        memcpy(a, g_a, 16);
        for (i = 0; i < 4; i++) a[i] = a[i] << 4;
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x72, 0xD0, 0x04 }, 5, &init);
    CHECK(r.ok == 1);
    {
        uint32_t a[4];
        memcpy(a, g_a, 16);
        for (i = 0; i < 4; i++) a[i] = a[i] >> 4;
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x72, 0xE0, 0x04 }, 5, &init);
    CHECK(r.ok == 1);
    {
        int32_t a[4];
        memcpy(a, g_a, 16);
        for (i = 0; i < 4; i++) a[i] = a[i] >> 4;
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    /* psllq / psrlq / pslldq / psrldq (73) */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x73, 0xF8, 0x04 }, 5, &init);
    CHECK(r.ok == 1);
    {
        uint64_t a[2];
        memcpy(a, g_a, 16);
        a[0] <<= 4; a[1] <<= 4;
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x73, 0xD0, 0x04 }, 5, &init);
    CHECK(r.ok == 1);
    {
        uint64_t a[2];
        memcpy(a, g_a, 16);
        a[0] >>= 4; a[1] >>= 4;
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x73, 0xF0, 0x03 }, 5, &init); /* pslldq xmm0,3 */
    CHECK(r.ok == 1);
    memset(exp, 0, 3);
    memcpy(exp + 3, g_a, 13);
    CHECK_XMM(r.cpu, 0, exp);
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x73, 0xD8, 0x03 }, 5, &init); /* psrldq xmm0,3 */
    CHECK(r.ok == 1);
    memcpy(exp, g_a + 3, 13);
    memset(exp + 13, 0, 3);
    CHECK_XMM(r.cpu, 0, exp);

    /* variable shifts by count in xmm1 (count = 4) */
    reset_mem();
    init_simd(&init);
    memset(init.xmm[1], 0, 16);
    init.xmm[1][0] = 4;
    r = run_legacy(0x66, 0xF2, 0, -1, &init); /* pslld xmm0, xmm1 */
    CHECK(r.ok == 1);
    {
        uint32_t a[4];
        memcpy(a, g_a, 16);
        for (i = 0; i < 4; i++) a[i] = a[i] << 4;
        memcpy(exp, a, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pmovmskb */
    {
        unsigned char pa[16];
        uint32_t expected = 0;
        for (i = 0; i < 16; i++)
        {
            pa[i] = (unsigned char)(((i & 1) ? 0x80 : 0x00) | (unsigned char)(i + 1));
            if (pa[i] & 0x80) expected |= 1u << i;
        }
        reset_mem();
        init_simd(&init);
        memcpy(init.xmm[0], pa, 16);
        memcpy(init.xmm[1], pa, 16);
        r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0xD7, 0xC1 }, 4, &init);
        CHECK(r.ok == 1);
        CHECK((uint32_t)r.cpu.gpr[0] == expected);
    }
}

static void test_sse_map_ops(void)
{
    cpuemu_run_result2 r, m;
    cpuemu_cpu_state init;
    unsigned char exp[16];
    int i;

    /* 0F 38 ops: both forms execute */
    {
        static const unsigned char ops[] = {
            0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
            0x10, 0x14, 0x15, 0x17, 0x1C, 0x1D, 0x1E,
            0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
            0x29, 0x2B, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x37,
            0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40
        };
        size_t k;
        for (k = 0; k < sizeof(ops); k++)
        {
            exec_map_pair(0x38, ops[k], -1, 0, &r, &m);
        }
        /* movntdqa: memory only */
        reset_mem();
        init_simd(&init);
        r = run_map(0x38, 0x2A, 1, -1, &init);
        CHECK(r.ok == 1);
        CHECK(r.executed == 1);
    }

    /* 0F 3A ops with immediates */
    {
        static const struct { unsigned char op; int imm; } ops[] = {
            { 0x08, 0x00 }, { 0x09, 0x00 }, { 0x0A, 0x00 }, { 0x0B, 0x00 },
            { 0x0C, 0x0F }, { 0x0D, 0x03 }, { 0x0E, 0x55 }, { 0x0F, 0x04 },
            { 0x14, 0x03 }, { 0x15, 0x02 }, { 0x16, 0x01 }, { 0x17, 0x00 },
            { 0x20, 0x03 }, { 0x21, 0x10 }, { 0x22, 0x01 },
            { 0x40, 0xFF }, { 0x41, 0xFF }, { 0x42, 0x00 }
        };
        size_t k;
        for (k = 0; k < sizeof(ops) / sizeof(ops[0]); k++)
        {
            exec_map_pair(0x3A, ops[k].op, ops[k].imm, 0, &r, &m);
        }
    }

    /* pshufb: dst A shuffled by mask B */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x00, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++)
    {
        unsigned char mask = g_b[i];
        exp[i] = (mask & 0x80) ? 0x00 : g_a[mask & 0x0F];
    }
    CHECK_XMM(r.cpu, 0, exp);

    /* pabsb/w/d on B (source = rm) */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x1C, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int8_t b[16];
        memcpy(b, g_b, 16);
        for (i = 0; i < 16; i++) exp[i] = (unsigned char)(b[i] < 0 ? -b[i] : b[i]);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x1D, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int16_t b[8];
        uint16_t o[8];
        memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++) o[i] = (uint16_t)(b[i] < 0 ? -b[i] : b[i]);
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x1E, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int32_t b[4];
        uint32_t o[4];
        memcpy(b, g_b, 16);
        for (i = 0; i < 4; i++) o[i] = (uint32_t)(b[i] < 0 ? -b[i] : b[i]);
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pmovsxbw / pmovzxbw / pmovzxbd / pmovsxbd / pmovzxwd / pmovzxdq */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x30, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 8; i++) { exp[2 * i] = g_b[i]; exp[2 * i + 1] = 0; }
    CHECK_XMM(r.cpu, 0, exp);

    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x20, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int8_t b[16];
        int16_t o[8];
        memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++) o[i] = b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x31, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 4; i++)
    {
        exp[4 * i] = g_b[i];
        exp[4 * i + 1] = 0; exp[4 * i + 2] = 0; exp[4 * i + 3] = 0;
    }
    CHECK_XMM(r.cpu, 0, exp);

    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x35, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint32_t b[4];
        uint64_t o[2];
        memcpy(b, g_b, 16);
        o[0] = b[0];
        o[1] = b[1];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pminb/pmaxb (signed bytes), pmind/pmaxd (signed dwords), pminuw/pmaxuw */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x38, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int8_t a[16], b[16];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 16; i++) exp[i] = (unsigned char)(a[i] < b[i] ? a[i] : b[i]);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x3C, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int8_t a[16], b[16];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 16; i++) exp[i] = (unsigned char)(a[i] > b[i] ? a[i] : b[i]);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x39, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int32_t a[4], b[4], o[4];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 4; i++) o[i] = a[i] < b[i] ? a[i] : b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x3E, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint16_t a[8], b[8], o[8];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 8; i++) o[i] = a[i] > b[i] ? a[i] : b[i];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* pcmpeqq / pcmpgtq */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x29, 0, -1, &init);
    CHECK(r.ok == 1);
    memset(exp, 0, 16);
    CHECK_XMM(r.cpu, 0, exp);
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x37, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        int64_t a[2], b[2], o[2];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        for (i = 0; i < 2; i++) o[i] = a[i] > b[i] ? -1 : 0;
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* phaddw / phaddd / phsubw / phsubd */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x01, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint16_t a[8], b[8], o[8];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        o[0] = (uint16_t)(a[0] + a[1]);
        o[1] = (uint16_t)(a[2] + a[3]);
        o[2] = (uint16_t)(a[4] + a[5]);
        o[3] = (uint16_t)(a[6] + a[7]);
        o[4] = (uint16_t)(b[0] + b[1]);
        o[5] = (uint16_t)(b[2] + b[3]);
        o[6] = (uint16_t)(b[4] + b[5]);
        o[7] = (uint16_t)(b[6] + b[7]);
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x06, 0, -1, &init);
    CHECK(r.ok == 1);
    {
        uint32_t a[4], b[4], o[4];
        memcpy(a, g_a, 16); memcpy(b, g_b, 16);
        o[0] = a[0] - a[1];
        o[1] = a[2] - a[3];
        o[2] = b[0] - b[1];
        o[3] = b[2] - b[3];
        memcpy(exp, o, 16);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* ptest sets flags: A & B nonzero -> ZF=0, CF=0; A & B == 0 -> ZF=1 */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x17, 0, -1, &init);
    CHECK(r.ok == 1);
    CHECK((r.cpu.rflags & FLAG_ZF) == 0);
    CHECK((r.cpu.rflags & FLAG_CF) == 0);

    /* palignr xmm0, xmm1, 4: concatenation of A:B shifted right by 4 bytes */
    reset_mem();
    init_simd(&init);
    r = run_map(0x3A, 0x0F, 0, 0x04, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_b + 4, 12);
    memcpy(exp + 12, g_a, 4);
    CHECK_XMM(r.cpu, 0, exp);

    /* blendps xmm0, xmm1, 0x0F: all lanes from xmm1 */
    reset_mem();
    init_simd(&init);
    r = run_map(0x3A, 0x0C, 0, 0x0F, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, g_b);
    reset_mem();
    init_simd(&init);
    r = run_map(0x3A, 0x0C, 0, 0x00, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, g_a);

    /* roundps xmm0, xmm1, 0 (round to nearest even) */
    reset_mem();
    init_simd(&init);
    {
        float in[4] = { 1.4f, 1.6f, -2.5f, 3.5f };
        float out[4] = { 1.0f, 2.0f, -2.0f, 4.0f };
        memcpy(init.xmm[1], in, 16);
        memcpy(exp, out, 16);
    }
    r = run_map(0x3A, 0x08, 0, 0x00, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* pextrb / pextrw / pextrd / pextrq / extractps to register */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x3A, 0x14, 0xC0, 0x03 }, 6, &init);
    CHECK(r.ok == 1);
    CHECK((r.cpu.gpr[0] & 0xFF) == g_a[3]);
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x3A, 0x15, 0xC0, 0x02 }, 6, &init);
    CHECK(r.ok == 1);
    {
        uint16_t v = 0;
        memcpy(&v, g_a + 4, 2);
        CHECK((uint16_t)r.cpu.gpr[0] == v);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x3A, 0x16, 0xC0, 0x01 }, 6, &init);
    CHECK(r.ok == 1);
    {
        uint32_t v = 0;
        memcpy(&v, g_a + 4, 4);
        CHECK((uint32_t)r.cpu.gpr[0] == v);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x48, 0x0F, 0x3A, 0x16, 0xC0, 0x01 }, 7, &init);
    CHECK(r.ok == 1);
    {
        uint64_t v = 0;
        memcpy(&v, g_a + 8, 8);
        CHECK(r.cpu.gpr[0] == v);
    }
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x3A, 0x17, 0xC0, 0x02 }, 6, &init);
    CHECK(r.ok == 1);
    {
        uint32_t v = 0;
        memcpy(&v, g_a + 8, 4);
        CHECK((uint32_t)r.cpu.gpr[0] == v);
    }

    /* pextrd to memory */
    reset_mem();
    init_simd(&init);
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x3A, 0x16, 0x07, 0x01 }, 6, &init);
    CHECK(r.ok == 1);
    {
        unsigned char out[4];
        int expected[4];
        memcpy(out, g_a + 4, 4);
        memcpy(exp, out, 4);
        memcpy(exp, out, 4);
        memcpy(expected, g_a + 4, 4);
        CHECK(memcmp(g_mem.data, expected, 4) == 0);
    }

    /* pinsrb / pinsrw / pinsrd / pinsrq / insertps into xmm0 */
    reset_mem();
    init_simd(&init);
    init.gpr[0] = 0xAB;
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x3A, 0x20, 0xC0, 0x02 }, 6, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_a, 16);
    exp[2] = 0xAB;
    CHECK_XMM(r.cpu, 0, exp);

    reset_mem();
    init_simd(&init);
    init.gpr[0] = 0xBEEF;
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x3A, 0x22, 0xC0, 0x01 }, 6, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_a, 16);
    { uint16_t v = 0xBEEF; memcpy(exp + 4, &v, 2); memcpy(exp + 6, &v, 2); }
    /* pinsrd writes 4 bytes */
    memcpy(exp, g_a, 16);
    { uint32_t v = 0xBEEF; memcpy(exp + 4, &v, 4); }
    CHECK_XMM(r.cpu, 0, exp);

    /* insertps: insert dword from xmm1 lane 1 into xmm0 lane 2 (imm = 0x20|0x10? use 0x20 dst lane 2, src lane 0) */
    reset_mem();
    init_simd(&init);
    r = run_map(0x3A, 0x21, 0, 0x20, &init);
    CHECK(r.ok == 1);
    memcpy(exp, g_a, 16);
    memcpy(exp + 8, g_b, 4);
    CHECK_XMM(r.cpu, 0, exp);

    /* dpps with all-ones mask: horizontal sum of A*B into lane 0 (lanes 1..3 zero) */
    reset_mem();
    init_simd(&init);
    {
        float va[4] = { 1.5f, 2.5f, -3.5f, 4.0f };
        float vb[4] = { 0.5f, 4.0f, 2.0f, 0.25f };
        float sum = va[0]*vb[0] + va[1]*vb[1] + va[2]*vb[2] + va[3]*vb[3];
        memcpy(init.xmm[0], va, 16);
        memcpy(init.xmm[1], vb, 16);
        for (i = 0; i < 4; i++) ((float*)exp)[i] = sum;
    }
    r = run_map(0x3A, 0x40, 0, 0xFF, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);

    /* blendvps: xmm0 is both dst and mask: lanes with MSB=1 come from xmm1 */
    reset_mem();
    init_simd(&init);
    r = run_map(0x38, 0x14, 0, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 4; i++)
    {
        if (g_a[i * 4 + 3] & 0x80)
            memcpy(exp + i * 4, g_b + i * 4, 4);
        else
            memcpy(exp + i * 4, g_a + i * 4, 4);
    }
    CHECK_XMM(r.cpu, 0, exp);

    /* pblendvb / blendvps with explicit mask xmm0: use dedicated encodings:
       pblendvb xmm1, xmm2 (mask in xmm0) via 66 0F 38 10 CA */
    reset_mem();
    init_simd(&init);
    {
        unsigned char mask[16];
        unsigned char c[16];
        memset(mask, 0, 16);
        mask[0] = 0x80; mask[5] = 0x80; mask[10] = 0x80; mask[15] = 0x80;
        memcpy(c, g_c, 16);
        init_simd(&init);
        memcpy(init.xmm[0], mask, 16);
        memcpy(init.xmm[1], g_a, 16);
        memcpy(init.xmm[2], g_b, 16);
        (void)c;
    }
    r = run_prog((const unsigned char[]){ 0x66, 0x0F, 0x38, 0x10, 0xCA }, 5, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (init.xmm[0][i] & 0x80) ? g_b[i] : g_a[i];
    CHECK_XMM(r.cpu, 1, exp);

    (void)test_sse_map_ops;
}

static void init_fp(cpuemu_cpu_state* state)
{
    float fa[4] = { 1.5f, 2.5f, -3.5f, 4.0f };
    float fb[4] = { 0.5f, 4.0f, 2.0f, 0.25f };
    float fc[4] = { 0.5f, 2.0f, 4.0f, 8.0f };
    float fah[4] = { -1.0f, 2.0f, -3.0f, 4.0f };
    float fbh[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float fch[4] = { 2.0f, 2.0f, 2.0f, 2.0f };
    memset(state, 0, sizeof(*state));
    state->rip = CODE_BASE;
    state->rflags = 0x202;
    state->gpr[4] = STACK_BASE + STACK_SIZE / 2;
    state->gpr[7] = DATA_BASE;
    memcpy(state->xmm[0], fa, 16);
    memcpy(state->xmm[1], fb, 16);
    memcpy(state->xmm[2], fc, 16);
    memcpy(state->ymm_hi[0], fah, 16);
    memcpy(state->ymm_hi[1], fbh, 16);
    memcpy(state->ymm_hi[2], fch, 16);
    memcpy(g_mem.data, fb, 16);
    memcpy(g_mem.data + 16, fbh, 16);
}

static void exec_vex_pair(int map, int pp, int L, int W, int vvvv, unsigned char op, int imm, int compare,
                          void (*init_fn)(cpuemu_cpu_state*), cpuemu_run_result2* out_reg, cpuemu_run_result2* out_mem)
{
    cpuemu_cpu_state init;
    reset_mem();
    init_fn(&init);
    *out_reg = run_vex(map, pp, L, W, vvvv, op, 0xC1, imm, &init);
    if (out_reg->ok != 1)
    {
        printf("  vex reg failed: map=%d pp=%d L=%d W=%d vvvv=%d op=0x%02x imm=%d reason=%d vec=%d\n",
               map, pp, L, W, vvvv, op, imm, out_reg->reason, out_reg->exception_vector);
    }
    CHECK(out_reg->ok == 1);
    CHECK(out_reg->executed == 1);
    reset_mem();
    init_fn(&init);
    *out_mem = run_vex(map, pp, L, W, vvvv, op, 0x07, imm, &init);
    CHECK(out_mem->ok == 1);
    CHECK(out_mem->executed == 1);
    if (compare)
    {
        check_bytes(out_reg->cpu.xmm[0], out_mem->cpu.xmm[0], 16, __LINE__);
        check_bytes(out_reg->cpu.ymm_hi[0], out_mem->cpu.ymm_hi[0], 16, __LINE__);
    }
}

static void test_avx_float(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r, m;
    unsigned char exp[16], exphi[16];
    float va[4] = { 1.5f, 2.5f, -3.5f, 4.0f };
    float vb[4] = { 0.5f, 4.0f, 2.0f, 0.25f };
    float vc[4] = { 0.5f, 2.0f, 4.0f, 8.0f };
    float vbh[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float vch[4] = { 2.0f, 2.0f, 2.0f, 2.0f };
    int i;

    /* vaddps L0: C + B, upper YMM cleared */
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 0, 0, 2, 0x58, 0xC1, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] + vb[i];
    CHECK_XMM(r.cpu, 0, exp);
    memset(exphi, 0, 16);
    CHECK_YMMHI(r.cpu, 0, exphi);

    /* vaddps L1: C + B in both halves */
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 1, 0, 2, 0x58, 0xC1, -1, &init);
    CHECK(r.ok == 1);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 4; i++) ((float*)exphi)[i] = vch[i] + vbh[i];
    CHECK_YMMHI(r.cpu, 0, exphi);

    /* mem form agrees for vaddps L1 */
    reset_mem(); init_fp(&init);
    m = run_vex(1, 0, 1, 0, 2, 0x58, 0x07, -1, &init);
    CHECK(m.ok == 1);
    CHECK_XMM(m.cpu, 0, exp);

    /* vsubps / vmulps / vdivps / vminps / vmaxps L0 */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] - vb[i];
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 0, 0, 2, 0x5C, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);

    for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] * vb[i];
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 0, 0, 2, 0x59, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);

    for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] / vb[i];
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 0, 0, 2, 0x5E, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);

    for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] < vb[i] ? vc[i] : vb[i];
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 0, 0, 2, 0x5D, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);

    for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] > vb[i] ? vc[i] : vb[i];
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 0, 0, 2, 0x5F, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);

    /* vsqrtps L0 and L1 (2 operands, vvvv=0) */
    for (i = 0; i < 4; i++) ((float*)exp)[i] = sqrtf(vb[i]);
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 0, 0, 0, 0x51, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);
    memset(exphi, 0, 16);
    CHECK_YMMHI(r.cpu, 0, exphi);
    reset_mem(); init_fp(&init);
    r = run_vex(1, 0, 1, 0, 0, 0x51, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 4; i++) ((float*)exphi)[i] = sqrtf(vbh[i]);
    CHECK_YMMHI(r.cpu, 0, exphi);

    /* scalar vaddss/vaddsd (dst lane0 = C0 + B0, upper lanes from src1 C) */
    memcpy(exp, vc, 16);
    ((float*)exp)[0] = vc[0] + vb[0];
    reset_mem(); init_fp(&init);
    r = run_vex(1, 2, 0, 0, 2, 0x58, 0xC1, -1, &init);
    CHECK(r.ok == 1); CHECK_XMM(r.cpu, 0, exp);
    memset(exphi, 0, 16);
    CHECK_YMMHI(r.cpu, 0, exphi);
    reset_mem(); init_fp(&init);
    m = run_vex(1, 2, 0, 0, 2, 0x58, 0x07, -1, &init);
    CHECK(m.ok == 1); CHECK_XMM(m.cpu, 0, exp);

    /* double packed: use C and B lanes as doubles */
    {
        double dc[2] = { 1.5, 2.5 };
        double db[2] = { 0.5, 4.0 };
        double dch[2] = { 10.0, 20.0 };
        double dbh[2] = { 2.0, 4.0 };
        memcpy(init.xmm[2], dc, 16);
        memcpy(init.xmm[1], db, 16);
        memcpy(init.ymm_hi[2], dch, 16);
        memcpy(init.ymm_hi[1], dbh, 16);
        memcpy(g_mem.data, db, 16);
        memcpy(g_mem.data + 16, dbh, 16);
        reset_mem(); init_fp(&init);
        memcpy(init.xmm[2], dc, 16); memcpy(init.xmm[1], db, 16);
        memcpy(init.ymm_hi[2], dch, 16); memcpy(init.ymm_hi[1], dbh, 16);
        memcpy(g_mem.data, db, 16); memcpy(g_mem.data + 16, dbh, 16);
        r = run_vex(1, 1, 1, 0, 2, 0x58, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        ((double*)exp)[0] = dc[0] + db[0]; ((double*)exp)[1] = dc[1] + db[1];
        CHECK_XMM(r.cpu, 0, exp);
        ((double*)exphi)[0] = dch[0] + dbh[0]; ((double*)exphi)[1] = dch[1] + dbh[1];
        CHECK_YMMHI(r.cpu, 0, exphi);

        reset_mem(); init_fp(&init);
        memcpy(init.xmm[2], dc, 16); memcpy(init.xmm[1], db, 16);
        memcpy(init.ymm_hi[2], dch, 16); memcpy(init.ymm_hi[1], dbh, 16);
        memcpy(g_mem.data, db, 16); memcpy(g_mem.data + 16, dbh, 16);
        r = run_vex(1, 1, 1, 0, 2, 0x59, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        ((double*)exp)[0] = dc[0] * db[0]; ((double*)exp)[1] = dc[1] * db[1];
        CHECK_XMM(r.cpu, 0, exp);

        reset_mem(); init_fp(&init);
        memcpy(init.xmm[2], dc, 16); memcpy(init.xmm[1], db, 16);
        memcpy(init.ymm_hi[2], dch, 16); memcpy(init.ymm_hi[1], dbh, 16);
        memcpy(g_mem.data, db, 16); memcpy(g_mem.data + 16, dbh, 16);
        r = run_vex(1, 1, 0, 0, 2, 0x5C, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        ((double*)exp)[0] = dc[0] - db[0]; ((double*)exp)[1] = dc[1] - db[1];
        CHECK_XMM(r.cpu, 0, exp);

        reset_mem(); init_fp(&init);
        memcpy(init.xmm[2], dc, 16); memcpy(init.xmm[1], db, 16);
        memcpy(g_mem.data, db, 16);
        r = run_vex(1, 3, 0, 0, 2, 0x58, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        ((double*)exp)[0] = dc[0] + db[0]; ((double*)exp)[1] = dc[1];
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* logical ops L0/L1 pair (init_simd gives byte patterns) */
    {
        static const struct { int pp; unsigned char op; int mode; } ops[] = {
            { 0, 0x54, 0 }, { 0, 0x55, 1 }, { 0, 0x56, 2 }, { 0, 0x57, 3 },
            { 1, 0x54, 0 }, { 1, 0x55, 1 }, { 1, 0x56, 2 }, { 1, 0x57, 3 }
        };
        size_t k;
        for (k = 0; k < sizeof(ops) / sizeof(ops[0]); k++)
        {
            int L;
            for (L = 0; L <= 1; L++)
            {
                exec_vex_pair(1, ops[k].pp, L, 0, 2, ops[k].op, -1, 1, init_simd, &r, &m);
                for (i = 0; i < 16; i++)
                {
                    unsigned char c = g_c[i], b = g_b[i];
                    if (ops[k].mode == 0) exp[i] = (unsigned char)(c & b);
                    else if (ops[k].mode == 1) exp[i] = (unsigned char)((~c & 0xFF) & b);
                    else if (ops[k].mode == 2) exp[i] = (unsigned char)(c | b);
                    else exp[i] = (unsigned char)(c ^ b);
                }
                CHECK_XMM(r.cpu, 0, exp);
            }
        }
    }

    /* vaddsubps/pd, vshufps/pd, vunpck*, vcmpps/pd pair checks */
    {
        exec_vex_pair(1, 0, 1, 0, 2, 0xD0, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 1, 1, 0, 2, 0xD0, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 0, 0, 0, 2, 0xC6, 0x1B, 1, init_fp, &r, &m);
        exec_vex_pair(1, 0, 1, 0, 2, 0xC6, 0xE4, 1, init_fp, &r, &m);
        exec_vex_pair(1, 1, 0, 0, 2, 0xC6, 0x01, 1, init_fp, &r, &m);
        exec_vex_pair(1, 0, 1, 0, 2, 0x14, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 0, 1, 0, 2, 0x15, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 1, 0, 0, 2, 0x14, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 1, 0, 0, 2, 0x15, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 0, 0, 0, 2, 0xC2, 0x00, 1, init_fp, &r, &m);
        exec_vex_pair(1, 0, 1, 0, 2, 0xC2, 0x01, 1, init_fp, &r, &m);
        exec_vex_pair(1, 1, 0, 0, 2, 0xC2, 0x00, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0xC2, 0x00, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0xC2, 0x00, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0x58, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x58, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0x59, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x59, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0x5C, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x5C, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0x5D, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x5D, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0x5E, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x5E, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0x5F, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x5F, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 2, 0x51, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x51, -1, 1, init_fp, &r, &m);
    }

    /* vcvtdq2ps / vcvtps2dq / vcvttps2dq / vcvtpd2ps / vcvtps2pd */
    {
        int L;
        for (L = 0; L <= 1; L++)
        {
            exec_vex_pair(1, 0, L, 0, 0, 0x5B, -1, 1, init_simd, &r, &m);
            exec_vex_pair(1, 1, L, 0, 0, 0x5B, -1, 1, init_simd, &r, &m);
            exec_vex_pair(1, 2, L, 0, 0, 0x5B, -1, 1, init_simd, &r, &m);
            exec_vex_pair(1, 0, L, 0, 0, 0x5A, -1, 0, init_fp, &r, &m);
            exec_vex_pair(1, 1, L, 0, 0, 0x5A, -1, 0, init_fp, &r, &m);
        }
        /* vcvtss2sd / vcvtsd2ss (3 operands) */
        exec_vex_pair(1, 2, 0, 0, 2, 0x5A, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 2, 0x5A, -1, 1, init_fp, &r, &m);
        /* fp to int */
        exec_vex_pair(1, 2, 0, 0, 0, 0x2C, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 0, 0x2C, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 2, 0, 0, 0, 0x2D, -1, 1, init_fp, &r, &m);
        exec_vex_pair(1, 3, 0, 0, 0, 0x2D, -1, 1, init_fp, &r, &m);
    }

    /* vcvtsi2ss / vcvtsi2sd with register and memory source */
    {
        int32_t five = 5;
        reset_mem(); init_fp(&init);
        init.gpr[1] = 5;
        r = run_vex(1, 2, 0, 0, 2, 0x2A, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        memcpy(exp, vc, 16);
        { float f = 5.0f; memcpy(exp, &f, 4); }
        CHECK_XMM(r.cpu, 0, exp);
        reset_mem(); init_fp(&init);
        memcpy(g_mem.data, &five, 4);
        m = run_vex(1, 2, 0, 0, 2, 0x2A, 0x07, -1, &init);
        CHECK(m.ok == 1);
        CHECK_XMM(m.cpu, 0, exp);
        reset_mem(); init_fp(&init);
        init.gpr[1] = 5;
        r = run_vex(1, 3, 0, 0, 2, 0x2A, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        memcpy(exp, vc, 16);
        { double d = 5.0; memcpy(exp, &d, 8); }
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* vmovmskps / vmovmskpd / vpmovmskb */
    {
        unsigned char pa[16], pahi[16];
        set_f32(pa, -1.0f, 1.0f, -2.0f, 2.0f);
        set_f32(pahi, 1.0f, -1.0f, 3.0f, -4.0f);
        reset_mem(); init_fp(&init);
        memcpy(init.xmm[1], pa, 16);
        memcpy(init.ymm_hi[1], pahi, 16);
        r = run_vex(1, 0, 0, 0, 0, 0x50, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[0] == 0x5);
        reset_mem(); init_fp(&init);
        memcpy(init.xmm[1], pa, 16);
        memcpy(init.ymm_hi[1], pahi, 16);
        r = run_vex(1, 0, 1, 0, 0, 0x50, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[0] == (0x5 | (0x0A << 4)));
        set_f64(pa, -1.5, 2.5);
        reset_mem(); init_fp(&init);
        memcpy(init.xmm[1], pa, 16);
        r = run_vex(1, 1, 0, 0, 0, 0x50, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[0] == 0x1);
        reset_mem(); init_simd(&init);
        r = run_vex(1, 1, 0, 0, 0, 0xD7, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        CHECK(r.cpu.gpr[0] == 0);
    }
}

static void test_avx_moves(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r;
    unsigned char exp[32];
    int L;

    /* loads: vmovups(10), vmovupd(10 pp1), vmovaps(28), vmovapd(28 pp1), vmovdqa(6F pp1), vmovdqu(6F pp2) */
    {
        static const struct { int pp; unsigned char op; } loads[] = {
            { 0, 0x10 }, { 1, 0x10 }, { 0, 0x28 }, { 1, 0x28 }, { 1, 0x6F }, { 2, 0x6F }
        };
        size_t k;
        for (k = 0; k < sizeof(loads) / sizeof(loads[0]); k++)
        {
            for (L = 0; L <= 1; L++)
            {
                reset_mem(); init_simd(&init);
                r = run_vex(1, loads[k].pp, L, 0, 0, loads[k].op, 0x07, -1, &init);
                CHECK(r.ok == 1);
                CHECK(r.executed == 1);
                CHECK_XMM(r.cpu, 0, g_b);
                if (L) { CHECK_YMMHI(r.cpu, 0, g_b_hi); }
                else { memset(exp, 0, 16); CHECK_YMMHI(r.cpu, 0, exp); }
            }
        }
    }

    /* stores: 11, 29, 7F */
    {
        static const struct { int pp; unsigned char op; } stores[] = {
            { 0, 0x11 }, { 1, 0x11 }, { 0, 0x29 }, { 1, 0x29 }, { 1, 0x7F }, { 2, 0x7F }, { 2, 0xE7 }
        };
        size_t k;
        for (k = 0; k < sizeof(stores) / sizeof(stores[0]); k++)
        {
            for (L = 0; L <= 1; L++)
            {
                reset_mem(); init_simd(&init);
                r = run_vex(1, stores[k].pp, L, 0, 0, stores[k].op, 0x07, -1, &init);
                CHECK(r.ok == 1);
                CHECK(r.executed == 1);
                CHECK_DATA(0, g_a, 16);
                if (L) { CHECK_DATA(16, g_a_hi, 16); }
                else { CHECK_DATA(16, g_b_hi, 16); }
            }
        }
    }

    /* vzeroupper (C5 F8 77) and vzeroall (C5 FC 77) */
    {
        const unsigned char vu[] = { 0xC5, 0xF8, 0x77 };
        const unsigned char va1[] = { 0xC5, 0xFC, 0x77 };
        reset_mem(); init_simd(&init);
        r = run_prog(vu, sizeof(vu), &init);
        CHECK(r.ok == 1);
        CHECK_XMM(r.cpu, 0, g_a);
        CHECK_XMM(r.cpu, 2, g_c);
        memset(exp, 0, 16);
        CHECK_YMMHI(r.cpu, 0, exp);
        CHECK_YMMHI(r.cpu, 2, exp);

        reset_mem(); init_simd(&init);
        r = run_prog(va1, sizeof(va1), &init);
        CHECK(r.ok == 1);
        memset(exp, 0, 32);
        CHECK_XMM(r.cpu, 0, exp);
        CHECK_XMM(r.cpu, 2, exp);
        CHECK_YMMHI(r.cpu, 0, exp);
        CHECK_YMMHI(r.cpu, 2, exp);
    }

    /* vmovd / vmovq */
    {
        reset_mem(); init_simd(&init);
        init.gpr[1] = 0x11223344ULL;
        r = run_vex(1, 1, 0, 0, 0, 0x6E, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        memset(exp, 0, 16);
        memcpy(exp, &init.gpr[1], 4);
        CHECK_XMM(r.cpu, 0, exp);

        reset_mem(); init_simd(&init);
        init.gpr[1] = 0x1122334455667788ULL;
        r = run_vex(1, 1, 0, 1, 0, 0x6E, 0xC1, -1, &init);
        CHECK(r.ok == 1);
        memset(exp, 0, 16);
        memcpy(exp, &init.gpr[1], 8);
        CHECK_XMM(r.cpu, 0, exp);

        /* VEX 66 0F 7E memory store forms: vmovd/vmovq [rdi], xmm0 */
        reset_mem(); init_simd(&init);
        r = run_vex(1, 1, 0, 0, 0, 0x7E, 0x07, -1, &init);
        CHECK(r.ok == 1);
        memcpy(exp, g_b, 16); memcpy(exp, g_a, 4);
        CHECK_DATA(0, exp, 16);
        CHECK_XMM(r.cpu, 0, g_a);
        reset_mem(); init_simd(&init);
        r = run_vex(1, 1, 0, 1, 0, 0x7E, 0x07, -1, &init);
        CHECK(r.ok == 1);
        memcpy(exp, g_b, 16); memcpy(exp, g_a, 8);
        CHECK_DATA(0, exp, 16);
        CHECK_XMM(r.cpu, 0, g_a);
    }
}

static void test_avx_map_ops(void)
{
    cpuemu_cpu_state init;
    cpuemu_run_result2 r, m;
    unsigned char exp[16];
    int i, L;

    /* map1 pp1: vpxor, vpcmpeqq style ops */
    for (L = 0; L <= 1; L++)
    {
        exec_vex_pair(1, 1, L, 0, 2, 0xEF, -1, 1, init_simd, &r, &m);
        for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_c[i] ^ g_b[i]);
        CHECK_XMM(r.cpu, 0, exp);
        for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_c_hi[i] ^ g_b_hi[i]);
        if (L) { CHECK_YMMHI(r.cpu, 0, exp); }
        else { memset(exp, 0, 16); CHECK_YMMHI(r.cpu, 0, exp); }

        exec_vex_pair(1, 1, L, 0, 1, 0x74, -1, 1, init_simd, &r, &m);
        memset(exp, 0xFF, 16);
        CHECK_XMM(r.cpu, 0, exp);
        exec_vex_pair(1, 1, L, 0, 1, 0x75, -1, 1, init_simd, &r, &m);
        memset(exp, 0xFF, 16);
        CHECK_XMM(r.cpu, 0, exp);
        exec_vex_pair(1, 1, L, 0, 1, 0x76, -1, 1, init_simd, &r, &m);
        memset(exp, 0xFF, 16);
        CHECK_XMM(r.cpu, 0, exp);

        exec_vex_pair(1, 1, L, 0, 2, 0xD1, -1, 1, init_simd, &r, &m);
        exec_vex_pair(1, 1, L, 0, 2, 0xD2, -1, 1, init_simd, &r, &m);
        exec_vex_pair(1, 1, L, 0, 2, 0xD3, -1, 1, init_simd, &r, &m);
        exec_vex_pair(1, 1, L, 0, 2, 0xE1, -1, 1, init_simd, &r, &m);
        exec_vex_pair(1, 1, L, 0, 2, 0xE2, -1, 1, init_simd, &r, &m);
        exec_vex_pair(1, 1, L, 0, 2, 0xF1, -1, 1, init_simd, &r, &m);
        exec_vex_pair(1, 1, L, 0, 2, 0xF2, -1, 1, init_simd, &r, &m);
        exec_vex_pair(1, 1, L, 0, 2, 0xF3, -1, 1, init_simd, &r, &m);

        /* vpshufd / vpshufhw / vpshuflw (vvvv must be 0) */
        exec_vex_pair(1, 1, L, 0, 0, 0x70, 0x1B, 1, init_simd, &r, &m);
        exec_vex_pair(1, 2, L, 0, 0, 0x70, 0x1B, 1, init_simd, &r, &m);
        exec_vex_pair(1, 3, L, 0, 0, 0x70, 0x1B, 1, init_simd, &r, &m);
    }

    /* vpmovmskb */
    reset_mem(); init_simd(&init);
    r = run_vex(1, 1, 0, 0, 0, 0xD7, 0xC1, -1, &init);
    CHECK(r.ok == 1);
    CHECK(r.cpu.gpr[0] == 0);

    /* vpsllw/vpsrlw/vpsraw and vpslld/vpsrld/vpsrad and vpsllq/vpsrlq/pslldq/psrldq imm */
    {
        static const struct { unsigned char op; unsigned char modrm; int imm; } shifts[] = {
            { 0x71, 0xF1, 2 }, /* vpsllw xmm0, xmm1, 2 */
            { 0x71, 0xD1, 2 }, /* vpsrlw */
            { 0x71, 0xE1, 2 }, /* vpsraw */
            { 0x72, 0xF1, 3 }, /* vpslld */
            { 0x72, 0xD1, 3 }, /* vpsrld */
            { 0x72, 0xE1, 3 }, /* vpsrad */
            { 0x73, 0xF1, 4 }, /* vpsllq */
            { 0x73, 0xD1, 4 }, /* vpsrlq */
            { 0x73, 0xF9, 5 }, /* vpslldq */
            { 0x73, 0xD9, 5 }  /* vpsrldq */
        };
        size_t k;
        for (k = 0; k < sizeof(shifts) / sizeof(shifts[0]); k++)
        {
            for (L = 0; L <= 1; L++)
            {
                reset_mem(); init_simd(&init);
                r = run_vex(1, 1, L, 0, 0, shifts[k].op, shifts[k].modrm, shifts[k].imm, &init);
                CHECK(r.ok == 1);
                CHECK(r.executed == 1);
            }
        }
        /* expected vpsllw xmm0, xmm1, 2 */
        reset_mem(); init_simd(&init);
        r = run_vex(1, 1, 0, 0, 0, 0x71, 0xF1, 2, &init);
        CHECK(r.ok == 1);
        {
            uint16_t b[8];
            memcpy(b, g_b, 16);
            for (i = 0; i < 8; i++) b[i] = (uint16_t)(b[i] << 2);
            memcpy(exp, b, 16);
            CHECK_XMM(r.cpu, 0, exp);
        }
        /* expected vpslld ymm0, ymm1, 3 */
        reset_mem(); init_simd(&init);
        r = run_vex(1, 1, 1, 0, 0, 0x72, 0xF1, 3, &init);
        CHECK(r.ok == 1);
        {
            uint32_t b[4], bh[4];
            memcpy(b, g_b, 16); memcpy(bh, g_b_hi, 16);
            for (i = 0; i < 4; i++) { b[i] <<= 3; bh[i] <<= 3; }
            memcpy(exp, b, 16);
            CHECK_XMM(r.cpu, 0, exp);
            memcpy(exp, bh, 16);
            CHECK_YMMHI(r.cpu, 0, exp);
        }
        /* vpsrldq xmm0, xmm1, 5 */
        reset_mem(); init_simd(&init);
        r = run_vex(1, 1, 0, 0, 0, 0x73, 0xD9, 5, &init);
        CHECK(r.ok == 1);
        memcpy(exp, g_b + 5, 11);
        memset(exp + 11, 0, 5);
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* map2 pp1 ops: pair checks */
    {
        static const unsigned char ops[] = {
            0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
            0x0C, 0x0D, 0x16, 0x36, 0x45, 0x46, 0x47,
            0x58, 0x59, 0x78, 0x79,
            0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9C, 0x9D, 0x9E, 0x9F,
            0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF,
            0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF
        };
        size_t k;
        for (k = 0; k < sizeof(ops); k++)
        {
            unsigned char op = ops[k];
            int three = ((op >= 0x00 && op <= 0x0D) || op == 0x16 || op == 0x36 || op == 0x45 || op == 0x46 || op == 0x47 ||
                         (op >= 0x96 && op <= 0xBF));
            int vvvv = three ? 2 : 0;
            int W = (op >= 0x96 && op <= 0xBF) ? 1 : 0;
            int scalar_fma = (op >= 0x96 && op <= 0xBF) && ((op & 1) != 0);
            for (L = 0; L <= 1; L++)
            {
                if ((op == 0x16 || op == 0x36) && !L) continue;
                if (scalar_fma && L) continue;
                exec_vex_pair(2, 1, L, W, vvvv, op, -1, three, init_simd, &r, &m);
            }
        }
        /* vptest (vvvv=0) */
        exec_vex_pair(2, 1, 0, 0, 0, 0x17, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 0, 0, 0, 0x0E, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 0, 0, 0, 0x0F, -1, 1, init_simd, &r, &m);

        /* vpabsb/w/d, vpmin/vpmax/vpmulld, vpmovsx/zx, vpackusdw, vpcmpeqq/vpcmpgtq */
        for (L = 0; L <= 1; L++)
        {
            static const unsigned char m2[] = {
                0x1C, 0x1D, 0x1E, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
                0x29, 0x2B, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x37,
                0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40
            };
            size_t k2;
            for (k2 = 0; k2 < sizeof(m2); k2++)
            {
                unsigned char op = m2[k2];
                int two = (op >= 0x1C && op <= 0x1E) || (op >= 0x20 && op <= 0x25) || (op >= 0x30 && op <= 0x35);
                exec_vex_pair(2, 1, L, 0, two ? 0 : 2, op, -1, 1, init_simd, &r, &m);
            }
        }
        /* vpbroadcastss/vpbroadcastb/w/d/q and vbroadcastss */
        exec_vex_pair(2, 1, 0, 0, 0, 0x18, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 1, 0, 0, 0x18, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 0, 0, 0, 0x78, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 0, 0, 0, 0x79, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 0, 0, 0, 0x58, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 0, 0, 0, 0x59, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 1, 0, 0, 0x58, -1, 1, init_simd, &r, &m);
        exec_vex_pair(2, 1, 1, 0, 0, 0x59, -1, 1, init_simd, &r, &m);
    }

    /* vpxor 256 expected */
    reset_mem(); init_simd(&init);
    r = run_vex(1, 1, 1, 0, 2, 0xEF, 0xC1, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_c[i] ^ g_b[i]);
    CHECK_XMM(r.cpu, 0, exp);
    for (i = 0; i < 16; i++) exp[i] = (unsigned char)(g_c_hi[i] ^ g_b_hi[i]);
    CHECK_YMMHI(r.cpu, 0, exp);

    /* vpshufb expected */
    reset_mem(); init_simd(&init);
    r = run_vex(2, 1, 0, 0, 2, 0x00, 0xC1, -1, &init);
    CHECK(r.ok == 1);
    for (i = 0; i < 16; i++)
    {
        unsigned char mask = g_b[i];
        exp[i] = (mask & 0x80) ? 0x00 : g_c[mask & 0x0F];
    }
    CHECK_XMM(r.cpu, 0, exp);

    /* FMA expected: dst=xmm0(A), src1=vvvv=xmm2(C), src2=rm=xmm1(B) */
    {
        float va[4] = { 1.5f, 2.5f, -3.5f, 4.0f };
        float vb[4] = { 0.5f, 4.0f, 2.0f, 0.25f };
        float vc[4] = { 0.5f, 2.0f, 4.0f, 8.0f };
        float vah[4] = { -1.0f, 2.0f, -3.0f, 4.0f };
        float vbh[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        float vch[4] = { 2.0f, 2.0f, 2.0f, 2.0f };
        unsigned char exph[16];

        reset_mem(); init_fp(&init);
        r = run_vex(2, 1, 1, 0, 2, 0x98, 0xC1, -1, &init); /* vfmadd132ps ymm */
        CHECK(r.ok == 1);
        for (i = 0; i < 4; i++) ((float*)exp)[i] = va[i] * vb[i] + vc[i];
        CHECK_XMM(r.cpu, 0, exp);
        for (i = 0; i < 4; i++) ((float*)exph)[i] = vah[i] * vbh[i] + vch[i];
        CHECK_YMMHI(r.cpu, 0, exph);

        reset_mem(); init_fp(&init);
        r = run_vex(2, 1, 0, 0, 2, 0xA8, 0xC1, -1, &init); /* vfmadd213ps xmm */
        CHECK(r.ok == 1);
        for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] * va[i] + vb[i];
        CHECK_XMM(r.cpu, 0, exp);

        reset_mem(); init_fp(&init);
        r = run_vex(2, 1, 0, 0, 2, 0xB8, 0xC1, -1, &init); /* vfmadd231ps xmm */
        CHECK(r.ok == 1);
        for (i = 0; i < 4; i++) ((float*)exp)[i] = vc[i] * vb[i] + va[i];
        CHECK_XMM(r.cpu, 0, exp);
    }

    /* AES pair checks */
    exec_vex_pair(2, 1, 0, 0, 0, 0xDB, -1, 1, init_simd, &r, &m); /* vaesimc */
    exec_vex_pair(2, 1, 0, 0, 2, 0xDC, -1, 1, init_simd, &r, &m); /* vaesenc */
    exec_vex_pair(2, 1, 0, 0, 2, 0xDD, -1, 1, init_simd, &r, &m); /* vaesenclast */
    exec_vex_pair(2, 1, 0, 0, 2, 0xDE, -1, 1, init_simd, &r, &m); /* vaesdec */
    exec_vex_pair(2, 1, 0, 0, 2, 0xDF, -1, 1, init_simd, &r, &m); /* vaesdeclast */

    /* map3 pp1 ops */
    {
        static const struct { unsigned char op; int imm; int three; int compare; } m3[] = {
            { 0x00, 0x1B, 0, 1 }, /* vpermq */
            { 0x01, 0x1B, 0, 1 }, /* vpermpd */
            { 0x02, 0x0F, 1, 1 }, /* vpblendd */
            { 0x04, 0x1B, 0, 1 }, /* vpermilps imm */
            { 0x05, 0x01, 0, 1 }, /* vpermilpd imm */
            { 0x06, 0x20, 1, 1 }, /* vperm2f128 */
            { 0x46, 0x20, 1, 1 }, /* vperm2i128 */
            { 0x08, 0x00, 0, 1 }, /* vroundps */
            { 0x09, 0x00, 0, 1 }, /* vroundpd */
            { 0x0A, 0x00, 1, 1 }, /* vroundss */
            { 0x0B, 0x00, 1, 1 }, /* vroundsd */
            { 0x0C, 0x0F, 1, 1 }, /* vblendps */
            { 0x0D, 0x03, 1, 1 }, /* vblendpd */
            { 0x0E, 0x55, 1, 1 }, /* vpblendw */
            { 0x0F, 0x04, 1, 1 }, /* vpalignr */
            { 0x18, 0x01, 1, 1 }, /* vinsertf128 */
            { 0x38, 0x01, 1, 1 }, /* vinserti128 */
            { 0x19, 0x01, 1, 0 }, /* vextractf128 */
            { 0x39, 0x01, 1, 0 }, /* vextracti128 */
            { 0x40, 0xFF, 1, 1 }, /* vdpps */
            { 0x41, 0xFF, 1, 1 }, /* vdppd */
            { 0x42, 0x00, 1, 1 }, /* vmpsadbw */
            { 0x4A, 0x30, 1, 1 }, /* vblendvps */
            { 0x4B, 0x30, 1, 1 }, /* vblendvpd */
            { 0x4C, 0x30, 1, 1 }, /* vpblendvb */
            { 0xDF, 0x01, 0, 1 }  /* vaeskeygenassist */
        };
        size_t k;
        for (k = 0; k < sizeof(m3) / sizeof(m3[0]); k++)
        {
            for (L = 0; L <= 1; L++)
            {
                if (m3[k].op == 0x00 || m3[k].op == 0x01 || m3[k].op == 0x06 || m3[k].op == 0x46) { if (!L) continue; }
                if ((m3[k].op == 0x18 || m3[k].op == 0x38 || m3[k].op == 0x19 || m3[k].op == 0x39) && !L) continue;
                if ((m3[k].op == 0x0A || m3[k].op == 0x0B || m3[k].op == 0x41 || m3[k].op == 0xDF) && L) continue;
                exec_vex_pair(3, 1, L, 0, m3[k].three ? 2 : 0, m3[k].op, m3[k].imm, m3[k].compare, init_simd, &r, &m);
            }
        }
    }
}

int main(void)
{
    test_sse_float_arith();
    test_sse_compare();
    test_sse_shuffles();
    test_sse_moves();
    test_sse_cvts();
    test_sse2_int_ops();
    test_sse_map_ops();
    test_avx_float();
    test_avx_moves();
    test_avx_map_ops();

    printf("%d/%d simd checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
