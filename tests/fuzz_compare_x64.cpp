/*
 * Random differential fuzzer for x64 mode.
 * Generates random register-only programs (no rsp, no memory, final ret),
 * runs the same bytes on the real CPU through tests/native_capture_x64.asm and
 * in cpuemu x64 mode, then compares rax/rcx/rdx/rbx/rbp/rsi/rdi/r8..r15 and
 * the flags CF, PF, ZF, SF, OF (mask 0x8C5). AF is excluded because logic and
 * shift instructions leave it undefined on a real CPU.
 */

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "cpuemu.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

constexpr std::uint64_t code_base = 0x10000000;
constexpr std::uint64_t stack_base = 0x20000000;
constexpr std::size_t stack_size = 0x100000;
constexpr std::uint64_t sentinel = 0xDEADBEEFDEADBEEFULL;
constexpr std::uint64_t flags_mask = 0x8C5; /* CF, PF, ZF, SF, OF */

struct capture
{
	std::uint64_t gpr[ 16 ];
	std::uint64_t rflags;
};

extern "C" void native_capture_call(void* fn, capture* out);

static const std::uint64_t initial_gprs[ 16 ] = {
	0x1111111111111111ULL,
	0x2222222222222222ULL,
	0x3333333333333333ULL,
	0x4444444444444444ULL,
	0x0000000000000000ULL, /* rsp: not compared */
	0x7777777777777777ULL,
	0x5555555555555555ULL,
	0x6666666666666666ULL,
	0x0123456789ABCDEFULL,
	0x0FEDCBA987654321ULL,
	0x1111222233334444ULL,
	0x5555666677778888ULL,
	0x9999AAAABBBBCCCCULL,
	0x0DDDDEEEEFFFF0000ULL,
	0x0A0B0C0D0E0F0102ULL,
	0x0F1E2D3C4B5A6978ULL
};

static void run_native(const std::uint8_t* code, std::size_t size, capture& out)
{
	std::memset(&out, 0, sizeof(out));
	void* mem = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!mem)
	{
		return;
	}
	std::memcpy(mem, code, size);
	FlushInstructionCache(GetCurrentProcess(), mem, size);
	native_capture_call(mem, &out);
	VirtualFree(mem, 0, MEM_RELEASE);
}

struct emu_memory
{
	std::uint8_t code[ 4096 ];
	std::uint8_t stack[ stack_size ];
};

static bool read_mem(void* user, std::uint64_t address, void* buffer, std::size_t length)
{
	emu_memory* mem = static_cast<emu_memory*>(user);

	if (address >= code_base && address + length <= code_base + sizeof(mem->code))
	{
		std::memcpy(buffer, mem->code + (address - code_base), length);
		return true;
	}

	if (address >= stack_base && address + length <= stack_base + sizeof(mem->stack))
	{
		std::memcpy(buffer, mem->stack + (address - stack_base), length);
		return true;
	}

	return false;
}

static bool write_mem(void* user, std::uint64_t address, const void* buffer, std::size_t length)
{
	emu_memory* mem = static_cast<emu_memory*>(user);

	if (address >= stack_base && address + length <= stack_base + sizeof(mem->stack))
	{
		std::memcpy(mem->stack + (address - stack_base), buffer, length);
		return true;
	}

	return false;
}

static bool run_emulator(emu_memory& mem, const std::uint8_t* bytes, std::size_t size, cpuemu_cpu_state& final_state)
{
	std::memset(&mem, 0, sizeof(mem));
	std::memcpy(mem.code, bytes, size);

	cpuemu_cpu_state init;
	std::memset(&init, 0, sizeof(init));
	std::memcpy(init.gpr, initial_gprs, sizeof(init.gpr));
	init.gpr[ 4 ] = stack_base + stack_size - 8;
	init.rip = code_base;
	init.rflags = 0x202;
	init.mode = CPUEMU_MODE_X64;

	std::memcpy(mem.stack + stack_size - 8, &sentinel, 8);

	const auto result = cpuemu_run_memory(read_mem, write_mem, nullptr, &mem, &init, sentinel, 100000);
	final_state = result.cpu;
	return result.ok == 1;
}

static std::uint64_t g_rng = 0x123456789ABCDEFULL;

static auto rng_next() -> std::uint64_t
{
	std::uint64_t x = g_rng;
	x ^= x << 13;
	x ^= x >> 7;
	x ^= x << 17;
	g_rng = x;
	return x;
}

