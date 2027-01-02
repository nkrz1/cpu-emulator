/*
 * Random differential fuzzer for x64 mode.
 * Generates random programs (register, immediate, shift, stack, control-flow
 * and memory instructions; memory accesses use a data area at a fixed
 * address), runs the same bytes on the real CPU through
 * tests/native_capture_x64.asm and in cpuemu x64 mode, then compares
 * rax/rcx/rdx/rbx/rbp/rsi/rdi/r8..r15, the flags CF, PF, ZF, SF, OF
 * (mask 0x8C5) and the contents of the data area. AF is excluded because
 * logic and shift instructions leave it undefined on a real CPU. The initial
 * flags are randomized for each program (bits from the compared mask).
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
constexpr std::size_t data_size = 0x10000;
constexpr std::size_t data_center = 0x2000;

static std::uint64_t g_data_base = 0;

struct capture
{
	std::uint64_t gpr[ 16 ];
	std::uint64_t rflags;
};

extern "C" void native_capture_call(void* fn, capture* out, std::uint64_t init_rflags);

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

static void fill_data(std::uint8_t* data)
{
	for (std::size_t i = 0; i < data_size; i++)
	{
		data[ i ] = static_cast<std::uint8_t>((i * 131u + 17u + (i >> 8)) & 0xFFu);
	}
}

static void run_native(const std::uint8_t* code, std::size_t size, std::uint64_t init_flags, capture& out)
{
	std::memset(&out, 0, sizeof(out));
	void* mem = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!mem)
	{
		return;
	}
	std::memcpy(mem, code, size);
	FlushInstructionCache(GetCurrentProcess(), mem, size);
	native_capture_call(mem, &out, init_flags);
	VirtualFree(mem, 0, MEM_RELEASE);
}

struct emu_memory
{
	std::uint8_t code[ 4096 ];
	std::uint8_t stack[ stack_size ];
	std::uint8_t data[ data_size ];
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

	if (address >= g_data_base && address + length <= g_data_base + data_size)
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

	if (address >= g_data_base && address + length <= g_data_base + data_size)
	{
		std::memcpy(mem->data + (address - g_data_base), buffer, length);
		return true;
	}

	return false;
}

static bool run_emulator(emu_memory& mem, const std::uint8_t* bytes, std::size_t size, std::uint64_t init_flags, cpuemu_cpu_state& final_state)
{
	std::memset(&mem, 0, sizeof(mem));
	std::memcpy(mem.code, bytes, size);
	fill_data(mem.data);

	cpuemu_cpu_state init;
	std::memset(&init, 0, sizeof(init));
	std::memcpy(init.gpr, initial_gprs, sizeof(init.gpr));
	init.gpr[ 4 ] = stack_base + stack_size - 8;
	init.rip = code_base;
	init.rflags = init_flags;
	init.mode = CPUEMU_MODE_X64;

	std::memcpy(mem.stack + stack_size - 8, &sentinel, 8);

	const auto result = cpuemu_run_memory(read_mem, write_mem, nullptr, &mem, &init, sentinel, 200000);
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
/* Registers usable as a memory base or index: exclude rsp (4) and r12 (12) so
 * a base-only encoding never needs a SIB byte. */
static const std::uint8_t base_regs[] = { 0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 13, 14, 15 };

static auto random_reg() -> std::uint8_t
{
	return usable_regs[ rng_next() % (sizeof(usable_regs) / sizeof(usable_regs[0])) ];
}

static auto random_base() -> std::uint8_t
{
	return base_regs[ rng_next() % (sizeof(base_regs) / sizeof(base_regs[0])) ];
}

/* 8-bit register number without a REX prefix: 0..3 = al/cl/dl/bl, 4..7 = ah/ch/dh/bh. */
static auto random_low_byte_reg() -> std::uint8_t
{
	return static_cast<std::uint8_t>(rng_next() % 8);
}

