#include <source/cpuemu.hpp>
#include <source/emulator/emulator.hpp>
#include <source/memory/memory.hpp>
#include <cstring>
#include <fstream>
#include <vector>

namespace
{
	constexpr std::uint64_t code_base = 0x10000000ULL;
	constexpr std::size_t stack_size = 0x100000;
	constexpr std::uint64_t return_sentinel = 0xDEADBEEFDEADBEEFULL;
	constexpr std::uint64_t return_sentinel32 = 0xDEADBEEFULL;
	constexpr std::uint64_t default_stack_base32 = 0x20000000ULL;

	struct code_buffers
	{
		std::vector< std::uint8_t >* image;
		std::vector< std::uint8_t >* stack;
		std::uint64_t stack_base;
	};

	auto code_read ( void* user, std::uint64_t address, void* buffer, std::size_t length ) -> bool
	{
		const auto& buffers = *static_cast< code_buffers* > ( user );

		if ( buffer == nullptr || length == 0 )
		{
			return false;
		}

		if ( address >= code_base && address + length <= code_base + buffers.image->size ( ) )
		{
			std::memcpy ( buffer, &( *buffers.image )[ static_cast< std::size_t > ( address - code_base ) ], length );
			return true;
		}

		if ( address >= buffers.stack_base && address + length <= buffers.stack_base + buffers.stack->size ( ) )
		{
			std::memcpy ( buffer, &( *buffers.stack )[ static_cast< std::size_t > ( address - buffers.stack_base ) ], length );
			return true;
		}

		return false;
	}

	auto code_write ( void* user, std::uint64_t address, const void* buffer, std::size_t length ) -> bool
	{
		const auto& buffers = *static_cast< code_buffers* > ( user );

		if ( buffer == nullptr || length == 0 )
		{
			return false;
		}

		if ( address >= buffers.stack_base && address + length <= buffers.stack_base + buffers.stack->size ( ) )
		{
			std::memcpy ( &( *buffers.stack )[ static_cast< std::size_t > ( address - buffers.stack_base ) ], buffer, length );
			return true;
		}

		return false;
	}

	auto run_code_impl ( const std::uint8_t* code, std::size_t size,
						std::uint64_t entry_offset,
						std::size_t max_instructions,
						bool trace,
						std::uint64_t fs_base,
						std::uint64_t gs_base,
						std::uint64_t stack_base,
						bool is_32 ) -> cpuemu::run_result
	{
		cpuemu::run_result out{};

		if ( code == nullptr || size == 0 || entry_offset >= size )
		{
			return out;
		}

		if ( is_32 && stack_base > 0xFFFFFFFFULL )
		{
			stack_base = default_stack_base32;
		}

		std::vector< std::uint8_t > image ( code, code + size );
		image.resize ( size + 15, 0 );
		std::vector< std::uint8_t > stack ( stack_size, 0 );

		code_buffers buffers{ &image, &stack, stack_base };
		emulator cpu ( code_read, code_write, &buffers );
		cpu.set_debug ( trace );
		cpu.set_mode ( is_32 );
		cpu.set_module_base ( code_base );

		auto& state = cpu.get_cpu ( );

		const std::size_t sentinel_size = is_32 ? 4 : 8;
		const std::uint64_t sentinel = is_32 ? return_sentinel32 : return_sentinel;
		std::uint64_t rsp = stack_base + stack_size - sentinel_size;

		if ( is_32 )
		{
			rsp &= 0xFFFFFFFFULL;
		}

		cpu.get_memory ( ).write ( rsp, &sentinel, sentinel_size );
		state.write_gpr ( 4, rsp );
		state.fs_base = fs_base;
		state.gs_base = gs_base;

		out.ok = cpu.run ( code_base + entry_offset, sentinel, max_instructions );
		out.rip = state.rip;
		out.rax = state.read_gpr ( 0 );
		out.executed = cpu.get_executed_count ( );

		if ( cpu.has_exception ( ) )
		{
			out.exception_vector = cpu.get_exception_vector ( );
			out.exception_error_code = cpu.get_exception_error_code ( );
		}

		return out;
	}

