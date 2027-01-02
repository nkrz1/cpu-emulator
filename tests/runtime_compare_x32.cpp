/*
 * x32 runtime comparison.
 * This program is built as a 32-bit (x86) executable, so the same bytes can
 * run on the real CPU and in cpuemu x32 mode. It compares eax/ecx/edx/ebx/esi/edi
 * and the flags CF, PF, AF, ZF, SF, DF, OF.
 */

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "cpuemu.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

constexpr std::uint32_t code_base = 0x10000000;
constexpr std::uint32_t stack_base = 0x20000000;
constexpr std::size_t stack_size = 0x100000;
constexpr std::uint32_t sentinel = 0xDEADBEEF;
constexpr std::uint32_t flag_mask = 0xCD5; /* CF, PF, AF, ZF, SF, DF, OF */

struct test_case
{
	const char* name;
	const char* hex;
};

static const test_case cases[] = {
	{ "add_basic", "B8 0A 00 00 00 83 C0 20 83 E8 02 C3" },
	{ "inc_dec_legacy", "B8 05 00 00 00 40 48 40 C3" },
	{ "logic_ops", "B8 F0 00 00 00 83 E0 3C 83 C8 03 83 F0 0F F7 D0 C3" },
	{ "shl_imm", "B8 01 00 00 00 C1 E0 04 C3" },
	{ "sar_imm", "B8 F0 FF FF FF C1 F8 02 C3" },
	{ "imul_reg", "B8 07 00 00 00 B9 06 00 00 00 0F AF C1 C3" },
	{ "adc_reg", "F9 B8 01 00 00 00 B9 02 00 00 00 11 C8 C3" },
	{ "adc_al_dl", "31 C0 B0 0A B2 05 F9 10 D0 C3" },
	{ "sbb_imm", "B8 0A 00 00 00 F9 1D 03 00 00 00 C3" },
	{ "sbb_al_imm", "31 C0 B0 0A F9 1C 02 C3" },
	{ "alias_82_add8", "31 C0 B0 0A 82 C0 05 C3" },
	{ "push_pop", "B8 2A 00 00 00 50 31 C0 58 C3" },
	{ "call_ret", "E8 01 00 00 00 C3 B8 2A 00 00 00 C3" },
	{ "loop_dec", "31 C0 B9 05 00 00 00 40 E2 FD C3" },
	{ "operand16", "31 C0 66 B8 34 12 C3" },
	{ "addr16", "53 56 BB F0 FF 00 00 BE 10 00 00 00 67 8D 40 04 5E 5B C3" },
	{ "arpl", "53 66 B8 01 00 66 BB 03 00 63 D8 0F B7 C0 5B C3" },
	{ "pusha_popa", "B8 07 00 00 00 60 31 C0 61 C3" },
	{ "movnti", "83 EC 10 B8 88 77 66 55 0F C3 04 24 8B 04 24 83 C4 10 C3" },
	{ "bswap", "B8 88 77 66 55 0F C8 C3" },
	{ "cmov_not_equal", "B8 01 00 00 00 B9 02 00 00 00 39 C8 0F 44 C1 C3" },
	{ "setcc_equal", "B8 05 00 00 00 39 C0 0F 94 C0 0F B6 C0 C3" },
	{ "flags_add_overflow", "B8 FF FF FF 7F 83 C0 01 C3" },
	{ "flags_sub_borrow", "31 C0 83 E8 01 C3" },
	{ "flags_sar_neg", "B8 F0 FF FF FF C1 F8 02 C3" },
	{ "flags_cmp_signed", "B8 FF FF FF FF 83 F8 01 C3" },
	{ "flags_test_parity", "B8 03 00 00 00 85 C0 C3" },
	{ "flags_inc_keeps_cf", "F9 B8 05 00 00 00 40 C3" },
	{ "flags_clc_stc", "F9 F8 F9 B8 05 00 00 00 11 C0 C3" },
	{ "regs_ecx_edx", "B9 11 22 33 44 BA 55 66 77 88 01 CA C3" },
	{ "mov_mem32", "8D 64 24 F8 C7 04 24 44 33 22 11 C7 44 24 04 88 77 66 55 8B 04 24 03 44 24 04 8D 64 24 08 C3" },
	{ "mov_mem16", "8D 64 24 F8 66 C7 44 24 02 34 12 66 8B 44 24 02 8D 64 24 08 C3" },
	{ "mov_mem8", "8D 64 24 F8 C6 04 24 AB 8A 04 24 8D 64 24 08 C3" },
	{ "sib_index4", "8D 64 24 E0 B8 03 00 00 00 C7 44 84 04 BE BA FE CA 8B 44 84 04 8D 64 24 20 C3" },
	{ "sib_index8", "8D 64 24 C0 B9 02 00 00 00 C7 44 CC 10 78 56 34 12 8B 44 CC 10 8D 64 24 40 C3" },
	{ "xchg_mem", "8D 64 24 F8 B8 AA 00 00 00 89 04 24 B9 BB 00 00 00 87 0C 24 8B 04 24 01 C8 8D 64 24 08 C3" },
	{ "xchg_eax_ecx", "B8 11 11 11 11 B9 22 22 22 22 91 C3" },
	{ "xadd_reg", "B8 05 00 00 00 B9 07 00 00 00 0F C1 C8 01 C8 C3" },
	{ "xadd_mem", "B8 05 00 00 00 B9 07 00 00 00 8D 64 24 F8 89 04 24 0F C1 0C 24 8B 04 24 01 C8 8D 64 24 08 C3" },
	{ "cmpxchg_equal", "B8 05 00 00 00 B9 09 00 00 00 8D 64 24 F8 89 04 24 0F B1 0C 24 8B 04 24 8D 64 24 08 C3" },
	{ "cmpxchg_not_equal", "B8 05 00 00 00 B9 09 00 00 00 8D 64 24 F8 C7 04 24 07 00 00 00 0F B1 0C 24 8B 04 24 03 04 24 8D 64 24 08 C3" },
	{ "bsf_reg", "B8 00 10 00 00 0F BC C8 89 C8 C3" },
	{ "bsr_reg", "B8 08 10 00 00 0F BD C8 89 C8 C3" },
	{ "bt_adc", "B9 00 01 00 00 0F BA E1 08 31 C0 83 D0 00 C3" },
	{ "bts_btr_btc", "B8 F0 00 00 00 0F BA E8 03 0F BA F0 04 0F BA F8 07 C3" },
	{ "adc_carry32", "F9 B8 FF FF FF FF 83 D0 00 C3" },
	{ "sbb_borrow32", "F9 31 C0 83 D8 00 C3" },
	{ "sbb_noborrow32", "F8 B8 20 00 00 00 83 D8 05 C3" },
	{ "shl_cl", "B8 01 00 00 00 B9 05 00 00 00 D3 E0 C3" },
	{ "shr_cl", "B8 00 00 00 80 B9 1F 00 00 00 D3 E8 C3" },
	{ "sar_cl", "B8 00 00 00 80 B9 1F 00 00 00 D3 F8 C3" },
	{ "rol_cl", "B8 78 56 34 12 B9 08 00 00 00 D3 C0 C3" },
	{ "ror_cl", "B8 78 56 34 12 B9 08 00 00 00 D3 C8 C3" },
	{ "rol_1", "B8 00 00 00 40 D1 C0 C3" },
	{ "ror_1", "B8 01 00 00 00 D1 C8 C3" },
	{ "shl_1", "B8 00 00 00 40 D1 E0 C3" },
	{ "shr_1", "B8 01 00 00 00 D1 E8 C3" },
	{ "high_ah", "B8 44 33 22 11 80 C4 11 C3" },
	{ "high_ch", "B9 DD CC BB AA 80 C5 01 89 C8 C3" },
	{ "high_bh", "BB 44 33 22 11 30 FF 89 D8 C3" },
	{ "op16_add", "B8 78 56 34 12 66 05 00 01 C3" },
	{ "op16_inc", "B8 FF FF 34 12 66 FF C0 C3" },
	{ "movsx_movzx_al", "B8 80 FF FF FF 0F BE C8 0F B6 D0 29 D1 89 C8 C3" },
	{ "movsx_word", "B8 00 80 00 00 0F BF C8 89 C8 C3" },
	{ "jcc_not_taken", "B8 01 00 00 00 B9 02 00 00 00 39 C8 73 03 83 C0 0A 83 C0 01 C3" },
	{ "jcc_taken", "B8 03 00 00 00 B9 02 00 00 00 39 C8 73 03 83 C0 0A 83 C0 01 C3" },
	{ "jmp_forward", "B8 01 00 00 00 EB 03 83 C0 0A 83 C0 01 C3" },
	{ "push_imm_pop", "6A 30 6A 12 58 59 01 C8 C3" },
	{ "stosd_stack", "57 8D 64 24 E0 8D 7C 24 08 B8 44 33 22 11 AB B8 88 77 66 55 AB 8B 47 F8 03 47 FC 8D 64 24 20 5F C3" },
	{ "std_stosd_desc", "57 8D 64 24 E0 8D 7C 24 08 B8 44 33 22 11 FD AB B8 88 77 66 55 AB FC 8B 47 04 03 47 08 8D 64 24 20 5F C3" },
	{ "rep_movsb_stack", "57 56 8D 64 24 E0 8D 3C 24 8D 74 24 08 C7 06 78 56 34 12 B9 04 00 00 00 FC F3 A4 8B 04 24 8D 64 24 20 5E 5F C3" },
	{ "repe_cmpsb_stack", "57 56 8D 64 24 E0 C7 04 24 DD CC BB AA C7 44 24 08 DD CC BB AA 8D 3C 24 8D 74 24 08 B9 04 00 00 00 FC F3 A6 0F 94 C1 0F B6 C1 8D 64 24 20 5E 5F C3" },
	{ "lea_disp32", "B9 00 02 00 00 8D 81 34 12 00 00 C3" },
	{ "lea_sib_disp8", "B9 05 00 00 00 BA 00 01 00 00 8D 44 8A 07 C3" },
	{ "mul32_high", "B8 00 00 00 80 B9 02 00 00 00 F7 E1 89 D0 C3" },
	{ "imul32", "B8 07 00 00 00 B9 FD FF FF FF F7 E9 C3" },
	{ "imul32_big", "B8 00 00 01 00 B9 00 00 01 00 F7 E9 89 D0 C3" },
	{ "imul32_3op", "B9 07 00 00 00 6B C1 06 C3" },
	{ "div32", "B8 64 00 00 00 31 D2 B9 07 00 00 00 F7 F1 69 C0 64 00 00 00 01 D0 C3" },
	{ "idiv32", "B8 9C FF FF FF 99 B9 07 00 00 00 F7 F9 69 C0 64 00 00 00 01 D0 C3" },
	{ "div8", "B8 64 00 00 00 B9 07 00 00 00 F6 F1 C3" },
	{ "neg_min32", "B8 00 00 00 80 F7 D8 C3" },
	{ "not32", "B8 0F 0F 0F 0F F7 D0 C3" },
	{ "inc32_max", "B8 FF FF FF 7F 40 C3" },
	{ "dec32_min", "B8 00 00 00 80 FF C8 C3" },
	{ "inc_mem32", "8D 64 24 F8 C7 04 24 FF FF FF 7F FF 04 24 8B 04 24 8D 64 24 08 C3" },
	{ "inc8_overflow", "B0 7F FE C0 C3" },
	{ "test_mem8", "8D 64 24 F8 C7 04 24 80 00 00 00 F6 04 24 80 0F 95 C1 0F B6 C1 8D 64 24 08 C3" },
	{ "cmp_mem", "8D 64 24 F8 C7 04 24 05 00 00 00 83 3C 24 06 0F 9C C1 0F B6 C1 8D 64 24 08 C3" },
	{ "mem_logic", "8D 64 24 F8 B8 0F 0F 0F 0F 89 04 24 B8 FF 00 FF 00 23 04 24 33 04 24 8D 64 24 08 C3" },
	{ "movsx_mem8", "8D 64 24 F8 C6 04 24 80 0F BE 04 24 0F B6 0C 24 29 C8 8D 64 24 08 C3" }
};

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

