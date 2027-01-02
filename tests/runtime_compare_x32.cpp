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
	{ "regs_ecx_edx", "B9 11 22 33 44 BA 55 66 77 88 01 CA C3" }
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
	if (std::strcmp(name, "imul_reg") == 0) return 0x801; /* CF, OF only */
	if (std::strcmp(name, "shl_imm") == 0 || std::strcmp(name, "sar_imm") == 0 ||
		std::strcmp(name, "flags_sar_neg") == 0) return 0xCC5; /* AF undefined */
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
		total++;
		if (!pass) failed++;
	}

	delete mem;
	std::printf("%d/%d x32 runtime comparisons passed\n", total - failed, total);
	return failed ? 1 : 0;
}
