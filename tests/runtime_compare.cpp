
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "cpuemu.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

struct test_case
{
	const char* name;
	const char* hex;
};

static const test_case cases[] = {
	{ "add_basic", "48 C7 C0 0A 00 00 00 48 83 C0 20 48 83 E8 02 C3" },
	{ "imul_reg", "48 C7 C0 07 00 00 00 48 C7 C1 06 00 00 00 48 0F AF C1 C3" },
	{ "logic_ops", "48 C7 C0 F0 00 00 00 48 83 E0 3C 48 83 C8 03 48 83 F0 0F 48 F7 D0 C3" },
	{ "shl_imm", "48 C7 C0 01 00 00 00 48 C1 E0 04 C3" },
	{ "sar_imm", "48 C7 C0 F0 FF FF FF 48 C1 F8 02 C3" },
	{ "factorial_5", "48 C7 C0 01 00 00 00 48 C7 C1 05 00 00 00 48 0F AF C1 48 FF C9 75 F8 C3" },
	{ "call_add", "48 C7 C1 14 00 00 00 48 C7 C2 16 00 00 00 E8 01 00 00 00 C3 48 89 C8 48 01 D0 C3" },
	{ "lea_sib", "48 C7 C1 64 00 00 00 48 8D 44 49 05 C3" },
	{ "r8_register", "49 C7 C0 28 00 00 00 4C 89 C0 C3" },
	{ "sse_addsd", "B8 03 00 00 00 F2 48 0F 2A C0 B8 04 00 00 00 F2 48 0F 2A C8 F2 0F 58 C1 F2 48 0F 2C C0 C3" },
	{ "vpxor_256_high", "48 31 C0 48 89 44 24 C0 48 89 44 24 C8 48 89 44 24 D8 48 89 44 24 A0 48 89 44 24 A8 48 89 44 24 B8 48 B8 F0 F0 F0 F0 F0 F0 F0 F0 48 89 44 24 D0 48 B8 0F 0F 0F 0F 0F 0F 0F 0F 48 89 44 24 B0 C4 E1 7E 6F 4C 24 C0 C4 E1 75 EF 44 24 A0 C4 E1 7E 7F 44 24 80 48 8B 44 24 90 C3" },
	{ "vpsllvd_256", "48 B8 01 00 00 00 02 00 00 00 48 89 44 24 C0 48 B8 04 00 00 00 08 00 00 00 48 89 44 24 C8 48 B8 10 00 00 00 20 00 00 00 48 89 44 24 D0 48 B8 40 00 00 00 80 00 00 00 48 89 44 24 D8 48 B8 01 00 00 00 02 00 00 00 48 89 44 24 A0 48 B8 03 00 00 00 04 00 00 00 48 89 44 24 A8 48 B8 05 00 00 00 06 00 00 00 48 89 44 24 B0 48 B8 07 00 00 00 08 00 00 00 48 89 44 24 B8 C4 E1 7E 6F 4C 24 C0 C4 E1 7E 6F 54 24 A0 C4 E2 75 47 C2 C4 E1 7E 7F 44 24 80 48 8B 44 24 90 C3" },
	{ "vpermq_imm_256", "48 B8 00 00 00 00 00 00 00 00 48 89 44 24 C0 48 B8 00 00 00 00 00 00 00 00 48 89 44 24 C8 48 B8 00 00 00 00 00 00 00 00 48 89 44 24 D0 48 B8 00 00 00 00 00 00 00 00 48 89 44 24 D8 48 B8 0A 00 00 00 00 00 00 00 48 89 44 24 A0 48 B8 14 00 00 00 00 00 00 00 48 89 44 24 A8 48 B8 1E 00 00 00 00 00 00 00 48 89 44 24 B0 48 B8 28 00 00 00 00 00 00 00 48 89 44 24 B8 C4 E1 7E 6F 4C 24 C0 C4 E1 7E 6F 54 24 A0 C4 E3 FD 00 C2 1B C4 E1 7E 7F 44 24 80 48 8B 44 24 90 C3" },
	{ "vaesenc", "48 B8 00 01 02 03 04 05 06 07 48 89 44 24 C0 48 B8 08 09 0A 0B 0C 0D 0E 0F 48 89 44 24 C8 48 B8 10 11 12 13 14 15 16 17 48 89 44 24 A0 48 B8 18 19 1A 1B 1C 1D 1E 1F 48 89 44 24 A8 F3 0F 6F 4C 24 C0 F3 0F 6F 54 24 A0 C4 E2 71 DC C2 F3 0F 7F 44 24 80 48 8B 44 24 80 C3" },
	{ "vfmadd132ps", "48 B8 00 00 80 3F 00 00 00 40 48 89 44 24 E0 48 B8 00 00 40 40 00 00 80 40 48 89 44 24 E8 48 B8 00 00 A0 40 00 00 C0 40 48 89 44 24 F0 48 B8 00 00 E0 40 00 00 00 41 48 89 44 24 F8 48 B8 00 00 00 3F 00 00 C0 3F 48 89 44 24 C0 48 B8 00 00 20 40 00 00 60 40 48 89 44 24 C8 48 B8 00 00 90 40 00 00 B0 40 48 89 44 24 D0 48 B8 00 00 D0 40 00 00 F0 40 48 89 44 24 D8 48 B8 00 00 20 41 00 00 A0 41 48 89 44 24 A0 48 B8 00 00 F0 41 00 00 20 42 48 89 44 24 A8 48 B8 00 00 48 42 00 00 70 42 48 89 44 24 B0 48 B8 00 00 8C 42 00 00 A0 42 48 89 44 24 B8 F3 0F 6F 44 24 E0 F3 0F 6F 4C 24 C0 F3 0F 6F 54 24 A0 C4 E2 71 98 C2 F3 0F 7F 44 24 80 48 8B 44 24 80 C3" },
	{ "vfmadd132sd", "48 B8 00 00 00 00 00 00 F0 3F 48 89 44 24 E0 48 B8 00 00 00 00 00 00 00 40 48 89 44 24 E8 48 B8 00 00 00 00 00 00 08 40 48 89 44 24 F0 48 B8 00 00 00 00 00 00 10 40 48 89 44 24 F8 48 B8 00 00 00 00 00 00 E0 3F 48 89 44 24 C0 48 B8 00 00 00 00 00 00 F8 3F 48 89 44 24 C8 48 B8 00 00 00 00 00 00 04 40 48 89 44 24 D0 48 B8 00 00 00 00 00 00 0C 40 48 89 44 24 D8 48 B8 00 00 00 00 00 00 24 40 48 89 44 24 A0 48 B8 00 00 00 00 00 00 34 40 48 89 44 24 A8 48 B8 00 00 00 00 00 00 3E 40 48 89 44 24 B0 48 B8 00 00 00 00 00 00 44 40 48 89 44 24 B8 F3 0F 6F 44 24 E0 F3 0F 6F 4C 24 C0 F3 0F 6F 54 24 A0 C4 E2 F1 99 C2 F3 0F 7F 44 24 80 48 8B 44 24 80 C3" },
	{ "gather_scale4_dd128", "48 B8 11 11 11 11 22 22 22 22 48 89 44 24 80 48 B8 33 33 33 33 44 44 44 44 48 89 44 24 88 48 B8 0B 00 00 00 16 00 00 00 48 89 44 24 A0 48 B8 21 00 00 00 2C 00 00 00 48 89 44 24 A8 48 B8 37 00 00 00 42 00 00 00 48 89 44 24 B0 48 B8 4D 00 00 00 58 00 00 00 48 89 44 24 B8 48 B8 00 00 00 00 02 00 00 00 48 89 44 24 C0 48 B8 01 00 00 00 03 00 00 00 48 89 44 24 C8 48 B8 00 00 00 80 00 00 00 00 48 89 44 24 E0 48 B8 00 00 00 80 00 00 00 00 48 89 44 24 E8 C4 E1 7A 6F 44 24 80 C4 E1 7A 6F 54 24 E0 C4 E1 7A 6F 5C 24 C0 C4 E2 69 90 44 9C A0 C4 E1 7A 7F 44 24 80 48 8B 44 24 88 C3" },
	{ "gather_high_regs_dd256", "48 B8 11 11 11 11 22 22 22 22 48 89 44 24 80 48 B8 33 33 33 33 44 44 44 44 48 89 44 24 88 48 B8 55 55 55 55 66 66 66 66 48 89 44 24 90 48 B8 77 77 77 77 88 88 88 88 48 89 44 24 98 48 B8 0B 00 00 00 16 00 00 00 48 89 44 24 A0 48 B8 21 00 00 00 2C 00 00 00 48 89 44 24 A8 48 B8 37 00 00 00 42 00 00 00 48 89 44 24 B0 48 B8 4D 00 00 00 58 00 00 00 48 89 44 24 B8 48 B8 00 00 00 00 02 00 00 00 48 89 44 24 C0 48 B8 01 00 00 00 03 00 00 00 48 89 44 24 C8 48 B8 04 00 00 00 06 00 00 00 48 89 44 24 D0 48 B8 05 00 00 00 07 00 00 00 48 89 44 24 D8 48 B8 00 00 00 80 00 00 00 00 48 89 44 24 E0 48 B8 00 00 00 80 00 00 00 00 48 89 44 24 E8 48 B8 00 00 00 00 00 00 00 80 48 89 44 24 F0 48 B8 00 00 00 00 00 00 00 80 48 89 44 24 F8 C4 61 7E 6F 44 24 80 C4 61 7E 6F 4C 24 E0 C4 61 7E 6F 54 24 C0 C4 22 35 90 44 94 A0 C4 61 7E 7F 44 24 80 48 8B 44 24 90 C3" },
	{ "adc_reg64", "F9 48 C7 C0 05 00 00 00 48 C7 C1 03 00 00 00 48 11 C8 C3" },
	{ "sbb_imm64", "F9 48 C7 C0 0A 00 00 00 48 1D 03 00 00 00 C3" },
	{ "movnti64", "48 83 EC 10 48 B8 88 77 66 55 44 33 22 11 48 0F C3 04 24 48 8B 04 24 48 83 C4 10 C3" },
	{ "gather_negative_idx_dd128", "48 B8 11 11 11 11 22 22 22 22 48 89 44 24 80 48 B8 33 33 33 33 44 44 44 44 48 89 44 24 88 48 B8 0B 00 00 00 16 00 00 00 48 89 44 24 A0 48 B8 21 00 00 00 2C 00 00 00 48 89 44 24 A8 48 B8 37 00 00 00 42 00 00 00 48 89 44 24 B0 48 B8 4D 00 00 00 58 00 00 00 48 89 44 24 B8 48 B8 FC FF FF FF FE FF FF FF 48 89 44 24 C0 48 B8 FF FF FF FF FD FF FF FF 48 89 44 24 C8 48 B8 00 00 00 80 00 00 00 00 48 89 44 24 E0 48 B8 00 00 00 80 00 00 00 00 48 89 44 24 E8 C4 E1 7A 6F 44 24 80 C4 E1 7A 6F 54 24 E0 C4 E1 7A 6F 5C 24 C0 C4 E2 69 90 44 9C B0 C4 E1 7A 7F 44 24 80 48 8B 44 24 88 C3" },
};