/*
 * Calls fn with known initial registers. The code under test must save and
 * restore ebx/esi/edi itself (the tests do this with push/pop or pusha/popa).
 */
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

static auto hex_to_bytes(const char* hex) -> std::vector<std::uint8_t>
{
	std::vector<std::uint8_t> out;
	int high = -1;
	for (const char* p = hex; *p; ++p)
	{
		const char c = *p;
		int v = -1;
		if (c >= '0' && c <= '9') v = c - '0';
		else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
		else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
		if (v < 0) continue;
		if (high < 0) high = v;
		else
		{
			out.push_back(static_cast<std::uint8_t>((high << 4) | v));
			high = -1;
		}
	}
	return out;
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

static auto flags_mask_for(const char* name) -> std::uint32_t
{
	if (std::strcmp(name, "imul_reg") == 0 || std::strcmp(name, "imul32") == 0 ||
		std::strcmp(name, "imul32_big") == 0 || std::strcmp(name, "imul32_3op") == 0 ||
		std::strcmp(name, "mul32_high") == 0) return 0x801; /* CF, OF only */
	if (std::strcmp(name, "bsf_reg") == 0 || std::strcmp(name, "bsr_reg") == 0) return 0x40; /* ZF only */
	if (std::strcmp(name, "rol_cl") == 0 || std::strcmp(name, "ror_cl") == 0) return 0x1; /* CF only */
	if (std::strcmp(name, "rol_1") == 0 || std::strcmp(name, "ror_1") == 0) return 0x801; /* CF, OF */
	if (std::strcmp(name, "shl_imm") == 0 || std::strcmp(name, "sar_imm") == 0 ||
		std::strcmp(name, "flags_sar_neg") == 0 || std::strcmp(name, "shl_cl") == 0 ||
		std::strcmp(name, "shr_cl") == 0 || std::strcmp(name, "sar_cl") == 0) return 0x4C5; /* AF and OF undefined (count > 1) */
	if (std::strcmp(name, "shl_1") == 0 || std::strcmp(name, "shr_1") == 0) return 0xCC5; /* AF undefined */
	if (std::strcmp(name, "test_mem8") == 0 || std::strcmp(name, "mem_logic") == 0 ||
		std::strcmp(name, "high_bh") == 0) return 0xCC5; /* AF undefined for logic */
	if (std::strcmp(name, "div8") == 0) return 0x0; /* div flags undefined */
	if (std::strcmp(name, "movnti") == 0) return 0x0; /* flags depend on the native esp value */
	return flag_mask;
}

static auto run_emulator(const std::vector<std::uint8_t>& bytes, emu_memory& mem, cpuemu_cpu_state& final_state) -> bool
{
	std::memset(&mem, 0, sizeof(mem));
	std::memcpy(mem.code, bytes.data(), bytes.size());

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
	std::memcpy(mem.stack + stack_size - 4, &ret_addr, 4);

	const auto result = cpuemu_run_memory(read_mem, write_mem, nullptr, &mem, &init, sentinel, 100000);
	final_state = result.cpu;
	return result.ok == 1;
}

int main()
{
	int failed = 0;
	int total = 0;
	emu_memory* mem = new emu_memory();

	for (const auto& test : cases)
	{
		const auto bytes = hex_to_bytes(test.hex);
		native_state native{};
		const bool native_ok = run_native(bytes.data(), bytes.size(), native);
		cpuemu_cpu_state emu{};
		const bool emu_ok = run_emulator(bytes, *mem, emu);

		bool pass = native_ok && emu_ok;
		if (pass)
		{
			if (native.eax != static_cast<std::uint32_t>(emu.gpr[ 0 ]) ||
				native.ecx != static_cast<std::uint32_t>(emu.gpr[ 1 ]) ||
				native.edx != static_cast<std::uint32_t>(emu.gpr[ 2 ]) ||
				native.ebx != static_cast<std::uint32_t>(emu.gpr[ 3 ]) ||
				native.esi != static_cast<std::uint32_t>(emu.gpr[ 6 ]) ||
				native.edi != static_cast<std::uint32_t>(emu.gpr[ 7 ]) ||
				((native.eflags ^ static_cast<std::uint32_t>(emu.rflags)) & flags_mask_for(test.name)) != 0)
			{
				pass = false;
			}
		}

		std::printf("[%s] %-22s eax=0x%x ecx=0x%x edx=0x%x flags=0x%x",
			pass ? "PASS" : "FAIL",
			test.name,
			native.eax,
			native.ecx,
			native.edx,
			native.eflags & flags_mask_for(test.name));

		if (!pass)
		{
			std::printf(" | emu eax=0x%x ecx=0x%x edx=0x%x flags=0x%x ok=%d",
				static_cast<unsigned>(emu.gpr[ 0 ]),
				static_cast<unsigned>(emu.gpr[ 1 ]),
				static_cast<unsigned>(emu.gpr[ 2 ]),
				static_cast<unsigned>(emu.rflags) & flags_mask_for(test.name),
				emu_ok ? 1 : 0);
		}

		std::printf("\n");
		std::fflush(stdout);
		total++;
		if (!pass) failed++;
	}

	delete mem;
	std::printf("%d/%d x32 runtime comparisons passed\n", total - failed, total);
	return failed ? 1 : 0;
}
