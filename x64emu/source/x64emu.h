#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#include <cstddef>
#include <cstdint>
#endif

#if defined(_WIN32)
#  if defined(X64EMU_BUILD_DLL)
#    define X64EMU_API __declspec(dllexport)
#  elif defined(X64EMU_USE_DLL)
#    define X64EMU_API __declspec(dllimport)
#  else
#    define X64EMU_API
#  endif
#else
#  define X64EMU_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct x64emu_run_result
{
	int ok;
	uint64_t rip;
	uint64_t rax;
} x64emu_run_result;

X64EMU_API const char* x64emu_version(void);

X64EMU_API x64emu_run_result x64emu_run_code(const uint8_t* code, size_t size,
	uint64_t entry_offset,
	size_t max_instructions,
	int trace,
	uint64_t fs_base,
	uint64_t gs_base,
	uint64_t stack_base);

X64EMU_API x64emu_run_result x64emu_run_file(const char* path,
	uint64_t entry_offset,
	size_t max_instructions,
	int trace,
	uint64_t fs_base,
	uint64_t gs_base,
	uint64_t stack_base);

#ifdef __cplusplus
}

namespace x64emu
{
	struct run_result
	{
		bool ok = false;
		std::uint64_t rip = 0;
		std::uint64_t rax = 0;
	};

	X64EMU_API auto version ( ) -> const char*;

	X64EMU_API auto run_code ( const std::uint8_t* code, std::size_t size,
					std::uint64_t entry_offset = 0,
					std::size_t max_instructions = 100000,
					bool trace = false,
					std::uint64_t fs_base = 0,
					std::uint64_t gs_base = 0,
					std::uint64_t stack_base = 0x7FFF00000000ULL ) -> run_result;

	X64EMU_API auto run_file ( const char* path,
					std::uint64_t entry_offset = 0,
					std::size_t max_instructions = 100000,
					bool trace = false,
					std::uint64_t fs_base = 0,
					std::uint64_t gs_base = 0,
					std::uint64_t stack_base = 0x7FFF00000000ULL ) -> run_result;
}
#endif
