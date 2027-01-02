#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include "../state.hpp"
#include "../handler.hpp"
#include "../decoder.hpp"

namespace instructions
{
	namespace mov
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			const auto size = dst.size;

			std::uint64_t value = 0;

			if ( src.type == operand_type::reg )
			{
				value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );

				if ( !mem.read ( address, &value, static_cast< std::size_t >( size ) ) )
				{
					return false;
				}
			}
			else if ( src.type == operand_type::imm )
			{

				value = src.imm;
			}
			else
			{
				return false;
			}

			if ( dst.type == operand_type::reg )
			{
				if ( size == operand_size::dword )
				{
					value &= 0xFFFFFFFF;
				}
				else if ( size == operand_size::byte )
				{
					value = ( cpu.read_gpr ( dst.reg ) & ~0xFFULL ) | ( value & 0xFF );
				}
				else if ( size == operand_size::word )
				{
					value = ( cpu.read_gpr ( dst.reg ) & ~0xFFFFULL ) | ( value & 0xFFFF );
				}

				cpu.write_gpr ( dst.reg, value );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );

				if ( !mem.write ( address, &value, static_cast< std::size_t >( size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			return true;
		}
	}

	namespace movsx
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::int64_t value = 0;

			if ( src.type == operand_type::reg )
			{

				const auto src_val = cpu.read_gpr ( src.reg );

				if ( src.size == operand_size::byte )
				{

					value = static_cast< std::int8_t >( src_val & 0xFF );
				}
				else if ( src.size == operand_size::word )
				{

					value = static_cast< std::int16_t >( src_val & 0xFFFF );
				}
				else if ( src.size == operand_size::dword )
				{

					value = static_cast< std::int32_t >( src_val & 0xFFFFFFFF );
				}
				else
				{
					return false;
				}
			}
			else if ( src.type == operand_type::mem )
			{

				const auto address = cpu.calculate_memory_address ( src.mem, instr );

				if ( src.size == operand_size::byte )
				{

					std::int8_t byte_val = 0;
					if ( !mem.read ( address, &byte_val, 1 ) )
					{
						return false;
					}
					value = byte_val;
				}
				else if ( src.size == operand_size::word )
				{

					std::int16_t word_val = 0;
					if ( !mem.read ( address, &word_val, 2 ) )
					{
						return false;
					}
					value = word_val;
				}
				else if ( src.size == operand_size::dword )
				{

					std::int32_t dword_val = 0;
					if ( !mem.read ( address, &dword_val, 4 ) )
					{
						return false;
					}
					value = dword_val;
				}
				else
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( dst.type == operand_type::reg )
			{
				if ( dst.size == operand_size::dword )
				{
					value = static_cast< std::uint32_t >( value );
				}

				cpu.write_gpr ( dst.reg, static_cast< std::uint64_t >( value ) );
			}
			else
			{
				return false;
			}

			return true;
		}
	}

	namespace movzx
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t value = 0;

			if ( src.type == operand_type::reg )
			{
				value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &value, static_cast< std::size_t >( src.size ) ) )
				{
					value = 0;
				}
			}
			else
			{
				return false;
			}

			if ( src.size == operand_size::byte )
			{

				value &= 0xFF;
			}
			else if ( src.size == operand_size::word )
			{

				value &= 0xFFFF;
			}

			if ( dst.type == operand_type::reg )
			{

				cpu.write_gpr ( dst.reg, value );
			}
			else
			{
				return false;
			}

			return true;
		}
	}

	namespace lea
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			if ( dst.type != operand_type::reg || src.type != operand_type::mem )
			{
				return false;
			}

			const auto address = cpu.calculate_effective_address ( src.mem, instr );

			cpu.write_gpr ( dst.reg, address );

			return true;
		}
	}

	namespace push
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& src = instr.operands[ 0 ];
			std::uint64_t value = 0;

			if ( src.type == operand_type::reg )
			{
				value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::imm )
			{
				value = src.imm;
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &value, static_cast< std::size_t > ( instr.stack_size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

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

			if ( !mem.write ( rsp, &value, ss ) )
			{
				return false;
			}

			cpu.write_gpr ( 4, rsp );

			return true;
		}
	}

	namespace pop
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];

			if ( dst.type != operand_type::reg && dst.type != operand_type::mem )
			{
				return false;
			}

			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			auto rsp = cpu.read_gpr ( 4 );
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}

			std::uint64_t value = 0;
			if ( !mem.read ( rsp, &value, ss ) )
			{
				return false;
			}

			rsp += ss;
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
				value &= 0xFFFFFFFFULL;
			}
			cpu.write_gpr ( 4, rsp );

			if ( dst.type == operand_type::reg )
			{
				if ( ss == 2 )
				{
					cpu.write_gpr_sized ( dst.reg, value, operand_size::word );
				}
				else
				{
					cpu.write_gpr ( dst.reg, value );
				}
			}
			else
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &value, ss ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace xchg
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& op1 = instr.operands[ 0 ];
			const auto& op2 = instr.operands[ 1 ];

			std::uint64_t val1 = 0;
			std::uint64_t val2 = 0;

			if ( op1.type == operand_type::reg )
			{
				val1 = cpu.read_gpr ( op1.reg );
			}
			else if ( op1.type == operand_type::mem )
			{
				const auto addr1 = cpu.calculate_memory_address ( op1.mem, instr );
				if ( !mem.read ( addr1, &val1, static_cast< std::size_t >( op1.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( op2.type == operand_type::reg )
			{
				val2 = cpu.read_gpr ( op2.reg );
			}
			else if ( op2.type == operand_type::mem )
			{
				const auto addr2 = cpu.calculate_memory_address ( op2.mem, instr );
				if ( !mem.read ( addr2, &val2, static_cast< std::size_t >( op2.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( op1.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( op1.reg, val2, op1.size );
			}
			else if ( op1.type == operand_type::mem )
			{
				const auto addr1 = cpu.calculate_memory_address ( op1.mem, instr );
				if ( !mem.write ( addr1, &val2, static_cast< std::size_t >( op1.size ) ) )
				{
					return false;
				}
			}

			if ( op2.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( op2.reg, val1, op2.size );
			}
			else if ( op2.type == operand_type::mem )
			{
				const auto addr2 = cpu.calculate_memory_address ( op2.mem, instr );
				if ( !mem.write ( addr2, &val1, static_cast< std::size_t >( op2.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}
}