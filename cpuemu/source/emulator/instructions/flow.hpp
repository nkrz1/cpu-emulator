#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include "../state.hpp"
#include "../handler.hpp"
#include "../decoder.hpp"

namespace instructions
{
	namespace jcc
	{
		inline auto should_jump ( const cpu_state& cpu, instruction_type type ) -> bool
		{
			const auto zf = cpu.get_flag ( cpu_state::flag_zf );
			const auto sf = cpu.get_flag ( cpu_state::flag_sf );
			const auto of = cpu.get_flag ( cpu_state::flag_of );
			const auto cf = cpu.get_flag ( cpu_state::flag_cf );
			const auto pf = cpu.get_flag ( cpu_state::flag_pf );

			switch ( type )
			{

				case instruction_type::je:
				case instruction_type::jz:
				{
					return zf;
				}

				case instruction_type::jne:
				case instruction_type::jnz:
				{
					return !zf;
				}

				case instruction_type::jg:
				{
					return !zf && ( sf == of );
				}

				case instruction_type::jge:
				{
					return sf == of;
				}

				case instruction_type::jl:
				{
					return sf != of;
				}

				case instruction_type::jle:
				{
					return zf || ( sf != of );
				}

				case instruction_type::ja:
				{
					return !cf && !zf;
				}

				case instruction_type::jae:
				{
					return !cf;
				}

				case instruction_type::jb:
				{
					return cf;
				}

				case instruction_type::jbe:
				{
					return cf || zf;
				}

				case instruction_type::js:
				{
					return sf;
				}

				case instruction_type::jns:
				{
					return !sf;
				}

				case instruction_type::jo:
				{
					return of;
				}

				case instruction_type::jno:
				{
					return !of;
				}

				case instruction_type::jp:
				{
					return pf;
				}

				case instruction_type::jnp:
				{
					return !pf;
				}

				default:
				{
					return false;
				}
			}
		}

		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 || instr.operands[ 0 ].type != operand_type::imm )
			{
				return false;
			}

			const auto rel_offset = static_cast< std::int64_t > ( instr.operands[ 0 ].imm );

			const auto next_instr = instr.address + instr.length;

			if ( instructions::jcc::should_jump ( cpu, instr.type ) )
			{

				const auto target = next_instr + rel_offset;
				cpu.rip = target;
			}
			else
			{

				cpu.rip = next_instr;
			}

			return true;
		}
	}

	namespace jcxz
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 || instr.operands[ 0 ].type != operand_type::imm )
			{
				return false;
			}

			const auto rcx = cpu.read_gpr ( 1 );
			bool is_zero = false;

			switch ( instr.type )
			{
				case instruction_type::jcxz:
				{
					is_zero = ( rcx & 0xFFFF ) == 0;
					break;
				}

				case instruction_type::jecxz:
				{
					is_zero = ( rcx & 0xFFFFFFFF ) == 0;
					break;
				}

				case instruction_type::jrcxz:
				{
					is_zero = rcx == 0;
					break;
				}

				default:
				{
					return false;
				}
			}

			const auto rel_offset = static_cast< std::int64_t >( instr.operands[ 0 ].imm );
			const auto next_instr = instr.address + instr.length;

			if ( is_zero )
			{
				cpu.rip = next_instr + rel_offset;
			}
			else
			{
				cpu.rip = next_instr;
			}

			return true;
		}
	}

	namespace loop
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 || instr.operands[ 0 ].type != operand_type::imm )
			{
				return false;
			}

			auto rcx = cpu.read_gpr ( 1 );
			bool zero = false;

			if ( instr.is_32 && instr.has_address_size )
			{
				const auto cx = static_cast< std::uint16_t > ( rcx ) - 1u;
				rcx = ( rcx & ~0xFFFFULL ) | cx;
				zero = ( cx == 0 );
			}
			else if ( instr.is_32 || instr.has_address_size )
			{
				const auto ecx = static_cast< std::uint32_t > ( rcx ) - 1u;
				rcx = ( rcx & ~0xFFFFFFFFULL ) | ecx;
				zero = ( ecx == 0 );
			}
			else
			{
				rcx -= 1;
				zero = ( rcx == 0 );
			}

			cpu.write_gpr ( 1, rcx );

			bool take = !zero;

			if ( instr.type == instruction_type::loope )
			{
				take = take && cpu.get_flag ( cpu_state::flag_zf );
			}
			else if ( instr.type == instruction_type::loopne )
			{
				take = take && !cpu.get_flag ( cpu_state::flag_zf );
			}

			const auto rel_offset = static_cast< std::int64_t >( instr.operands[ 0 ].imm );
			const auto next_instr = instr.address + instr.length;

			cpu.rip = take ? ( next_instr + rel_offset ) : next_instr;
			return true;
		}
	}

	namespace call
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			std::uint64_t target = 0;

			if ( instr.operands[ 0 ].type == operand_type::imm )
			{

				const auto rel_offset = static_cast< std::int64_t > ( instr.operands[ 0 ].imm );
				target = ( instr.address + instr.length ) + rel_offset;
			}
			else if ( instr.operands[ 0 ].type == operand_type::reg )
			{

				target = cpu.read_gpr ( instr.operands[ 0 ].reg );
			}
			else if ( instr.operands[ 0 ].type == operand_type::mem )
			{

				const auto address = cpu.calculate_memory_address ( instr.operands[ 0 ].mem, instr );
				if ( !mem.read ( address, &target, static_cast< std::size_t > ( instr.operands[ 0 ].size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			const auto return_address = instr.address + instr.length;

			auto rsp = cpu.read_gpr ( 4 );
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}

			rsp -= ss;

			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}

			if ( !mem.write ( rsp, &return_address, ss ) )
			{
				return false;
			}

			cpu.write_gpr ( 4, rsp );
			cpu.rip = target;

			return true;
		}
	}

	namespace pushfq
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			auto rsp = cpu.read_gpr ( 4 );
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}
			rsp -= ss;
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}
			cpu.write_gpr ( 4, rsp );
			const auto flags = cpu.rflags;
			return mem.write ( rsp, &flags, ss );
		}
	}

	namespace jmp
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			std::uint64_t target = 0;

			if ( instr.operands[ 0 ].type == operand_type::imm )
			{

				const auto rel_offset = static_cast< std::int64_t > ( instr.operands[ 0 ].imm );
				target = ( instr.address + instr.length ) + rel_offset;
			}
			else if ( instr.operands[ 0 ].type == operand_type::reg )
			{

				target = cpu.read_gpr ( instr.operands[ 0 ].reg );
			}
			else if ( instr.operands[ 0 ].type == operand_type::mem )
			{

				const auto address = cpu.calculate_memory_address ( instr.operands[ 0 ].mem, instr );
				if ( !mem.read ( address, &target, static_cast< std::size_t > ( instr.operands[ 0 ].size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			cpu.rip = target;

			return true;
		}
	}
}