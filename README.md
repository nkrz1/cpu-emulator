# cpuemu

> **Important: this project absolutely does not replace Unicorn.**
> It is **not made to replace Unicorn**. It is a **personal, educational** project.
> It does not try to be compatible, complete, or equal to Unicorn. If you need a
> reliable, maintained CPU emulator, use [Unicorn](https://github.com/unicorn-engine/unicorn).

## What is it?

`cpuemu` is a small x64 and x32 (32-bit x86) emulator written in C++20 for Windows,
made for learning. The same library and the same CLI run both modes.
It decodes and executes a subset of x64 and x86 instructions (general registers,
flags, stack, SSE/AVX, control flow...) on a memory image given by read and write callbacks.

The project has these parts:

- `cpuemu_lib`: the static library (`cpuemu-lib.lib`), optional DLL (`cpuemu.dll`) and its public C/C++ API (`cpuemu.h`).
- `cpuemu`: a CLI (`cpuemu-main.exe`) that runs a raw binary file that contains x64 or x32 code.
- `examples/`: three examples: C, C++ and exceptions.
- `tests/`: CLI tests, API tests, exception tests, fuzzers and comparisons against the real CPU behavior.

## Why this project?

To learn how an x64/x86 CPU works: decoding, execution, stack, flags, and so on.

It can also help the [rdbg](https://github.com/nkrz1/rdbg) project: potentially
to **simulate a CPU in the debugger** while taking the **stack** and other things
(registers, flags, memory) into account. Nothing is promised: it is only a direction.

Again: **Unicorn is not the goal to beat or to replace.**

## Requirements

- Windows x64
- Visual Studio (C++ tools and `msbuild`, toolset `v145`)

## Build

```bat
msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=x64
```

The outputs go to `bin/`:

- `bin/cpuemu-main.exe`: the CLI
- `bin/cpuemu-lib.lib`: the static library
- `bin/cpuemu.h`: the public header, copied next to the library

DLL build:

```bat
msbuild cpuemu.slnx /p:Configuration=ReleaseDll /p:Platform=x64
```

The outputs go to `bin/`:

- `bin/cpuemu.dll`: the library as a DLL
- `bin/cpuemu.lib`: the import library
- `bin/cpuemu.h`: the public header
- `bin/dll/cpuemu-main.exe`: a CLI that uses the DLL (`CPUEMU_USE_DLL`)

A client that uses the DLL must define `CPUEMU_USE_DLL` before including
`cpuemu.h` and link `bin/cpuemu.lib`. `tests\run_dll_test.bat` builds the DLL and
runs a small client (`tests/dll_client.c`).

Win32 (x86) build:

```bat
msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=Win32
```

The outputs go to `bin/win32/`: `cpuemu-main.exe`, `cpuemu-lib.lib` and
`cpuemu.h`. The x86 emulator runs x64 and x32 programs the same way.

CMake also works (Windows only):

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
cmake --install build --config Release --prefix install
```

The outputs go to `build/bin/` (`Release` subfolder with Visual Studio generators).
`cmake --install` installs `bin/cpuemu-main.exe`, `lib/cpuemu-lib.lib`,
`include/cpuemu.h` and a CMake package in `lib/cmake/cpuemu`
(`find_package(cpuemu CONFIG REQUIRED)`, target `cpuemu::cpuemu_lib`).
The test scripts expect the MSBuild layout in `bin/`.

Windows CI (`.github/workflows/ci.yml`) builds the project (MSBuild Release x64,
Win32 and CMake) and runs all test suites on each push and pull request. A
coverage workflow (`.github/workflows/coverage.yml`) measures line coverage with
`clang-cl` and `llvm-cov`. A release workflow (`.github/workflows/release.yml`)
builds and publishes the zip when a `v*` tag is pushed. A nightly workflow
(`.github/workflows/nightly.yml`) runs long fuzzing (decoder, x32 and x64)
and a coverage run on a daily schedule, and uploads the logs and coverage
report.

To build a release zip locally:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\package.ps1
```

It writes `dist/cpuemu-<version>-win64.zip` (CLI, static library, header, README,
and the DLL files when they exist in `bin/`) and prints its SHA256.
Version is currently `1.4.0`.

## Use the CLI

```bat
cpuemu-main.exe <file> [options]
cpuemu-main.exe --version
```

Options:

| Option | Description |
| --- | --- |
| `--entry <hex>` | start offset in the file (default: 0) |
| `--max <n>` | maximum number of instructions to run (default: 100000) |
| `--fs-base <hex>` | initial FS segment base (default: 0) |
| `--gs-base <hex>` | initial GS segment base (default: 0) |
| `--stack-base <hex>` | stack base, 1 MiB (default: 7FFF00000000, x32: 20000000) |
| `--reg <name>=<hex>` | set an initial register (`rax`..`r15`, `eax`..`edi`); can be repeated |
| `--stop <hex>` | stop before this code offset (the instruction is not executed) |
| `--dump` | print all registers and `rflags` after the run |
| `--x32` | run in 32-bit x86 mode (default: x64) |
| `--trace` | print each instruction |

Output: `ok=<0|1> rip=0x... rax=0x...`. The code stops when it returns to the
sentinel address placed on the stack (`ret`), or before `--stop` when given.
With `--dump`, the CLI also prints the 16 general registers and `rflags`.
When an exception happens, the CLI prints an extra line
`exception=vector=<n> error_code=0x<hex>` (also for `#PF` with `STOP_MEMORY`).

## Library example

The simplest way is to build a small piece of machine code and pass it to
`cpuemu::run_code`.

```cpp
#include "cpuemu.h"
#include <cstdio>

int main()
{
    unsigned char code[] = {
        0x48, 0xC7, 0xC0, 0x0A, 0x00, 0x00, 0x00,
        0x48, 0x83, 0xC0, 0x20,
        0xC3
    };

    auto result = cpuemu::run_code(code, sizeof(code));

    std::printf("ok=%d rip=0x%llx rax=0x%llx\n",
        result.ok ? 1 : 0,
        static_cast<unsigned long long>(result.rip),
        static_cast<unsigned long long>(result.rax));

    return (result.ok && result.rax == 42) ? 0 : 1;
}
```

Three full examples are included:

- `examples/c_example.c`: the C API version (`cpuemu_run_code`).
- `examples/cpp_example.cpp`: the C++ version (`cpuemu::run_code`).
- `examples/exception_example.c`: `cpuemu_run_memory` with a `#DE` (div by zero)
  reported with no handler, then delivered to a handler.

To build and run them (after you build the library):

```bat
examples\build.bat
```

The C and C++ examples check that `rax == 42`. The exception example prints:

```text
no handler: ok=0 reason=5 exception=vector=0 error_code=0x0 rip=0x10000005 executed=1
with handler: ok=1 reason=0 rax=99 rsp=0x200003f0 executed=3
```

All examples return 0 when their checks pass.

## Run on a memory given by callbacks

`cpuemu_run_memory` executes with a memory supplied by your own callbacks. It gives
the complete initial CPU state and returns a detailed stop reason. The C++ version
is `cpuemu::run_memory`.

```c
#include "cpuemu.h"
#include <string.h>

typedef struct
{
    uint8_t code[ 64 ];
    uint8_t stack[ 4096 ];
} memory_t;

static bool read_mem(void* user, uint64_t address, void* buffer, size_t length)
{
    memory_t* mem = (memory_t*)user;

    if ( address >= 0x10000000ULL && address + length <= 0x10000000ULL + sizeof( mem->code ) )
    {
        memcpy( buffer, mem->code + ( address - 0x10000000ULL ), length );
        return true;
    }

    if ( address >= 0x20000000ULL && address + length <= 0x20000000ULL + sizeof( mem->stack ) )
    {
        memcpy( buffer, mem->stack + ( address - 0x20000000ULL ), length );
        return true;
    }

    return false;
}

static bool write_mem(void* user, uint64_t address, const void* buffer, size_t length)
{
    memory_t* mem = (memory_t*)user;

    if ( address >= 0x20000000ULL && address + length <= 0x20000000ULL + sizeof( mem->stack ) )
    {
        memcpy( mem->stack + ( address - 0x20000000ULL ), buffer, length );
        return true;
    }

    return false;
}

int main(void)
{
    memory_t mem;
    memset( &mem, 0, sizeof( mem ) );

    /* mov eax, 42; ret */
    const uint8_t code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    memcpy( mem.code, code, sizeof( code ) );

    cpuemu_cpu_state init;
    memset( &init, 0, sizeof( init ) );
    init.rip = 0x10000000ULL;
    init.rflags = 0x202;
    init.gpr[ 4 ] = 0x20000800ULL; /* rsp */

    /* Stop before the ret at 0x10000005. */
    cpuemu_run_result2 r = cpuemu_run_memory( read_mem, write_mem, NULL, &mem,
        &init, 0x10000005ULL, 1000 );

    return ( r.ok == 1 && r.reason == CPUEMU_STOP_ADDRESS &&
             r.executed == 1 && r.cpu.gpr[ 0 ] == 42 ) ? 0 : 1;
}
```

Callback rules:

- `read_fn` and `write_fn` return `false` to refuse an access. The run stops with
  `CPUEMU_STOP_MEMORY`; `fault_address` and `fault_is_write` describe the access.
- `step_fn` is optional. It is called once for each executed instruction with its
  `rip`, bytes, length and instruction type.
- `stop_address` is never executed. If `initial->rip == stop_address`, the run
  executes 0 instructions and returns `ok = 1`.
- `max_instructions == 0` executes 0 instructions and returns `CPUEMU_STOP_BUDGET`.
- `initial` gives all registers, segment bases, `exception_handler`, and the
  XMM/YMM registers (`xmm[16][16]` = low 128 bits, `ymm_hi[16][16]` = high 128
  bits). The output state has the same fields, plus `mode` and `rflags`.
- Stop reasons: `CPUEMU_STOP_ADDRESS`, `CPUEMU_STOP_BUDGET`, `CPUEMU_STOP_FAULT`,
  `CPUEMU_STOP_MEMORY`, `CPUEMU_STOP_NULL_RIP`, `CPUEMU_STOP_EXCEPTION`.
- `exception_vector` (in `cpuemu_run_result` and `cpuemu_run_result2`) is the
  x86 exception vector, or `-1` (`CPUEMU_EXCEPTION_NONE`) when no exception
  happened. `exception_error_code` is the error code (see "Exceptions").
- A memory access refused by a callback still stops with `CPUEMU_STOP_MEMORY`
  (and gives `fault_address` and `fault_is_write`). `exception_vector` is then
  `14` (`#PF`) and `exception_error_code` is `6` for a write or `4` for a read.
- `cpuemu_run_result` and the C++ `run_result` now include `executed`, the number
  of instructions that ran.
- `cpuemu_run_memory_ex` takes an extra `cpuemu_exception_fn` callback. It is
  called once for each exception when it is raised, before delivery or stop. It
  only notifies; it does not change the run. See "Exception hook and step API".
- `cpuemu_run_memory_flat` and `cpuemu_run_memory_flat_ex` take a
  `cpuemu_memory` region instead of callbacks (see "Flat memory region").

The final CPU state is always filled, including when the run stops on a fault.

### Flat memory region

If your code, stack and data fit in one byte buffer, use
`cpuemu_run_memory_flat` (or `cpuemu_run_memory_flat_ex` with an exception
hook; C++: `cpuemu::run_memory_flat` / `run_memory_flat_ex`). A
`cpuemu_memory` describes the region (`data`, `base`, `size`, `writable`).
There is no callback per access: the emulator reads and writes the buffer
directly. An access outside `[base, base + size)`, or a write when `writable
== 0`, stops with `CPUEMU_STOP_MEMORY` and is reported as `#PF` (error code 4
for a read, 6 for a write). All other rules (state, stop address, budget,
step and exception hooks, exception delivery) are the same as
`cpuemu_run_memory`.

## 32-bit x86 mode (x32)

There is one emulator for both modes. Set the mode to `CPUEMU_MODE_X32` to run
32-bit x86 code:

- With the CLI: add `--x32`.
- With `cpuemu_run_memory`: set `initial.mode = CPUEMU_MODE_X32`.
- With `cpuemu_run_code_ex` / `cpuemu_run_file_ex` (C++: `cpuemu::run_code_ex`
  / `run_file_ex`): pass `CPUEMU_MODE_X32` as `mode`.
- `cpuemu_run_code` and `cpuemu_run_file` stay in x64 mode.

```c
/* mov eax, 42; inc eax; ret */
const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0x40, 0xC3 };

cpuemu_run_result r = cpuemu_run_code_ex(code, sizeof( code ), 0, 100, 0, 0, 0, 0,
    CPUEMU_MODE_X32);
/* r.ok == 1, r.rax == 43, r.rip == 0xDEADBEEF */
```

Differences from x64 mode:

- Bytes `0x40` to `0x4F` are `inc` / `dec` of a 32-bit register, not REX prefixes.
  Only the eight x86 registers and `eax..edi` are used.
- Memory addresses are 32-bit and wrap at `0xFFFFFFFF`. `[disp32]` and
  `[index * scale + disp32]` are absolute addresses.
- `push`, `pop`, `call`, `ret`, `leave`, `enter`, `pushf` and `popf` use 4 bytes
  and `esp` (2 bytes with the `0x66` prefix).
- `loop` and `rep` use `ecx`. `jecxz` is the default for opcode `0xE3`.
- `ret` sentinel for `run_code_ex` / `run_file_ex` is `0xDEADBEEF`.

x86 features that also work in both modes:

- `adc` with a register or memory operand (`0x10` to `0x13`) and `sbb al` / `sbb eax`
  with an immediate (`0x1C`, `0x1D`).
- `movnti` (`0x0F 0xC3`) as a normal store to memory (`r/m32` or `r/m64` with REX.W).
- `cli` (`0xFA`) and `sti` (`0xFB`) raise `#GP(0)` (they are privileged). They do
  not change IF.
- 16-bit addressing with the `0x67` prefix (`[bx+si]`, `[bp+di+disp8]`, `[disp16]`, ...).
  Effective addresses wrap at `0xFFFF`.
- `mov` with absolute `moffs` (`0xA0` to `0xA3`): 2, 4 or 8 address
  bytes depending on the mode and the `0x67` prefix.
- `arpl` (`0x63`, which is `movsxd` in x64 mode), `pusha` / `popa` (`0x60` / `0x61`).
- `0x82` (`add r/m8, imm8`, a legacy alias of `0x80`) is accepted in x32 mode only.
- `0x66` operand-size prefix for 16-bit operands on the same opcodes as x64.
- `loop`, `rep` and string instructions use `cx` / `si` / `di` with `0x67`.

Limits in x32 mode: segment-register instructions (far `jmp`/`call`, `les`/`lds`,
`bound`, `push`/`pop` of segments), BCD adjust instructions (`aaa`, `daa`, ...), x87,
`iret` and control-register / descriptor-table instructions are not implemented.
`hlt`, `cli`/`sti` and `in`/`out` raise `#GP(0)`. This is the same level as x64 mode.

## Exceptions

Basic x86 exceptions are reported. There is no IDT. When an exception happens
and no handler is set, the run stops with `ok = 0` and `CPUEMU_STOP_EXCEPTION`.
The result gives `exception_vector` and `exception_error_code`. In the CLI, the
result adds a line `exception=vector=<n> error_code=0x<hex>`.

| Exception | Vector | When | Saved `rip` | Error code |
| --- | --- | --- | --- | --- |
| `#DE` divide error | 0 | `div` / `idiv` by zero, or quotient too large for the destination | `div` / `idiv` address | 0 (none pushed) |
| `#DB` debug trap | 1 | trap flag `TF` (bit 8 of `rflags`) set: raised after the instruction | address of the next instruction | 0 (none pushed) |
| `#BP` breakpoint | 3 | `int3` (`0xCC`) | address after `int3` | 0 (none pushed) |
| `#OF` overflow | 4 | `into` (`0xCE`) when `OF` is set (a trap) | address after `into` | 0 (none pushed) |
| `#UD` invalid opcode | 6 | `ud2` (`0x0F 0x0B`), bytes that do not decode, invalid encoding, instruction not supported | start of the instruction | 0 (none pushed) |
| software interrupt | `n` | `int n` (`0xCD imm8`) | address after the instruction | 0 (none pushed) |
| `#GP` general protection | 13 | `hlt` (`0xF4`), `cli` (`0xFA`), `sti` (`0xFB`), `in` (`0xE4`-`0xE7`, `0xEC`-`0xED`), `out` (`0xE6`/`0xE7`, `0xEE`/`0xEF`) | address of the instruction | 0 (pushed) |
| `#PF` page fault | 14 | memory read/write/fetch refused by a callback | address of the access or instruction | bit 2 = 1 (user), bit 1 = write, bit 0 = 0 (not present) (pushed) |

Rules without a handler (`exception_handler == 0`):

- An exception is a fault or a trap like on a real x86 CPU: `#DE`, `#UD`, `#GP`
  and `#PF` save the address of the faulting instruction, `#DB`, `#BP`, `int n`
  and `#OF` save the address of the next instruction.
- The instruction that raises a reported fault exception is not counted in
  `executed`. The instruction trapped by `TF` (`#DB`) does count in `executed`.
- `#DB` from `TF`: set `rflags` bit 8 to single-step. After each instruction the
  emulator raises `#DB` (vector 1, no error code) with saved `rip` = next
  instruction. With a handler for `#DB`, `TF` is cleared before the handler runs
  (the pushed `rflags` keeps `TF`); without a handler the run stops with
  `CPUEMU_STOP_EXCEPTION`, vector 1. Hardware breakpoints are not emulated.
- On `#DE`, registers and flags are not changed. `into` with `OF = 0` does
  nothing and continues.
- `#DE` covers every operand size, including the 32-bit quotient overflow
  (`edx >= divisor`) and the signed overflow (`INT64_MIN / -1`, quotient not
  fitting the destination).
- `#BP`, `#UD`, `int n` and `#OF` push no error code, so `exception_error_code`
  is 0 and the stack is not changed.
- `cli` and `sti` raise `#GP(0)` and do not change IF. `in`/`out` also raise
  `#GP(0)` (privileged I/O is not emulated).
- `#GP` (from `hlt`, `cli`, `sti`, `in`, `out`) has an error code (0). `#PF` has an error
  code: `4` for a read or fetch, `6` for a write (bit 2 = user mode, bit 1 =
  write, bit 0 = not present). `#PF` keeps the stop reason
  `CPUEMU_STOP_MEMORY` and still fills `fault_address` and `fault_is_write`;
  `exception_vector` is 14 and `exception_error_code` is 4 or 6. `#GP` stops
  with `CPUEMU_STOP_EXCEPTION`.
- Instructions that the emulator does not support raise `#UD` (vector 6), not
  `CPUEMU_STOP_FAULT`. `CPUEMU_STOP_FAULT` remains only for a fetch failure
  without a memory fault.
- `#DB` is generated only by the trap flag (`TF`). There is no hardware
  breakpoint support and no hardware interrupt delivery.

Example:

```bat
bin\cpuemu-main.exe div_zero.bin
```

```text
ok=0 rip=0x10000005 rax=0x0
exception=vector=0 error_code=0x0
```

### Exception delivery

Set `initial.exception_handler` (in `cpuemu_cpu_state`) to a non-zero address to
let the emulator deliver exceptions itself instead of stopping. There is still no
IDT: the emulator pushes a small frame on the stack, jumps to the handler and
continues the run.

Frame (pushes happen in this order, so the last pushed value is at the lowest
address):

1. `rflags`
2. saved `rip`
3. error code, only for exceptions that have one (`#GP`, `#PF`)

Each slot is 8 bytes in x64 mode and 4 bytes in x32 mode (the 32-bit low parts
are pushed). `rsp`/`esp` is updated. The delivery step counts in `executed`, and
the run does not stop for a delivered exception (the result `exception_vector`
stays `-1` if the run finishes normally). A handler can end the run by jumping
to the `stop_address` passed to `cpuemu_run_memory`.

`examples/exception_example.c` shows both cases: a reported `#DE` and a `#DE`
delivered to a handler that does `mov eax, 99`.

### Exception hook and step API

The C API has two more functions (`cpuemu.h`):

- `cpuemu_run_memory_ex(read_fn, write_fn, step_fn, user, initial,
  stop_address, max_instructions, exception_fn)` works like
  `cpuemu_run_memory`, with one extra callback:
  `void exception_fn(void* user, int vector, uint64_t error_code, uint64_t
  saved_rip, int has_error_code)`. The hook is called once per exception when it
  is raised, before delivery or stop. It only notifies. The C++ wrapper is
  `cpuemu::run_memory_ex`.
- `cpuemu_step(read_fn, write_fn, step_fn, user, cpuemu_cpu_state* state, size_t
  max_instructions)` runs up to `max_instructions` instructions starting at
  `state->rip` and updates `*state` in place. `max_instructions == 0` runs 0
  steps. It stops before `rip == 0`. The result has the same fields as
  `cpuemu_run_memory`. The C++ wrapper is `cpuemu::step`.

`cpuemu_cpu_state` is the full CPU snapshot: general registers, `rip`, `rflags`,
segment bases, `mode`, `exception_handler`, `xmm` and `ymm_hi`. To save and
restore the CPU, copy the struct (`memcpy` / assignment).

## Example tests and output

### CLI on a tiny program

The simplest program is `mov eax, 42; ret`, hex bytes `B8 2A 00 00 00 C3`.
Save the bytes to `hello.bin` and run:

```bat
bin\cpuemu-main.exe hello.bin
```

Output:

```text
ok=1 rip=0xdeadbeefdeadbeef rax=0x2a
```

`ok=1` means the program stopped by `ret`. `rax=0x2a` is 42. `rip` is the sentinel
return address.

With `--trace`, the CLI prints each instruction:

```bat
bin\cpuemu-main.exe hello.bin --trace
```

Output:

```text
[emu] rip=0x10000000 (ida: 0x180000000) mov len=5 bytes=b8 2a 00 00 00
[emu] rip=0x10000005 (ida: 0x180000005) ret len=1 bytes=c3
[emu] run OK at end_address after 2 instructions
ok=1 rip=0xdeadbeefdeadbeef rax=0x2a
```

Each trace line gives the mnemonic, the length and the raw bytes. When a run
with `--trace` reports an exception, the CLI adds a line such as
`[emu] stopped: exception=vector=3 error_code=0x0 at rip=0x10000001`.

### CLI on a loop

This program adds 10 + 9 + ... + 1 in a loop:

```asm
xor eax, eax
mov ecx, 10
loop:
    add rax, rcx
    dec rcx
    jnz loop
    ret
```

The program starts with `rax = 0` and `rcx = 10`. The loop adds `rcx` to `rax` and
decrements `rcx` until it is zero.

Hex bytes: `31 C0 B9 0A 00 00 00 48 01 C8 48 FF C9 75 F8 C3`.

```bat
bin\cpuemu-main.exe sum.bin
```

Output:

```text
ok=1 rip=0xdeadbeefdeadbeef rax=0x37
```

`0x37` is 55, the sum of 1 to 10.

### Normal x64 code on the real CPU and in cpuemu

The runtime comparison runs the same x64 machine code in two ways: natively on the
real CPU, and in cpuemu. Then it compares `rax`, and the flags for the flag tests.

```bat
tests\run_runtime_compare.bat
```

Output (shortened):

```text
[PASS] add_basic                    native=0x28 emu=ok1 rax=0x28
[PASS] imul_reg                     native=0x2a emu=ok1 rax=0x2a
[PASS] factorial_5                  native=0x78 emu=ok1 rax=0x78
[PASS] call_add                     native=0x2a emu=ok1 rax=0x2a
[PASS] r8_register                  native=0x28 emu=ok1 rax=0x28
[PASS] sse_addsd                    native=0x7 emu=ok1 rax=0x7
[PASS] vpxor_256_high               native=0xffffffffffffffff emu=ok1 rax=0xffffffffffffffff
[PASS] vfmadd132ps                  native=0x4226000041280000 emu=ok1 rax=0x4226000041280000
[PASS] adc_reg64                    native=0x9 emu=ok1 rax=0x9
[PASS] movnti64                     native=0x1122334455667788 emu=ok1 rax=0x1122334455667788
[PASS] flags_add_overflow           native=0x894 emu=ok1 flags=0x894
[PASS] flags_sub_borrow             native=0x95 emu=ok1 flags=0x95
106/106 runtime comparisons passed
```

### x32 runtime comparison

`tests\run_runtime_compare_x32.bat` builds a 32-bit test program. That program runs
the same x32 bytes on the real x86 CPU and in cpuemu (x32 mode). It compares
`eax`, `ecx`, `edx`, `ebx`, `esi`, `edi` and the flags.

Output (shortened):

```text
[PASS] add_basic              eax=0x28 ecx=0x22222222 edx=0x33333333 flags=0x4
[PASS] adc_reg                eax=0x4 ecx=0x2 edx=0x33333333 flags=0x0
[PASS] flags_add_overflow     eax=0x80000000 ecx=0x22222222 edx=0x33333333 flags=0x894
91/91 x32 runtime comparisons passed
```

### CLI test suite

You can run the included tests like this:

```powershell
# CLI tests (each test is a small program in hex with the expected rax value)
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1

# C API tests for cpuemu_run_memory (use bin/cpuemu-lib.lib)
powershell -ExecutionPolicy Bypass -File tests\run_api_tests.ps1

# Exception tests (all vectors, error codes, saved rip, handler delivery)
powershell -ExecutionPolicy Bypass -File tests\run_exception_tests.ps1

# Feature and SIMD tests (SSE/AVX/FMA/AES, memory paths, misc instructions)
powershell -ExecutionPolicy Bypass -File tests\run_feature_tests.ps1
```

```bat
:: Comparison with the real CPU behavior (x64)
tests\run_runtime_compare.bat

:: Comparison with the real CPU behavior (x32)
:: Builds a 32-bit test program that runs the same bytes on the real x86 CPU and in cpuemu.
tests\run_runtime_compare_x32.bat

:: Fuzzers: random bytes for the decoder, random x32 and x64 programs compared with the real CPU
:: Optional arguments: decoder iterations and x32 program count (x64: 500 programs).
tests\run_fuzz.bat 20000 3000

:: x64 differential fuzzer alone (optional arguments: programs, seed)
tests\run_fuzz_x64.bat 2000
tests\run_fuzz_x64.bat 5000 0x1234

:: Code coverage (clang-cl and llvm-cov, report in a temp folder)
powershell -ExecutionPolicy Bypass -File scripts\coverage.ps1

:: DLL build and client test (builds ReleaseDll x64)
tests\run_dll_test.bat

:: Loop benchmark: prints instructions, milliseconds and MIPS
tests\run_bench.bat

:: Run all test suites in one command
tests\run_all.bat
```

Both runtime comparison scripts check the result value (`rax` / `eax`) and the
flags (`CF`, `PF`, `ZF`, `SF`, `OF`, and `AF` when the instruction defines it).
The x32 script also compares `eax`, `ecx`, `edx`, `ebx`, `esi` and `edi`.
The suites run 106 cases in x64 and 91 cases in x32: memory addressing modes,
8/16-bit operations, shifts, `adc`/`sbb`, bit operations, string operations,
`mul`/`div`, control flow and stack operations.
Flags that the instruction leaves undefined on a real CPU are not compared.

`tests\run_all.bat` runs, in order: API tests, exception tests, feature and
SIMD tests, CLI tests, the x64 and x32 runtime comparisons, a short fuzzing
run, the DLL test and the benchmark (report only). Each script prints its own
counter. It returns 0 only when every suite passes.

`tests/fuzz_decode.cpp` runs random bytes in x64 and x32 mode and checks that the
emulator always returns a valid stop reason without crashing.
`tests/fuzz_compare_x32.cpp` and `tests/fuzz_compare_x64.cpp` generate random
programs with register, memory (fixed data area), stack, control-flow and
8/16-bit operations, run them on the real CPU and in cpuemu, and compare
registers, flags (mask `0x8C5`, no `AF`) and the data area. The x64 fuzzer uses
`tests/native_capture_x64.asm`; `tests/run_fuzz_x64.bat` runs it alone and
`tests/run_fuzz.bat` runs the decoder fuzzer plus x32 and x64.

`scripts/coverage.ps1` builds an instrumented copy of the library in a temp
folder with the `clang-cl` and `llvm-cov` tools from Visual Studio, runs the
API, exception, feature/SIMD, fuzz, runtime and benchmark tests, and writes a
text and HTML report for `cpuemu/source/`. With the feature/SIMD tests added
in 1.4.0 it measured 75.23 % line coverage (before: 31.46 %).
A nightly workflow (`.github/workflows/nightly.yml`) runs long fuzzing and
the coverage script on a schedule and uploads the reports.
`tests/run_tests.ps1` supports `Trace` and `Match` fields to check `--trace`
output.

### Performance

The emulator has a small 512-entry decode cache (address plus the 15 fetched
bytes; self-modifying code is still detected because the bytes are compared).
On the loop benchmark in `tests/benchmark.cpp` (3 instructions per iteration,
5,000,000 iterations, plus a warmup and 3 timed runs), the measured speed was
about 34 to 36 MIPS at 1.3.0, and about 41 to 45 MIPS at 1.4.0 on the
development machine (the machine was shared during the 1.4.0 run, so allow
about 10 % noise). This is a local measurement, not a guarantee. The 1.4.0
gains come from raw function-pointer memory callbacks, using the cached
instruction by reference, and not filling the trace ring when debug is off.
The new flat-memory API measured about 1.0 to 1.2x over callbacks on the same
loop (high noise).

The cache benefit was measured on the same source snapshot with the same compile
flags (the machine was shared, so the values vary by about 2 to 3 %):

- with the decode cache: about 33.5 to 34.3 MIPS
- without the decode cache: about 10.4 to 11.0 MIPS
- speedup: about 3.1x (68 % less time), cache hit rate 99.99996 % on the loop

The loop benchmark is the best case for the cache.

## Developer docs

- `docs/ARCHITECTURE.md`: source layout, decode pipeline, decode cache, memory
  model, exception model, hooks, how to add an instruction, test map, builds
  and CI.
- `docs/API.md`: reference for every public function and type in `cpuemu.h`,
  including the flat-memory API, `#DB`/`TF`, handler frame, stop reasons and
  examples.
- `CHANGELOG.md`: changes per version (1.0.0 to 1.4.0).

## Limits

- Windows only.
- Two modes: x64 (default) and x32 (32-bit x86).
- Only a subset of instructions: many opcodes are not implemented.
- The behavior is not guaranteed to match a real CPU on all edge cases.
- Exceptions: no IDT; `#DE`, `#DB` (from `TF` only), `#BP`, `#UD`, `#OF`
  (`into`), `int n`, `#GP` (`hlt`, `cli`, `sti`, `in`, `out`) and `#PF`
  (memory access refused) are reported, with an optional simplified handler
  delivery. Hardware interrupts, hardware breakpoints, `iret`, the present bit
  of `#PF` (always 0), `#SS`, `#NP` and other faults are not handled. System
  calls are not supported.
- **It is not a replacement for Unicorn, and that is not the goal.**

## License / use

Personal and educational project. Use it to learn, not as a critical dependency.