	auto read_file ( const char* path, std::vector< std::uint8_t >& image ) -> bool
	{
		if ( path == nullptr )
		{
			return false;
		}

		std::ifstream file ( path, std::ios::binary | std::ios::ate );

		if ( !file )
		{
			return false;
		}

		const auto size = static_cast< std::size_t > ( file.tellg ( ) );

		if ( size == 0 )
		{
			return false;
		}

		image.resize ( size );
		file.seekg ( 0, std::ios::beg );

		return static_cast< bool > ( file.read ( reinterpret_cast< char* > ( image.data ( ) ), static_cast< std::streamsize > ( size ) ) );
	}
}

namespace cpuemu
{
	auto version ( ) -> const char*
	{
		return "1.4.0";
	}

	auto run_code ( const std::uint8_t* code, std::size_t size,
					std::uint64_t entry_offset,
					std::size_t max_instructions,
					bool trace,
					std::uint64_t fs_base,
					std::uint64_t gs_base,
					std::uint64_t stack_base ) -> run_result
	{
		return run_code_impl ( code, size, entry_offset, max_instructions, trace, fs_base, gs_base, stack_base, false );
	}

	auto run_code_ex ( const std::uint8_t* code, std::size_t size,
					   std::uint64_t entry_offset,
					   std::size_t max_instructions,
					   bool trace,
					   std::uint64_t fs_base,
					   std::uint64_t gs_base,
					   std::uint64_t stack_base,
					   cpuemu_mode mode ) -> run_result
	{
		return run_code_impl ( code, size, entry_offset, max_instructions, trace, fs_base, gs_base, stack_base, mode == CPUEMU_MODE_X32 );
	}

	auto run_file ( const char* path,
					std::uint64_t entry_offset,
					std::size_t max_instructions,
					bool trace,
					std::uint64_t fs_base,
					std::uint64_t gs_base,
					std::uint64_t stack_base ) -> run_result
	{
		std::vector< std::uint8_t > image;

		if ( !read_file ( path, image ) )
		{
			return { };
		}

		return run_code_impl ( image.data ( ), image.size ( ), entry_offset, max_instructions, trace, fs_base, gs_base, stack_base, false );
	}

	auto run_file_ex ( const char* path,
					   std::uint64_t entry_offset,
					   std::size_t max_instructions,
					   bool trace,
					   std::uint64_t fs_base,
					   std::uint64_t gs_base,
					   std::uint64_t stack_base,
					   cpuemu_mode mode ) -> run_result
	{
		std::vector< std::uint8_t > image;

		if ( !read_file ( path, image ) )
		{
			return { };
		}

		return run_code_impl ( image.data ( ), image.size ( ), entry_offset, max_instructions, trace, fs_base, gs_base, stack_base, mode == CPUEMU_MODE_X32 );
	}

