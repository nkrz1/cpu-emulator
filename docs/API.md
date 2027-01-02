# cpuemu API reference

Header: `cpuemu.h` (installed as `bin/cpuemu.h`). Version: 1.4.0.

The header is C-compatible and also provides a C++ namespace wrapper
`cpuemu`. Define `CPUEMU_USE_DLL` before including it when linking against
`cpuemu.dll` (import library `cpuemu.lib`). The static library is
`cpuemu-lib.lib`.

```c
#include "cpuemu.h"
```

```cpp
#include "cpuemu.h" // namespace cpuemu is available too
```

## Result types

### `cpuemu_run_result` (returned by `run_code` / `run_file`)

| Field | Type | Meaning |
| --- | --- | --- |
| `ok` | `int` | `1` if the program reached the return sentinel (normal return), else `0` |
| `rip` | `uint64_t` | final `rip` |
| `rax` | `uint64_t` | final `rax` |
| `exception_vector` | `int` | x86 vector, or `-1` (`CPUEMU_EXCEPTION_NONE`) when none |
| `exception_error_code` | `uint64_t` | error code, `0` when the exception pushes none |
| `executed` | `uint64_t` | number of executed instructions (0 on early failure) |

C++ `cpuemu::run_result` has the same fields (`ok` is `bool`).

### `cpuemu_run_result2` (returned by `run_memory*` and `step`)

| Field | Type | Meaning |
| --- | --- | --- |
| `ok` | `int` | `1` only when the run stopped at the stop address (`CPUEMU_STOP_ADDRESS`) |
| `reason` | `int` | `cpuemu_stop_reason` |
| `executed` | `uint64_t` | number of executed instructions |
| `cpu` | `cpuemu_cpu_state` | final CPU state (always filled, also on fault) |
| `fault_address` | `uint64_t` | valid when `reason == CPUEMU_STOP_MEMORY` |
| `fault_is_write` | `int` | valid when `reason == CPUEMU_STOP_MEMORY` |
| `exception_vector` | `int` | vector or `-1` when none |
| `exception_error_code` | `uint64_t` | error code, `0` when none |

## Enumerations

### `cpuemu_mode`

- `CPUEMU_MODE_X64 = 0`: 64-bit mode (default).
- `CPUEMU_MODE_X32 = 1`: 32-bit x86 mode.

### `cpuemu_stop_reason`

- `CPUEMU_STOP_ADDRESS = 0`: `rip == stop_address`; the instruction is not
  executed. `ok = 1`.
- `CPUEMU_STOP_BUDGET = 1`: `max_instructions` reached (or `max_instructions ==
  0`).
- `CPUEMU_STOP_FAULT = 2`: fetch failed without a memory fault, internal
  failure, or invalid arguments.
- `CPUEMU_STOP_MEMORY = 3`: memory read or write refused (callback returned
  `false`, flat access out of range, or flat write to a read-only region).
- `CPUEMU_STOP_NULL_RIP = 4`: `rip == 0` (checked before executing address 0).
- `CPUEMU_STOP_EXCEPTION = 5`: CPU exception reported (no handler set).

### `cpuemu_exception_vector`

- `CPUEMU_EXCEPTION_NONE = -1`
- `CPUEMU_EXCEPTION_DIVIDE_ERROR = 0` (`#DE`: `div`/`idiv` by zero or quotient
  overflow)
- `CPUEMU_EXCEPTION_DEBUG = 1` (`#DB` from trap flag single-step)
- `CPUEMU_EXCEPTION_BREAKPOINT = 3` (`#BP`: `int3`)
- `CPUEMU_EXCEPTION_OVERFLOW = 4` (`#OF`: `into` with OF=1)
- `CPUEMU_EXCEPTION_INVALID_OPCODE = 6` (`#UD`: `ud2`, invalid bytes, invalid
  encoding, unsupported instruction)
- `CPUEMU_EXCEPTION_GENERAL_PROTECTION = 13` (`#GP`: `hlt`, `cli`/`sti`,
  `in`/`out`; error code 0)
- `CPUEMU_EXCEPTION_PAGE_FAULT = 14` (`#PF`: refused memory access; error code
  `(write ? 2 : 0) | 4`)
- `int n` (`0xCD imm8`) reports vector `n` with no error code.

Error codes are pushed for `#GP` (0) and `#PF` (`4` read/fetch, `6` write) and
for no other exception. `exception_error_code` is 0 when no code is pushed.

## CPU state