/*
 * These cases return the flags register in rax (pushfq; pop rax; ret).
 * The goal is to compare CF, PF, AF, ZF, SF, DF and OF with the real CPU.
 */
static constexpr std::uint64_t flags_mask = 0xCD5;

struct flag_case
{
	const char* name;
	const char* hex;
	std::uint64_t mask;
};

static const flag_case flag_cases[] = {
	{ "flags_add_overflow", "B8 FF FF FF 7F 83 C0 01 9C 58 C3", 0xCD5 },
	{ "flags_sub_borrow", "31 C0 83 E8 01 9C 58 C3", 0xCD5 },
	{ "flags_sar_neg", "B8 F0 FF FF FF C1 F8 02 9C 58 C3", 0xCC5 },
	{ "flags_cmp_signed", "B8 FF FF FF FF 83 F8 01 9C 58 C3", 0xCD5 },
	{ "flags_test_parity", "B8 03 00 00 00 85 C0 9C 58 C3", 0xCC5 },
	{ "flags_inc_keeps_cf", "F9 B8 05 00 00 00 FF C0 9C 58 C3", 0xCD5 },
	{ "flags_stc_adc", "F9 B8 FF FF FF FF 83 D0 00 9C 58 C3", 0xCD5 },
	{ "flags_clc", "F9 F8 9C 58 C3", 0x1 },
};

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