	namespace
	{
		auto run_memory_impl ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
			cpuemu_exception_fn exception_fn, void* user,
			const cpuemu_cpu_state* initial, cpuemu_cpu_state* io_state,
			std::uint64_t stop_address, bool has_stop_address, std::size_t max_instructions,
			const cpuemu_memory* flat ) -> cpuemu_run_result2
		{
			cpuemu_run_result2 out{ };
			out.exception_vector = CPUEMU_EXCEPTION_NONE;

			try
			{
				const cpuemu_cpu_state* source = ( initial != nullptr ) ? initial : io_state;

				if ( source == nullptr )
				{
					out.reason = CPUEMU_STOP_FAULT;
					return out;
				}

				const cpuemu_cpu_state init = *source;

				emulator cpu ( read_fn, write_fn, user );

				if ( flat != nullptr )
				{
					cpu.set_flat_memory ( flat->data, ( flat->writable != 0 ) ? flat->data : nullptr, flat->base, flat->size );
				}
				cpu.set_debug ( false );
				cpu.set_module_base ( init.rip );

				if ( step_fn != nullptr )
				{
					cpu.set_step_hook ( [ step_fn, user ] ( std::uint64_t rip, const std::uint8_t* bytes, std::uint8_t length, std::uint32_t type ) -> void
					{
						step_fn ( user, rip, bytes, length, type );
					} );
				}

				if ( exception_fn != nullptr )
				{
					cpu.set_exception_hook ( [ exception_fn, user ] ( int vector, std::uint64_t error_code, std::uint64_t saved_rip, bool has_error_code ) -> void
					{
						exception_fn ( user, vector, error_code, saved_rip, has_error_code ? 1 : 0 );
					} );
				}

				const bool is_32 = init.mode == CPUEMU_MODE_X32;
				cpu.set_mode ( is_32 );

				auto& state = cpu.get_cpu ( );
				state.reset ( );

				for ( std::size_t i = 0; i < 16; i++ )
				{
					state.gpr[ i ] = is_32 ? ( init.gpr[ i ] & 0xFFFFFFFFULL ) : init.gpr[ i ];

					for ( std::size_t j = 0; j < 16; j++ )
					{
						state.xmm[ i ][ j ] = init.xmm[ i ][ j ];
						state.ymm_hi[ i ][ j ] = init.ymm_hi[ i ][ j ];
					}

					state.ymm[ i ].fill ( 0 );
					for ( std::size_t j = 0; j < 16; j++ )
					{
						state.ymm[ i ][ j ] = init.xmm[ i ][ j ];
						state.ymm[ i ][ 16 + j ] = init.ymm_hi[ i ][ j ];
					}
				}

				cpu.set_exception_handler ( init.exception_handler );

				state.rip = is_32 ? ( init.rip & 0xFFFFFFFFULL ) : init.rip;
				if ( is_32 )
				{
					stop_address &= 0xFFFFFFFFULL;
				}
				state.rflags = init.rflags;
				state.fs_base = init.fs_base;
				state.gs_base = init.gs_base;

				auto snapshot = [ & ] ( )
				{
					for ( std::size_t i = 0; i < 16; i++ )
					{
						out.cpu.gpr[ i ] = state.gpr[ i ];

						for ( std::size_t j = 0; j < 16; j++ )
						{
							out.cpu.xmm[ i ][ j ] = state.xmm[ i ][ j ];
							out.cpu.ymm_hi[ i ][ j ] = state.ymm_hi[ i ][ j ];
						}
					}

					out.cpu.rip = state.rip;
					out.cpu.rflags = state.rflags;
					out.cpu.fs_base = state.fs_base;
					out.cpu.gs_base = state.gs_base;
					out.cpu.mode = is_32 ? CPUEMU_MODE_X32 : CPUEMU_MODE_X64;
					out.cpu.exception_handler = cpu.get_exception_handler ( );
				};

				std::uint64_t executed = 0;
				bool stopped = false;

				if ( has_stop_address && state.rip == stop_address )
				{
					out.ok = 1;
					out.reason = CPUEMU_STOP_ADDRESS;
					stopped = true;
				}
				else if ( max_instructions == 0 )
				{
					out.reason = CPUEMU_STOP_BUDGET;
					stopped = true;
				}

				while ( !stopped )
				{
					if ( has_stop_address && state.rip == stop_address )
					{
						out.ok = 1;
						out.reason = CPUEMU_STOP_ADDRESS;
						break;
					}

					if ( state.rip == 0 )
					{
						out.reason = CPUEMU_STOP_NULL_RIP;
						break;
					}

					if ( executed >= max_instructions )
					{
						out.reason = CPUEMU_STOP_BUDGET;
						break;
					}

					if ( !cpu.step ( state.rip ) )
					{
						if ( cpu.get_last_step_executed ( ) )
						{
							executed++;
						}

						if ( cpu.get_memory ( ).has_last_fault ( ) )
						{
							out.reason = CPUEMU_STOP_MEMORY;
							out.fault_address = cpu.get_memory ( ).get_last_fault_address ( );
							out.fault_is_write = cpu.get_memory ( ).get_last_fault_was_write ( ) ? 1 : 0;
							if ( cpu.has_exception ( ) )
							{
								out.exception_vector = cpu.get_exception_vector ( );
								out.exception_error_code = cpu.get_exception_error_code ( );
							}
							else
							{
								out.exception_vector = CPUEMU_EXCEPTION_PAGE_FAULT;
								out.exception_error_code = ( out.fault_is_write ? 2ULL : 0ULL ) | 4ULL;
							}
						}
						else if ( cpu.has_exception ( ) )
						{
							out.reason = CPUEMU_STOP_EXCEPTION;
							out.exception_vector = cpu.get_exception_vector ( );
							out.exception_error_code = cpu.get_exception_error_code ( );
						}
						else
						{
							out.reason = CPUEMU_STOP_FAULT;
						}

						break;
					}

					executed++;
				}

				out.executed = executed;
				snapshot ( );

				if ( io_state != nullptr )
				{
					*io_state = out.cpu;
				}

				return out;
			}
			catch ( ... )
			{
				out.ok = 0;
				out.reason = CPUEMU_STOP_FAULT;
				out.exception_vector = CPUEMU_EXCEPTION_NONE;
				return out;
			}
		}
	}

	auto run_memory ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2
	{
		return run_memory_impl ( read_fn, write_fn, step_fn, nullptr, user, initial, nullptr,
			stop_address, true, max_instructions, nullptr );
	}

	auto run_memory_ex ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
					cpuemu_exception_fn exception_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2
	{
		return run_memory_impl ( read_fn, write_fn, step_fn, exception_fn, user, initial, nullptr,
			stop_address, true, max_instructions, nullptr );
	}

	auto run_memory_flat ( const cpuemu_memory* memory, cpuemu_step_fn step_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2
	{
		if ( memory == nullptr )
		{
			cpuemu_run_result2 out{ };
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}

		return run_memory_impl ( nullptr, nullptr, step_fn, nullptr, user, initial, nullptr,
			stop_address, true, max_instructions, memory );
	}

	auto run_memory_flat_ex ( const cpuemu_memory* memory, cpuemu_step_fn step_fn,
					cpuemu_exception_fn exception_fn,
					void* user,
					const cpuemu_cpu_state* initial,
					std::uint64_t stop_address,
					std::size_t max_instructions ) -> cpuemu_run_result2
	{
		if ( memory == nullptr )
		{
			cpuemu_run_result2 out{ };
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}

		return run_memory_impl ( nullptr, nullptr, step_fn, exception_fn, user, initial, nullptr,
			stop_address, true, max_instructions, memory );
	}

	auto step ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
					void* user,
					cpuemu_cpu_state* state,
					std::size_t max_instructions ) -> cpuemu_run_result2
	{
		if ( state == nullptr )
		{
			cpuemu_run_result2 out{ };
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}

		return run_memory_impl ( read_fn, write_fn, step_fn, nullptr, user, nullptr, state,
			0, false, max_instructions, nullptr );
	}
}