struct program
{
	std::uint8_t bytes[ 2048 ];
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

static void emit64(program& p, std::uint64_t v)
{
	emit32(p, static_cast<std::uint32_t>(v & 0xFFFFFFFFULL));
	emit32(p, static_cast<std::uint32_t>(v >> 32));
}

static void patch32(program& p, std::size_t offset, std::uint32_t v)
{
	p.bytes[ offset + 0 ] = static_cast<std::uint8_t>(v & 0xFF);
	p.bytes[ offset + 1 ] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
	p.bytes[ offset + 2 ] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
	p.bytes[ offset + 3 ] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

/* Emits a REX prefix only when it is needed (W, R, X or B bit set). */
static void emit_rex(program& p, bool w, std::uint8_t reg, std::uint8_t index, std::uint8_t rm)
{
	std::uint8_t rex = 0x40;
	if (w) rex |= 0x08;
	if (reg >= 8) rex |= 0x04;
	if (index >= 8) rex |= 0x02;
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

static void emit_modrm_reg(program& p, std::uint8_t reg, std::uint8_t rm)
{
	emit_modrm(p, 3, reg, rm);
}

/* Reg-reg opcodes for r/m, r (and test) with a 32/64-bit or 16-bit operand. */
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
	const int width_sel = static_cast<int>(rng_next() % 4); /* 0: 64, 1: 32, 2: 16, 3: 8 */
	const std::uint8_t ext_choices[] = { 4, 5, 7 };
	const std::uint8_t extension = ext_choices[ rng_next() % 3 ];
	const std::uint8_t mode = static_cast<std::uint8_t>(rng_next() % 3); /* 0: by 1, 1: by CL, 2: imm8 */

	if (width_sel == 3) /* 8-bit, no REX so 0..7 are al..bh */
	{
		const std::uint8_t reg = random_low_byte_reg();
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
	const std::uint32_t max_count = (width_sel == 0) ? 64u : (width_sel == 1) ? 32u : 16u;
	const bool wide = width_sel == 0;

	auto emit_prefix = [&]()
	{
		if (width_sel == 2)
		{
			emit(p, 0x66);
		}
		emit_rex(p, wide, 0, 0, reg);
	};

	if (mode == 0)
	{
		emit_prefix();
		emit(p, 0xD1);
		emit_modrm_reg(p, extension, reg);
	}
	else if (mode == 1)
	{
		const std::uint8_t count = static_cast<std::uint8_t>(rng_next() % max_count);
		emit(p, 0xB1);
		emit(p, count);
		emit_prefix();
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
		emit_prefix();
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
	const std::uint8_t dst = random_low_byte_reg();
	const std::uint8_t src = random_low_byte_reg();

	emit(p, alu8_rm_r[ op ]);
	emit_modrm_reg(p, src, dst);
}

static void gen_word_reg(program& p)
{
	const std::uint8_t op = static_cast<std::uint8_t>(rng_next() % 10);
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();

	emit(p, 0x66);
	emit_rex(p, false, src, 0, dst);
	emit(p, alu_rm_r[ op ]);
	emit_modrm_reg(p, src, dst);
}

static void gen_memory(program& p)
{
	const std::uint8_t base = random_base();
	const bool with_index = (rng_next() % 2) != 0;
	std::uint8_t index = 0;
	std::uint8_t scale_bits = 0;

	const std::uint64_t address = g_data_base + data_center + (rng_next() % 0x2000ULL);
	emit_rex(p, true, 0, 0, base);
	emit(p, static_cast<std::uint8_t>(0xB8 + (base & 7)));
	emit64(p, address);

	if (with_index)
	{
		do
		{
			index = random_base();
		} while (index == base);
		emit_rex(p, false, 0, 0, index);
		emit(p, static_cast<std::uint8_t>(0xB8 + (index & 7)));
		emit32(p, static_cast<std::uint32_t>(rng_next() % 16));
		scale_bits = static_cast<std::uint8_t>(rng_next() % 4);
	}

	const std::uint8_t disp = static_cast<std::uint8_t>(rng_next());
	p.uses_memory = true;

	/* True when any REX prefix will be emitted for this memory operand
	 * (ignoring the operand-width W bit). For byte operations, registers
	 * 4..7 without REX are ah/ch/dh/bh, with REX they are spl/bpl/sil/dil. */
	const bool base_needs_rex = base >= 8 || (with_index && index >= 8);

	/* Emits prefixes (66h then REX) before the opcode. */
	auto emit_mem_prefix = [&](std::uint8_t reg_field, bool wide, bool operand16)
	{
		if (operand16)
		{
			emit(p, 0x66);
		}
		emit_rex(p, wide, reg_field, with_index ? index : 0, base);
	};

	/* Emits ModRM (+ SIB and disp8) after the opcode. */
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

	/* Byte-register operations: if a REX prefix is needed for the base or
	 * index, restrict the byte register to al..bl (0..3); otherwise
	 * al..bh (0..7) is fine. */
	auto emit_byte_mem_op = [&](std::uint8_t opcode)
	{
		const std::uint8_t reg = base_needs_rex
			? static_cast<std::uint8_t>(rng_next() % 4)
			: static_cast<std::uint8_t>(rng_next() % 8);
		emit_mem_prefix(reg, false, false);
		emit(p, opcode);
		put_mem(reg);
	};

	const std::uint8_t sub = static_cast<std::uint8_t>(rng_next() % 16);
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	const bool wide = (rng_next() & 1) != 0;

	switch (sub)
	{
		case 0: /* mov [mem], r64 */
			emit_mem_prefix(src, true, false);
			emit(p, 0x89);
			put_mem(src);
			break;
		case 1: /* mov r64, [mem] */
			emit_mem_prefix(dst, true, false);
			emit(p, 0x8B);
			put_mem(dst);
			break;
		case 2: /* mov [mem], r32 */
			emit_mem_prefix(src, false, false);
			emit(p, 0x89);
			put_mem(src);
			break;
		case 3: /* mov r32, [mem] */
			emit_mem_prefix(dst, false, false);
			emit(p, 0x8B);
			put_mem(dst);
			break;
		case 4: /* mov [mem], r8 */
			emit_byte_mem_op(0x88);
			break;
		case 5: /* mov r8, [mem] */
			emit_byte_mem_op(0x8A);
			break;
		case 6: /* alu [mem], r */
			emit_mem_prefix(src, wide, false);
			emit(p, alu_rm_r[ rng_next() % 8 ]);
			put_mem(src);
			break;
		case 7: /* alu r, [mem] */
			emit_mem_prefix(dst, wide, false);
			emit(p, alu_r_rm[ rng_next() % 8 ]);
			put_mem(dst);
			break;
		case 8: /* alu [mem], imm8 */
		{
			const std::uint8_t ext = static_cast<std::uint8_t>(rng_next() % 8);
			emit_mem_prefix(ext, wide, false);
			emit(p, 0x83);
			put_mem(ext);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		}
		case 9: /* test [mem], r */
			emit_mem_prefix(src, wide, false);
			emit(p, 0x85);
			put_mem(src);
			break;
		case 10: /* inc/dec/neg/not [mem] */
		{
			const std::uint8_t which = static_cast<std::uint8_t>(rng_next() % 4);
			emit_mem_prefix(which, wide, false);
			emit(p, which < 2 ? 0xFF : 0xF7);
			put_mem(which);
			break;
		}
		case 11: /* shift [mem], 1 */
		{
			const std::uint8_t ext[] = { 4, 5, 7 };
			const std::uint8_t which = ext[ rng_next() % 3 ];
			emit_mem_prefix(which, wide, false);
			emit(p, 0xD1);
			put_mem(which);
			break;
		}
		case 12: /* mov [mem], imm32 */
			emit_mem_prefix(0, wide, false);
			emit(p, 0xC7);
			put_mem(0);
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		case 13: /* 16-bit mov [mem], r16 */
			emit_mem_prefix(src, false, true);
			emit(p, 0x89);
			put_mem(src);
			break;
		case 14: /* 16-bit alu [mem], r16 */
			emit_mem_prefix(src, false, true);
			emit(p, alu_rm_r[ rng_next() % 8 ]);
			put_mem(src);
			break;
		default: /* 8-bit alu [mem], r8 */
			emit_byte_mem_op(alu8_rm_r[ rng_next() % 8 ]);
			break;
	}
}

static void gen_misc(program& p)
{
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	const std::uint8_t flag_cc = static_cast<std::uint8_t>(rng_next() % 16);
	const bool wide = (rng_next() & 1) != 0;

	switch (rng_next() % 14)
	{
		case 0: /* cmovcc r64/r32, r */
			emit_rex(p, wide, dst, 0, src);
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0x40 + flag_cc));
			emit_modrm_reg(p, dst, src);
			break;
		case 1: /* setcc r/m8 (al..bh) */
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0x90 + flag_cc));
			emit_modrm_reg(p, 0, random_low_byte_reg());
			break;
		case 2: /* movzx/movsx r64, r/m8 (REX.W: 4..7 = spl/bpl/sil/dil) */
		{
			/* With a REX prefix, register 4 is spl (low byte of RSP),
			 * which differs between the real stack and the emulator. Use
			 * 5..7 (bpl/sil/dil) instead. */
			std::uint8_t src8 = static_cast<std::uint8_t>(rng_next() % 8);
			if (src8 == 4) src8 = 5;
			emit_rex(p, true, dst, 0, src8);
			emit(p, 0x0F);
			emit(p, (rng_next() & 1) ? 0xBE : 0xB6);
			emit_modrm_reg(p, dst, src8);
			break;
		}
		case 3: /* movzx/movsx r32, r/m8 */
		{
			std::uint8_t src8 = static_cast<std::uint8_t>(rng_next() % 8);
			/* If a REX prefix is needed (r8-r15 source or destination),
			 * avoid register 4 (spl = low byte of RSP, not compared). */
			if (src8 == 4 && (dst >= 8 || src8 >= 8)) src8 = 5;
			emit_rex(p, false, dst, 0, src8);
			emit(p, 0x0F);
			emit(p, (rng_next() & 1) ? 0xBE : 0xB6);
			emit_modrm_reg(p, dst, src8);
			break;
		}
		case 4: /* movzx/movsx r64, r/m16 */
			emit_rex(p, true, dst, 0, src);
			emit(p, 0x0F);
			emit(p, (rng_next() & 1) ? 0xBF : 0xB7);
			emit_modrm_reg(p, dst, src);
			break;
		case 5: /* xchg r64/r32, r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x87);
			emit_modrm_reg(p, src, dst);
			break;
		case 6: /* xchg r8, r8 */
			emit(p, 0x86);
			emit_modrm_reg(p, random_low_byte_reg(), random_low_byte_reg());
			break;
		case 7: /* xadd r64/r32, r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x0F);
			emit(p, 0xC1);
			emit_modrm_reg(p, src, dst);
			break;
		case 8: /* xadd r8, r8 */
			emit(p, 0x0F);
			emit(p, 0xC0);
			emit_modrm_reg(p, random_low_byte_reg(), random_low_byte_reg());
			break;
		case 9: /* test r8, imm8 */
			emit(p, 0xF6);
			emit_modrm_reg(p, 0, random_low_byte_reg());
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		case 10: /* neg or not r8 */
			emit(p, 0xF6);
			emit_modrm_reg(p, (rng_next() & 1) ? 3 : 2, random_low_byte_reg());
			break;
		case 11: /* lea r64, [base+disp8] or [base+disp32] */
		{
			const std::uint8_t base = random_base();
			const bool long_disp = (rng_next() & 1) != 0;
			emit_rex(p, true, dst, 0, base);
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
		case 12: /* clc / stc / cmc */
		{
			static const std::uint8_t simple_flags[] = { 0xF8, 0xF9, 0xF5 };
			emit(p, simple_flags[ rng_next() % 3 ]);
			break;
		}
		default: /* movsxd r64, r/m32 */
			emit_rex(p, true, dst, 0, src);
			emit(p, 0x63);
			emit_modrm_reg(p, dst, src);
			break;
	}
}

static void gen_simple(program& p)
{
	const std::uint8_t dst = random_reg();
	const std::uint8_t src = random_reg();
	const std::uint8_t base = random_base();
	const bool wide = (rng_next() & 1) != 0;
	const std::uint8_t kind = static_cast<std::uint8_t>(rng_next() % 28);

	switch (kind)
	{
		case 0: /* add r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x01);
			emit_modrm_reg(p, src, dst);
			break;
		case 1: /* sub r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x29);
			emit_modrm_reg(p, src, dst);
			break;
		case 2: /* adc r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x11);
			emit_modrm_reg(p, src, dst);
			break;
		case 3: /* sbb r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x19);
			emit_modrm_reg(p, src, dst);
			break;
		case 4: /* and r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x21);
			emit_modrm_reg(p, src, dst);
			break;
		case 5: /* or r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x09);
			emit_modrm_reg(p, src, dst);
			break;
		case 6: /* xor r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x31);
			emit_modrm_reg(p, src, dst);
			break;
		case 7: /* cmp r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x39);
			emit_modrm_reg(p, src, dst);
			break;
		case 8: /* test r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x85);
			emit_modrm_reg(p, src, dst);
			break;
		case 9: /* mov r,r */
			emit_rex(p, wide, src, 0, dst);
			emit(p, 0x89);
			emit_modrm_reg(p, src, dst);
			break;
		case 10: /* mov r64, imm64 */
			emit_rex(p, true, 0, 0, dst);
			emit(p, static_cast<std::uint8_t>(0xB8 + (dst & 7)));
			emit64(p, rng_next());
			break;
		case 11: /* mov r32, imm32 (zero-extends) */
			emit_rex(p, false, 0, 0, dst);
			emit(p, static_cast<std::uint8_t>(0xB8 + (dst & 7)));
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		case 12: /* alu r, imm8 */
		{
			const std::uint8_t extension = static_cast<std::uint8_t>(rng_next() % 8);
			emit_rex(p, wide, 0, 0, dst);
			emit(p, 0x83);
			emit_modrm_reg(p, extension, dst);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		}
		case 13: /* alu r, imm32 */
		{
			const std::uint8_t extension = static_cast<std::uint8_t>(rng_next() % 8);
			emit_rex(p, wide, 0, 0, dst);
			emit(p, 0x81);
			emit_modrm_reg(p, extension, dst);
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
		}
		case 14: /* inc/dec r64 */
			emit_rex(p, true, 0, 0, dst);
			emit(p, 0xFF);
			emit_modrm_reg(p, (rng_next() & 1) ? 1 : 0, dst);
			break;
		case 15: /* neg or not r64 */
			emit_rex(p, true, 0, 0, dst);
			emit(p, 0xF7);
			emit_modrm_reg(p, (rng_next() & 1) ? 3 : 2, dst);
			break;
		case 16: /* imul r64,r64 */
			emit_rex(p, true, dst, 0, src);
			emit(p, 0x0F);
			emit(p, 0xAF);
			emit_modrm_reg(p, dst, src);
			emit_flag_reset(p);
			break;
		case 17: /* bswap r64 */
			emit_rex(p, true, 0, 0, dst);
			emit(p, 0x0F);
			emit(p, static_cast<std::uint8_t>(0xC8 + (dst & 7)));
			break;
		case 18: /* shifts by 1 or CL or imm8 (64/32/16/8-bit) */
			gen_shift(p);
			break;
		case 19: /* 8-bit register op */
			gen_byte_reg(p);
			break;
		case 20: /* 16-bit register op */
			gen_word_reg(p);
			break;
		case 21: /* misc */
			gen_misc(p);
			break;
		case 22: /* push/pop pair */
		{
			const std::uint8_t other = random_reg();
			emit_rex(p, false, 0, 0, dst);
			emit(p, static_cast<std::uint8_t>(0x50 + (dst & 7)));
			emit_rex(p, false, 0, 0, other);
			emit(p, static_cast<std::uint8_t>(0x58 + (other & 7)));
			break;
		}
		case 23: /* 8-bit alu r8, imm8 */
		{
			const std::uint8_t op = static_cast<std::uint8_t>(rng_next() % 8);
			emit(p, 0x80);
			emit_modrm_reg(p, op, random_low_byte_reg());
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		}
		case 24: /* movsxd r64, r/m32 */
			emit_rex(p, true, dst, 0, src);
			emit(p, 0x63);
			emit_modrm_reg(p, dst, src);
			break;
		case 25: /* lea r64, [base+disp8] */
			emit_rex(p, true, dst, 0, base);
			emit(p, 0x8D);
			emit_modrm(p, 1, dst, base);
			emit(p, static_cast<std::uint8_t>(rng_next()));
			break;
		case 26: /* test r, imm32 */
			emit_rex(p, wide, 0, 0, dst);
			emit(p, 0xF7);
			emit_modrm_reg(p, 0, dst);
			emit32(p, static_cast<std::uint32_t>(rng_next()));
			break;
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

	/* Native data area at a fixed address; fall back to any address if busy. */
	void* native_data = VirtualAlloc(reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x30000000)),
		data_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!native_data)
	{
		native_data = VirtualAlloc(nullptr, data_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	}
	if (!native_data)
	{
		std::printf("x64 fuzz: cannot allocate data area\n");
		return 1;
	}
	g_data_base = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(native_data));
	std::uint8_t* native_data_bytes = static_cast<std::uint8_t*>(native_data);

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
		p.uses_memory = false;
		const std::uint64_t init_flags = 0x202ULL | (rng_next() & flags_mask);
		const std::size_t instruction_count = 1 + static_cast<std::size_t>(rng_next() % 10);
		const bool has_call = (rng_next() % 4) == 0;
		const std::size_t call_at = has_call ? static_cast<std::size_t>(rng_next() % instruction_count) : ~static_cast<std::size_t>(0);
		std::size_t call_pos = 0;

