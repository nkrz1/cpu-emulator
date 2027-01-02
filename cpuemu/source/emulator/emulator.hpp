#pragma once
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <array>
#include "types.hpp"
#include "state.hpp"
#include "decoder.hpp"
#include "handler.hpp"

#include "instructions/movement.hpp"
#include "instructions/floating.hpp"
#include "instructions/sse_int.hpp"
#include "instructions/arithmetic.hpp"
#include "instructions/flow.hpp"
#include "instructions/avx.hpp"
#include "instructions/avx_ext.hpp"
#include "instructions/avx_fma_aes.hpp"
#include "instructions/misc.hpp"

using external_call_fn = std::function< bool ( std::uint64_t address, cpu_state& cpu, const memory_handler& mem ) >;

inline external_call_fn g_external_call_handler;

inline auto clear_external_call_handler ( ) -> void
{
	g_external_call_handler = nullptr;
}

inline auto has_external_call_handler ( ) -> bool
{
	return static_cast< bool > ( g_external_call_handler );
}

class emulator
{
public:
	using call_trace_fn = std::function< void ( std::uint64_t target, std::uint64_t call_site ) >;
	using step_hook_fn = std::function< void ( std::uint64_t rip, const std::uint8_t* bytes, std::uint8_t length, std::uint32_t type ) >;
	using exception_hook_fn = std::function< void ( int vector, std::uint64_t error_code, std::uint64_t saved_rip, bool has_error_code ) >;

	emulator ( memory_read_fn read_callback, memory_write_fn write_callback );
	emulator ( memory_read_raw_fn read_callback, memory_write_raw_fn write_callback, void* user );
	~emulator ( ) = default;

	auto set_flat_memory ( const std::uint8_t* read_data, std::uint8_t* write_data, std::uint64_t base, std::size_t size ) -> void;
	auto clear_flat_memory ( ) -> void;

	auto step ( std::uint64_t address ) -> bool;
	auto run ( std::uint64_t start_address, std::uint64_t end_address, std::size_t max_instructions = 10000 ) -> bool;
	auto reset ( ) -> void;
	auto get_cpu ( ) -> cpu_state&;
	auto get_cpu ( ) const -> const cpu_state&;
	auto get_memory ( ) -> memory_handler&;
	auto get_memory ( ) const -> const memory_handler&;
	auto has_exception ( ) const -> bool;
	auto get_exception_vector ( ) const -> std::uint8_t;
	auto get_exception_error_code ( ) const -> std::uint64_t;
	auto get_executed_count ( ) const -> std::uint64_t;
	auto get_last_step_executed ( ) const -> bool;
	auto set_exception_handler ( std::uint64_t address ) -> void;
	auto get_exception_handler ( ) const -> std::uint64_t;
	auto set_debug ( bool value ) -> void;
	auto set_mode ( bool is_32 ) -> void;
	auto set_module_base ( std::uint64_t base ) -> void;
	auto get_module_base ( ) const -> std::uint64_t;
	auto set_call_trace_hook ( call_trace_fn fn ) -> void;
	auto set_step_hook ( step_hook_fn fn ) -> void;
	auto set_exception_hook ( exception_hook_fn fn ) -> void;

private:
	auto execute ( const instruction& instr ) -> bool;
	auto handle_exception ( std::uint64_t saved_rip, std::uint8_t vector, std::uint64_t error_code, bool has_error_code ) -> bool;
	auto push_exception_value ( std::uint64_t value ) -> bool;
	auto clear_decode_cache ( ) -> void;
	auto fetch_instruction ( std::uint64_t address, std::uint8_t* buffer, std::size_t max_size ) -> bool;
	auto is_control_flow_instruction ( instruction_type type ) const -> bool;
	auto push_trace ( std::uint64_t rip, const std::uint8_t* bytes, std::uint8_t length, std::uint16_t type ) -> void;
	auto dump_trace ( ) -> void;

	template< typename... Args >
	auto log ( const char* fmt, Args... args ) -> void
	{
		if ( !this->m_debug )
		{
			return;
		}

		std::printf ( fmt, args... );
	}

	struct trace_entry
	{
		std::uint64_t rip;
		std::uint8_t bytes[ 8 ];
		std::uint8_t length;
		std::uint16_t type;
	};

	struct decode_cache_entry
	{
		std::uint64_t address = 0;
		std::uint8_t bytes[ 15 ] = { };
		bool valid = false;
		instruction instr = { };
	};

	static constexpr std::size_t trace_capacity = 32;
	static constexpr std::size_t decode_cache_size = 512;

	std::uint64_t m_base;
	cpu_state m_cpu;
	memory_handler m_memory;
	decoder m_decoder;
	bool m_should_stop;
	bool m_debug;
	bool m_has_exception = false;
	std::uint8_t m_exception_vector = 0;
	std::uint64_t m_exception_error_code = 0;
	std::uint64_t m_exception_handler = 0;
	std::uint64_t m_executed_count = 0;
	bool m_last_step_executed = false;
	std::array< decode_cache_entry, decode_cache_size > m_decode_cache;
	call_trace_fn m_call_trace_hook;
	step_hook_fn m_step_hook;
	exception_hook_fn m_exception_hook;
	std::array< trace_entry, trace_capacity > m_trace;
	std::size_t m_trace_head;
	std::size_t m_trace_count;
};

inline emulator::emulator ( memory_read_fn read_callback, memory_write_fn write_callback )
	: m_base ( 0 ), m_memory ( read_callback, write_callback ), m_should_stop ( false ), m_debug ( false ),
	m_trace ( { } ), m_trace_head ( 0 ), m_trace_count ( 0 )
{ }

inline emulator::emulator ( memory_read_raw_fn read_callback, memory_write_raw_fn write_callback, void* user )
	: m_base ( 0 ), m_memory ( read_callback, write_callback, user ), m_should_stop ( false ), m_debug ( false ),
	m_trace ( { } ), m_trace_head ( 0 ), m_trace_count ( 0 )
{ }

inline auto emulator::set_flat_memory ( const std::uint8_t* read_data, std::uint8_t* write_data, std::uint64_t base, std::size_t size ) -> void
{
	this->m_memory.set_flat_memory ( read_data, write_data, base, size );
}

inline auto emulator::clear_flat_memory ( ) -> void
{
	this->m_memory.clear_flat_memory ( );
}

inline auto emulator::set_debug ( bool value ) -> void
{
	this->m_debug = value;
}

inline auto emulator::has_exception ( ) const -> bool
{
	return this->m_has_exception;
}

inline auto emulator::get_exception_vector ( ) const -> std::uint8_t
{
	return this->m_exception_vector;
}

inline auto emulator::get_exception_error_code ( ) const -> std::uint64_t
{
	return this->m_exception_error_code;
}

inline auto emulator::get_executed_count ( ) const -> std::uint64_t
{
	return this->m_executed_count;
}

inline auto emulator::get_last_step_executed ( ) const -> bool
{
	return this->m_last_step_executed;
}

inline auto emulator::set_mode ( bool is_32 ) -> void
{
	this->m_cpu.is_32 = is_32;
	this->m_decoder.set_32bit ( is_32 );
	this->clear_decode_cache ( );
}

inline auto emulator::clear_decode_cache ( ) -> void
{
	for ( auto& entry : this->m_decode_cache )
	{
		entry.valid = false;
	}
}

inline auto emulator::set_exception_handler ( std::uint64_t address ) -> void
{
	this->m_exception_handler = address;
}

inline auto emulator::get_exception_handler ( ) const -> std::uint64_t
{
	return this->m_exception_handler;
}

inline auto emulator::get_cpu ( ) -> cpu_state&
{
	return this->m_cpu;
}

inline auto emulator::get_cpu ( ) const -> const cpu_state&
{
	return this->m_cpu;
}