extern "C"
{
	auto cpuemu_version ( void ) -> const char*
	{
		return cpuemu::version ( );
	}

	auto cpuemu_run_code ( const uint8_t* code, size_t size,
						   uint64_t entry_offset,
						   size_t max_instructions,
						   int trace,
						   uint64_t fs_base,
						   uint64_t gs_base,
						   uint64_t stack_base ) -> cpuemu_run_result
	{
		const auto result = cpuemu::run_code ( code, size, entry_offset, max_instructions,
				trace != 0, fs_base, gs_base, stack_base );
		return { result.ok ? 1 : 0, result.rip, result.rax, result.exception_vector, result.exception_error_code, result.executed };
	}

	auto cpuemu_run_code_ex ( const uint8_t* code, size_t size,
						  uint64_t entry_offset,
						  size_t max_instructions,
						  int trace,
						  uint64_t fs_base,
						  uint64_t gs_base,
						  uint64_t stack_base,
						  int mode ) -> cpuemu_run_result
	{
		const auto result = cpuemu::run_code_ex ( code, size, entry_offset, max_instructions,
				trace != 0, fs_base, gs_base, stack_base,
				mode == CPUEMU_MODE_X32 ? CPUEMU_MODE_X32 : CPUEMU_MODE_X64 );
		return { result.ok ? 1 : 0, result.rip, result.rax, result.exception_vector, result.exception_error_code, result.executed };
	}

	auto cpuemu_run_file ( const char* path,
						   uint64_t entry_offset,
						   size_t max_instructions,
						   int trace,
						   uint64_t fs_base,
						   uint64_t gs_base,
						   uint64_t stack_base ) -> cpuemu_run_result
	{
		const auto result = cpuemu::run_file ( path, entry_offset, max_instructions,
				trace != 0, fs_base, gs_base, stack_base );
		return { result.ok ? 1 : 0, result.rip, result.rax, result.exception_vector, result.exception_error_code, result.executed };
	}

	auto cpuemu_run_file_ex ( const char* path,
						   uint64_t entry_offset,
						   size_t max_instructions,
						   int trace,
						   uint64_t fs_base,
						   uint64_t gs_base,
						   uint64_t stack_base,
						   int mode ) -> cpuemu_run_result
	{
		const auto result = cpuemu::run_file_ex ( path, entry_offset, max_instructions,
				trace != 0, fs_base, gs_base, stack_base,
				mode == CPUEMU_MODE_X32 ? CPUEMU_MODE_X32 : CPUEMU_MODE_X64 );
		return { result.ok ? 1 : 0, result.rip, result.rax, result.exception_vector, result.exception_error_code, result.executed };
	}

	auto cpuemu_run_memory ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
						 void* user,
						 const cpuemu_cpu_state* initial,
						 uint64_t stop_address,
						 size_t max_instructions ) -> cpuemu_run_result2
	{
		try
		{
			return cpuemu::run_memory ( read_fn, write_fn, step_fn, user, initial, stop_address, max_instructions );
		}
		catch ( ... )
		{
			cpuemu_run_result2 out{ };
			out.ok = 0;
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}
	}

	auto cpuemu_run_memory_ex ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
							cpuemu_exception_fn exception_fn,
							void* user,
							const cpuemu_cpu_state* initial,
							uint64_t stop_address,
							size_t max_instructions ) -> cpuemu_run_result2
	{
		try
		{
			return cpuemu::run_memory_ex ( read_fn, write_fn, step_fn, exception_fn, user, initial, stop_address, max_instructions );
		}
		catch ( ... )
		{
			cpuemu_run_result2 out{ };
			out.ok = 0;
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}
	}

	auto cpuemu_step ( cpuemu_read_fn read_fn, cpuemu_write_fn write_fn, cpuemu_step_fn step_fn,
					   void* user,
					   cpuemu_cpu_state* state,
					   size_t max_instructions ) -> cpuemu_run_result2
	{
		try
		{
			return cpuemu::step ( read_fn, write_fn, step_fn, user, state, max_instructions );
		}
		catch ( ... )
		{
			cpuemu_run_result2 out{ };
			out.ok = 0;
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}
	}

	auto cpuemu_run_memory_flat ( const cpuemu_memory* memory, cpuemu_step_fn step_fn,
							 void* user,
							 const cpuemu_cpu_state* initial,
							 uint64_t stop_address,
							 size_t max_instructions ) -> cpuemu_run_result2
	{
		try
		{
			return cpuemu::run_memory_flat ( memory, step_fn, user, initial, stop_address, max_instructions );
		}
		catch ( ... )
		{
			cpuemu_run_result2 out{ };
			out.ok = 0;
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}
	}

	auto cpuemu_run_memory_flat_ex ( const cpuemu_memory* memory, cpuemu_step_fn step_fn,
								cpuemu_exception_fn exception_fn,
								void* user,
								const cpuemu_cpu_state* initial,
								uint64_t stop_address,
								size_t max_instructions ) -> cpuemu_run_result2
	{
		try
		{
			return cpuemu::run_memory_flat_ex ( memory, step_fn, exception_fn, user, initial, stop_address, max_instructions );
		}
		catch ( ... )
		{
			cpuemu_run_result2 out{ };
			out.ok = 0;
			out.reason = CPUEMU_STOP_FAULT;
			out.exception_vector = CPUEMU_EXCEPTION_NONE;
			return out;
		}
	}
}
