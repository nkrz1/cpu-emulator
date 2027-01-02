# cpuemu architecture

This document explains how the emulator is built, where each part lives, and
where to add a feature. It describes version 1.4.0 of the tree.

## Layers

```text
cpuemu.h            public C API (+ C++ wrappers in namespace cpuemu)
  ^
library.cpp         glue: run_code / run_file / run_memory / step / flat memory
  ^
source/emulator/    header-only emulator: state, decoder, memory, exceptions
  ^
source/emulator/instructions/   one header per instruction family
```

- `cpuemu/source/cpuemu.h` is the only header a user needs. `bin/cpuemu.h` is a
  copy of it. All public symbols use `CPUEMU_API`.
- `cpuemu/source/library.cpp` is the only `.cpp` file of the library. It is
  compiled by the MSBuild projects (`cpuemu_lib/cpuemu_lib.vcxproj`,
  `cpuemu/cpuemu.vcxproj`) and by `CMakeLists.txt`. Everything else is headers
  included from `library.cpp` or `main.cpp`.
- `cpuemu/main.cpp` is the CLI. It does not add emulator logic: it loads a file
  and calls `cpuemu_run_memory`.
- `cpuemu/source/trace_names.hpp` maps `instruction_type` to a short mnemonic
  for the CLI trace. It is used only by `main.cpp`.

Files that are **not** part of the library build (legacy debugger helpers,
kept for reference and for the rdbg direction):

- `cpuemu/source/imports.hpp`: includes the two headers below.
- `cpuemu/source/emulator/extcall.hpp`: hookable Win32 calls, fake TEB/stack,
  heap helpers for running real modules. It is wired through the global
  `g_external_call_handler` (`external_call_fn`, checked at the top of
  `emulator::step`) but nothing installs a handler in the current library.
- `cpuemu/source/memory/memory.hpp`: `mem_lib`, process memory read/write
  helpers (`ReadProcessMemory` / `WriteProcessMemory`).

## CPU state

`cpu_state` (`cpuemu/source/emulator/state.hpp`) is the internal state:

| Field | Meaning |
| --- | --- |
| `gpr[16]` | `rax`..`r15` (index 0..15; 4 = `rsp`) |
| `rip` | next instruction address |
| `rflags` | flags register (CF, PF, AF, ZF, SF, TF, IF, DF, OF bits defined as `flag_*` constants) |
| `fs_base`, `gs_base` | segment bases |
| `xmm[16][16]` | low 128 bits of `xmm0`..`xmm15` |
| `ymm[16][32]` | full 256 bits, used by AVX instructions |
| `ymm_hi[16][16]` | high 128 bits, kept in sync with `ymm` |
| `is_32` | x32 mode flag |
| `exception_pending`, `exception_has_error_code`, `exception_vector`, `exception_error_code`, `exception_saved_rip` | exception raised by the current instruction, consumed after `execute` |
| `instr` | last executed instruction (used by some helpers) |

Helpers: `read_gpr` / `write_gpr` (handle AH/CH/DH/BH for 8-bit high registers),
`write_gpr_sized`, `read_xmm` / `write_xmm` / `read_ymm_hi` / `write_ymm_hi` /
`zero_ymm_hi`, `get_flag` / `set_flag`, flag updates (`update_flags_zsp`,
`update_flags_logic`, `update_af_add`, `update_af_sub`),
`calculate_effective_address` / `calculate_memory_address` (ModRM/SIB, 16-bit
addressing, x32 wrapping), `raise_exception`, `reset`.

`cpuemu_cpu_state` in `cpuemu.h` is the public mirror of this state. It adds
`mode` and `exception_handler`. A copy of `cpuemu_cpu_state` is a full
save/restore snapshot.

## Decode pipeline

1. `emulator::step(address)` fetches 15 bytes with
   `memory_handler::read(address, buffer, 15)`. A refused fetch sets the memory
   fault. The run turns it into `#PF` (vector 14, code 4) or stops with
   `CPUEMU_STOP_FAULT` when there is no fault.