### `cpuemu_cpu_state`

| Field | Meaning |
| --- | --- |
| `uint64_t gpr[16]` | `0=rax, 1=rcx, 2=rdx, 3=rbx, 4=rsp, 5=rbp, 6=rsi, 7=rdi, 8..15=r8..r15` |
| `uint64_t rip` | instruction pointer |
| `uint64_t rflags` | flags (bit 8 = TF trap flag, bit 9 = IF, bit 10 = DF) |
| `uint64_t fs_base`, `gs_base` | segment bases |
| `uint32_t mode` | `cpuemu_mode`; input only (result copies the mode used) |
| `uint64_t exception_handler` | `0` = report exceptions; non-zero = deliver exceptions to this address |
| `uint8_t xmm[16][16]` | low 128 bits of `xmm0`..`xmm15` |
| `uint8_t ymm_hi[16][16]` | high 128 bits of `ymm0`..`ymm15` |

A copy of this struct is a full save/restore snapshot (registers, flags, XMM,
YMM upper halves, mode, exception handler). In x32 mode, input `gpr`, `rip` and
`stop_address` are masked to 32 bits.

### `cpuemu_memory` (flat memory region)

```c
typedef struct cpuemu_memory
{
    uint8_t* data;
    uint64_t base;
    size_t size;
    int writable;
} cpuemu_memory;
```

One contiguous region `[base, base + size)`. Reads and writes inside the region
access `data` directly. `writable == 0` makes writes fail like a refused
callback write. Out-of-range accesses fail like a refused callback access.
If `data == nullptr` or `size == 0`, every access fails.

## Callback types

```c
typedef bool (*cpuemu_read_fn)(void* user, uint64_t address, void* buffer, size_t length);
typedef bool (*cpuemu_write_fn)(void* user, uint64_t address, const void* buffer, size_t length);
typedef void (*cpuemu_step_fn)(void* user, uint64_t rip, const uint8_t* bytes, uint8_t length, uint32_t type);
typedef void (*cpuemu_exception_fn)(void* user, int vector, uint64_t error_code, uint64_t saved_rip, int has_error_code);
```

- `cpuemu_read_fn` / `cpuemu_write_fn`: return `true` when the whole access is
  served, `false` to refuse it. A refused access stops the run with
  `CPUEMU_STOP_MEMORY`; `fault_address` and `fault_is_write` describe it; it is
  also reported as `#PF` (vector 14, error code `4` read / `6` write). The
  fetch reads up to 15 bytes in one call. `buffer == NULL` or `length == 0`
  must be handled as a refusal (return `false`).
- `cpuemu_step_fn` (optional): called once for each executed instruction with
  its `rip`, raw bytes (valid for the call), length, and instruction type
  (`instruction_type` in `internal/types.hpp`; stable per version, see
  `trace_names.hpp`).
- `cpuemu_exception_fn` (optional): called once per exception when it is
  raised, before delivery or stop. `saved_rip` is the RIP that will be saved
  (faulting instruction, or next instruction for a trap). `has_error_code` is
  `1` for `#GP` and `#PF`. The hook only notifies; it cannot change control
  flow.

## Functions

### Version

```c
CPUEMU_API const char* cpuemu_version(void);
```

Returns the library version string (`"1.4.0"`). C++: `cpuemu::version()`.

### Run a code buffer

```c
CPUEMU_API cpuemu_run_result cpuemu_run_code(const uint8_t* code, size_t size,
    uint64_t entry_offset, size_t max_instructions, int trace,
    uint64_t fs_base, uint64_t gs_base, uint64_t stack_base);

CPUEMU_API cpuemu_run_result cpuemu_run_code_ex(const uint8_t* code, size_t size,
    uint64_t entry_offset, size_t max_instructions, int trace,
    uint64_t fs_base, uint64_t gs_base, uint64_t stack_base, int mode);
```

- Runs `code[entry_offset..]` in x64 mode (`run_code`) or the given `mode`
  (`run_code_ex`).
- Code is mapped at `0x10000000` (`rip = 0x10000000 + entry_offset`). A 1 MiB
  stack is mapped at `stack_base` (default in the C++ wrapper:
  `0x7FFF00000000`; in x32 mode a `stack_base` above `0xFFFFFFFF` is replaced
  by `0x20000000`). `rsp` starts at the top of the stack minus the sentinel
  size.
