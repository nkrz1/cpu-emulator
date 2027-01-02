#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#include <cstddef>
#include <cstdint>
#else
#include <stdbool.h>
#endif

#if defined(_WIN32)
#  if defined(CPUEMU_BUILD_DLL)
#    define CPUEMU_API __declspec(dllexport)
#  elif defined(CPUEMU_USE_DLL)
#    define CPUEMU_API __declspec(dllimport)
#  else
#    define CPUEMU_API
#  endif
#else
#  define CPUEMU_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cpuemu_run_result
{
	int ok;
	uint64_t rip;
	uint64_t rax;
	int exception_vector;          /* cpuemu_exception_vector, -1 if none */
	uint64_t exception_error_code; /* error code (0 when the exception pushes none) */
	uint64_t executed;             /* number of executed instructions (0 on early failure) */
} cpuemu_run_result;

typedef enum cpuemu_mode
{
	CPUEMU_MODE_X64 = 0,   /* 64-bit mode (default) */
	CPUEMU_MODE_X32 = 1    /* 32-bit x86 mode */
} cpuemu_mode;

CPUEMU_API const char* cpuemu_version(void);

CPUEMU_API cpuemu_run_result cpuemu_run_code(const uint8_t* code, size_t size,
	uint64_t entry_offset,
	size_t max_instructions,
	int trace,
	uint64_t fs_base,
	uint64_t gs_base,
	uint64_t stack_base);

CPUEMU_API cpuemu_run_result cpuemu_run_code_ex(const uint8_t* code, size_t size,
	uint64_t entry_offset,
	size_t max_instructions,
	int trace,
	uint64_t fs_base,
	uint64_t gs_base,
	uint64_t stack_base,
	int mode);

CPUEMU_API cpuemu_run_result cpuemu_run_file(const char* path,
	uint64_t entry_offset,
	size_t max_instructions,
	int trace,
	uint64_t fs_base,
	uint64_t gs_base,
	uint64_t stack_base);

CPUEMU_API cpuemu_run_result cpuemu_run_file_ex(const char* path,
	uint64_t entry_offset,
	size_t max_instructions,
	int trace,
	uint64_t fs_base,
	uint64_t gs_base,
	uint64_t stack_base,
	int mode);

typedef bool (*cpuemu_read_fn)(void* user, uint64_t address, void* buffer, size_t length);
typedef bool (*cpuemu_write_fn)(void* user, uint64_t address, const void* buffer, size_t length);
typedef void (*cpuemu_step_fn)(void* user, uint64_t rip, const uint8_t* bytes, uint8_t length, uint32_t type);

/*
 * Flat memory region for cpuemu_run_memory_flat / cpuemu_run_memory_flat_ex.
 * Accesses inside [base, base + size) read from / write to data directly.
 * If writable is 0, writes fail like a refused callback write (#PF, error
 * code 6). Out-of-range accesses fail like a refused callback access.
 */
typedef struct cpuemu_memory
{
	uint8_t* data;
	uint64_t base;
	size_t size;
	int writable;
} cpuemu_memory;

typedef struct cpuemu_cpu_state
{
	uint64_t gpr[16];   /* 0=rax 1=rcx 2=rdx 3=rbx 4=rsp 5=rbp 6=rsi 7=rdi 8..15=r8..r15 */
	uint64_t rip;
	uint64_t rflags;
	uint64_t fs_base;
	uint64_t gs_base;
	uint32_t mode;      /* cpuemu_mode, 0 = x64, 1 = x32 */
	uint64_t exception_handler; /* 0 = report only; else deliver exceptions to this address */
	uint8_t xmm[16][16];   /* low 128 bits of xmm0..xmm15 */
	uint8_t ymm_hi[16][16]; /* high 128 bits of ymm0..ymm15 */
} cpuemu_cpu_state;