2. Decode cache: 512 entries (`m_decode_cache`), slot
   `(address ^ (address >> 9)) & 511`. Each entry stores `address`, a copy of
   the 15 fetched bytes, a `valid` flag and a decoded `instruction`. A hit needs
   the same address and the same 15 bytes (`memcmp`), so self-modifying code is
   detected. `set_mode` and decode errors clear entries as needed. The step
   uses a reference to `cache_entry.instr` directly.
3. On a miss, `decoder::decode(bytes, 15, instr)` (`decoder.hpp`) fills an
   `instruction` (`types.hpp`):
   - `type`: `instruction_type` enum (one value per mnemonic family),
   - `opcode`, `length`, `operands[4]` (`operand_type`: reg / xmm / mem / imm;
     `operand_size`: byte / word / dword / qword / oword / yword),
   - prefix information: REX (`rex_w/r/x/b`), `0x66` operand size, `0x67`
     address size, segment prefix, `rep`/`repne`/`lock`, and VEX fields
     (`vex_l`, `vex_w`, `vex_vvvv`, `vex_pp`, `vex_map`).
   The decoder parses prefixes, REX, VEX, ModRM, SIB, displacements and
   immediates, then dispatches by opcode to its `decode_*` methods. Invalid or
   unknown bytes return `false` and raise `#UD` (vector 6) in `step`.
4. `emulator::execute(instr)` is a `switch (instr.type)` that calls the
   matching executor, for example `instructions::mov::execute(cpu, mem, instr)`
   or `instructions::add::execute(...)`. An executor updates the state and
   returns `false` on failure: a pending exception
   (`cpu_state::raise_exception`) or a memory fault (`memory_handler`).
5. After a successful instruction: trace entry (only when debug is on), step
   hook, `rip` update for non-control-flow instructions (`rip = address +
   length`, masked to 32 bits in x32), then the trap-flag check (see
   Exceptions).

Instruction families in `cpuemu/source/emulator/instructions/`:

| Header | Contents |
| --- | --- |
| `movement.hpp` | `mov`, `movzx`, `movsx`/`movsxd`, `lea`, `push`/`pop`, `xchg`, `movbe`, string ops |
| `arithmetic.hpp` | `add`/`adc`/`sub`/`sbb`, `mul`/`imul`/`div`/`idiv`, `inc`/`dec`/`neg`, `cmp`/`test`, logic, shifts/rotates, `bt*`, `bsf`/`bsr`, `bswap`, `lzcnt`/`tzcnt`/`popcnt`, `cmov*`, `set*`, `xadd`, `cmpxchg` |
| `flow.hpp` | jumps, `call`, `ret`, `leave`, `enter`, `loop*`, `jrcxz`-family |
| `floating.hpp` | SSE scalar/packed floating point, conversions, comparisons |
| `sse_int.hpp` | SSE integer/vector ops |
| `avx.hpp`, `avx_ext.hpp`, `avx_fma_aes.hpp` | AVX/AVX2, FMA, AES, gathers, permutes |
| `misc.hpp` | `clc`/`stc`/`cmc`/`cld`/`std`/`cli`/`sti`, `lahf`/`sahf`, `nop`, `cpuid`, `rdtsc`/`rdtscp`, `syscall`/`sysret`, `int`, `into`, `ud2`, `hlt`, `in`/`out`, fences, `pause`, prefetch, `ldmxcsr`/`stmxcsr` |

### Add an instruction

1. Add a value to `instruction_type` in `types.hpp`.
2. Decode it in `decoder.hpp` (extend the existing opcode/VEX case or add a
   `decode_*` method).
3. Implement `namespace instructions::<family>` executor taking
   `(cpu_state&, const memory_handler&, const instruction&)` (or only what it
   needs) in the right header.
4. Add the `case` in `emulator::execute`.
5. Add the mnemonic in `trace_names.hpp`.
6. Add tests: a CLI case in `tests/run_tests.ps1`, API/exception checks, a
   runtime comparison case if the real CPU can run it, and fuzz coverage when
   useful.

## Memory model

