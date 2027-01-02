#include <source/cpuemu.hpp>
#include <source/trace_names.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	constexpr std::uint64_t code_base = 0x10000000ULL;
	constexpr std::size_t stack_size = 0x100000;
	constexpr std::uint64_t return_sentinel = 0xDEADBEEFDEADBEEFULL;
	constexpr std::uint64_t return_sentinel32 = 0xDEADBEEFULL;
	constexpr std::uint64_t default_stack_base32 = 0x20000000ULL;

	struct memory_view
	{
		std::vector< std::uint8_t > code;
		std::vector< std::uint8_t > stack;
		std::uint64_t stack_base = 0;
	};

	struct reg_override
	{
		int index = -1;
		std::uint64_t value = 0;
	};

	auto read_memory ( void* user, std::uint64_t address, void* buffer, std::size_t length ) -> bool
	{
		auto& view = *static_cast< memory_view* > ( user );

		if ( address >= code_base && address + length <= code_base + view.code.size ( ) )
		{
			std::memcpy ( buffer, &view.code[ static_cast< std::size_t > ( address - code_base ) ], length );
			return true;
		}

		if ( address >= view.stack_base && address + length <= view.stack_base + view.stack.size ( ) )
		{
			std::memcpy ( buffer, &view.stack[ static_cast< std::size_t > ( address - view.stack_base ) ], length );
			return true;
		}

		return false;
	}

	auto write_memory ( void* user, std::uint64_t address, const void* buffer, std::size_t length ) -> bool
	{
		auto& view = *static_cast< memory_view* > ( user );

		if ( address >= view.stack_base && address + length <= view.stack_base + view.stack.size ( ) )
		{
			std::memcpy ( &view.stack[ static_cast< std::size_t > ( address - view.stack_base ) ], buffer, length );
			return true;
		}

		return false;
	}

	auto step_trace ( void*, std::uint64_t rip, const std::uint8_t* bytes, std::uint8_t length, std::uint32_t type ) -> void
	{
		const std::uint64_t ida = 0x180000000ULL + rip - code_base;
		const char* mnemonic = trace_names::name ( static_cast< instruction_type > ( type ), bytes, length );
		std::printf ( "[emu] rip=0x%llx (ida: 0x%llx) %s len=%u bytes=",
					  static_cast< unsigned long long > ( rip ),
					  static_cast< unsigned long long > ( ida ),
					  mnemonic,
					  static_cast< unsigned > ( length ) );

		const unsigned count = ( length > 15 ) ? 15u : static_cast< unsigned > ( length );
		for ( unsigned i = 0; i < count; i++ )
		{
			std::printf ( "%s%02x", i ? " " : "", static_cast< unsigned > ( bytes[ i ] ) );
		}

		std::printf ( "\n" );
	}

	auto register_index ( const char* name ) -> int
	{
		static const char* names[ 16 ] = {
			"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
			"r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"
		};
		static const char* names32[ 8 ] = {
			"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"
		};

		for ( int i = 0; i < 16; i++ )
		{
			if ( std::strcmp ( name, names[ i ] ) == 0 )
			{
				return i;
			}
		}

		for ( int i = 0; i < 8; i++ )
		{
			if ( std::strcmp ( name, names32[ i ] ) == 0 )
			{
				return i;
			}
		}

		return -1;
	}

	auto print_usage ( ) -> void
	{
		std::printf (
			"cpuemu - x64 / x32 code emulator\n"
			"\n"
			"Usage:\n"
			"  cpuemu <file> [options]\n"
			"  cpuemu --version\n"
			"\n"
			"Options:\n"
			"  --entry <hex>      start offset in the file (default: 0)\n"
			"  --max <n>          instruction budget (default: 100000)\n"
			"  --fs-base <hex>    initial FS segment base (default: 0)\n"
			"  --gs-base <hex>    initial GS segment base (default: 0)\n"
			"  --stack-base <hex> stack region base, 1 MiB (default: 7FFF00000000, x32: 20000000)\n"
			"  --reg <name>=<hex> set an initial register (rax..r15, eax..edi)\n"
			"  --stop <hex>       stop before this code offset (not executed)\n"
			"  --dump             print all registers and flags after the run\n"
			"  --x32              run in 32-bit x86 mode\n"
			"  --trace            print each instruction\n" );
	}
}