/* Registers usable as general operands: all except rsp (4). */
static const std::uint8_t usable_regs[] = { 0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
/* Registers usable as a lea base with mod=01: exclude rsp and r12 (rm=4 needs SIB). */
static const std::uint8_t lea_bases[] = { 0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 13, 14, 15 };

static auto random_reg() -> std::uint8_t
{
	return usable_regs[ rng_next() % (sizeof(usable_regs) / sizeof(usable_regs[0])) ];
}

static auto random_base() -> std::uint8_t
{
	return lea_bases[ rng_next() % (sizeof(lea_bases) / sizeof(lea_bases[0])) ];
}

struct program
{
	std::uint8_t bytes[ 256 ];
	std::size_t size;
};

static void emit(program& p, std::uint8_t b)
{
	p.bytes[ p.size++ ] = b;
}

static void emit32(program& p, std::uint32_t v)
{
	emit(p, static_cast<std::uint8_t>(v & 0xFF));
	emit(p, static_cast<std::uint8_t>((v >> 8) & 0xFF));
	emit(p, static_cast<std::uint8_t>((v >> 16) & 0xFF));
	emit(p, static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

static void emit64(program& p, std::uint64_t v)
{
	emit32(p, static_cast<std::uint32_t>(v & 0xFFFFFFFFULL));
	emit32(p, static_cast<std::uint32_t>(v >> 32));
}

static void emit_rex(program& p, bool w, std::uint8_t reg, std::uint8_t rm)
{
	std::uint8_t rex = 0x40;
	if (w) rex |= 0x08;
	if (reg >= 8) rex |= 0x04;
	if (rm >= 8) rex |= 0x01;
	if (rex != 0x40)
	{
		emit(p, rex);
	}
}

static void emit_modrm(program& p, std::uint8_t mod, std::uint8_t reg, std::uint8_t rm)
{
	emit(p, static_cast<std::uint8_t>((mod << 6) | ((reg & 7) << 3) | (rm & 7)));
}

static void generate_instruction(program& p)
{
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	const std::uint8_t base = random_base();
	const bool wide = (rng_next() & 1) != 0;
	const std::uint8_t kind = static_cast<std::uint8_t>(rng_next() % 24);
	const std::uint8_t flag_cc = static_cast<std::uint8_t>(rng_next() % 16);

	switch (kind)
	{
		case 0: /* add r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x01);
			emit_modrm(p, 3, src, dst);
			break;
		case 1: /* sub r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x29);
			emit_modrm(p, 3, src, dst);
			break;
		case 2: /* adc r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x11);
			emit_modrm(p, 3, src, dst);
			break;
		case 3: /* sbb r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x19);
			emit_modrm(p, 3, src, dst);
			break;
		case 4: /* and r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x21);
			emit_modrm(p, 3, src, dst);
			break;
		case 5: /* or r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x09);
			emit_modrm(p, 3, src, dst);
			break;
		case 6: /* xor r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x31);
			emit_modrm(p, 3, src, dst);
			break;
		case 7: /* cmp r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x39);
			emit_modrm(p, 3, src, dst);
			break;
		case 8: /* test r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x85);
			emit_modrm(p, 3, src, dst);
			break;
		case 9: /* mov r,r */
			emit_rex(p, wide, src, dst);
			emit(p, 0x89);
			emit_modrm(p, 3, src, dst);
			break;
		case 10: /* mov r64, imm64 */
			emit_rex(p, true, 0, dst);
			emit(p, static_cast<std::uint8_t>(0xB8 + (dst & 7)));
			emit64(p, rng_next());
			break;
		case 11: /* mov r32, imm32 (zero-extends) */
			emit_rex(p, false, 0, dst);
			emit(p, static_cast<std::uint8_t>(0xB8 + (dst & 7)));
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		case 12: /* alu r64, imm8 */
		{
			const std::uint8_t extension = static_cast<std::uint8_t>(rng_next() % 8);
			emit_rex(p, true, 0, dst);
			emit(p, 0x83);
			emit_modrm(p, 3, extension, dst);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		}
		case 13: /* inc r64 */
			emit_rex(p, true, 0, dst);
			emit(p, 0xFF);
			emit_modrm(p, 3, 0, dst);
			break;
		case 14: /* dec r64 */
			emit_rex(p, true, 0, dst);
			emit(p, 0xFF);
			emit_modrm(p, 3, 1, dst);
			break;
		case 15: /* neg or not r64 */
			emit_rex(p, true, 0, dst);
			emit(p, 0xF7);
			emit_modrm(p, 3, (rng_next() & 1) ? 3 : 2, dst);
			break;
		case 16: /* imul r64,r64 */
			emit_rex(p, true, dst, src);
			emit(p, 0x0F);
			emit(p, 0xAF);
			emit_modrm(p, 3, dst, src);
			/* SF/ZF/PF are undefined after imul; add eax,0 sets defined flags. */
			emit(p, 0x83);
			emit(p, 0xC0);
			emit(p, 0x00);
			break;
		case 17: /* bswap r64 */
			emit_rex(p, true, 0, dst);
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0xC8 + (dst & 7)));
			break;
		case 18: /* lea r64,[base+disp8] */
			emit_rex(p, true, dst, base);
			emit(p, 0x8D);
			emit_modrm(p, 1, dst, base);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		case 19: /* shift by 1: shl/shr/sar */
		{
			static const std::uint8_t shift_ext[] = { 4, 5, 7 };
			emit_rex(p, true, 0, dst);
			emit(p, 0xD1);
			emit_modrm(p, 3, shift_ext[ rng_next() % 3 ], dst);
			break;
		}
		case 20: /* xchg r64,r64 */
			emit_rex(p, true, src, dst);
			emit(p, 0x87);
			emit_modrm(p, 3, src, dst);
			break;
		case 21: /* movzx/movsx r64, r/m8 */
			emit_rex(p, true, dst, src);
			emit(p, 0x0F);
			emit(p, (rng_next() & 1) ? 0xBE : 0xB6);
			emit_modrm(p, 3, dst, src);
			break;
		case 22: /* movsxd r64, r/m32 */
			emit_rex(p, true, dst, src);
			emit(p, 0x63);
			emit_modrm(p, 3, dst, src);
			break;
		default: /* cmovcc r64,r64 */
			emit_rex(p, true, dst, src);
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0x40 + flag_cc));
			emit_modrm(p, 3, dst, src);
			break;
	}
}