`memory_handler` (`handler.hpp`) owns the memory access path:

- Callback mode: raw function pointers `memory_read_raw_fn` /
  `memory_write_raw_fn` with a `void* user` (used by `cpuemu_run_memory`,
  `cpuemu_step`, CLI, tests). This is the hot path and avoids `std::function`.
  The older `std::function` constructor is still available for internal use.
- Flat mode: `set_flat_memory(read_data, write_data, base, size)` points at one
  byte buffer. Reads and writes inside `[base, base + size)` are a bounds check
  plus `memcpy`; `write_data == nullptr` makes writes fail (read-only region).
  Used by `cpuemu_run_memory_flat` / `_ex`.
- Every refused access (callback returns `false`, out of range, read-only
  write) records `last_fault_address`, `last_fault_was_write` and sets the fault
  flag. `emulator::step` turns it into `#PF` with error code
  `(write ? 2 : 0) | 4` (bit 2 = user, bit 1 = write, bit 0 = not present).
  An instruction that fails because of a memory access saves its own address
  as `rip`.

`library.cpp` drives the run (`run_memory_impl` for all `run_memory*` and
`step` entry points):

- Builds the `emulator`, sets mode, copies `cpuemu_cpu_state` into
  `cpu_state` (masking `gpr`/`rip`/`stop_address` to 32 bits in x32), installs
  the optional step and exception hooks, sets the exception handler.
- Loop before each instruction: stop if `rip == stop_address` (when a stop
  address is given) with `CPUEMU_STOP_ADDRESS` and `ok = 1`; stop if `rip == 0`
  with `CPUEMU_STOP_NULL_RIP`; stop if `executed >= max_instructions` with
  `CPUEMU_STOP_BUDGET`.
- Calls `emulator::step(rip)`. On failure: `CPUEMU_STOP_MEMORY` if a memory
  fault is recorded (with `#PF` fields and `fault_address`/`fault_is_write`),
  else `CPUEMU_STOP_EXCEPTION` if an exception was reported, else
  `CPUEMU_STOP_FAULT`.
- Counts instructions in `executed` (the trapping instruction of a TF `#DB`
  counts) and copies the final state into the result.
- `cpuemu_step` uses the same loop with no stop address and updates the caller's
  `cpuemu_cpu_state` in place.
- C++ exceptions are caught at the public boundary and turn into
  `CPUEMU_STOP_FAULT`.

`run_code` / `run_file` (`run_code_impl`) use the callback mode with two
buffers: the code image at `0x10000000` (`code_base`, padded with 15 zero
bytes) and a 1 MiB stack (default base `0x7FFF00000000`, x32
`0x20000000`). A sentinel return address (`0xDEADBEEFDEADBEEF`, x32
`0xDEADBEEF`) sits at the top of the stack; reaching it is `ok = 1`.

## Exceptions

There is no IDT. `cpu_state::raise_exception(saved_rip, vector, error_code,
has_error_code)` records an exception during an executor. `emulator::step`
collects it, and `handle_exception` does the delivery:

1. Calls the exception hook (`set_exception_hook`, used by
   `cpuemu_run_memory_ex` / `_flat_ex`) with `(vector, error_code, saved_rip,
   has_error_code)`. The hook only notifies.
2. If `m_exception_handler != 0`: pushes `rflags`, then `saved_rip`, then the
   error code when the exception has one (8-byte slots in x64, 4-byte slots in
   x32, `push_exception_value` updates `rsp`/`esp`), sets `rip` to the handler
   and returns `true`. For vector 1 (`#DB`) the handler entry clears TF in
   `rflags` so the handler does not trap; the pushed `rflags` still has TF set.
3. Otherwise: sets `rip = saved_rip`, stores the reported exception in the
   emulator fields and returns `false`; the run stops with
   `CPUEMU_STOP_EXCEPTION` (or `CPUEMU_STOP_MEMORY` for `#PF`) and fills
   `exception_vector` / `exception_error_code`.