- The return sentinel (`0xDEADBEEFDEADBEEF`, x32 `0xDEADBEEF`) is placed at
  the top of the stack. A `ret` to the sentinel makes `ok = 1`.
- Returns `ok = 0` with zeroed fields when `code == NULL`, `size == 0` or
  `entry_offset >= size`.
- `trace` (non-zero) prints internal debug lines to stdout. In C++ it is
  `bool`. `fs_base` / `gs_base` set the segment bases.
- `max_instructions` bounds the run; `executed` gives the number of
  instructions run. `caught C++ exceptions` are not expected here.

C++ defaults: `run_code(code, size, entry_offset = 0, max_instructions =
100000, trace = false, fs_base = 0, gs_base = 0, stack_base =
0x7FFF00000000)`. `run_code_ex` has no defaults for the trailing parameters
and takes `cpuemu_mode mode`.

### Run a file

```c
CPUEMU_API cpuemu_run_result cpuemu_run_file(const char* path,
    uint64_t entry_offset, size_t max_instructions, int trace,
    uint64_t fs_base, uint64_t gs_base, uint64_t stack_base);

CPUEMU_API cpuemu_run_result cpuemu_run_file_ex(const char* path,
    uint64_t entry_offset, size_t max_instructions, int trace,
    uint64_t fs_base, uint64_t gs_base, uint64_t stack_base, int mode);
```

Reads the whole file and runs it with the same rules as `run_code`. A missing
or empty file returns a zeroed result (`ok = 0`).

### Run on callback memory

```c
CPUEMU_API cpuemu_run_result2 cpuemu_run_memory(
    cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
    void* user, const cpuemu_cpu_state* initial,
    uint64_t stop_address, size_t max_instructions);

CPUEMU_API cpuemu_run_result2 cpuemu_run_memory_ex(
    cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
    cpuemu_exception_fn exception_fn, void* user,
    const cpuemu_cpu_state* initial,
    uint64_t stop_address, size_t max_instructions);
```

- Starts at `initial->rip` with the given state. `initial` must not be `NULL`
  (otherwise `CPUEMU_STOP_FAULT`).
- `step_fn` and `exception_fn` may be `NULL`.
- `stop_address` is never executed: if `rip == stop_address` before an
  instruction, the run stops with `ok = 1`, `CPUEMU_STOP_ADDRESS`. It is
  checked before each instruction and before the run starts.
- `max_instructions == 0` executes nothing and returns `CPUEMU_STOP_BUDGET`
  with `executed = 0`.
- `rip == 0` stops with `CPUEMU_STOP_NULL_RIP` before executing address 0.
- Returns `CPUEMU_STOP_EXCEPTION` (or `CPUEMU_STOP_MEMORY` for `#PF`) when an
  exception happens and `initial->exception_handler == 0`.
- C++: `cpuemu::run_memory(...)` and `cpuemu::run_memory_ex(...)` take the
  same arguments without the `CPUEMU_API` glue and return
  `cpuemu_run_result2`.

### Step in place (save / restore / continue)

```c
CPUEMU_API cpuemu_run_result2 cpuemu_step(
    cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
    void* user, cpuemu_cpu_state* state, size_t max_instructions);
```

Runs up to `max_instructions` instructions starting at `state->rip` and updates
`*state` in place (registers, `rip`, `rflags`, XMM/YMM, `mode`,
`exception_handler` are kept). No stop address. Stops before `rip == 0`.
On normal completion the reason is `CPUEMU_STOP_BUDGET` (`ok = 0`) and
`executed` tells how many instructions ran. `max_instructions == 0` runs
nothing. Save the state with a struct copy and restore it by copying back.
Returns `CPUEMU_STOP_FAULT` when `state == NULL` or a memory callback is
missing. C++: `cpuemu::step(..., cpuemu_cpu_state* state, size_t
max_instructions)`.

### Flat memory

```c
CPUEMU_API cpuemu_run_result2 cpuemu_run_memory_flat(
    const cpuemu_memory* memory, cpuemu_step_fn step_fn, void* user,
    const cpuemu_cpu_state* initial,
    uint64_t stop_address, size_t max_instructions);

CPUEMU_API cpuemu_run_result2 cpuemu_run_memory_flat_ex(
    const cpuemu_memory* memory, cpuemu_step_fn step_fn,
    cpuemu_exception_fn exception_fn, void* user,
    const cpuemu_cpu_state* initial,
    uint64_t stop_address, size_t max_instructions);
```