static auto run_native(const std::uint8_t* code, std::size_t size) -> std::uint64_t
{
	void* mem = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!mem) return 0;
	std::memcpy(mem, code, size);
	FlushInstructionCache(GetCurrentProcess(), mem, size);
	using native_fn = std::uint64_t (*)();
	const auto fn = reinterpret_cast<native_fn>(mem);
	const std::uint64_t result = fn();
	VirtualFree(mem, 0, MEM_RELEASE);
	return result;
}

int main()
{
	int failed = 0;
	int total = 0;
	for (const auto& test : cases)
	{
		const auto bytes = hex_to_bytes(test.hex);
		const std::uint64_t native = run_native(bytes.data(), bytes.size());
		const auto emu = cpuemu::run_code(bytes.data(), bytes.size());
		const bool pass = emu.ok && emu.rax == native;
		std::printf("[%s] %-28s native=0x%llx emu=ok%d rax=0x%llx\n",
			pass ? "PASS" : "FAIL",
			test.name,
			static_cast<unsigned long long>(native),
			emu.ok ? 1 : 0,
			static_cast<unsigned long long>(emu.rax));
		total++;
		if (!pass) failed++;
	}
	for (const auto& test : flag_cases)
	{
		const auto bytes = hex_to_bytes(test.hex);
		const std::uint64_t native = run_native(bytes.data(), bytes.size()) & test.mask;
		const auto emu = cpuemu::run_code(bytes.data(), bytes.size());
		const std::uint64_t emu_flags = emu.rax & test.mask;
		const bool pass = emu.ok && emu_flags == native;
		std::printf("[%s] %-28s native=0x%llx emu=ok%d flags=0x%llx\n",
			pass ? "PASS" : "FAIL",
			test.name,
			static_cast<unsigned long long>(native),
			emu.ok ? 1 : 0,
			static_cast<unsigned long long>(emu_flags));
		total++;
		if (!pass) failed++;
	}
	std::printf("%d/%d runtime comparisons passed\n", total - failed, total);
	return failed ? 1 : 0;
}