Saved `rip` rules: faults (`#DE`, `#UD`, `#GP`, `#PF`) save the instruction
address; traps (`#BP`, `#OF` from `into`, `int n`, `#DB` from TF) save the
address of the next instruction. `#DB` from TF is raised in `step` after the
instruction and `rip` update, with no error code. Instructions that raise a
fault are not counted in `executed`; a TF-trapped instruction is counted.
`in`/`out` are decoded (`in_instr`, `out_instr`) and raise `#GP(0)` with an
error code. Unsupported instructions raise `#UD` (vector 6).

| Exception | Vector | Code | Saved `rip` |
| --- | --- | --- | --- |
| `#DE` divide error | 0 | none | `div`/`idiv` address |
| `#DB` debug trap | 1 | none | next instruction (TF) |
| `#BP` `int3` | 3 | none | next instruction |
| `#OF` `into` | 4 | none | next instruction |
| `#UD` | 6 | none | instruction address |
| `int n` | n | none | next instruction |
| `#GP` (`hlt`, `cli`, `sti`, `in`/`out`) | 13 | 0 (pushed) | instruction address |
| `#PF` | 14 | `(write ? 2 : 0) | 4` (pushed) | faulting instruction address |

Limits: no IDT/privilege levels, no hardware interrupts, no `#DB` from
hardware breakpoints, `iret` and control-register/descriptor-table instructions
are not decoded (they raise `#UD`), and `#PF` bit 0 is always 0.

## Hooks and tracing

- Step hook (`set_step_hook`, public `cpuemu_step_fn`): called once per
  executed instruction with `rip`, bytes, length and `instruction_type`.
- Exception hook (`set_exception_hook`, public `cpuemu_exception_fn`): called
  per exception with vector, error code, saved `rip`, `has_error_code`.
- Call trace hook (`set_call_trace_hook`): internal, unused by the public API.
- External call handler (`g_external_call_handler`): internal, checked at the
  start of `step`, unused by the public API.
- Debug trace: when `m_debug` is on (`emulator::set_debug`), `step` prints
  `[emu] rip=... type=<n> len=<n>` lines and stores the last 32 instructions in
  a ring buffer (`m_trace`). The CLI trace does not use this ring buffer: it
  passes `step_trace` as step hook to print
  `[emu] rip=0x... (ida: 0x...) <mnemonic> len=N bytes=...`. On a reported
  exception the CLI prints `[emu] stopped: exception=vector=N error_code=0x...
  at rip=0x...` in trace mode.

## Versioning and API files

- `cpuemu::version()` / `cpuemu_version()` return the string in
  `library.cpp` (currently `1.4.0`). `scripts/package.ps1` reads that string
  to name the zip, and the release workflow passes the tag version.
- Add a public function in `cpuemu.h` (C declaration + optional `cpuemu`
  namespace wrapper) and implement it in `library.cpp` (usually through
  `run_memory_impl`). Keep the header C-compatible (no C++ in the `extern "C"`
  block).

## Test suite map

Run everything with `tests\run_all.bat` (needs a Release x64 build in `bin/`).
The scripts compile test programs with `cl.exe` after loading `vcvars64.bat`
(located with `vswhere`; fallback `Visual Studio\18\Community`).