static bool same_gprs(const capture& native, const cpuemu_cpu_state& emu)
{
	for (int i = 0; i < 16; i++)
	{
		if (i == 4) continue; /* rsp differs by construction */
		if (native.gpr[ i ] != emu.gpr[ i ])
		{
			return false;
		}
	}
	return true;
}

int main(int argc, char** argv)
{
	std::uint64_t programs = 2000;

	if (argc > 1)
	{
		programs = std::strtoull(argv[1], nullptr, 10);
	}
	if (argc > 2)
	{
		g_rng = std::strtoull(argv[2], nullptr, 0);
	}

	const std::uint64_t seed = g_rng;

	emu_memory* mem = static_cast<emu_memory*>(std::malloc(sizeof(emu_memory)));
	if (!mem)
	{
		return 1;
	}

	std::printf("x64 fuzz compare: programs=%llu seed=0x%llx\n",
		static_cast<unsigned long long>(programs),
		static_cast<unsigned long long>(seed));

	std::uint64_t failed = 0;
	std::uint64_t passed = 0;
	const std::uint64_t max_reported = 5;

	for (std::uint64_t i = 0; i < programs; i++)
	{
		program p{};
		const std::size_t instruction_count = 1 + static_cast<std::size_t>(rng_next() % 8);
		for (std::size_t j = 0; j < instruction_count; j++)
		{
			generate_instruction(p);
		}
		emit(p, 0xC3); /* ret */

		capture native{};
		run_native(p.bytes, p.size, native);
		cpuemu_cpu_state emu{};
		const bool emu_ok = run_emulator(*mem, p.bytes, p.size, emu);

		bool pass = emu_ok;
		if (pass)
		{
			if (!same_gprs(native, emu) ||
				((native.rflags ^ emu.rflags) & flags_mask) != 0)
			{
				pass = false;
			}
		}

		if (pass)
		{
			passed++;
			continue;
		}

		failed++;
		if (failed <= max_reported)
		{
			std::printf("MISMATCH program=%llu seed=0x%llx bytes=",
				static_cast<unsigned long long>(i),
				static_cast<unsigned long long>(seed));
			for (std::size_t j = 0; j < p.size; j++)
			{
				std::printf("%02X", p.bytes[ j ]);
			}
			std::printf("\n");
			for (int r = 0; r < 16; r++)
			{
				if (native.gpr[ r ] != emu.gpr[ r ])
				{
					std::printf("  reg[%d] native=0x%016llx emu=0x%016llx\n",
						r,
						static_cast<unsigned long long>(native.gpr[ r ]),
						static_cast<unsigned long long>(emu.gpr[ r ]));
				}
			}
			std::printf("  native flags=0x%llx  emu flags=0x%llx  emu_ok=%d\n",
				static_cast<unsigned long long>(native.rflags & flags_mask),
				static_cast<unsigned long long>(emu.rflags & flags_mask),
				emu_ok ? 1 : 0);
		}
	}

	std::free(mem);

	if (failed != 0)
	{
		std::printf("%llu/%llu x64 fuzz programs passed, %llu mismatches (seed=0x%llx)\n",
			static_cast<unsigned long long>(passed),
			static_cast<unsigned long long>(programs),
			static_cast<unsigned long long>(failed),
			static_cast<unsigned long long>(seed));
		return 1;
	}

	std::printf("%llu/%llu x64 fuzz programs passed\n",
		static_cast<unsigned long long>(passed),
		static_cast<unsigned long long>(programs));
	return 0;
}