auto main ( int argc, char** argv ) -> int
{
	if ( argc < 2 )
	{
		print_usage ( );
		return 1;
	}

	if ( std::strcmp ( argv[ 1 ], "--version" ) == 0 )
	{
		std::printf ( "cpuemu %s\n", cpuemu::version ( ) );
		return 0;
	}

	std::string path;
	std::uint64_t entry = 0;
	std::size_t max_instructions = 100000;
	std::uint64_t fs_base = 0;
	std::uint64_t gs_base = 0;
	std::uint64_t stack_base = 0x7FFF00000000ULL;
	bool trace = false;
	bool x32 = false;
	bool dump = false;
	bool has_stop = false;
	std::uint64_t stop_offset = 0;
	std::vector< reg_override > overrides;

	for ( int index = 1; index < argc; index++ )
	{
		if ( std::strcmp ( argv[ index ], "--entry" ) == 0 && index + 1 < argc )
		{
			entry = std::strtoull ( argv[ ++index ], nullptr, 16 );
		}
		else if ( std::strcmp ( argv[ index ], "--max" ) == 0 && index + 1 < argc )
		{
			max_instructions = static_cast< std::size_t > ( std::strtoull ( argv[ ++index ], nullptr, 10 ) );
		}
		else if ( std::strcmp ( argv[ index ], "--fs-base" ) == 0 && index + 1 < argc )
		{
			fs_base = std::strtoull ( argv[ ++index ], nullptr, 16 );
		}
		else if ( std::strcmp ( argv[ index ], "--gs-base" ) == 0 && index + 1 < argc )
		{
			gs_base = std::strtoull ( argv[ ++index ], nullptr, 16 );
		}
		else if ( std::strcmp ( argv[ index ], "--stack-base" ) == 0 && index + 1 < argc )
		{
			stack_base = std::strtoull ( argv[ ++index ], nullptr, 16 );
		}
		else if ( std::strcmp ( argv[ index ], "--reg" ) == 0 && index + 1 < argc )
		{
			const char* spec = argv[ ++index ];
			const char* equals = std::strchr ( spec, '=' );

			if ( equals == nullptr )
			{
				print_usage ( );
				return 1;
			}

			std::string name ( spec, static_cast< std::size_t > ( equals - spec ) );
			const int reg = register_index ( name.c_str ( ) );

			if ( reg < 0 )
			{
				std::printf ( "unknown register: %s\n", name.c_str ( ) );
				return 1;
			}

			overrides.push_back ( { reg, std::strtoull ( equals + 1, nullptr, 16 ) } );
		}
		else if ( std::strcmp ( argv[ index ], "--stop" ) == 0 && index + 1 < argc )
		{
			stop_offset = std::strtoull ( argv[ ++index ], nullptr, 16 );
			has_stop = true;
		}
		else if ( std::strcmp ( argv[ index ], "--trace" ) == 0 )
		{
			trace = true;
		}
		else if ( std::strcmp ( argv[ index ], "--dump" ) == 0 )
		{
			dump = true;
		}
		else if ( std::strcmp ( argv[ index ], "--x32" ) == 0 )
		{
			x32 = true;
		}
		else if ( argv[ index ][ 0 ] != '-' )
		{
			path = argv[ index ];
		}
		else
		{
			print_usage ( );
			return 1;
		}
	}

	if ( path.empty ( ) )
	{
		print_usage ( );
		return 1;
	}

	std::ifstream file ( path, std::ios::binary | std::ios::ate );

	if ( !file || file.tellg ( ) <= 0 )
	{
		return 1;
	}

	const auto file_size = static_cast< std::size_t > ( file.tellg ( ) );
	memory_view view;
	view.code.resize ( file_size + 15, 0 );
	file.seekg ( 0, std::ios::beg );

	if ( !file.read ( reinterpret_cast< char* > ( view.code.data ( ) ), static_cast< std::streamsize > ( file_size ) ) )
	{
		return 1;
	}

	if ( x32 && stack_base > 0xFFFFFFFFULL )
	{
		stack_base = default_stack_base32;
	}

	view.stack.assign ( stack_size, 0 );
	view.stack_base = stack_base;

	const std::size_t sentinel_size = x32 ? 4 : 8;
	const std::uint64_t sentinel = x32 ? return_sentinel32 : return_sentinel;
	std::uint64_t rsp = stack_base + stack_size - sentinel_size;

	if ( x32 )
	{
		rsp &= 0xFFFFFFFFULL;
	}

	std::memcpy ( &view.stack[ static_cast< std::size_t > ( rsp - stack_base ) ], &sentinel, sentinel_size );

	cpuemu_cpu_state initial;
	std::memset ( &initial, 0, sizeof ( initial ) );
	initial.rip = code_base + entry;
	initial.rflags = 0x202;
	initial.gpr[ 4 ] = rsp;
	initial.fs_base = fs_base;
	initial.gs_base = gs_base;
	initial.mode = x32 ? CPUEMU_MODE_X32 : CPUEMU_MODE_X64;

	for ( const auto& item : overrides )
	{
		initial.gpr[ item.index ] = item.value;
	}

	const std::uint64_t stop_address = has_stop ? ( code_base + stop_offset ) : sentinel;

	const auto result = cpuemu_run_memory ( read_memory, write_memory,
		trace ? step_trace : nullptr, &view, &initial, stop_address, max_instructions );

	std::printf ( "ok=%d rip=0x%llx rax=0x%llx\n",
				  result.ok ? 1 : 0,
				  static_cast< unsigned long long > ( result.cpu.rip ),
				  static_cast< unsigned long long > ( result.cpu.gpr[ 0 ] ) );

	if ( result.exception_vector >= 0 )
	{
		std::printf ( "exception=vector=%d error_code=0x%llx\n",
					  result.exception_vector,
					  static_cast< unsigned long long > ( result.exception_error_code ) );

		if ( trace )
		{
			std::printf ( "[emu] stopped: exception=vector=%d error_code=0x%llx at rip=0x%llx\n",
						  result.exception_vector,
						  static_cast< unsigned long long > ( result.exception_error_code ),
						  static_cast< unsigned long long > ( result.cpu.rip ) );
		}
	}

	if ( dump )
	{
		const auto& g = result.cpu.gpr;
		std::printf ( "  rax=%016llx rcx=%016llx rdx=%016llx rbx=%016llx\n",
					  static_cast< unsigned long long > ( g[ 0 ] ), static_cast< unsigned long long > ( g[ 1 ] ),
					  static_cast< unsigned long long > ( g[ 2 ] ), static_cast< unsigned long long > ( g[ 3 ] ) );
		std::printf ( "  rsp=%016llx rbp=%016llx rsi=%016llx rdi=%016llx\n",
					  static_cast< unsigned long long > ( g[ 4 ] ), static_cast< unsigned long long > ( g[ 5 ] ),
					  static_cast< unsigned long long > ( g[ 6 ] ), static_cast< unsigned long long > ( g[ 7 ] ) );
		std::printf ( "   r8=%016llx  r9=%016llx r10=%016llx r11=%016llx\n",
					  static_cast< unsigned long long > ( g[ 8 ] ), static_cast< unsigned long long > ( g[ 9 ] ),
					  static_cast< unsigned long long > ( g[ 10 ] ), static_cast< unsigned long long > ( g[ 11 ] ) );
		std::printf ( "  r12=%016llx r13=%016llx r14=%016llx r15=%016llx\n",
					  static_cast< unsigned long long > ( g[ 12 ] ), static_cast< unsigned long long > ( g[ 13 ] ),
					  static_cast< unsigned long long > ( g[ 14 ] ), static_cast< unsigned long long > ( g[ 15 ] ) );
		std::printf ( "  rflags=0x%llx\n", static_cast< unsigned long long > ( result.cpu.rflags ) );
	}

	return result.ok ? 0 : 1;
}