| Suite | Script | Source | What it checks |
| --- | --- | --- | --- |
| API | `run_api_tests.ps1` | `api_tests.c` | `cpuemu_run_code(_ex)`, `run_memory(_ex)`, `step`, save/restore, flat memory, hooks, stop reasons, exceptions, XMM/YMM |
| Exceptions | `run_exception_tests.ps1` | `exception_tests.c` | Each vector, error code, saved RIP, handler delivery x64/x32, `#DB`/TF, `in`/`out` `#GP` |
| Features | `run_feature_tests.ps1` | `feature_tests.c`, `simd_tests.c` | SSE/AVX/FMA/AES, memory paths, string ops, bit ops, less common instructions |
| CLI | `run_tests.ps1` | inline hex cases | One row per test: expected `rax`, `Reject`, `Exception`, `X32`, `Stop`, `Trace`/`Match` fields |
| Runtime compare x64 | `run_runtime_compare.bat` | `runtime_compare.cpp` | The same fixed byte programs on the real CPU and in cpuemu; compares registers and defined flags |
| Runtime compare x32 | `run_runtime_compare_x32.bat` | `runtime_compare_x32.cpp` | Same, built as a 32-bit program and run in x32 mode |
| Fuzzing | `run_fuzz.bat [decode_iters] [compare_iters]` | `fuzz_decode.cpp`, `fuzz_compare_x32.cpp`, `fuzz_compare_x64.cpp` | Random bytes must stop cleanly; random programs must match the real CPU (registers, flags, data area) |
| x64 fuzzer alone | `run_fuzz_x64.bat [programs] [seed]` | `fuzz_compare_x64.cpp`, `native_capture_x64.asm` | Native capture with `ml64` |
| DLL | `run_dll_test.bat` | `dll_client.c` | Builds `ReleaseDll` and runs a client linked to `cpuemu.lib` |
| Benchmark | `run_bench.bat` | `benchmark.cpp` | Loop benchmark: instructions, milliseconds, MIPS |
| Coverage | `scripts/coverage.ps1` | temp instrumented build | clang-cl + `llvm-cov` report for `cpuemu/source/` |

How the differential fuzzers work: they build a program buffer at a fixed code
address, a stack and a data area; they run the bytes on the real CPU (inline
asm wrapper for x32, `native_capture_x64.asm` for x64) and in cpuemu through
`cpuemu_run_memory`, then compare registers, flags on mask `0x8C5` (no AF) and
the data area. Initial flags are randomized per program. Undefined flags are
avoided by the generators (for example a defined-flags instruction after
`imul`, restricted shift counts).

To add a CLI test, append a row to `$tests` in `tests/run_tests.ps1`. To add a
runtime comparison case, append `{ "name", "HEX BYTES" }` to `cases` in
`tests/runtime_compare.cpp` or `runtime_compare_x32.cpp`. New C tests should
link `bin\cpuemu-lib.lib` and include `bin\cpuemu.h`, print
`N/N checks passed` and return non-zero on failure; add them to
`tests\run_all.bat` and to `scripts/coverage.ps1`.

## Build, packaging and CI

- MSBuild (`cpuemu.slnx`):
  - `Release|x64`: `bin/cpuemu-main.exe`, `bin/cpuemu-lib.lib`,
    `bin/cpuemu.h`.
  - `ReleaseDll|x64`: `bin/cpuemu.dll`, `bin/cpuemu.lib`, `bin/cpuemu.h`,
    `bin/dll/cpuemu-main.exe` (CLI built with `CPUEMU_USE_DLL`).
  - `Release|Win32`: same outputs in `bin/win32/`.
  - Toolset: `v145` when Visual Studio ships MSVC 14.50 or newer, otherwise
    `v143`.
- CMake (`CMakeLists.txt`): Windows only, C++20, static library
  `cpuemu_lib`, CLI `cpuemu-main`, `build/bin/` outputs, install export
  `cpuemu::cpuemu_lib` and `cmake/cpuemuConfig.cmake`.
- Packaging: `scripts/package.ps1` builds Release x64 (unless `-NoBuild`) and
  writes `dist/cpuemu-<version>-win64.zip` with CLI, library, header, README
  and DLL files when present, then prints the SHA256.
- Workflows (`.github/workflows/`):
  - `ci.yml`: Windows job (MSBuild Release x64, Win32 build, Win32 smoke test,
    `tests\run_all.bat`) and CMake job (configure, build, install, check
    installed files and `--version`).
  - `coverage.yml`: installs LLVM if needed, runs `scripts/coverage.ps1`,
    uploads `report.txt` and `html/` as artifact.
  - `release.yml`: on `v*` tags, packages the zip and publishes a GitHub
    release.
  - `nightly.yml`: daily schedule and manual dispatch: long decoder/x32/x64
    fuzzing plus a coverage run; uploads fuzz logs and coverage artifacts
    and writes a summary with the line coverage.
