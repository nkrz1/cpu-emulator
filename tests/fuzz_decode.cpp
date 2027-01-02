/*
 * Decoder fuzzer.
 * Runs random byte buffers through cpuemu_run_memory in x64 and x32 mode.
 * The goal is simple: never crash, never hang, always return a valid result.
 */

#include "cpuemu.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

constexpr uint64_t code_base = 0x10000000ULL;
constexpr uint64_t stack_base = 0x20000000ULL;
constexpr size_t code_size = 4096;
constexpr size_t stack_size = 0x10000;
constexpr uint64_t sentinel_x64 = 0xDEADBEEFDEADBEEFULL;
constexpr uint64_t sentinel_x32 = 0xDEADBEEFULL;
constexpr size_t budget = 10000;

struct memory_ctx
{
    uint8_t code[code_size];
    uint8_t stack[stack_size];
};

static bool read_mem(void* user, uint64_t address, void* buffer, size_t length)
{
    memory_ctx* mem = static_cast<memory_ctx*>(user);

    if (address >= code_base && address + length <= code_base + code_size)
    {
        std::memcpy(buffer, mem->code + (address - code_base), length);
        return true;
    }

    if (address >= stack_base && address + length <= stack_base + stack_size)
    {
        std::memcpy(buffer, mem->stack + (address - stack_base), length);
        return true;
    }

    return false;
}

static bool write_mem(void* user, uint64_t address, const void* buffer, size_t length)
{
    memory_ctx* mem = static_cast<memory_ctx*>(user);

    if (address >= stack_base && address + length <= stack_base + stack_size)
    {
        std::memcpy(mem->stack + (address - stack_base), buffer, length);
        return true;
    }

    return false;
}

struct rng_state
{
    uint64_t value;
};

static uint64_t rng_next(rng_state& rng)
{
    uint64_t x = rng.value;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    rng.value = x;
    return x;
}

struct counters
{
    uint64_t iterations = 0;
    uint64_t stops[8] = { };
    uint64_t bad_results = 0;
};

static memory_ctx* g_mem = nullptr;

static void run_one(const uint8_t* bytes, size_t size, uint32_t mode, rng_state& rng, counters& stats, uint64_t seed, uint64_t index)
{
    std::memset(g_mem, 0, sizeof(*g_mem));
    std::memcpy(g_mem->code, bytes, size);

    cpuemu_cpu_state init;
    std::memset(&init, 0, sizeof(init));
    init.rip = code_base;
    init.rflags = 0x202;
    init.mode = mode;
    init.gpr[4] = (mode == CPUEMU_MODE_X32) ? (stack_base + stack_size - 4) : (stack_base + stack_size - 8);
    for (int i = 0; i < 16; i++)
    {
        if (i == 4 || i == 0)
        {
            continue;
        }
        init.gpr[i] = rng_next(rng);
    }
    init.gpr[0] = rng_next(rng) & 0xFFFFFFFFULL;

    const uint64_t stop = (mode == CPUEMU_MODE_X32) ? sentinel_x32 : sentinel_x64;
    const uint64_t stop_bytes = (mode == CPUEMU_MODE_X32) ? 4u : 8u;
    std::memcpy(g_mem->stack + (init.gpr[4] - stack_base), &stop, static_cast<size_t>(stop_bytes));

    const cpuemu_run_result2 res = cpuemu_run_memory(read_mem, write_mem, nullptr, g_mem, &init, stop, budget);

    bool bad = false;
    if (res.reason < CPUEMU_STOP_ADDRESS || res.reason > CPUEMU_STOP_EXCEPTION)
    {
        bad = true;
    }
    if ((res.ok == 1) != (res.reason == CPUEMU_STOP_ADDRESS))
    {
        bad = true;
    }
    if (res.reason == CPUEMU_STOP_EXCEPTION && res.exception_vector < 0)
    {
        bad = true;
    }

    if (bad)
    {
        stats.bad_results++;
        std::printf("BAD RESULT seed=0x%llx index=%llu mode=%s size=%zu reason=%d ok=%d vector=%d bytes=",
            (unsigned long long)seed,
            (unsigned long long)index,
            mode == CPUEMU_MODE_X32 ? "x32" : "x64",
            size,
            res.reason,
            res.ok,
            res.exception_vector);
        for (size_t i = 0; i < size; i++)
        {
            std::printf("%02x", bytes[i]);
        }
        std::printf("\n");
        return;
    }

    stats.stops[res.reason]++;
}

