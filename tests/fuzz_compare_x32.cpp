/*
 * Random differential fuzzer for x32 mode.
 * This program is built as a 32-bit (x86) executable. It generates random
 * programs made of register-only ALU/logic/mov/shift-by-1 instructions, runs
 * the same bytes on the real x86 CPU and in cpuemu x32 mode, then compares
 * eax/ecx/edx/ebx/esi/edi and the flags CF, PF, ZF, SF, OF (mask 0x8C5).
 * AF is excluded because logic and shift instructions leave it undefined on a
 * real CPU.
 */

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "cpuemu.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

constexpr std::uint32_t code_base = 0x10000000;
constexpr std::uint32_t stack_base = 0x20000000;
constexpr std::size_t stack_size = 0x100000;
constexpr std::uint32_t sentinel = 0xDEADBEEF;
constexpr std::uint32_t flags_mask = 0x8C5; /* CF, PF, ZF, SF, OF */

struct native_state
{
	std::uint32_t eflags;
	std::uint32_t eax;
	std::uint32_t ecx;
	std::uint32_t edx;
	std::uint32_t ebx;
	std::uint32_t esi;
	std::uint32_t edi;
};

static native_state* g_native_out = nullptr;

/* Calls fn with known initial registers; saves and restores ebx/esi/edi. */
static void __declspec(naked) native_call(void* fn)
{
	__asm
	{
		push ebp
		mov ebp, esp
		push ebx
		push esi
		push edi
		push 0x202
		popfd
		mov eax, 0x11111111
		mov ecx, 0x22222222
		mov edx, 0x33333333
		mov ebx, 0x44444444
		mov esi, 0x55555555
		mov edi, 0x66666666
		call dword ptr [ebp+8]
		push eax
		mov eax, g_native_out
		mov [eax+8], ecx
		mov [eax+12], edx
		mov [eax+16], ebx
		mov [eax+20], esi
		mov [eax+24], edi
		pop dword ptr [eax+4]
		pushfd
		pop dword ptr [eax]
		pop edi
		pop esi
		pop ebx
		pop ebp
		ret
	}
}

static auto run_native(const std::uint8_t* code, std::size_t size, native_state& out) -> bool
{
	void* mem = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!mem) return false;
	std::memcpy(mem, code, size);
	FlushInstructionCache(GetCurrentProcess(), mem, size);
	g_native_out = &out;
	native_call(mem);
	g_native_out = nullptr;
	VirtualFree(mem, 0, MEM_RELEASE);
	return true;
}

struct emu_memory
{
	std::uint8_t code[ 4096 ];
	std::uint8_t stack[ stack_size ];
};

static emu_memory* g_mem = nullptr;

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