inline auto emulator::get_memory ( ) -> memory_handler&
{
	return this->m_memory;
}

inline auto emulator::get_memory ( ) const -> const memory_handler&
{
	return this->m_memory;
}

inline auto emulator::set_module_base ( std::uint64_t base ) -> void
{
	this->m_base = base;
}

inline auto emulator::get_module_base ( ) const -> std::uint64_t
{
	return this->m_base;
}

inline auto emulator::set_call_trace_hook ( call_trace_fn fn ) -> void
{
	this->m_call_trace_hook = std::move ( fn );
}

inline auto emulator::set_step_hook ( step_hook_fn fn ) -> void
{
	this->m_step_hook = std::move ( fn );
}

inline auto emulator::set_exception_hook ( exception_hook_fn fn ) -> void
{
	this->m_exception_hook = std::move ( fn );
}

inline auto emulator::reset ( ) -> void
{
	this->m_cpu.reset ( );
	this->m_should_stop = false;
	this->m_trace_head = 0;
	this->m_trace_count = 0;
}

inline auto emulator::fetch_instruction ( std::uint64_t address, std::uint8_t* buffer, std::size_t max_size ) -> bool
{
	return this->m_memory.read ( address, buffer, max_size );
}

inline auto emulator::push_trace ( std::uint64_t rip, const std::uint8_t* bytes, std::uint8_t length, std::uint16_t type ) -> void
{
	auto& slot = this->m_trace[ this->m_trace_head ];
	slot.rip = rip;
	slot.length = length;
	slot.type = type;

	for ( std::size_t i = 0; i < 8; i++ )
	{
		slot.bytes[ i ] = bytes[ i ];
	}

	this->m_trace_head = ( this->m_trace_head + 1 ) % trace_capacity;

	if ( this->m_trace_count < trace_capacity )
	{
		this->m_trace_count++;
	}
}

inline auto emulator::dump_trace ( ) -> void
{
	if ( this->m_trace_count == 0 )
	{
		return;
	}

	const auto start = ( this->m_trace_head + trace_capacity - this->m_trace_count ) % trace_capacity;

	this->log ( "  --- last %zu instructions ---\n", this->m_trace_count );

	for ( std::size_t i = 0; i < this->m_trace_count; i++ )
	{
		const auto& entry = this->m_trace[ ( start + i ) % trace_capacity ];
		this->log ( "  [-%2zu] rip=0x%llx (ida: 0x%llx) type=%u len=%u  %02x %02x %02x %02x %02x %02x %02x %02x\n",
					this->m_trace_count - i,
					static_cast< unsigned long long > ( entry.rip ),
					static_cast< unsigned long long > ( 0x180000000 + entry.rip - this->m_base ),
					static_cast< unsigned > ( entry.type ),
					static_cast< unsigned > ( entry.length ),
					entry.bytes[ 0 ], entry.bytes[ 1 ], entry.bytes[ 2 ], entry.bytes[ 3 ],
					entry.bytes[ 4 ], entry.bytes[ 5 ], entry.bytes[ 6 ], entry.bytes[ 7 ] );
	}
}

inline auto emulator::is_control_flow_instruction ( instruction_type type ) const -> bool
{
	switch ( type )
	{
		case instruction_type::jmp:
		case instruction_type::call:
		case instruction_type::ret:
		case instruction_type::syscall:
		case instruction_type::je:
		case instruction_type::jne:
		case instruction_type::jg:
		case instruction_type::jge:
		case instruction_type::jl:
		case instruction_type::jle:
		case instruction_type::ja:
		case instruction_type::jae:
		case instruction_type::jb:
		case instruction_type::jbe:
		case instruction_type::jz:
		case instruction_type::jnz:
		case instruction_type::js:
		case instruction_type::jns:
		case instruction_type::jo:
		case instruction_type::jno:
		case instruction_type::jp:
		case instruction_type::jnp:
		case instruction_type::jcxz:
		case instruction_type::jecxz:
		case instruction_type::jrcxz:
		case instruction_type::loop:
		case instruction_type::loope:
		case instruction_type::loopne:
			return true;

		default:
			return false;
	}
}