Same rules as `cpuemu_run_memory` / `_ex`, but memory is one `cpuemu_memory`
region with no callback per access. Code, stack, data and handler all live in
the region. No callbacks are used (the callback arguments do not exist). An
out-of-range access or a write when `writable == 0` stops with
`CPUEMU_STOP_MEMORY` and is reported as `#PF` (error code 4 read, 6 write).
If `memory == NULL`, the result is `CPUEMU_STOP_FAULT`. `step_fn` and
`exception_fn` are optional. C++: `cpuemu::run_memory_flat(...)` and
`cpuemu::run_memory_flat_ex(...)`.

## Exception delivery frame

Set `initial.exception_handler` (or `state.exception_handler` for
`cpuemu_step`) to a non-zero address to deliver exceptions instead of
reporting them. There is no IDT: the emulator pushes a frame on the stack and
jumps to the handler.

Push order (last pushed = lowest address):

1. `rflags`
2. saved `rip` (faulting instruction address, or next instruction for a trap)
3. error code, only for `#GP` and `#PF`

Each slot is 8 bytes in x64 and 4 bytes in x32. `rsp`/`esp` is updated. The
delivery is part of the trapping/faulting instruction: a delivered exception
does not stop the run, and `exception_vector` in the result stays `-1` when
the run ends normally. For `#DB` from TF, TF is cleared in `rflags` when the
handler starts; the pushed `rflags` still has TF set, so a handler can set TF
again before returning to continue stepping. Hardware interrupts, `iret`, and
privilege checks are not emulated.

## Trap flag (`#DB`)

When `rflags` bit 8 (TF) is set, each executed instruction is followed by a
`#DB` (vector 1, no error code) whose saved `rip` is the next instruction.
The instruction counts in `executed`. With `exception_handler == 0` the run
stopped with `CPUEMU_STOP_EXCEPTION`, vector 1, and `executed` includes the
trapping instruction. With a handler, TF is cleared before the handler runs.
No hardware breakpoint debug registers exist.

## CLI quick reference

See `README.md` for options and examples. The CLI prints `ok=<0|1> rip=0x...
rax=0x...`, an extra `exception=vector=<n> error_code=0x<hex>` line on a
reported exception, the register dump with `--dump`, and per-instruction trace
lines with `--trace`. `--version` prints `cpuemu 1.4.0`.

## Examples

A C example that runs a tiny program with `cpuemu_run_code`:

```c
#include "cpuemu.h"
#include <stdio.h>

int main(void)
{
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 }; /* mov eax,42; ret */
    cpuemu_run_result r = cpuemu_run_code(code, sizeof( code ), 0, 100, 0, 0, 0, 0);
    printf("ok=%d rax=0x%llx executed=%llu\n", r.ok,
           (unsigned long long)r.rax, (unsigned long long)r.executed);
    return (r.ok && r.rax == 42) ? 0 : 1;
}
```

A flat-memory example (code and stack in one buffer):

```c
#include "cpuemu.h"
#include <string.h>

int main(void)
{
    uint8_t mem[0x2000];
    memset(mem, 0, sizeof(mem));
    const uint64_t base = 0x10000000ULL;
    /* mov eax,42; ret */
    const uint8_t code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    memcpy(mem, code, sizeof(code));

    cpuemu_memory m = { mem, base, sizeof(mem), 1 };
    cpuemu_cpu_state init;
    memset(&init, 0, sizeof(init));
    init.rip = base;
    init.rflags = 0x202;
    init.gpr[4] = base + sizeof(mem) - 8;

    cpuemu_run_result2 r = cpuemu_run_memory_flat(&m, NULL, NULL, &init, base + 5, 100);
    return (r.ok == 1 && r.reason == CPUEMU_STOP_ADDRESS && r.cpu.gpr[0] == 42) ? 0 : 1;
}
```

The full compilable examples are `examples/c_example.c`,
`examples/cpp_example.cpp`, and `examples/exception_example.c`. Build them
with `examples\build.bat` after building the library.

## Versioning note

The version string follows semantic-ish numbering tied to the GitHub release
tags (`v1.0.0`, `v1.1.0`, `v1.3.0`, ...). The public C API is small and may
change between minor versions; the struct layouts (`cpuemu_cpu_state`,
`cpuemu_run_result`, `cpuemu_run_result2`, `cpuemu_memory`) are part of the
ABI, so rebuild clients after a library update. Only a subset of x86/x64 is
emulated and results can differ from real hardware on edge cases; see the
limits in `README.md`.
