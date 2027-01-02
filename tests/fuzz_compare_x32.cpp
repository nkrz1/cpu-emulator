/*
 * Random differential fuzzer for x32 mode.
 * This program is built as a 32-bit (x86) executable. It generates random
 * programs made of register, immediate, shift, stack, control-flow and
 * memory instructions (memory accesses use a data area at a fixed address),
 * runs the same bytes on the real x86 CPU and in cpuemu x32 mode, then
 * compares eax/ecx/edx/ebx/esi/edi, the flags CF, PF, ZF, SF, OF (mask 0x8C5)
 * and the contents of the data area. AF is excluded because logic and shift
 * instructions leave it undefined on a real CPU. The initial flags are
 * randomized for each program (bits from the compared mask).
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
constexpr std::size_t data_size = 0x10000;
constexpr std::size_t data_center = 0x2000;

static std::uint32_t g_data_base = 0;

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

/* Calls fn with known initial registers and flags; saves/restores ebx/esi/edi. */
static void __declspec(naked) native_call(void* fn, std::uint32_t init_flags)
{
	__asm
	{
		push ebp
		mov ebp, esp
		push ebx
		push esi
		push edi
		mov eax, [ebp+12]
		push eax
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

static void fill_data(std::uint8_t* data)
{
	for (std::size_t i = 0; i < data_size; i++)
	{
		data[ i ] = static_cast<std::uint8_t>((i * 131u + 17u + (i >> 8)) & 0xFFu);
	}
}

static auto run_native(const std::uint8_t* code, std::size_t size, std::uint32_t init_flags, native_state& out) -> bool
{
	void* mem = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!mem) return false;
	std::memcpy(mem, code, size);
	FlushInstructionCache(GetCurrentProcess(), mem, size);
	g_native_out = &out;
	native_call(mem, init_flags);
	g_native_out = nullptr;
	VirtualFree(mem, 0, MEM_RELEASE);
	return true;
}

struct emu_memory
{
	std::uint8_t code[ 4096 ];
	std::uint8_t stack[ stack_size ];
	std::uint8_t data[ data_size ];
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

	if (address >= g_data_base && address + length <= static_cast<std::uint64_t>(g_data_base) + data_size)
	{
		std::memcpy(buffer, mem->data + (address - g_data_base), length);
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

	if (address >= g_data_base && address + length <= static_cast<std::uint64_t>(g_data_base) + data_size)
	{
		std::memcpy(mem->data + (address - g_data_base), buffer, length);
		return true;
	}

	return false;
}

static auto run_emulator(const std::uint8_t* bytes, std::size_t size, std::uint32_t init_flags, cpuemu_cpu_state& final_state) -> bool
{
	std::memset(g_mem, 0, sizeof(*g_mem));
	std::memcpy(g_mem->code, bytes, size);
	fill_data(g_mem->data);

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
	init.rflags = init_flags;
	init.mode = CPUEMU_MODE_X32;

	const std::uint32_t ret_addr = sentinel;
	std::memcpy(g_mem->stack + stack_size - 4, &ret_addr, 4);

	const auto result = cpuemu_run_memory(read_mem, write_mem, nullptr, g_mem, &init, sentinel, 200000);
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

/* Registers usable as 32-bit general operands: eax, ecx, edx, ebx, esi, edi. */
static const std::uint8_t usable_regs[] = { 0, 1, 2, 3, 6, 7 };

static auto random_reg() -> std::uint8_t
{
	return usable_regs[ rng_next() % 6 ];
}

/* 8-bit register numbers in x32: 0..3 = al/cl/dl/bl, 4..7 = ah/ch/dh/bh. */
static auto random_byte_reg() -> std::uint8_t
{
	return static_cast<std::uint8_t>(rng_next() % 8);
}

struct program
{
	std::uint8_t bytes[ 1024 ];
	std::size_t size;
	bool uses_memory;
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

static void patch32(program& p, std::size_t offset, std::uint32_t v)
{
	p.bytes[ offset + 0 ] = static_cast<std::uint8_t>(v & 0xFF);
	p.bytes[ offset + 1 ] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
	p.bytes[ offset + 2 ] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
	p.bytes[ offset + 3 ] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

static void emit_modrm(program& p, std::uint8_t mod, std::uint8_t reg, std::uint8_t rm)
{
	emit(p, static_cast<std::uint8_t>((mod << 6) | ((reg & 7) << 3) | (rm & 7)));
}

static void emit_modrm_reg(program& p, std::uint8_t reg, std::uint8_t rm)
{
	emit_modrm(p, 3, reg, rm);
}

/* Reg-reg opcodes for r/m, r (and test) with a 32-bit or 16-bit operand. */
static const std::uint8_t alu_rm_r[ 10 ] = { 0x01, 0x09, 0x11, 0x19, 0x21, 0x29, 0x31, 0x39, 0x89, 0x85 };
/* Reg-reg opcodes for r, r/m. */
static const std::uint8_t alu_r_rm[ 8 ] = { 0x03, 0x0B, 0x13, 0x1B, 0x23, 0x2B, 0x33, 0x3B };
/* 8-bit versions. */
static const std::uint8_t alu8_rm_r[ 10 ] = { 0x00, 0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x38, 0x88, 0x84 };
static const std::uint8_t alu8_r_rm[ 8 ] = { 0x02, 0x0A, 0x12, 0x1A, 0x22, 0x2A, 0x32, 0x3A };

/* add eax,0: sets all compared flags (CF,PF,ZF,SF,OF) to defined values
 * without changing the value of eax. Used after instructions that leave
 * some compared flags undefined (imul, shifts by more than 1). */
static void emit_flag_reset(program& p)
{
	emit(p, 0x83);
	emit(p, 0xC0);
	emit(p, 0x00);
}

static void gen_shift(program& p)
{
	const int width_sel = static_cast<int>(rng_next() % 3);
	const std::uint8_t ext_choices[] = { 4, 5, 7 };
	const std::uint8_t extension = ext_choices[ rng_next() % 3 ];
	const std::uint8_t mode = static_cast<std::uint8_t>(rng_next() % 3); /* 0: by 1, 1: by CL, 2: imm8 */

	if (width_sel == 1) /* 8-bit */
	{
		const std::uint8_t reg = random_byte_reg();
		if (mode == 0)
		{
			emit(p, 0xD0);
			emit_modrm_reg(p, extension, reg);
		}
		else if (mode == 1)
		{
			const std::uint8_t count = static_cast<std::uint8_t>(rng_next() % 8);
			emit(p, 0xB1);
			emit(p, count);
			emit(p, 0xD2);
			emit_modrm_reg(p, extension, reg);
			if (count > 1)
			{
				emit_flag_reset(p);
			}
		}
		else
		{
			const std::uint8_t count = static_cast<std::uint8_t>(rng_next() % 8);
			emit(p, 0xC0);
			emit_modrm_reg(p, extension, reg);
			emit(p, count);
			if (count > 1)
			{
				emit_flag_reset(p);
			}
		}
		return;
	}

	const std::uint8_t reg = random_reg();
	const std::uint32_t max_count = (width_sel == 2) ? 16u : 32u;

	if (width_sel == 2) /* 16-bit */
	{
		emit(p, 0x66);
	}

	if (mode == 0)
	{
		emit(p, 0xD1);
		emit_modrm_reg(p, extension, reg);
	}
	else if (mode == 1)
	{
		const std::uint8_t count = static_cast<std::uint8_t>(rng_next() % max_count);
		emit(p, 0xB1);
		emit(p, count);
		emit(p, 0xD3);
		emit_modrm_reg(p, extension, reg);
		if (count > 1)
		{
			emit_flag_reset(p);
		}
	}
	else
	{
		const std::uint8_t count = static_cast<std::uint8_t>(rng_next() % max_count);
		emit(p, 0xC1);
		emit_modrm_reg(p, extension, reg);
		emit(p, count);
		if (count > 1)
		{
			emit_flag_reset(p);
		}
	}
}

static void gen_byte_reg(program& p)
{
	const std::uint8_t op = static_cast<std::uint8_t>(rng_next() % 10);
	const std::uint8_t dst = random_byte_reg();
	const std::uint8_t src = random_byte_reg();

	emit(p, alu8_rm_r[ op ]);
	emit_modrm_reg(p, src, dst);
}

static void gen_word_reg(program& p)
{
	const std::uint8_t op = static_cast<std::uint8_t>(rng_next() % 10);
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();

	emit(p, 0x66);
	emit(p, alu_rm_r[ op ]);
	emit_modrm_reg(p, src, dst);
}

static void gen_memory(program& p)
{
	const std::uint8_t base = random_reg();
	const bool with_index = (rng_next() % 2) != 0;
	std::uint8_t index = 0;
	std::uint8_t scale_bits = 0;

	const std::uint32_t address = g_data_base + static_cast<std::uint32_t>(data_center + (rng_next() % 0x2000u));
	emit(p, static_cast<std::uint8_t>(0xB8 + base));
	emit32(p, address);

	if (with_index)
	{
		do
		{
			index = random_reg();
		} while (index == base);
		emit(p, static_cast<std::uint8_t>(0xB8 + index));
		emit32(p, static_cast<std::uint32_t>(rng_next() % 16));
		scale_bits = static_cast<std::uint8_t>(rng_next() % 4);
	}

	const std::uint8_t disp = static_cast<std::uint8_t>(rng_next());

	auto put_mem = [&](std::uint8_t reg_field)
	{
		if (with_index)
		{
			emit_modrm(p, 1, reg_field, 4);
			emit(p, static_cast<std::uint8_t>((scale_bits << 6) | ((index & 7) << 3) | (base & 7)));
		}
		else
		{
			emit_modrm(p, 1, reg_field, base);
		}
		emit(p, disp);
	};

	const std::uint8_t sub = static_cast<std::uint8_t>(rng_next() % 16);
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	p.uses_memory = true;

	switch (sub)
	{
		case 0: /* mov [mem], r32 */
			emit(p, 0x89);
			put_mem(src);
			break;
		case 1: /* mov r32, [mem] */
			emit(p, 0x8B);
			put_mem(dst);
			break;
		case 2: /* mov [mem], r8 */
			emit(p, 0x88);
			put_mem(random_byte_reg());
			break;
		case 3: /* mov r8, [mem] */
			emit(p, 0x8A);
			put_mem(random_byte_reg());
			break;
		case 4: /* alu [mem], r32 */
			emit(p, alu_rm_r[ rng_next() % 8 ]);
			put_mem(src);
			break;
		case 5: /* alu r32, [mem] */
			emit(p, alu_r_rm[ rng_next() % 8 ]);
			put_mem(dst);
			break;
		case 6: /* alu [mem], imm8 */
			emit(p, 0x83);
			put_mem(static_cast<std::uint8_t>(rng_next() % 8));
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		case 7: /* test [mem], r32 */
			emit(p, 0x85);
			put_mem(src);
			break;
		case 8: /* inc/dec/neg/not [mem] */
		{
			const std::uint8_t which = static_cast<std::uint8_t>(rng_next() % 4);
			if (which < 2)
			{
				emit(p, 0xFF);
				put_mem(which);
			}
			else
			{
				emit(p, 0xF7);
				put_mem(which);
			}
			break;
		}
		case 9: /* shift [mem], 1 */
		{
			const std::uint8_t ext[] = { 4, 5, 7 };
			emit(p, 0xD1);
			put_mem(ext[ rng_next() % 3 ]);
			break;
		}
		case 10: /* mov dword [mem], imm32 */
			emit(p, 0xC7);
			put_mem(0);
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		case 11: /* 16-bit mov [mem], r16 */
			emit(p, 0x66);
			emit(p, 0x89);
			put_mem(src);
			break;
		case 12: /* 8-bit alu [mem], r8 */
			emit(p, alu8_rm_r[ rng_next() % 8 ]);
			put_mem(random_byte_reg());
			break;
		case 13: /* 8-bit alu r8, [mem] */
			emit(p, alu8_r_rm[ rng_next() % 8 ]);
			put_mem(random_byte_reg());
			break;
		case 14: /* 16-bit alu [mem], r16 */
			emit(p, 0x66);
			emit(p, alu_rm_r[ rng_next() % 8 ]);
			put_mem(src);
			break;
		default: /* 16-bit mov r16, [mem] */
			emit(p, 0x66);
			emit(p, 0x8B);
			put_mem(dst);
			break;
	}
}

static void gen_misc(program& p)
{
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	const std::uint8_t flag_cc = static_cast<std::uint8_t>(rng_next() % 16);

	switch (rng_next() % 12)
	{
		case 0: /* cmovcc r32, r32 */
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0x40 + flag_cc));
			emit_modrm_reg(p, dst, src);
			break;
		case 1: /* setcc r/m8 */
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0x90 + flag_cc));
			emit_modrm_reg(p, 0, random_byte_reg());
			break;
		case 2: /* movzx/movsx r32, r/m8 */
			emit(p, 0x0F);
			emit(p, (rng_next() & 1) ? 0xBE : 0xB6);
			emit_modrm_reg(p, dst, random_byte_reg());
			break;
		case 3: /* movzx/movsx r32, r/m16 */
			emit(p, 0x0F);
			emit(p, (rng_next() & 1) ? 0xBF : 0xB7);
			emit_modrm_reg(p, dst, src);
			break;
		case 4: /* xchg r32, r32 */
			emit(p, 0x87);
			emit_modrm_reg(p, src, dst);
			break;
		case 5: /* xchg r8, r8 */
			emit(p, 0x86);
			emit_modrm_reg(p, random_byte_reg(), random_byte_reg());
			break;
		case 6: /* xadd r32, r32 */
			emit(p, 0x0F);
			emit(p, 0xC1);
			emit_modrm_reg(p, src, dst);
			break;
		case 7: /* xadd r8, r8 */
			emit(p, 0x0F);
			emit(p, 0xC0);
			emit_modrm_reg(p, random_byte_reg(), random_byte_reg());
			break;
		case 8: /* test r8, imm8 */
			emit(p, 0xF6);
			emit_modrm_reg(p, 0, random_byte_reg());
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		case 9: /* neg or not r8 */
			emit(p, 0xF6);
			emit_modrm_reg(p, (rng_next() & 1) ? 3 : 2, random_byte_reg());
			break;
		case 10: /* lea r32, [base+disp8] or [base+disp32] */
		{
			const std::uint8_t base = random_reg();
			const bool long_disp = (rng_next() & 1) != 0;
			emit(p, 0x8D);
			if (long_disp)
			{
				emit_modrm(p, 2, dst, base);
				emit32(p, static_cast<std::uint32_t>(rng_next()));
			}
			else
			{
				emit_modrm(p, 1, dst, base);
				emit(p, static_cast<std::uint8_t>(rng_next()));
			}
			break;
		}
		default: /* clc / stc / cmc */
		{
			static const std::uint8_t simple_flags[] = { 0xF8, 0xF9, 0xF5 };
			emit(p, simple_flags[ rng_next() % 3 ]);
			break;
		}
	}
}

static void gen_simple(program& p)
{
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	const std::uint8_t kind = static_cast<std::uint8_t>(rng_next() % 24);

	switch (kind)
	{
		case 0: /* add r32,r32 */
			emit(p, 0x01);
			emit_modrm_reg(p, src, dst);
			break;
		case 1: /* sub r32,r32 */
			emit(p, 0x29);
			emit_modrm_reg(p, src, dst);
			break;
		case 2: /* adc r32,r32 */
			emit(p, 0x11);
			emit_modrm_reg(p, src, dst);
			break;
		case 3: /* sbb r32,r32 */
			emit(p, 0x19);
			emit_modrm_reg(p, src, dst);
			break;
		case 4: /* and r32,r32 */
			emit(p, 0x21);
			emit_modrm_reg(p, src, dst);
			break;
		case 5: /* or r32,r32 */
			emit(p, 0x09);
			emit_modrm_reg(p, src, dst);
			break;
		case 6: /* xor r32,r32 */
			emit(p, 0x31);
			emit_modrm_reg(p, src, dst);
			break;
		case 7: /* cmp r32,r32 */
			emit(p, 0x39);
			emit_modrm_reg(p, src, dst);
			break;
		case 8: /* test r32,r32 */
			emit(p, 0x85);
			emit_modrm_reg(p, src, dst);
			break;
		case 9: /* mov r32,r32 */
			emit(p, 0x89);
			emit_modrm_reg(p, src, dst);
			break;
		case 10: /* mov r32, imm32 */
			emit(p, static_cast<std::uint8_t>(0xB8 + dst));
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		case 11: /* alu r32, imm8 */
		{
			const std::uint8_t extension = static_cast<std::uint8_t>(rng_next() % 8);
			emit(p, 0x83);
			emit_modrm_reg(p, extension, dst);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		}
		case 12: /* alu r32, imm32 */
		{
			const std::uint8_t extension = static_cast<std::uint8_t>(rng_next() % 8);
			emit(p, 0x81);
			emit_modrm_reg(p, extension, dst);
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		}
		case 13: /* inc/dec r32 */
			emit(p, static_cast<std::uint8_t>(((rng_next() & 1) ? 0x48 : 0x40) + dst));
			break;
		case 14: /* neg or not r32 */
			emit(p, 0xF7);
			emit_modrm_reg(p, (rng_next() & 1) ? 3 : 2, dst);
			break;
		case 15: /* imul r32,r32 */
			emit(p, 0x0F);
			emit(p, 0xAF);
			emit_modrm_reg(p, dst, src);
			emit_flag_reset(p);
			break;
		case 16: /* bswap r32 */
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0xC8 + dst));
			break;
		case 17: /* shifts/rotates by 1 or CL or imm8 */
			gen_shift(p);
			break;
		case 18: /* 8-bit register op */
			gen_byte_reg(p);
			break;
		case 19: /* 16-bit register op */
			gen_word_reg(p);
			break;
		case 20: /* misc: cmov/setcc/movzx/xchg/xadd/cmpxchg/lea/flags */
			gen_misc(p);
			break;
		case 21: /* push/pop pair */
		{
			const std::uint8_t other = random_reg();
			emit(p, static_cast<std::uint8_t>(0x50 + dst));
			emit(p, static_cast<std::uint8_t>(0x58 + other));
			break;
		}
		case 22: /* 8-bit alu r8, imm8 */
		{
			const std::uint8_t op = static_cast<std::uint8_t>(rng_next() % 8);
			emit(p, 0x80);
			emit_modrm_reg(p, op, random_byte_reg());
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		}
		default: /* memory access */
			gen_memory(p);
			break;
	}
}