		for (std::size_t j = 0; j < instruction_count && p.size < 1500; j++)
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
			if (p.size < 1900)
			{
				gen_simple(p);
			}
			emit(p, 0xC3); /* function ret */
			patch32(p, call_pos + 1, static_cast<std::uint32_t>(fn_offset - (call_pos + 5)));
		}

				fill_data(native_data_bytes);
		capture native{};
		run_native(p.bytes, p.size, init_flags, native);
		cpuemu_cpu_state emu{};
		const bool emu_ok = run_emulator(*mem, p.bytes, p.size, init_flags, emu);

		bool data_equal = true;
		if (p.uses_memory)
		{
			data_equal = std::memcmp(native_data_bytes, mem->data, data_size) == 0;
		}

		bool pass = emu_ok && data_equal;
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
			std::printf("MISMATCH program=%llu seed=0x%llx init_flags=0x%llx bytes=",
				static_cast<unsigned long long>(i),
				static_cast<unsigned long long>(seed),
				static_cast<unsigned long long>(init_flags));
			for (std::size_t j = 0; j < p.size; j++)
			{
				std::printf("%02X", p.bytes[ j ]);
			}
			std::printf("\n");
			for (int r = 0; r < 16; r++)
			{
				if (r == 4) continue;
				if (native.gpr[ r ] != emu.gpr[ r ])
				{
					std::printf("  reg[%d] native=0x%016llx emu=0x%016llx\n",
						r,
						static_cast<unsigned long long>(native.gpr[ r ]),
						static_cast<unsigned long long>(emu.gpr[ r ]));
				}
			}
			std::printf("  native flags=0x%llx  emu flags=0x%llx  emu_ok=%d data=%s\n",
				static_cast<unsigned long long>(native.rflags & flags_mask),
				static_cast<unsigned long long>(emu.rflags & flags_mask),
				emu_ok ? 1 : 0,
				data_equal ? "ok" : "differs");
			if (!data_equal)
			{
				for (std::size_t k = 0; k < data_size; k++)
				{
					if (native_data_bytes[ k ] != mem->data[ k ])
					{
						std::printf("  first data diff at +0x%x: native=0x%02x emu=0x%02x\n",
							static_cast<unsigned>(k), native_data_bytes[ k ], mem->data[ k ]);
						break;
					}
				}
			}
		}
	}

	std::free(mem);
	VirtualFree(native_data, 0, MEM_RELEASE);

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