typedef enum cpuemu_stop_reason
{
	CPUEMU_STOP_ADDRESS = 0,       /* rip == stop_address (the instruction is not executed) */
	CPUEMU_STOP_BUDGET = 1,        /* max_instructions reached */
	CPUEMU_STOP_FAULT = 2,         /* fetch failed without a memory fault, or internal failure */
	CPUEMU_STOP_MEMORY = 3,        /* memory read or write refused by a callback */
	CPUEMU_STOP_NULL_RIP = 4,      /* rip == 0 */
	CPUEMU_STOP_EXCEPTION = 5      /* CPU exception (#DE, #BP, #UD, or int n) */
} cpuemu_stop_reason;

typedef enum cpuemu_exception_vector
{
	CPUEMU_EXCEPTION_NONE = -1,
	CPUEMU_EXCEPTION_DIVIDE_ERROR = 0,   /* #DE: div/idiv by zero or quotient overflow */
	CPUEMU_EXCEPTION_DEBUG = 1,          /* #DB: trap flag (TF) single-step, raised after the instruction, saved RIP = next instruction */
	CPUEMU_EXCEPTION_BREAKPOINT = 3,     /* #BP: int3 (0xCC) */
	CPUEMU_EXCEPTION_OVERFLOW = 4,       /* #OF: into with OF=1 */
	CPUEMU_EXCEPTION_INVALID_OPCODE = 6, /* #UD: ud2, invalid bytes or unsupported instruction */
	CPUEMU_EXCEPTION_GENERAL_PROTECTION = 13, /* #GP: hlt, cli/sti, in/out */
	CPUEMU_EXCEPTION_PAGE_FAULT = 14     /* #PF: memory access refused by a callback; error code = (write?2:0) | 4 */
} cpuemu_exception_vector;

typedef struct cpuemu_run_result2
{
	int ok;                        /* 1 if STOP_ADDRESS */
	int reason;                    /* cpuemu_stop_reason */
	uint64_t executed;             /* number of executed instructions */
	cpuemu_cpu_state cpu;          /* final state */
	uint64_t fault_address;        /* valid if reason == MEMORY */
	int fault_is_write;            /* valid if reason == MEMORY */
	int exception_vector;          /* cpuemu_exception_vector, -1 if none */
	uint64_t exception_error_code; /* error code (0 when the exception pushes none) */
} cpuemu_run_result2;

/*
 * exception_fn is called once for each exception, before it is delivered to
 * initial->exception_handler or reported in the result. saved_rip is the RIP
 * that will be saved (faulting instruction, or instruction after a trap), and
 * has_error_code is 1 when the exception carries an error code (#PF, #GP).
 * The callback only notifies; it does not change control flow.
 */
typedef void (*cpuemu_exception_fn)(void* user, int vector, uint64_t error_code, uint64_t saved_rip, int has_error_code);

CPUEMU_API cpuemu_run_result2 cpuemu_run_memory(
	cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
	void* user,
	const cpuemu_cpu_state* initial,
	uint64_t stop_address,
	size_t max_instructions);

CPUEMU_API cpuemu_run_result2 cpuemu_run_memory_ex(
	cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
	cpuemu_exception_fn exception_fn,
	void* user,
	const cpuemu_cpu_state* initial,
	uint64_t stop_address,
	size_t max_instructions);

/*
 * Executes up to max_instructions starting at state->rip on the given memory
 * and updates *state in place (registers, rip, flags, xmm/ymm_hi, mode and
 * exception_handler are kept). A copy of cpuemu_cpu_state is a full
 * save/restore snapshot. The run stops with CPUEMU_STOP_NULL_RIP before
 * executing address 0, or with the usual exception/memory/fault reasons.
 * On normal completion reason is CPUEMU_STOP_BUDGET (ok is 0), and executed
 * gives the number of instructions run. max_instructions = 0 executes nothing
 * and returns CPUEMU_STOP_BUDGET with executed = 0.
 */