int main(int argc, char** argv)
{
    uint64_t iterations = 20000;
    uint64_t seed = 0xC0FFEE1234567890ULL;

    if (argc > 1)
    {
        iterations = std::strtoull(argv[1], nullptr, 10);
    }
    if (argc > 2)
    {
        seed = std::strtoull(argv[2], nullptr, 0);
    }

    g_mem = static_cast<memory_ctx*>(std::malloc(sizeof(memory_ctx)));
    if (!g_mem)
    {
        return 1;
    }

    rng_state rng{ seed };
    counters stats;

    std::printf("decode fuzz: iterations=%llu seed=0x%llx\n",
        (unsigned long long)iterations,
        (unsigned long long)seed);

    /* Hand-picked nasty buffers. */
    static const uint8_t nasty_00[] = { 0x00 };
    static const uint8_t nasty_ff[] = { 0xFF };
    static const uint8_t nasty_ffff[] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    static const uint8_t nasty_0f0f[] = { 0x0F, 0x0F };
    static const uint8_t nasty_prefixes[] = { 0x66, 0x66, 0x66, 0x66, 0x67, 0x67, 0xF2, 0xF3, 0x2E, 0x3E, 0x26, 0x36, 0x64, 0x65, 0x90 };
    static const uint8_t nasty_rex[] = { 0x48, 0x49, 0x4C, 0x4F, 0x48, 0x48, 0x48, 0x48, 0x48, 0x48, 0x48, 0x48, 0x48, 0x48, 0x48 };
    static const uint8_t nasty_vex[] = { 0xC4, 0xE1, 0x7E, 0x6F, 0xC0, 0xC5, 0xF8, 0x77, 0xC3 };
    static const uint8_t nasty_vex_bad[] = { 0xC4, 0xFF, 0xFF, 0xFF, 0xFF };
    static const uint8_t nasty_lock[] = { 0xF0, 0xF0, 0xF0, 0x90 };
    static const uint8_t nasty_nops[] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0xC3 };

    struct nasty_entry
    {
        const char* name;
        const uint8_t* bytes;
        size_t size;
    };
    const nasty_entry nasty[] = {
        { "all_00", nasty_00, sizeof(nasty_00) },
        { "all_ff", nasty_ff, sizeof(nasty_ff) },
        { "ff_x15", nasty_ffff, sizeof(nasty_ffff) },
        { "0f_0f", nasty_0f0f, sizeof(nasty_0f0f) },
        { "prefix_run", nasty_prefixes, sizeof(nasty_prefixes) },
        { "rex_run", nasty_rex, sizeof(nasty_rex) },
        { "vex", nasty_vex, sizeof(nasty_vex) },
        { "vex_bad", nasty_vex_bad, sizeof(nasty_vex_bad) },
        { "lock_run", nasty_lock, sizeof(nasty_lock) },
        { "nops", nasty_nops, sizeof(nasty_nops) }
    };

    for (const auto& entry : nasty)
    {
        for (uint32_t mode : { static_cast<uint32_t>(CPUEMU_MODE_X64), static_cast<uint32_t>(CPUEMU_MODE_X32) })
        {
            run_one(entry.bytes, entry.size, mode, rng, stats, 0, 0);
            stats.iterations++;
        }
    }

    uint8_t buffer[32];

    for (uint64_t i = 0; i < iterations; i++)
    {
        const size_t size = 1 + static_cast<size_t>(rng_next(rng) % sizeof(buffer));
        const uint32_t mode = (rng_next(rng) & 1) ? CPUEMU_MODE_X32 : CPUEMU_MODE_X64;

        for (size_t j = 0; j < size; j++)
        {
            /* Bias toward common prefixes now and then. */
            const uint64_t pick = rng_next(rng);
            switch (pick % 16)
            {
                case 0: buffer[j] = 0x66; break;
                case 1: buffer[j] = 0x67; break;
                case 2: buffer[j] = 0xF2; break;
                case 3: buffer[j] = 0xF3; break;
                case 4: buffer[j] = 0x0F; break;
                case 5: buffer[j] = static_cast<uint8_t>(0x40 + (pick >> 8) % 16); break;
                case 6: buffer[j] = 0xC4; break;
                case 7: buffer[j] = 0xC5; break;
                default: buffer[j] = static_cast<uint8_t>(pick >> 8); break;
            }
        }

        run_one(buffer, size, mode, rng, stats, seed, i);
        stats.iterations++;
    }

    std::printf("decode fuzz: %llu stops (address=%llu budget=%llu fault=%llu memory=%llu null_rip=%llu exception=%llu)\n",
        (unsigned long long)stats.iterations,
        (unsigned long long)stats.stops[CPUEMU_STOP_ADDRESS],
        (unsigned long long)stats.stops[CPUEMU_STOP_BUDGET],
        (unsigned long long)stats.stops[CPUEMU_STOP_FAULT],
        (unsigned long long)stats.stops[CPUEMU_STOP_MEMORY],
        (unsigned long long)stats.stops[CPUEMU_STOP_NULL_RIP],
        (unsigned long long)stats.stops[CPUEMU_STOP_EXCEPTION]);

    std::free(g_mem);

    if (stats.bad_results != 0)
    {
        std::printf("decode fuzz: FAILED (%llu bad results)\n", (unsigned long long)stats.bad_results);
        return 1;
    }

    std::printf("decode fuzz: OK\n");
    return 0;
}
