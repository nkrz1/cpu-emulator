#include <source/x64emu.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static auto print_usage ( ) -> void
{
	std::printf (
		"x64emu - x64 / x32 code emulator\n"
		"\n"
		"Usage:\n"
		"  x64emu <file> [options]\n"
		"  x64emu --version\n"
		"\n"
		"Options:\n"
		"  --entry <hex>   start offset in the file (default: 0)\n"
		"  --max <n>       instruction budget (default: 100000)\n"
		"  --fs-base <hex>    initial FS segment base (default: 0)\n"
		"  --gs-base <hex>    initial GS segment base (default: 0)\n"
		"  --stack-base <hex> stack region base, 1 MiB (default: 7FFF00000000, x32: 20000000)\n"
		"  --x32           run in 32-bit x86 mode\n"
		"  --trace         print each instruction\n" );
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
		std::printf ( "x64emu %s\n", x64emu::version ( ) );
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
		else if ( std::strcmp ( argv[ index ], "--trace" ) == 0 )
		{
			trace = true;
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

	const auto result = x64emu::run_file_ex ( path.c_str ( ), entry, max_instructions, trace, fs_base, gs_base, stack_base,
		x32 ? X64EMU_MODE_X32 : X64EMU_MODE_X64 );

	std::printf ( "ok=%d rip=0x%llx rax=0x%llx\n",
				  result.ok ? 1 : 0,
				  static_cast< unsigned long long > ( result.rip ),
				  static_cast< unsigned long long > ( result.rax ) );

	return result.ok ? 0 : 1;
}