static auto run_emulator(const std::uint8_t* bytes, std::size_t size, cpuemu_cpu_state& final_state) -> bool
{
	std::memset(g_mem, 0, sizeof(*g_mem));
	std::memcpy(g_mem->code, bytes, size);

	cpuemu_cpu_state init;
	std::memset(&init, 0, sizeof(init));
	init.gpr[ 0 ] = 0x11111111;
	init.gpr[ 1 ] = 0x22222222;
	init.gpr[ 2 ] = 0x33333333;
	init.gpr[ 3 ] = 0x44444444;
	init.gpr[ 5 ] = 0x77777777;
	init.gpr[ 6 ] = 0x55555555;
	init.gpr[ 7 ] = 0x66666666;
	init.gpr[ 4 ] = stack_base + stack_size - 4;
	init.rip = code_base;
	init.rflags = 0x202;
	init.mode = CPUEMU_MODE_X32;

	const std::uint32_t ret_addr = sentinel;
	std::memcpy(g_mem->stack + stack_size - 4, &ret_addr, 4);

	const auto result = cpuemu_run_memory(read_mem, write_mem, nullptr, g_mem, &init, sentinel, 100000);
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

/* Registers usable in generated code: eax, ecx, edx, ebx, esi, edi. */
static const std::uint8_t usable_regs[] = { 0, 1, 2, 3, 6, 7 };

static auto random_reg() -> std::uint8_t
{
	return usable_regs[ rng_next() % 6 ];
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

static void emit_modrm(program& p, std::uint8_t mod, std::uint8_t reg, std::uint8_t rm)
{
	emit(p, static_cast<std::uint8_t>((mod << 6) | ((reg & 7) << 3) | (rm & 7)));
}

static void generate_instruction(program& p)
{
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	const std::uint8_t kind = static_cast<std::uint8_t>(rng_next() % 19);
	const std::uint8_t flag_cc = static_cast<std::uint8_t>(rng_next() % 16);

	switch (kind)
	{
		case 0: /* add r32,r32 */
			emit(p, 0x01);
			emit_modrm(p, 3, src, dst);
			break;
		case 1: /* sub r32,r32 */
			emit(p, 0x29);
			emit_modrm(p, 3, src, dst);
			break;
		case 2: /* adc r32,r32 */
			emit(p, 0x11);
			emit_modrm(p, 3, src, dst);
			break;
		case 3: /* sbb r32,r32 */
			emit(p, 0x19);
			emit_modrm(p, 3, src, dst);
			break;
		case 4: /* and r32,r32 */
			emit(p, 0x21);
			emit_modrm(p, 3, src, dst);
			break;
		case 5: /* or r32,r32 */
			emit(p, 0x09);
			emit_modrm(p, 3, src, dst);
			break;
		case 6: /* xor r32,r32 */
			emit(p, 0x31);
			emit_modrm(p, 3, src, dst);
			break;
		case 7: /* cmp r32,r32 */
			emit(p, 0x39);
			emit_modrm(p, 3, src, dst);
			break;
		case 8: /* test r32,r32 */
			emit(p, 0x85);
			emit_modrm(p, 3, src, dst);
			break;
		case 9: /* mov r32,r32 */
			emit(p, 0x89);
			emit_modrm(p, 3, src, dst);
			break;
		case 10: /* mov r32, imm32 */
			emit(p, static_cast<std::uint8_t>(0xB8 + dst));
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		case 11: /* alu r32, imm8 */
		{
			const std::uint8_t extension = static_cast<std::uint8_t>(rng_next() % 8);
			emit(p, 0x83);
			emit_modrm(p, 3, extension, dst);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		}
		case 12: /* inc r32 */
			emit(p, static_cast<std::uint8_t>(0x40 + dst));
			break;
		case 13: /* dec r32 */
			emit(p, static_cast<std::uint8_t>(0x48 + dst));
			break;
		case 14: /* neg or not r32 */
			emit(p, 0xF7);
			emit_modrm(p, 3, (rng_next() & 1) ? 3 : 2, dst);
			break;
		case 15: /* imul r32,r32 */
			emit(p, 0x0F);
			emit(p, 0xAF);
			emit_modrm(p, 3, dst, src);
			/* SF/ZF/PF are undefined after imul; add eax,0 sets defined flags. */
			emit(p, 0x83);
			emit(p, 0xC0);
			emit(p, 0x00);
			break;
		case 16: /* bswap r32 */
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0xC8 + dst));
			break;
		case 17: /* lea r32,[base+disp8] */
			emit(p, 0x8D);
			emit_modrm(p, 1, dst, src);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		default:
		{
			const std::uint8_t sub = static_cast<std::uint8_t>(rng_next() % 4);
			if (sub == 0) /* shl/shr/sar r32,1 */
			{
				static const std::uint8_t shift_ext[] = { 4, 5, 7 };
				emit(p, 0xD1);
				emit_modrm(p, 3, shift_ext[ rng_next() % 3 ], dst);
			}
			else if (sub == 1) /* xchg r32,r32 */
			{
				emit(p, 0x87);
				emit_modrm(p, 3, src, dst);
			}
			else if (sub == 2) /* movzx/movsx r32, r/m8 */
			{
				emit(p, 0x0F);
				emit(p, (rng_next() & 1) ? 0xBE : 0xB6);
				emit_modrm(p, 3, dst, src);
			}
			else /* cmovcc r32,r32 */
			{
				emit(p, 0x0F);
				emit(p, static_cast<std::uint8_t>(0x40 + flag_cc));
				emit_modrm(p, 3, dst, src);
			}
			break;
		}
	}
}

