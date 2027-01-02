/*
 * cpuemu x64 benchmark.
 *
 * Runs a tight loop (mov rcx,N; xor eax,eax; loop: add rax,rcx; dec rcx;
 * jnz loop; ret) and reports instructions, elapsed time and MIPS (millions of
 * instructions per second) from cpuemu_run_code. The result is checked against
 * N*(N+1)/2.
 *
 * Usage: benchmark.exe [iterations]
 */

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "cpuemu.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static auto build_loop_program(std::uint32_t n) -> std::vector<std::uint8_t>
{
	std::vector<std::uint8_t> code;
	const auto emit = [&code](std::initializer_list<std::uint8_t> bytes)
	{
		code.insert(code.end(), bytes.begin(), bytes.end());
	};

	/* mov rcx, n (48 C7 C1 imm32) */
	emit({ 0x48, 0xC7, 0xC1,
		static_cast<std::uint8_t>(n & 0xFF),
		static_cast<std::uint8_t>((n >> 8) & 0xFF),
		static_cast<std::uint8_t>((n >> 16) & 0xFF),
		static_cast<std::uint8_t>((n >> 24) & 0xFF) });
	/* xor eax, eax */
	emit({ 0x31, 0xC0 });
	/* loop: add rax, rcx (offset 9) */
	emit({ 0x48, 0x01, 0xC8 });
	/* dec rcx */
	emit({ 0x48, 0xFF, 0xC9 });
	/* jnz loop: next = 17, target = 9, rel8 = -8 */
	emit({ 0x75, 0xF8 });
	/* ret */
	emit({ 0xC3 });
	return code;
}

int main(int argc, char** argv)
{
	std::uint64_t n = 5000000;
	if (argc > 1 && argv[1][0] != '\0')
	{
		const char* arg = argv[1];
		char* end = nullptr;
		const unsigned long long parsed = std::strtoull(arg, &end, 10);
		if (end == arg || parsed == 0 || parsed > 0x7FFFFFFFULL)
		{
			std::printf("invalid iteration count: %s\n", arg);
			return 1;
		}
		n = parsed;
	}

	const auto code = build_loop_program(static_cast<std::uint32_t>(n));
	const std::uint64_t expected_rax = n * (n + 1) / 2;
	const std::uint64_t expected_instructions = 3 * n + 3;
	const std::size_t max_instructions = static_cast<std::size_t>(3 * n + 10);

	LARGE_INTEGER frequency;
	if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart == 0)
	{
		std::printf("QueryPerformanceFrequency failed\n");
		return 1;
	}

	auto run_once = [&](const char* label, std::uint64_t& out_executed, double& out_ms, double& out_mips) -> bool
	{
		LARGE_INTEGER start;
		LARGE_INTEGER end;
		QueryPerformanceCounter(&start);
		const auto result = cpuemu::run_code(code.data(), code.size(), 0, max_instructions, false, 0, 0,
			0x7FFF00000000ULL);
		QueryPerformanceCounter(&end);

		const double seconds = static_cast<double>(end.QuadPart - start.QuadPart) / static_cast<double>(frequency.QuadPart);
		const std::uint64_t executed = result.executed;
		out_executed = executed;
		out_ms = seconds * 1000.0;
		out_mips = seconds > 0.0 ? (static_cast<double>(executed) / seconds) / 1e6 : 0.0;

		const bool pass = result.ok && result.rax == expected_rax && executed == expected_instructions;
		if (label != nullptr)
		{
			std::printf("%-8s %llu instructions, %.3f ms, %.1f MIPS%s\n",
				label,
				static_cast<unsigned long long>(executed),
				out_ms,
				out_mips,
				pass ? "" : "  [WRONG RESULT]");
		}
		if (!pass)
		{
			std::printf("  failed: ok=%d rax=0x%llx expected=0x%llx executed=%llu expected=%llu exception=%d\n",
				result.ok ? 1 : 0,
				static_cast<unsigned long long>(result.rax),
				static_cast<unsigned long long>(expected_rax),
				static_cast<unsigned long long>(executed),
				static_cast<unsigned long long>(expected_instructions),
				result.exception_vector);
		}
		return pass;
	};

	/* Warmup (not printed). */
	std::uint64_t warmup_executed = 0;
	double warmup_ms = 0.0, warmup_mips = 0.0;
	if (!run_once(nullptr, warmup_executed, warmup_ms, warmup_mips))
	{
		run_once("warmup", warmup_executed, warmup_ms, warmup_mips);
		return 1;
	}

	constexpr int runs = 3;
	double best_mips = 0.0;
	double best_ms = 0.0;
	std::uint64_t last_executed = 0;

	for (int i = 0; i < runs; i++)
	{
		std::uint64_t executed = 0;
		double ms = 0.0, mips = 0.0;
		if (!run_once("run", executed, ms, mips))
		{
			run_once("run", executed, ms, mips);
			return 1;
		}
		last_executed = executed;
		if (mips > best_mips)
		{
			best_mips = mips;
			best_ms = ms;
		}
	}

	std::printf("benchmark: %llu instructions, %.3f ms (best), %.1f MIPS, rax=OK\n",
		static_cast<unsigned long long>(last_executed),
		best_ms,
		best_mips);
	return 0;
}
