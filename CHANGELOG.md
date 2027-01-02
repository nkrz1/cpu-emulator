# Changelog

All notable changes to cpuemu. Format follows Keep a Changelog
(https://keepachangelog.com/). Dates are in ISO form (YYYY-MM-DD).
The project was named `x64emu` before version 1.2.0.

## [1.4.0] - 2027-01-02

Working tree based on `2cd0239`; version string in `library.cpp` is `1.4.0`.

### Added

- Flat-memory API: `cpuemu_memory`, `cpuemu_run_memory_flat`,
  `cpuemu_run_memory_flat_ex`, and C++ `cpuemu::run_memory_flat` /
  `run_memory_flat_ex`. One buffer `[base, base + size)`; no memory callback
  per access. Out-of-range accesses and writes to a read-only region raise
  `#PF` (error code 4 read / 6 write) and stop with `CPUEMU_STOP_MEMORY`.
- Trap flag single-step: when `rflags` TF (bit 8) is set, each executed
  instruction raises `#DB` (vector 1, `CPUEMU_EXCEPTION_DEBUG`), no error
  code, saved RIP = next instruction. The trapping instruction counts in
  `executed`. A delivered `#DB` clears TF before the handler runs; the pushed
  `rflags` keeps TF.
- `in` and `out` (opcodes `0xE4`-`0xE7`, `0xEC`-`0xEF`) are decoded and raise
  `#GP(0)` with error code, saved RIP at the instruction. Trace mnemonics `in`
  and `out`.
- Feature/SIMD tests: `tests/feature_tests.c`, `tests/simd_tests.c`,
  `tests/run_feature_tests.ps1`, wired into `tests/run_all.bat` and the
  coverage run.
- Extended differential fuzzers (x32 and x64): memory operands with addressing
  modes against a fixed data area, stack operations, forward control flow,
  8/16-bit operations, shifts by `CL`/imm, `adc`/`sbb`, `setcc`, randomized
  initial flags, and data-area comparison.
- More fixed runtime comparison cases in `tests/runtime_compare.cpp` and
  `tests/runtime_compare_x32.cpp`.
- Developer documentation: `docs/ARCHITECTURE.md`, `docs/API.md`, this
  changelog.
- Nightly workflow (`.github/workflows/nightly.yml`): scheduled long fuzzing
  and coverage run with uploaded logs and reports.
- Coverage raised from 31.46 % to 75.23 % of lines with the new tests.

### Changed

- Performance: the core memory path uses raw function pointers and a user
  context instead of `std::function` in the hot path; the step loop uses the
  cached `instruction` by reference instead of copying it; the internal trace
  ring is only filled when debug is on. Local loop benchmark improved from
  about 34-36 MIPS to about 41-45 MIPS on the development machine (the machine
  was shared, about 10 % noise). The flat-memory API measured about 1.0-1.2x
  over callbacks on the same loop (high noise).
- Version bumped to `1.4.0`.

### Fixed

- `cmovcc` with a 32-bit destination now zeroes the upper 32 bits of the
  64-bit register when the condition is false (x64 fuzzer mismatch).
- Rotate by 1 (`rol`/`ror`/`rcl`/`rcr`) now sets `OF`; `rcl`/`rcr` mask the
  count before the modulo.
- `bt`/`bts`/`btr`/`btc` with a memory operand and a register index now use
  the full bit-string offset (address advances, signed index supported).
- 16-bit immediate decode with the `66` prefix (accumulator opcodes, `C7`,
  `81 /r`, `F6/F7 test`, `68 push`, `69 imul`).
- `66 0F 14/15` decode as `unpcklpd`/`unpckhpd`.
- `sqrtps`, `sqrtpd`, `rsqrtps`, `rsqrtss` are decoded and executed.
- `66 0F 6E` is `movd` (4 bytes, upper bits cleared); `F3 0F 7E` reg-reg
  reads the XMM source.
- `movss`/`movsd` reg-reg preserve the upper bits of the destination.
- VEX `66 0F 7E` decodes the store forms `vmovd`/`vmovq r/m, xmm`.
- `VEX.66.0F3A 19` decodes as `vextractf128`.
- `pop r16` preserves the upper bits of the 64-bit register.

## [1.3.0] - 2027-01-02

Tag `v1.3.0`, commits `72c9972`, `195571d`, `2cd0239`.

### Added

- Basic x86 exceptions: `#DE`, `#BP`, `#UD`, `#OF` (`into`), software
  interrupts (`int n`), `#GP` (`hlt`, `cli`, `sti`), `#PF` for refused memory
  accesses. Results carry `exception_vector` and `exception_error_code`; CLI
  prints `exception=vector=<n> error_code=0x<hex>`.
- Exception delivery to `cpuemu_cpu_state.exception_handler` (pushed
  `rflags`, saved RIP, optional error code; x64 and x32 frames). No IDT.
- `#PF` error code `(write ? 2 : 0) | 4` (read/fetch 4, write 6). `cli`/`sti`
  raise `#GP(0)`. `into` raises `#OF` (vector 4) when OF=1. Unsupported
  instructions raise `#UD`; `CPUEMU_STOP_FAULT` is kept for fetch failures
  without a memory fault.
- Full state API: `cpuemu_cpu_state` with GPRs, `rip`, `rflags`, segment
  bases, mode, exception handler, `xmm` and `ymm_hi`; `executed` count in
  `cpuemu_run_result` and C++ `run_result`.
- `cpuemu_run_memory_ex` with `cpuemu_exception_fn` notification hook
  (C++ `cpuemu::run_memory_ex`).
- `cpuemu_step` (C++ `cpuemu::step`): run in place, save/restore by struct
  copy, stops before `rip == 0`.
- CLI: `--stop <hex>`, readable `--trace` output with mnemonics, lengths and
  bytes (`cpuemu/source/trace_names.hpp`), and a `[emu] stopped:
  exception=...` trace line. `--dump` prints all 16 registers and `rflags`.
- x64 differential fuzzer (`tests/fuzz_compare_x64.cpp`,
  `tests/native_capture_x64.asm`, `tests/run_fuzz_x64.bat`), plus the x32
  fuzzer and decoder fuzzer in `tests/fuzz_compare_x32.cpp` and
  `tests/fuzz_decode.cpp`; `tests/run_fuzz.bat` runs all three.
- Win32 (x86) MSBuild configuration (`Release|Win32`, outputs in
  `bin/win32/`), CMake build/install with `find_package(cpuemu CONFIG)`,
  Win32 smoke test in CI.
- `ReleaseDll` build (`cpuemu.dll`, `cpuemu.lib`, `bin/dll/cpuemu-main.exe`)
  and `CPUEMU_USE_DLL` client test.
- Coverage script `scripts/coverage.ps1` (clang-cl + llvm-cov) and coverage
  workflow; measured 31.46 % lines on `cpuemu/source/` at this version.
- 512-entry decode cache (~3.1x speedup on the loop benchmark, 33.5-34.3 MIPS
  with cache vs 10.4-11.0 without on the same snapshot, about 2-3 % noise).
- Packaging script `scripts/package.ps1` (`dist/cpuemu-<version>-win64.zip`
  with SHA256) and release workflow publishing the zip on `v*` tags.
- CLI test rows for trace output, `cli`/`sti` `#GP`, exceptions, `--stop`.
- Fixes for x86 flag/register details: `inc`/`dec` OF, AH/BH/CH/DH high
  byte registers, `adc` memory forms and `sbb` immediates, `movnti`, 16-bit
  addressing, `moffs` forms, `pusha`/`popa`, `arpl`, `0x82` alias in x32.
- CI robustness: test scripts locate `vcvars64.bat` with `vswhere` (fallback
  VS 18); fuzzers emit a defined-flags instruction after `imul` so undefined
  SF/ZF/PF do not cause false mismatches on CI.

## [1.2.0] - 2027-01-02

No tag; commits `6b8f249`, `774e18a`, `79ee71f`, `421fb44`. Version string was
`1.2.0` from `6b8f249` until the 1.3.0 bump in `72c9972`.

### Added

- Rename from `x64emu` to `cpuemu`; one library, CLI and solution for both
  modes (`cpuemu.h`, `cpuemu.slnx`).
- x32 (32-bit x86) mode: `CPUEMU_MODE_X32`, `cpuemu_run_code_ex`,
  `cpuemu_run_file_ex`, `--x32`; 32-bit addressing with wrapping, 32-bit
  `push`/`pop`/`call`/`ret`/`flags`, `loop`/`rep` with `ecx`, `0x40`-`0x4F`
  as `inc`/`dec`, sentinel `0xDEADBEEF`; `arpl`, `pusha`/`popa`, `0x82`.
- `cpuemu_run_memory` callback API with full initial state and detailed
  result (`fault_address`, `fault_is_write`, stop reasons).
- Basic exception handling (`#DE`, `#UD`, `#BP`, `int n`, stop reason
  `CPUEMU_STOP_EXCEPTION`).
- CLI options: `--dump`, `--reg <name>=<hex>`, `--entry`, `--max`,
  `--fs-base`, `--gs-base`, `--stack-base`.
- x32 runtime comparison against the real CPU
  (`tests/runtime_compare_x32.cpp`), x64 runtime comparison
  (`tests/runtime_compare.cpp`), `tests/run_all.bat`, CLI tests with stricter
  flag checks.
- GitHub Actions CI and CMake build/install config.

## [1.1.0] - 2027-01-01

Tag `v1.1.0`, commits `0e3a1fa`, `bee5bae`, `d1b2a11`.

### Added

- Callback-driven memory API `x64emu_run_memory` (initial state and result
  structs with memory read/write callbacks).
- First x32 mode work.
- Version bump to `1.1.0`.

## [1.0.0] - 2026-12-29

Tag `v1.0.0`, initial commit `015db72`.

### Added

- Initial x64 emulator under the name `x64emu`: header-only decoder/executor
  for a subset of x86-64, static library and CLI, basic C/C++ examples,
  README.