/* Forward conditional or unconditional jump over 1..2 simple instructions. */
static void gen_control(program& p)
{
	if (rng_next() & 1)
	{
		const std::uint8_t cc = static_cast<std::uint8_t>(rng_next() % 16);
		emit(p, 0x0F);
		const std::size_t cc_pos = p.size;
		emit(p, static_cast<std::uint8_t>(0x80 + cc));
		emit32(p, 0);
		gen_simple(p);
		gen_simple(p);
		patch32(p, cc_pos + 1, static_cast<std::uint32_t>(p.size - (cc_pos + 5)));
	}
	else
	{
		const std::size_t op_pos = p.size;
		emit(p, 0xE9);
		emit32(p, 0);
		gen_simple(p);
		gen_simple(p);
		patch32(p, op_pos + 1, static_cast<std::uint32_t>(p.size - (op_pos + 5)));
	}
}

int main(int argc, char** argv)
{
	std::uint64_t programs = 1000;

	if (argc > 1)
	{
		programs = std::strtoull(argv[1], nullptr, 10);
	}
	if (argc > 2)
	{
		g_rng = std::strtoull(argv[2], nullptr, 0);
	}

	const std::uint64_t seed = g_rng;

	/* Native data area at a fixed address; fall back to any address if busy. */
	void* native_data = VirtualAlloc(reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x30000000)),
		data_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!native_data)
	{
		native_data = VirtualAlloc(nullptr, data_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	}
	if (!native_data)
	{
		std::printf("x32 fuzz: cannot allocate data area\n");
		return 1;
	}
	g_data_base = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(native_data));
	std::uint8_t* native_data_bytes = static_cast<std::uint8_t*>(native_data);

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
		p.uses_memory = false;
		const std::uint32_t init_flags = 0x202u | static_cast<std::uint32_t>(rng_next() & flags_mask);
		const std::size_t instruction_count = 1 + static_cast<std::size_t>(rng_next() % 10);
		const bool has_call = (rng_next() % 4) == 0;
		const std::size_t call_at = has_call ? static_cast<std::size_t>(rng_next() % instruction_count) : ~static_cast<std::size_t>(0);
		std::size_t call_pos = 0;

		for (std::size_t j = 0; j < instruction_count && p.size < 700; j++)
		{
			if (j == call_at)
			{
				call_pos = p.size;
				emit(p, 0xE8);
				emit32(p, 0);
			}
			if ((rng_next() % 7) == 0)
			{
				gen_control(p);
			}
			else
			{
				gen_simple(p);
			}
		}
		emit(p, 0xC3); /* main ret */

		if (has_call)
		{
			const std::size_t fn_offset = p.size;
			gen_simple(p);
			if (p.size < 900)
			{
				gen_simple(p);
			}
			emit(p, 0xC3); /* function ret */
			patch32(p, call_pos + 1, static_cast<std::uint32_t>(fn_offset - (call_pos + 5)));
		}

		fill_data(native_data_bytes);
		native_state native{};
		const bool native_ok = run_native(p.bytes, p.size, init_flags, native);
		cpuemu_cpu_state emu{};
		const bool emu_ok = run_emulator(p.bytes, p.size, init_flags, emu);

		bool data_equal = true;
		if (p.uses_memory)
		{
			data_equal = std::memcmp(native_data_bytes, g_mem->data, data_size) == 0;
		}

		bool pass = native_ok && emu_ok && data_equal;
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
			std::printf("MISMATCH program=%llu seed=0x%llx init_flags=0x%x bytes=",
				(static_cast<unsigned long long>(i)),
				(static_cast<unsigned long long>(seed)),
				init_flags);
			for (std::size_t j = 0; j < p.size; j++)
			{
				std::printf("%02X", p.bytes[ j ]);
			}
			std::printf("\n");
			std::printf("  native: eax=0x%08x ecx=0x%08x edx=0x%08x ebx=0x%08x esi=0x%08x edi=0x%08x flags=0x%x\n",
				native.eax, native.ecx, native.edx, native.ebx, native.esi, native.edi, native.eflags & flags_mask);
			std::printf("  emu:    eax=0x%08x ecx=0x%08x edx=0x%08x ebx=0x%08x esi=0x%08x edi=0x%08x flags=0x%x ok=%d data=%s\n",
				static_cast<unsigned>(emu.gpr[ 0 ]),
				static_cast<unsigned>(emu.gpr[ 1 ]),
				static_cast<unsigned>(emu.gpr[ 2 ]),
				static_cast<unsigned>(emu.gpr[ 3 ]),
				static_cast<unsigned>(emu.gpr[ 6 ]),
				static_cast<unsigned>(emu.gpr[ 7 ]),
				static_cast<unsigned>(emu.rflags) & flags_mask,
				emu_ok ? 1 : 0,
				data_equal ? "ok" : "differs");
			if (!data_equal)
			{
				for (std::size_t k = 0; k < data_size; k++)
				{
					if (native_data_bytes[ k ] != g_mem->data[ k ])
					{
						std::printf("  first data diff at +0x%x: native=0x%02x emu=0x%02x\n",
							static_cast<unsigned>(k), native_data_bytes[ k ], g_mem->data[ k ]);
						break;
					}
				}
			}
		}
	}

	std::free(g_mem);
	VirtualFree(native_data, 0, MEM_RELEASE);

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