inline auto emulator::execute ( const instruction& instr ) -> bool
{
	switch ( instr.type )
	{
		case instruction_type::mov:
		{
			return instructions::mov::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movzx:
		{
			return instructions::movzx::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movsx:
		case instruction_type::movsxd:
		{
			return instructions::movsx::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::loop:
		case instruction_type::loope:
		case instruction_type::loopne:
		{
			return instructions::loop::execute ( this->m_cpu, instr );
		}

		case instruction_type::lea:
		{
			return instructions::lea::execute ( this->m_cpu, instr );
		}

		case instruction_type::push:
		{
			return instructions::push::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pushfq:
		{
			return instructions::pushfq::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pop:
		{
			return instructions::pop::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pusha:
		{
			return instructions::pusha::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::popa:
		{
			return instructions::popa::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::arpl:
		{
			return instructions::arpl::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::xadd:
		{
			return instructions::xadd::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::shld:
		{
			return instructions::shld::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::shrd:
		{
			return instructions::shrd::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::lzcnt:
		{
			return instructions::lzcnt::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::tzcnt:
		{
			return instructions::tzcnt::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::popcnt:
		{
			return instructions::popcnt::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::clc:
		{
			return instructions::flags::clc ( this->m_cpu, instr );
		}

		case instruction_type::stc:
		{
			return instructions::flags::stc ( this->m_cpu, instr );
		}

		case instruction_type::cmc:
		{
			return instructions::flags::cmc ( this->m_cpu, instr );
		}

		case instruction_type::cld:
		{
			return instructions::flags::cld ( this->m_cpu, instr );
		}

		case instruction_type::std_instr:
		{
			return instructions::flags::std_instr ( this->m_cpu, instr );
		}

		case instruction_type::cli:
		{
			return instructions::flags::cli ( this->m_cpu, instr );
		}

		case instruction_type::sti:
		{
			return instructions::flags::sti ( this->m_cpu, instr );
		}

		case instruction_type::lahf:
		{
			return instructions::flags::lahf ( this->m_cpu, instr );
		}

		case instruction_type::sahf:
		{
			return instructions::flags::sahf ( this->m_cpu, instr );
		}

		case instruction_type::cwd:
		{
			return instructions::cwd::execute ( this->m_cpu, instr );
		}

		case instruction_type::str_movs:
		case instruction_type::str_cmps:
		case instruction_type::str_stos:
		case instruction_type::str_lods:
		case instruction_type::str_scas:
		{
			return instructions::strings::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::xchg:
		{
			return instructions::xchg::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::add:
		{
			return instructions::add::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::adc:
		{
			return instructions::adc::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sub:
		{
			return instructions::sub::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sbb:
		{
			return instructions::sbb::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::mul:
		{
			return instructions::mul::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::imul:
		{
			return instructions::imul::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::div:
		{
			return instructions::div::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::idiv:
		{
			return instructions::idiv::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::inc:
		{
			return instructions::inc::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::dec:
		{
			return instructions::dec::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::neg:
		{
			return instructions::neg::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cmp:
		{
			return instructions::cmp::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::test:
		{
			return instructions::test::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::and_instr:
		{
			return instructions::and_instr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::or_instr:
		{
			return instructions::or_instr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::xor_instr:
		{
			return instructions::xor_instr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::not_instr:
		{
			return instructions::not_instr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::shl:
		{
			return instructions::shl::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::shr:
		{
			return instructions::shr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sar:
		{
			return instructions::sar::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::rol:
		{
			return instructions::rol::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::ror:
		{
			return instructions::ror::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::rcl:
		{
			return instructions::rcl::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::rcr:
		{
			return instructions::rcr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::bt:
		{
			return instructions::bt::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::bts:
		{
			return instructions::bts::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::btr:
		{
			return instructions::btr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::btc:
		{
			return instructions::btc::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::bswap:
		{
			return instructions::bswap::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::bsf:
		{
			return instructions::bsf::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::bsr:
		{
			return instructions::bsr::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::call:
		{
			if ( !instructions::call::execute ( this->m_cpu, this->m_memory, instr ) )
			{
				return false;
			}

			if ( this->m_call_trace_hook )
			{
				this->m_call_trace_hook ( this->m_cpu.rip, instr.address );
			}

			return true;
		}

		case instruction_type::stmxcsr:
		{
			const auto address = this->m_cpu.calculate_memory_address ( instr.operands[ 0 ].mem, instr );
			const std::uint32_t mxcsr = 0x00001F80;
			if ( !this->m_memory.write ( address, &mxcsr, 4 ) )
			{
				return false;
			}
			this->m_cpu.rip = instr.address + instr.length;
			return true;
		}

		case instruction_type::fstcw:
		{
			const auto address = this->m_cpu.calculate_memory_address ( instr.operands[ 0 ].mem, instr );
			const std::uint16_t cw = 0x037F;
			if ( !this->m_memory.write ( address, &cw, 2 ) )
			{
				return false;
			}
			this->m_cpu.rip = instr.address + instr.length;
			return true;
		}

		case instruction_type::ret:
		{
			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			auto rsp = this->m_cpu.read_gpr ( 4 );
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}

			std::uint64_t return_address = 0;

			if ( !this->m_memory.read ( rsp, &return_address, ss ) )
			{
				return false;
			}

			rsp += ss;

			if ( instr.opcode == 0xC2 && instr.operand_count > 0 )
			{
				rsp += instr.operands[ 0 ].imm;
			}

			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
				return_address &= 0xFFFFFFFFULL;
			}

			this->m_cpu.write_gpr ( 4, rsp );
			this->m_cpu.rip = return_address;
			return true;
		}

		case instruction_type::leave:
		{
			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			auto rsp = this->m_cpu.read_gpr ( 5 );
			std::uint64_t saved = 0;

			if ( !this->m_memory.read ( rsp, &saved, ss ) )
			{
				return false;
			}

			if ( instr.is_32 )
			{
				saved &= 0xFFFFFFFFULL;
				rsp = ( rsp + ss ) & 0xFFFFFFFFULL;
			}
			else
			{
				rsp += ss;
			}

			this->m_cpu.write_gpr ( 5, saved );
			this->m_cpu.write_gpr ( 4, rsp );
			return true;
		}

		case instruction_type::jmp:
		{
			return instructions::jmp::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::je:
		case instruction_type::jne:
		case instruction_type::jg:
		case instruction_type::jge:
		case instruction_type::jl:
		case instruction_type::jle:
		case instruction_type::ja:
		case instruction_type::jae:
		case instruction_type::jb:
		case instruction_type::jbe:
		case instruction_type::jz:
		case instruction_type::jnz:
		case instruction_type::js:
		case instruction_type::jns:
		case instruction_type::jo:
		case instruction_type::jno:
		case instruction_type::jp:
		case instruction_type::jnp:
		{
			return instructions::jcc::execute ( this->m_cpu, instr );
		}

		case instruction_type::jcxz:
		case instruction_type::jecxz:
		case instruction_type::jrcxz:
		{
			return instructions::jcxz::execute ( this->m_cpu, instr );
		}

		case instruction_type::cmove:
		case instruction_type::cmovne:
		case instruction_type::cmovg:
		case instruction_type::cmovge:
		case instruction_type::cmovl:
		case instruction_type::cmovle:
		case instruction_type::cmova:
		case instruction_type::cmovae:
		case instruction_type::cmovb:
		case instruction_type::cmovbe:
		case instruction_type::cmovs:
		case instruction_type::cmovns:
		case instruction_type::cmovo:
		case instruction_type::cmovno:
		case instruction_type::cmovp:
		case instruction_type::cmovnp:
		{
			return instructions::cmov::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sete:
		case instruction_type::setne:
		case instruction_type::setg:
		case instruction_type::setge:
		case instruction_type::setl:
		case instruction_type::setle:
		case instruction_type::seta:
		case instruction_type::setae:
		case instruction_type::setb:
		case instruction_type::setbe:
		case instruction_type::sets:
		case instruction_type::setns:
		case instruction_type::seto:
		case instruction_type::setno:
		case instruction_type::setp:
		case instruction_type::setnp:
		{
			return instructions::setcc::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movss:
		{
			return instructions::sse::movss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::addss:
		{
			return instructions::sse::addss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::subss:
		{
			return instructions::sse::subss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::mulss:
		{
			return instructions::sse::mulss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::divss:
		{
			return instructions::sse::divss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sqrtss:
		{
			return instructions::sse::sqrtss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sqrtps:
		{
			return instructions::sse::sqrtps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sqrtpd:
		{
			return instructions::sse::sqrtpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movsd:
		{
			return instructions::sse::movsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::addsd:
		{
			return instructions::sse::addsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::subsd:
		{
			return instructions::sse::subsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::mulsd:
		{
			return instructions::sse::mulsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::divsd:
		{
			return instructions::sse::divsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::sqrtsd:
		{
			return instructions::sse::sqrtsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::rsqrtps:
		{
			return instructions::sse::rsqrtps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::rsqrtss:
		{
			return instructions::sse::rsqrtss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtsi2ss:
		{
			return instructions::sse::cvtsi2ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtsi2sd:
		{
			return instructions::sse::cvtsi2sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtpd2ps:
		{
			return instructions::sse::cvtpd2ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtps2pd:
		{
			return instructions::sse::cvtps2pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtss2sd:
		{
			return instructions::sse::cvtss2sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtsd2ss:
		{
			return instructions::sse::cvtsd2ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtss2sd:
		{
			return instructions::sse::vcvtss2sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtsd2ss:
		{
			return instructions::sse::vcvtsd2ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvttss2si:
		{
			return instructions::sse::cvttss2si ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvttsd2si:
		{
			return instructions::sse::cvttsd2si ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movaps:
		{
			return instructions::sse::movaps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movups:
		{
			return instructions::sse::movups ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movapd:
		{
			return instructions::sse::movapd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movupd:
		{
			return instructions::sse::movupd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movdqa:
		{
			return instructions::sse::movdqa ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movdqu:
		{
			return instructions::sse::movdqu ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movq:
		{
			return instructions::sse::movq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movlps:
		{
			return instructions::sse::movlps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movhps:
		{
			return instructions::sse::movhps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::shufps:
		{
			return instructions::sse::shufps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::shufpd:
		{
			return instructions::sse::shufpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cmpps:
		{
			return instructions::sse::cmpps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cmppd:
		{
			return instructions::sse::cmppd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cmpss:
		{
			return instructions::sse::cmpss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cmpsd:
		{
			return instructions::sse::cmpsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movmskps:
		{
			return instructions::sse::movmskps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movmskpd:
		{
			return instructions::sse::movmskpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovmskb:
		{
			return instructions::sse::pmovmskb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::unpcklps:
		{
			return instructions::sse::unpcklps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::unpckhps:
		{
			return instructions::sse::unpckhps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::unpcklpd:
		{
			return instructions::sse::unpcklpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::unpckhpd:
		{
			return instructions::sse::unpckhpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::xorps:
		{
			return instructions::sse::xorps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::xorpd:
		{
			return instructions::sse::xorpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::andps:
		{
			return instructions::sse::andps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::andpd:
		{
			return instructions::sse::andpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::addps:
		{
			return instructions::sse::addps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::subps:
		{
			return instructions::sse::subps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::mulps:
		{
			return instructions::sse::mulps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::divps:
		{
			return instructions::sse::divps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::rcpps:
		{
			return instructions::sse::rcpps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::rcpss:
		{
			return instructions::sse::rcpss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::addpd:
		{
			return instructions::sse::addpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::subpd:
		{
			return instructions::sse::subpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::mulpd:
		{
			return instructions::sse::mulpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::divpd:
		{
			return instructions::sse::divpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pshufhw:
		{
			return instructions::sse::pshufhw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pshuflw:
		{
			return instructions::sse::pshuflw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::paddb:
		{
			return instructions::sse::paddb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::paddw:
		{
			return instructions::sse::paddw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::paddd:
		{
			return instructions::sse::paddd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::paddq:
		{
			return instructions::sse::paddq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psubb:
		{
			return instructions::sse::psubb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psubw:
		{
			return instructions::sse::psubw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psubd:
		{
			return instructions::sse::psubd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psubq:
		{
			return instructions::sse::psubq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpeqb:
		{
			return instructions::sse::pcmpeqb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpeqw:
		{
			return instructions::sse::pcmpeqw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpeqd:
		{
			return instructions::sse::pcmpeqd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pandn:
		{
			return instructions::sse::pandn ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmullw:
		{
			return instructions::sse::pmullw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmulhuw:
		{
			return instructions::sse::pmulhuw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmulhw:
		{
			return instructions::sse::pmulhw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmuludq:
		{
			return instructions::sse::pmuludq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psadbw:
		{
			return instructions::sse::psadbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pminub:
		{
			return instructions::sse::pminub ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmaxub:
		{
			return instructions::sse::pmaxub ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pminw:
		{
			return instructions::sse::pminw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmaxw:
		{
			return instructions::sse::pmaxw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pavgb:
		{
			return instructions::sse::pavgb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pavgw:
		{
			return instructions::sse::pavgw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pshufb:
		{
			return instructions::sse::pshufb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pabsb:
		{
			return instructions::sse::pabsb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pabsw:
		{
			return instructions::sse::pabsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pabsd:
		{
			return instructions::sse::pabsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmulld:
		{
			return instructions::sse::pmulld ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pminb:
		{
			return instructions::sse::pminb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmaxb:
		{
			return instructions::sse::pmaxb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmind:
		{
			return instructions::sse::pmind ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmaxd:
		{
			return instructions::sse::pmaxd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pminuw:
		{
			return instructions::sse::pminuw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmaxuw:
		{
			return instructions::sse::pmaxuw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pminud:
		{
			return instructions::sse::pminud ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmaxud:
		{
			return instructions::sse::pmaxud ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpeqq:
		{
			return instructions::sse::pcmpeqq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpgtq:
		{
			return instructions::sse::pcmpgtq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovzxbw:
		{
			return instructions::sse::pmovzxbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovzxbd:
		{
			return instructions::sse::pmovzxbd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovzxbq:
		{
			return instructions::sse::pmovzxbq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovzxwd:
		{
			return instructions::sse::pmovzxwd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovzxwq:
		{
			return instructions::sse::pmovzxwq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovzxdq:
		{
			return instructions::sse::pmovzxdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovsxbw:
		{
			return instructions::sse::pmovsxbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovsxbd:
		{
			return instructions::sse::pmovsxbd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovsxbq:
		{
			return instructions::sse::pmovsxbq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovsxwd:
		{
			return instructions::sse::pmovsxwd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovsxwq:
		{
			return instructions::sse::pmovsxwq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmovsxdq:
		{
			return instructions::sse::pmovsxdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::blendps:
		{
			return instructions::sse::blendps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::blendpd:
		{
			return instructions::sse::blendpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pblendw:
		{
			return instructions::sse::pblendw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::blendvps:
		{
			return instructions::sse::blendvps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::blendvpd:
		{
			return instructions::sse::blendvpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pblendvb:
		{
			return instructions::sse::pblendvb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::palignr:
		{
			return instructions::sse::palignr ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::ptest:
		{
			return instructions::sse::ptest ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psignb:
		{
			return instructions::sse::psignb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psignw:
		{
			return instructions::sse::psignw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psignd:
		{
			return instructions::sse::psignd ( this->m_cpu, this->m_memory, instr );
		}


		case instruction_type::packusdw:
		{
			return instructions::sse::packusdw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::phaddw:
		{
			return instructions::sse::phaddw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::phaddd:
		{
			return instructions::sse::phaddd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::phaddsw:
		{
			return instructions::sse::phaddsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::phsubw:
		{
			return instructions::sse::phsubw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::phsubd:
		{
			return instructions::sse::phsubd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::phsubsw:
		{
			return instructions::sse::phsubsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmaddubsw:
		{
			return instructions::sse::pmaddubsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pmulhrsw:
		{
			return instructions::sse::pmulhrsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::mpsadbw:
		{
			return instructions::sse::mpsadbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movntdqa:
		{
			return instructions::sse::movntdqa ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::crc32:
		{
			return instructions::sse::crc32 ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::extractps:
		{
			return instructions::sse::extractps ( this->m_cpu, this->m_memory, instr );
		}


		case instruction_type::roundps:
		{
			return instructions::sse::roundps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::roundpd:
		{
			return instructions::sse::roundpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::roundss:
		{
			return instructions::sse::roundss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::roundsd:
		{
			return instructions::sse::roundsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::insertps:
		{
			return instructions::sse::insertps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pinsrb:
		{
			return instructions::sse::pinsrb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pinsrw:
		{
			return instructions::sse::pinsrw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pinsrd:
		{
			return instructions::sse::pinsrd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pinsrq:
		{
			return instructions::sse::pinsrq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pextrb:
		{
			return instructions::sse::pextrb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pextrw:
		{
			return instructions::sse::pextrw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pextrd:
		{
			return instructions::sse::pextrd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pextrq:
		{
			return instructions::sse::pextrq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::dpps:
		{
			return instructions::sse::dpps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::dppd:
		{
			return instructions::sse::dppd ( this->m_cpu, this->m_memory, instr );
		}


		case instruction_type::pause:
		case instruction_type::sfence:
		case instruction_type::lfence:
		case instruction_type::mfence:
		{
			this->m_cpu.rip = instr.address + instr.length;
			return true;
		}

		case instruction_type::popfq:
		{
			return instructions::popfq::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::xlat:
		{
			return instructions::xlat::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movnti:
		{
			return instructions::movnti::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::enter:
		{
			return instructions::enter::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cmpxchg8b:
		{
			return instructions::cmpxchg8b::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pshufd:
		{
			return instructions::sse::pshufd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psrldq:
		{
			return instructions::sse::psrldq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pslldq:
		{
			return instructions::sse::pslldq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psrlq:
		{
			return instructions::sse::psrlq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psllq:
		{
			return instructions::sse::psllq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psrld:
		{
			return instructions::sse::psrld ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pslld:
		{
			return instructions::sse::pslld ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psrlw:
		{
			return instructions::sse::psrlw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psllw:
		{
			return instructions::sse::psllw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psrad:
		{
			return instructions::sse::psrad ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::psraw:
		{
			return instructions::sse::psraw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtdq2ps:
		{
			return instructions::sse::cvtdq2ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvtps2dq:
		{
			return instructions::sse::cvtps2dq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cvttps2dq:
		{
			return instructions::sse::cvttps2dq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::minss:
		{
			return instructions::sse::minss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::minsd:
		{
			return instructions::sse::minsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::minps:
		{
			return instructions::sse::minps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::minpd:
		{
			return instructions::sse::minpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::maxss:
		{
			return instructions::sse::maxss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::maxsd:
		{
			return instructions::sse::maxsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::maxps:
		{
			return instructions::sse::maxps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::maxpd:
		{
			return instructions::sse::maxpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::andnps:
		{
			return instructions::sse::andnps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::andnpd:
		{
			return instructions::sse::andnpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::movd:
		{
			return instructions::sse::movd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pxor:
		{
			return instructions::sse::pxor ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pand:
		{
			return instructions::sse::pand ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::por:
		{
			return instructions::sse::por ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpcklbw:
		{
			return instructions::sse::punpcklbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpcklwd:
		{
			return instructions::sse::punpcklwd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpckldq:
		{
			return instructions::sse::punpckldq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpcklqdq:
		{
			return instructions::sse::punpcklqdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpckhbw:
		{
			return instructions::sse::punpckhbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpckhwd:
		{
			return instructions::sse::punpckhwd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpckhdq:
		{
			return instructions::sse::punpckhdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::punpckhqdq:
		{
			return instructions::sse::punpckhqdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::packsswb:
		{
			return instructions::sse::packsswb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::packuswb:
		{
			return instructions::sse::packuswb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::packssdw:
		{
			return instructions::sse::packssdw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpgtb:
		{
			return instructions::sse::pcmpgtb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpgtw:
		{
			return instructions::sse::pcmpgtw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::pcmpgtd:
		{
			return instructions::sse::pcmpgtd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::ucomiss:
		{
			return instructions::sse::ucomiss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::comiss:
		{
			return instructions::sse::comiss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::ucomisd:
		{
			return instructions::sse::ucomisd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::comisd:
		{
			return instructions::sse::comisd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::orps:
		{
			return instructions::sse::orps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::orpd:
		{
			return instructions::sse::orpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::nop:
		{
			this->m_cpu.rip = instr.address + instr.length;
			return true;
		}

		case instruction_type::rdtsc:
		{
			return instructions::rdtsc::execute ( this->m_cpu, instr );
		}

		case instruction_type::rdtscp:
		{
			return instructions::rdtscp::execute ( this->m_cpu, instr );
		}

		case instruction_type::cpuid:
		{
			return instructions::cpuid::execute ( this->m_cpu, instr );
		}

		case instruction_type::cdq:
		{
			return instructions::cdq::execute ( this->m_cpu, instr );
		}

		case instruction_type::cqo:
		{
			return instructions::cqo::execute ( this->m_cpu, instr );
		}

		case instruction_type::cbw:
		{
			return instructions::cbw::execute ( this->m_cpu, instr );
		}

		case instruction_type::cwde:
		{
			return instructions::cwde::execute ( this->m_cpu, instr );
		}

		case instruction_type::cdqe:
		{
			return instructions::cdqe::execute ( this->m_cpu, instr );
		}

		case instruction_type::cmpxchg:
		{
			return instructions::cmpxchg::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::cmpxchg16b:
		{
			return instructions::cmpxchg16b::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vzeroupper:
		{
			return instructions::vzeroupper::execute ( this->m_cpu, instr );
		}

		case instruction_type::vzeroall:
		{
			return instructions::vzeroall::execute ( this->m_cpu, instr );
		}

		case instruction_type::vbroadcastss:
		{
			return instructions::vbroadcastss::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vperm2f128:
		case instruction_type::vperm2i128:
		{
			return instructions::vperm2f128::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vinsertf128:
		{
			return instructions::vinsertf128::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpxor:
		{
			return instructions::avx256::vpxor ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpshufb:
		{
			return instructions::avx256::vpshufb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vphaddw:
		{
			return instructions::avx256::vphaddw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vphaddd:
		{
			return instructions::avx256::vphaddd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vphaddsw:
		{
			return instructions::avx256::vphaddsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmaddubsw:
		{
			return instructions::avx256::vpmaddubsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmulhrsw:
		{
			return instructions::avx256::vpmulhrsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmpsadbw:
		{
			return instructions::avx256::vmpsadbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmovntdqa:
		{
			return instructions::avx256::vmovntdqa ( this->m_cpu, this->m_memory, instr );
		}


		case instruction_type::vphsubw:
		{
			return instructions::avx256::vphsubw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vphsubd:
		{
			return instructions::avx256::vphsubd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vphsubsw:
		{
			return instructions::avx256::vphsubsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsignb:
		{
			return instructions::avx256::vpsignb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsignw:
		{
			return instructions::avx256::vpsignw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsignd:
		{
			return instructions::avx256::vpsignd ( this->m_cpu, this->m_memory, instr );
		}


		case instruction_type::vpcmpeqb:
		{
			return instructions::avx256::vpcmpeqb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpcmpeqw:
		{
			return instructions::avx256::vpcmpeqw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpcmpeqd:
		{
			return instructions::avx256::vpcmpeqd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovmskb:
		{
			return instructions::avx256::vpmovmskb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmovdqu256:
		case instruction_type::vmovdqa256:
		case instruction_type::vmovups256:
		case instruction_type::vmovupd256:
		case instruction_type::vmovaps256:
		case instruction_type::vmovapd256:
		{
			return instructions::avx256::execute_move ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vroundps:
		{
			return instructions::avx256::vroundps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vroundpd:
		{
			return instructions::avx256::vroundpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vroundss:
		{
			return instructions::avx256::vroundss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vroundsd:
		{
			return instructions::avx256::vroundsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vblendps:
		{
			return instructions::avx256::vblendps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vblendpd:
		{
			return instructions::avx256::vblendpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpblendw:
		{
			return instructions::avx256::vpblendw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpblendvb:
		{
			return instructions::avx256::vpblendvb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vblendvps:
		{
			return instructions::avx256::vblendvps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vblendvpd:
		{
			return instructions::avx256::vblendvpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpabsb:
		{
			return instructions::avx256::vpabsb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpabsw:
		{
			return instructions::avx256::vpabsw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpabsd:
		{
			return instructions::avx256::vpabsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovsxbw:
		{
			return instructions::avx256::vpmovsxbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovsxbd:
		{
			return instructions::avx256::vpmovsxbd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovsxbq:
		{
			return instructions::avx256::vpmovsxbq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovsxwd:
		{
			return instructions::avx256::vpmovsxwd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovsxwq:
		{
			return instructions::avx256::vpmovsxwq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovsxdq:
		{
			return instructions::avx256::vpmovsxdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovzxbw:
		{
			return instructions::avx256::vpmovzxbw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovzxbd:
		{
			return instructions::avx256::vpmovzxbd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovzxbq:
		{
			return instructions::avx256::vpmovzxbq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovzxwd:
		{
			return instructions::avx256::vpmovzxwd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovzxwq:
		{
			return instructions::avx256::vpmovzxwq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmovzxdq:
		{
			return instructions::avx256::vpmovzxdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpminb:
		{
			return instructions::avx256::vpminb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmind:
		{
			return instructions::avx256::vpmind ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpminuw:
		{
			return instructions::avx256::vpminuw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpminud:
		{
			return instructions::avx256::vpminud ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmaxb:
		{
			return instructions::avx256::vpmaxb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmaxd:
		{
			return instructions::avx256::vpmaxd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmaxuw:
		{
			return instructions::avx256::vpmaxuw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmaxud:
		{
			return instructions::avx256::vpmaxud ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpmulld:
		{
			return instructions::avx256::vpmulld ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpackusdw:
		{
			return instructions::avx256::vpackusdw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vdpps:
		{
			return instructions::avx256::vdpps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vdppd:
		{
			return instructions::avx256::vdppd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaddps:
		{
			return instructions::avx256ext::vaddps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaddpd:
		{
			return instructions::avx256ext::vaddpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaddss:
		{
			return instructions::avx256ext::vaddss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaddsd:
		{
			return instructions::avx256ext::vaddsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsubps:
		{
			return instructions::avx256ext::vsubps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsubpd:
		{
			return instructions::avx256ext::vsubpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsubss:
		{
			return instructions::avx256ext::vsubss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsubsd:
		{
			return instructions::avx256ext::vsubsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmulps:
		{
			return instructions::avx256ext::vmulps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmulpd:
		{
			return instructions::avx256ext::vmulpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmulss:
		{
			return instructions::avx256ext::vmulss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmulsd:
		{
			return instructions::avx256ext::vmulsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vdivps:
		{
			return instructions::avx256ext::vdivps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vdivpd:
		{
			return instructions::avx256ext::vdivpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vdivss:
		{
			return instructions::avx256ext::vdivss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vdivsd:
		{
			return instructions::avx256ext::vdivsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vminps:
		{
			return instructions::avx256ext::vminps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vminpd:
		{
			return instructions::avx256ext::vminpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vminss:
		{
			return instructions::avx256ext::vminss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vminsd:
		{
			return instructions::avx256ext::vminsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmaxps:
		{
			return instructions::avx256ext::vmaxps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmaxpd:
		{
			return instructions::avx256ext::vmaxpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmaxss:
		{
			return instructions::avx256ext::vmaxss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmaxsd:
		{
			return instructions::avx256ext::vmaxsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsqrtps:
		{
			return instructions::avx256ext::vsqrtps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsqrtpd:
		{
			return instructions::avx256ext::vsqrtpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsqrtss:
		{
			return instructions::avx256ext::vsqrtss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vsqrtsd:
		{
			return instructions::avx256ext::vsqrtsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vandps:
		{
			return instructions::avx256ext::vandps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vandpd:
		{
			return instructions::avx256ext::vandpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vandnps:
		{
			return instructions::avx256ext::vandnps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vandnpd:
		{
			return instructions::avx256ext::vandnpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vorps:
		{
			return instructions::avx256ext::vorps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vorpd:
		{
			return instructions::avx256ext::vorpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vxorps:
		{
			return instructions::avx256ext::vxorps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vxorpd:
		{
			return instructions::avx256ext::vxorpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaddsubps:
		{
			return instructions::avx256ext::vaddsubps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaddsubpd:
		{
			return instructions::avx256ext::vaddsubpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vshufps:
		{
			return instructions::avx256ext::vshufps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vshufpd:
		{
			return instructions::avx256ext::vshufpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vunpcklps:
		{
			return instructions::avx256ext::vunpcklps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vunpckhps:
		{
			return instructions::avx256ext::vunpckhps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vunpcklpd:
		{
			return instructions::avx256ext::vunpcklpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vunpckhpd:
		{
			return instructions::avx256ext::vunpckhpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcmpps:
		{
			return instructions::avx256ext::vcmpps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcmppd:
		{
			return instructions::avx256ext::vcmppd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcmpss:
		{
			return instructions::avx256ext::vcmpss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcmpsd:
		{
			return instructions::avx256ext::vcmpsd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmovmskps:
		{
			return instructions::avx256ext::vmovmskps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vmovmskpd:
		{
			return instructions::avx256ext::vmovmskpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtsi2ss:
		{
			return instructions::avx256ext::vcvtsi2ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtsi2sd:
		{
			return instructions::avx256ext::vcvtsi2sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvttss2si:
		{
			return instructions::avx256ext::vcvttss2si ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvttsd2si:
		{
			return instructions::avx256ext::vcvttsd2si ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtss2si:
		{
			return instructions::avx256ext::vcvtss2si ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtsd2si:
		{
			return instructions::avx256ext::vcvtsd2si ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtdq2ps:
		{
			return instructions::avx256ext::vcvtdq2ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtps2dq:
		{
			return instructions::avx256ext::vcvtps2dq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvttps2dq:
		{
			return instructions::avx256ext::vcvttps2dq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtdq2pd:
		{
			return instructions::avx256ext::vcvtdq2pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtpd2dq:
		{
			return instructions::avx256ext::vcvtpd2dq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvttpd2dq:
		{
			return instructions::avx256ext::vcvttpd2dq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtps2pd:
		{
			return instructions::avx256ext::vcvtps2pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vcvtpd2ps:
		{
			return instructions::avx256ext::vcvtpd2ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsllw:
		{
			return instructions::avx256ext::vpsllw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpslld:
		{
			return instructions::avx256ext::vpslld ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsllq:
		{
			return instructions::avx256ext::vpsllq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsrlw:
		{
			return instructions::avx256ext::vpsrlw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsrld:
		{
			return instructions::avx256ext::vpsrld ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsrlq:
		{
			return instructions::avx256ext::vpsrlq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsraw:
		{
			return instructions::avx256ext::vpsraw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsrad:
		{
			return instructions::avx256ext::vpsrad ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpslldq:
		{
			return instructions::avx256ext::vpslldq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsrldq:
		{
			return instructions::avx256ext::vpsrldq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpshufd:
		{
			return instructions::avx256ext::vpshufd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpshufhw:
		{
			return instructions::avx256ext::vpshufhw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpshuflw:
		{
			return instructions::avx256ext::vpshuflw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpalignr:
		{
			return instructions::avx256ext::vpalignr ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsllvd:
		{
			return instructions::avx256ext::vpsllvd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsllvq:
		{
			return instructions::avx256ext::vpsllvq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsrlvd:
		{
			return instructions::avx256ext::vpsrlvd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsrlvq:
		{
			return instructions::avx256ext::vpsrlvq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpsravd:
		{
			return instructions::avx256ext::vpsravd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vptest:
		{
			return instructions::avx256ext::vptest ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpcmpeqq:
		{
			return instructions::avx256ext::vpcmpeqq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpcmpgtq:
		{
			return instructions::avx256ext::vpcmpgtq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpblendd:
		{
			return instructions::avx256ext::vpblendd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpermq:
		{
			return instructions::avx256ext::vpermq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpermpd:
		{
			return instructions::avx256ext::vpermpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpermilps:
		{
			return instructions::avx256ext::vpermilps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpermilpd:
		{
			return instructions::avx256ext::vpermilpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpbroadcastb:
		{
			return instructions::avx256ext::vpbroadcastb ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpbroadcastw:
		{
			return instructions::avx256ext::vpbroadcastw ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpbroadcastd:
		{
			return instructions::avx256ext::vpbroadcastd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpbroadcastq:
		{
			return instructions::avx256ext::vpbroadcastq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpermd:
		{
			return instructions::avx256ext::vpermd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpermps:
		{
			return instructions::avx256ext::vpermps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vextracti128:
		{
			return instructions::avx256ext::vextracti128 ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vextractf128:
		{
			return instructions::avx256ext::vextracti128 ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vinserti128:
		{
			return instructions::vinsertf128::execute ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd132ps:
		{
			return instructions::avxfma::vfmadd132ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd132pd:
		{
			return instructions::avxfma::vfmadd132pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd132ss:
		{
			return instructions::avxfma::vfmadd132ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd132sd:
		{
			return instructions::avxfma::vfmadd132sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd213ps:
		{
			return instructions::avxfma::vfmadd213ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd213pd:
		{
			return instructions::avxfma::vfmadd213pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd213ss:
		{
			return instructions::avxfma::vfmadd213ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd213sd:
		{
			return instructions::avxfma::vfmadd213sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd231ps:
		{
			return instructions::avxfma::vfmadd231ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd231pd:
		{
			return instructions::avxfma::vfmadd231pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd231ss:
		{
			return instructions::avxfma::vfmadd231ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmadd231sd:
		{
			return instructions::avxfma::vfmadd231sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub132ps:
		{
			return instructions::avxfma::vfmsub132ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub132pd:
		{
			return instructions::avxfma::vfmsub132pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub132ss:
		{
			return instructions::avxfma::vfmsub132ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub132sd:
		{
			return instructions::avxfma::vfmsub132sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub213ps:
		{
			return instructions::avxfma::vfmsub213ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub213pd:
		{
			return instructions::avxfma::vfmsub213pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub213ss:
		{
			return instructions::avxfma::vfmsub213ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub213sd:
		{
			return instructions::avxfma::vfmsub213sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub231ps:
		{
			return instructions::avxfma::vfmsub231ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub231pd:
		{
			return instructions::avxfma::vfmsub231pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub231ss:
		{
			return instructions::avxfma::vfmsub231ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsub231sd:
		{
			return instructions::avxfma::vfmsub231sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd132ps:
		{
			return instructions::avxfma::vfnmadd132ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd132pd:
		{
			return instructions::avxfma::vfnmadd132pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd132ss:
		{
			return instructions::avxfma::vfnmadd132ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd132sd:
		{
			return instructions::avxfma::vfnmadd132sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd213ps:
		{
			return instructions::avxfma::vfnmadd213ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd213pd:
		{
			return instructions::avxfma::vfnmadd213pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd213ss:
		{
			return instructions::avxfma::vfnmadd213ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd213sd:
		{
			return instructions::avxfma::vfnmadd213sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd231ps:
		{
			return instructions::avxfma::vfnmadd231ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd231pd:
		{
			return instructions::avxfma::vfnmadd231pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd231ss:
		{
			return instructions::avxfma::vfnmadd231ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmadd231sd:
		{
			return instructions::avxfma::vfnmadd231sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub132ps:
		{
			return instructions::avxfma::vfnmsub132ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub132pd:
		{
			return instructions::avxfma::vfnmsub132pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub132ss:
		{
			return instructions::avxfma::vfnmsub132ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub132sd:
		{
			return instructions::avxfma::vfnmsub132sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub213ps:
		{
			return instructions::avxfma::vfnmsub213ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub213pd:
		{
			return instructions::avxfma::vfnmsub213pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub213ss:
		{
			return instructions::avxfma::vfnmsub213ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub213sd:
		{
			return instructions::avxfma::vfnmsub213sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub231ps:
		{
			return instructions::avxfma::vfnmsub231ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub231pd:
		{
			return instructions::avxfma::vfnmsub231pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub231ss:
		{
			return instructions::avxfma::vfnmsub231ss ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfnmsub231sd:
		{
			return instructions::avxfma::vfnmsub231sd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmaddsub132ps:
		{
			return instructions::avxfma::vfmaddsub132ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmaddsub132pd:
		{
			return instructions::avxfma::vfmaddsub132pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmaddsub213ps:
		{
			return instructions::avxfma::vfmaddsub213ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmaddsub213pd:
		{
			return instructions::avxfma::vfmaddsub213pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmaddsub231ps:
		{
			return instructions::avxfma::vfmaddsub231ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmaddsub231pd:
		{
			return instructions::avxfma::vfmaddsub231pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsubadd132ps:
		{
			return instructions::avxfma::vfmsubadd132ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsubadd132pd:
		{
			return instructions::avxfma::vfmsubadd132pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsubadd213ps:
		{
			return instructions::avxfma::vfmsubadd213ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsubadd213pd:
		{
			return instructions::avxfma::vfmsubadd213pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsubadd231ps:
		{
			return instructions::avxfma::vfmsubadd231ps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vfmsubadd231pd:
		{
			return instructions::avxfma::vfmsubadd231pd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaesimc:
		{
			return instructions::avxfma::vaesimc ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaesenc:
		{
			return instructions::avxfma::vaesenc ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaesenclast:
		{
			return instructions::avxfma::vaesenclast ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaesdec:
		{
			return instructions::avxfma::vaesdec ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaesdeclast:
		{
			return instructions::avxfma::vaesdeclast ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vaeskeygenassist:
		{
			return instructions::avxfma::vaeskeygenassist ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vgatherdps:
		{
			return instructions::avxfma::vgatherdps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vgatherdpd:
		{
			return instructions::avxfma::vgatherdpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vgatherqps:
		{
			return instructions::avxfma::vgatherqps ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vgatherqpd:
		{
			return instructions::avxfma::vgatherqpd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpgatherdd:
		{
			return instructions::avxfma::vpgatherdd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpgatherdq:
		{
			return instructions::avxfma::vpgatherdq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpgatherqd:
		{
			return instructions::avxfma::vpgatherqd ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::vpgatherqq:
		{
			return instructions::avxfma::vpgatherqq ( this->m_cpu, this->m_memory, instr );
		}

		case instruction_type::int_instr:
		{
			const auto vector = ( instr.operand_count > 0 ) ? static_cast< std::uint8_t >( instr.operands[ 0 ].imm & 0xFF ) : 3;
			this->m_cpu.raise_exception ( instr.address + instr.length, vector, 0 );
			return false;
		}

		case instruction_type::into_instr:
		{
			if ( this->m_cpu.get_flag ( cpu_state::flag_of ) )
			{
				this->m_cpu.raise_exception ( instr.address + instr.length, 4, 0 );
				return false;
			}
			return true;
		}

		case instruction_type::ud2:
		{
			this->m_cpu.raise_exception ( instr.address, 6, 0 );
			return false;
		}

		case instruction_type::hlt:
		{
			this->log ( "[emu] hlt at 0x%llx: #GP(0)\n", static_cast< unsigned long long >( instr.address ) );
			this->m_cpu.raise_exception ( instr.address, 13, 0, true );
			return false;
		}

		case instruction_type::in_instr:
		case instruction_type::out_instr:
		{
			this->log ( "[emu] in/out at 0x%llx: #GP(0)\n", static_cast< unsigned long long >( instr.address ) );
			this->m_cpu.raise_exception ( instr.address, 13, 0, true );
			return false;
		}

		case instruction_type::syscall:
		{
			this->m_cpu.gpr[ 0 ] = 0;
			this->m_cpu.rip = instr.address + instr.length;
			return true;
		}

		default:
		{
			this->log ( "[emu] unsupported instruction type=%d at 0x%llx: #UD\n",
					static_cast< int > ( instr.type ), static_cast< unsigned long long > ( instr.address ) );
			this->m_cpu.raise_exception ( instr.address, 6, 0 );
			return false;
		}
	}
}

inline auto emulator::push_exception_value ( std::uint64_t value ) -> bool
{
	std::uint64_t rsp = this->m_cpu.read_gpr ( 4 );
	const bool is_32 = this->m_cpu.is_32;
	const std::size_t size = is_32 ? 4 : 8;

	if ( is_32 )
	{
		rsp = ( rsp - 4 ) & 0xFFFFFFFFULL;
	}
	else
	{
		rsp = rsp - 8;
	}

	if ( !this->m_memory.write ( rsp, &value, size ) )
	{
		return false;
	}

	this->m_cpu.write_gpr ( 4, rsp );
	return true;
}

inline auto emulator::handle_exception ( std::uint64_t saved_rip, std::uint8_t vector, std::uint64_t error_code, bool has_error_code ) -> bool
{
	if ( this->m_cpu.is_32 )
	{
		saved_rip &= 0xFFFFFFFFULL;
	}

	if ( this->m_exception_hook )
	{
		this->m_exception_hook ( static_cast< int > ( vector ), error_code, saved_rip, has_error_code );
	}

	if ( this->m_exception_handler != 0 )
	{
		const bool pushed = this->push_exception_value ( this->m_cpu.rflags ) &&
			this->push_exception_value ( saved_rip ) &&
			( !has_error_code || this->push_exception_value ( error_code ) );

		if ( pushed )
		{
			std::uint64_t handler = this->m_exception_handler;
			if ( this->m_cpu.is_32 )
			{
				handler &= 0xFFFFFFFFULL;
			}
			if ( vector == 1 )
			{
				/* Entering the debug handler clears TF so the handler itself does not trap. */
				this->m_cpu.set_flag ( cpu_state::flag_tf, false );
			}
			this->m_cpu.rip = handler;
			this->log ( "[emu] exception vector=%u delivered to 0x%llx\n",
						static_cast< unsigned > ( vector ),
						static_cast< unsigned long long > ( handler ) );
			return true;
		}
	}

	this->m_cpu.rip = saved_rip;
	this->m_has_exception = true;
	this->m_exception_vector = vector;
	this->m_exception_error_code = error_code;
	this->log ( "[emu] exception vector=%u error_code=0x%llx rip=0x%llx\n",
				static_cast< unsigned > ( vector ),
				static_cast< unsigned long long > ( error_code ),
				static_cast< unsigned long long > ( saved_rip ) );
	return false;
}

inline auto emulator::step ( std::uint64_t address ) -> bool
{
	this->m_last_step_executed = false;
	this->m_memory.clear_fault ( );
	this->m_cpu.exception_pending = false;

	if ( g_external_call_handler && g_external_call_handler ( address, this->m_cpu, this->m_memory ) )
	{
		return true;
	}

	std::uint8_t instruction_bytes[ 15 ];

	if ( !this->fetch_instruction ( address, instruction_bytes, sizeof ( instruction_bytes ) ) )
	{
		this->log ( "[emu] FAIL fetch rip=0x%llx\n", static_cast< unsigned long long > ( address ) );

		if ( this->m_memory.has_last_fault ( ) )
		{
			const std::uint64_t fault_code = ( this->m_memory.get_last_fault_was_write ( ) ? 2ULL : 0ULL ) | 4ULL;
			return this->handle_exception ( address, 14, fault_code, true );
		}

		return false;
	}

	const std::size_t cache_slot = static_cast< std::size_t > ( ( address ^ ( address >> 9 ) ) & ( decode_cache_size - 1 ) );
	auto& cache_entry = this->m_decode_cache[ cache_slot ];

	if ( cache_entry.valid && cache_entry.address == address &&
		std::memcmp ( cache_entry.bytes, instruction_bytes, sizeof ( instruction_bytes ) ) == 0 )
	{
	}
	else
	{
		if ( !this->m_decoder.decode ( instruction_bytes, sizeof ( instruction_bytes ), cache_entry.instr ) )
		{
			cache_entry.valid = false;
			this->log ( "[emu] FAIL decode rip=0x%llx (ida: 0x%llx) bytes=%02x %02x %02x %02x %02x %02x %02x %02x\n",
						  static_cast< unsigned long long > ( address ),
						  static_cast< unsigned long long > ( 0x180000000 + address - this->m_base ),
						  instruction_bytes[ 0 ], instruction_bytes[ 1 ], instruction_bytes[ 2 ], instruction_bytes[ 3 ],
						  instruction_bytes[ 4 ], instruction_bytes[ 5 ], instruction_bytes[ 6 ], instruction_bytes[ 7 ] );
			return this->handle_exception ( address, 6, 0, false );
		}

		cache_entry.address = address;
		std::memcpy ( cache_entry.bytes, instruction_bytes, sizeof ( instruction_bytes ) );
		cache_entry.valid = true;
	}

	instruction& instr = cache_entry.instr;
	instr.address = address;

	if ( instr.length == 0 || instr.length > 15 )
	{
		this->log ( "[emu] FAIL invalid length rip=0x%llx (ida: 0x%llx) len=%u bytes=%02x %02x %02x %02x %02x\n",
					static_cast< unsigned long long > ( address ),
			  static_cast< unsigned long long > ( 0x180000000 + address - this->m_base ),
					  static_cast< unsigned > ( instr.length ),
					  instruction_bytes[ 0 ], instruction_bytes[ 1 ],
					  instruction_bytes[ 2 ], instruction_bytes[ 3 ],
					  instruction_bytes[ 4 ] );
		return this->handle_exception ( address, 6, 0, false );
	}

	this->log ( "[emu] rip=0x%llx (ida: 0x%llx) type=%d len=%u\n",
				static_cast< unsigned long long > ( address ),
				static_cast< unsigned long long > ( 0x180000000 + address - this->m_base ),
				static_cast< int > ( instr.type ),
				static_cast< unsigned > ( instr.length ) );

	if ( !this->execute ( instr ) )
	{
		if ( this->m_cpu.exception_pending )
		{
			const auto saved_rip = this->m_cpu.exception_saved_rip;
			const auto vector = this->m_cpu.exception_vector;
			const auto error_code = this->m_cpu.exception_error_code;
			const bool has_error_code = this->m_cpu.exception_has_error_code;
			this->m_cpu.exception_pending = false;
			return this->handle_exception ( saved_rip, vector, error_code, has_error_code );
		}

		if ( this->m_memory.has_last_fault ( ) )
		{
			const std::uint64_t fault_code = ( this->m_memory.get_last_fault_was_write ( ) ? 2ULL : 0ULL ) | 4ULL;
			return this->handle_exception ( address, 14, fault_code, true );
		}

		this->log ( "[emu] unsupported execute rip=0x%llx type=%d: #UD\n",
					  static_cast< unsigned long long > ( address ),
					  static_cast< int > ( instr.type ) );
		return this->handle_exception ( address, 6, 0, false );
	}

	if ( this->m_debug )
	{
		this->push_trace ( address, instruction_bytes, instr.length, static_cast< std::uint16_t > ( instr.type ) );
	}

	if ( this->m_step_hook )
	{
		this->m_step_hook ( address, instruction_bytes, instr.length, static_cast< std::uint32_t > ( instr.type ) );
	}

	if ( !this->is_control_flow_instruction ( instr.type ) )
	{
		this->m_cpu.instr = instr;
		this->m_cpu.rip = address + instr.length;
	}

	if ( this->m_cpu.is_32 )
	{
		this->m_cpu.rip &= 0xFFFFFFFFULL;
	}

	if ( this->m_cpu.get_flag ( cpu_state::flag_tf ) )
	{
		/* Trap flag: #DB after the instruction, saved RIP = next instruction. */
		const std::uint64_t trap_rip = this->m_cpu.rip;
		if ( this->m_exception_handler == 0 )
		{
			this->m_last_step_executed = true;
		}
		return this->handle_exception ( trap_rip, 1, 0, false );
	}

	return true;
}

inline auto emulator::run ( std::uint64_t start_address, std::uint64_t end_address, std::size_t max_instructions ) -> bool
{
	this->m_cpu.rip = start_address;
	this->m_should_stop = false;
	this->m_has_exception = false;
	this->m_exception_vector = 0;
	this->m_exception_error_code = 0;
	this->m_cpu.exception_pending = false;
	this->m_executed_count = 0;

	std::size_t instruction_count = 0;

	while ( !this->m_should_stop && instruction_count < max_instructions )
	{
		if ( this->m_cpu.rip == end_address )
		{
			this->m_executed_count = instruction_count;
			this->log ( "[emu] run OK at end_address after %zu instructions\n", instruction_count );
			return true;
		}

		if ( this->m_cpu.rip == 0 )
		{
			this->m_executed_count = instruction_count;
			this->log ( "[emu] run FAIL null rip at instruction_count=%zu\n", instruction_count );
			return false;
		}

		if ( !this->step ( this->m_cpu.rip ) )
		{
			if ( this->m_last_step_executed )
			{
				instruction_count++;
			}
			this->m_executed_count = instruction_count;
			this->log ( "[emu] run FAIL at instruction_count=%zu rip=0x%llx\n",
						instruction_count, static_cast< unsigned long long > ( this->m_cpu.rip ) );
			return false;
		}

		instruction_count++;
	}

	this->m_executed_count = instruction_count;
	if ( this->m_cpu.rip != end_address )
	{
		this->log ( "[emu] run FAIL budget exhausted after %zu instructions, rip=0x%llx (ida: 0x%llx) stopped=%d\n",
					instruction_count,
					static_cast< unsigned long long > ( this->m_cpu.rip ),
					static_cast< unsigned long long > ( 0x180000000 + this->m_cpu.rip - this->m_base ),
					this->m_should_stop ? 1 : 0 );
	}

	return this->m_cpu.rip == end_address;
}