CPUEMU_API cpuemu_run_result2 cpuemu_step(
	cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
	void* user,
	cpuemu_cpu_state* state,
	size_t max_instructions);

/*
 * Buffer-backed variants of cpuemu_run_memory / cpuemu_run_memory_ex. Memory
 * comes from a cpuemu_memory region (no callbacks per access). step_fn,
 * initial, stop_address, max_instructions, results and exception rules are
 * the same as cpuemu_run_memory.
 */
CPUEMU_API cpuemu_run_result2 cpuemu_run_memory_flat(
	const cpuemu_memory* memory, cpuemu_step_fn step_fn,
	void* user,
	const cpuemu_cpu_state* initial,
	uint64_t stop_address,
	size_t max_instructions);

CPUEMU_API cpuemu_run_result2 cpuemu_run_memory_flat_ex(
	const cpuemu_memory* memory, cpuemu_step_fn step_fn,
	cpuemu_exception_fn exception_fn,
	void* user,
	const cpuemu_cpu_state* initial,
	uint64_t stop_address,
	size_t max_instructions);

/*
 * Trap flag (TF, rflags bit 8): after each executed instruction a #DB
 * (vector 1, no error code) is raised with saved RIP = next instruction. The
 * instruction counts in executed. When the exception is delivered to
 * exception_handler, TF is cleared before the handler runs and the pushed
 * rflags still has TF set. With exception_handler = 0 the run stops with
 * CPUEMU_STOP_EXCEPTION, vector 1, and executed counts the trapping
 * instruction. #DB is not generated for hardware breakpoints.
 */

#ifdef __cplusplus
}

namespace cpuemu
{
	struct run_result
	{
		bool ok = false;
		std::uint64_t rip = 0;
		std::uint64_t rax = 0;
		int exception_vector = -1;
		std::uint64_t exception_error_code = 0;
		std::uint64_t executed = 0;
	};

	CPUEMU_API auto version ( ) -> const char*;

	CPUEMU_API auto run_code ( const std::uint8_t* code, std::size_t size,
					std::uint64_t entry_offset = 0,
					std::size_t max_instructions = 100000,
					bool trace = false,
					std::uint64_t fs_base = 0,
					std::uint64_t gs_base = 0,
					std::uint64_t stack_base = 0x7FFF00000000ULL ) -> run_result;

	CPUEMU_API auto run_code_ex ( const std::uint8_t* code, std::size_t size,
					std::uint64_t entry_offset,
					std::size_t max_instructions,
					bool trace,
					std::uint64_t fs_base,
					std::uint64_t gs_base,
					std::uint64_t stack_base,
					cpuemu_mode mode ) -> run_result;

	CPUEMU_API auto run_file ( const char* path,
					std::uint64_t entry_offset = 0,
					std::size_t max_instructions = 100000,
					bool trace = false,
					std::uint64_t fs_base = 0,
					std::uint64_t gs_base = 0,
					std::uint64_t stack_base = 0x7FFF00000000ULL ) -> run_result;

	CPUEMU_API auto run_file_ex ( const char* path,
					std::uint64_t entry_offset,
					std::size_t max_instructions,
					bool trace,
					std::uint64_t fs_base,
					std::uint64_t gs_base,
					std::uint64_t stack_base,
					cpuemu_mode mode ) -> run_result;

	CPUEMU_API auto run_memory ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2;

	CPUEMU_API auto run_memory_ex ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
					cpuemu_exception_fn exception_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2;

	CPUEMU_API auto step ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
					void* user,
					cpuemu_cpu_state* state,
					std::size_t max_instructions ) -> cpuemu_run_result2;

	CPUEMU_API auto run_memory_flat ( const cpuemu_memory* memory, cpuemu_step_fn step_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2;

	CPUEMU_API auto run_memory_flat_ex ( const cpuemu_memory* memory, cpuemu_step_fn step_fn,
					cpuemu_exception_fn exception_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2;
}
#endif