int main(int argc, char** argv)
{
	std::uint64_t programs = 3000;

	if (argc > 1)
	{
		programs = std::strtoull(argv[1], nullptr, 10);
	}
	if (argc > 2)
	{
		g_rng = std::strtoull(argv[2], nullptr, 0);
	}

	const std::uint64_t seed = g_rng;

	/* The test program itself runs on the real CPU; prefer a large stack. */
	g_mem = static_cast<emu_memory*>(std::malloc(sizeof(emu_memory)));
	if (!g_mem)
	{
		return 1;
	}

	std::printf("x32 fuzz compare: programs=%llu seed=0x%llx\n",
		(static_cast<unsigned long long>(programs)),
		(static_cast<unsigned long long>(seed)));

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

		native_state native{};
		const bool native_ok = run_native(p.bytes, p.size, native);
		cpuemu_cpu_state emu{};
		const bool emu_ok = run_emulator(p.bytes, p.size, emu);

		bool pass = native_ok && emu_ok;
		if (pass)
		{
			if (native.eax != static_cast<std::uint32_t>(emu.gpr[ 0 ]) ||
				native.ecx != static_cast<std::uint32_t>(emu.gpr[ 1 ]) ||
				native.edx != static_cast<std::uint32_t>(emu.gpr[ 2 ]) ||
				native.ebx != static_cast<std::uint32_t>(emu.gpr[ 3 ]) ||
				native.esi != static_cast<std::uint32_t>(emu.gpr[ 6 ]) ||
				native.edi != static_cast<std::uint32_t>(emu.gpr[ 7 ]) ||
				((native.eflags ^ static_cast<std::uint32_t>(emu.rflags)) & flags_mask) != 0)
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
				(static_cast<unsigned long long>(i)),
				(static_cast<unsigned long long>(seed)));
			for (std::size_t j = 0; j < p.size; j++)
			{
				std::printf("%02X", p.bytes[ j ]);
			}
			std::printf("\n");
			std::printf("  native: eax=0x%08x ecx=0x%08x edx=0x%08x ebx=0x%08x esi=0x%08x edi=0x%08x flags=0x%x\n",
				native.eax, native.ecx, native.edx, native.ebx, native.esi, native.edi, native.eflags & flags_mask);
			std::printf("  emu:    eax=0x%08x ecx=0x%08x edx=0x%08x ebx=0x%08x esi=0x%08x edi=0x%08x flags=0x%x ok=%d\n",
				static_cast<unsigned>(emu.gpr[ 0 ]),
				static_cast<unsigned>(emu.gpr[ 1 ]),
				static_cast<unsigned>(emu.gpr[ 2 ]),
				static_cast<unsigned>(emu.gpr[ 3 ]),
				static_cast<unsigned>(emu.gpr[ 6 ]),
				static_cast<unsigned>(emu.gpr[ 7 ]),
				static_cast<unsigned>(emu.rflags) & flags_mask,
				emu_ok ? 1 : 0);
		}
	}

	std::free(g_mem);

	if (failed != 0)
	{
		std::printf("%llu/%llu x32 fuzz programs passed, %llu mismatches (seed=0x%llx)\n",
			(static_cast<unsigned long long>(passed)),
			(static_cast<unsigned long long>(programs)),
			(static_cast<unsigned long long>(failed)),
			(static_cast<unsigned long long>(seed)));
		return 1;
	}

	std::printf("%llu/%llu x32 fuzz programs passed\n",
		(static_cast<unsigned long long>(passed)),
		(static_cast<unsigned long long>(programs)));
	return 0;
}
