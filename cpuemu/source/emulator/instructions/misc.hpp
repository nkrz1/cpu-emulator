#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include "../state.hpp"
#include "../handler.hpp"
#include "../decoder.hpp"

namespace instructions
{
	namespace detail
	{
		inline auto read_rm ( const cpu_state& cpu, const memory_handler& mem,
							  const operand& op, const instruction& instr, std::uint64_t& out ) -> bool
		{
			if ( op.type == operand_type::reg )
			{
				out = cpu.read_gpr ( op.reg );
				return true;
			}

			if ( op.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( op.mem, instr );
				return mem.read ( address, &out, static_cast< std::size_t >( op.size ) );
			}

			return false;
		}

		inline auto write_rm ( cpu_state& cpu, const memory_handler& mem,
							   const operand& op, const instruction& instr, std::uint64_t value ) -> bool
		{
			if ( op.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( op.reg, value, op.size );
				return true;
			}

			if ( op.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( op.mem, instr );
				return mem.write ( address, &value, static_cast< std::size_t >( op.size ) );
			}

			return false;
		}

		inline auto resolve_count ( const cpu_state& cpu, const operand& count_op, std::uint64_t& out ) -> bool
		{
			if ( count_op.type != operand_type::imm )
			{
				return false;
			}

			out = ( count_op.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : count_op.imm;
			return true;
		}

		inline auto size_mask ( operand_size size ) -> std::uint64_t
		{
			return ( size == operand_size::byte ) ? 0xFFULL :
				( size == operand_size::word ) ? 0xFFFFULL :
				( size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
		}
	}

	namespace xadd
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			if ( src.type != operand_type::reg )
			{
				return false;
			}

			std::uint64_t dst_value = 0;
			if ( !detail::read_rm ( cpu, mem, dst, instr, dst_value ) )
			{
				return false;
			}

			const auto mask = detail::size_mask ( dst.size );
			const auto sign_bit = ( mask >> 1 ) + 1;
			const auto a = cpu.read_gpr ( src.reg ) & mask;
			const auto b = dst_value & mask;

			const auto raw_sum = a + b;
			const bool carry_out = ( mask == 0xFFFFFFFFFFFFFFFFULL ) ? ( raw_sum < a ) : ( raw_sum > mask );
			const auto result = raw_sum & mask;

			cpu.update_flags_zsp ( result, dst.size );
			cpu.set_flag ( cpu_state::flag_cf, carry_out );
			cpu.set_flag ( cpu_state::flag_of, ( ( ~( a ^ b ) ) & ( a ^ result ) & sign_bit ) != 0 );

			cpu.write_gpr_sized ( src.reg, b, dst.size );

			return detail::write_rm ( cpu, mem, dst, instr, result );
		}
	}

	template< bool Left >
	inline auto double_shift ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
	{
		if ( instr.operand_count < 3 )
		{
			return false;
		}

		const auto& dst = instr.operands[ 0 ];
		const auto& src = instr.operands[ 1 ];

		std::uint64_t dst_value = 0;
		if ( !detail::read_rm ( cpu, mem, dst, instr, dst_value ) )
		{
			return false;
		}

		std::uint64_t src_value = 0;
		if ( !detail::read_rm ( cpu, mem, src, instr, src_value ) )
		{
			return false;
		}

		std::uint64_t count = 0;
		if ( !detail::resolve_count ( cpu, instr.operands[ 2 ], count ) )
		{
			return false;
		}

		const int bits = static_cast< int >( dst.size ) * 8;
		const auto mask = detail::size_mask ( dst.size );

		dst_value &= mask;
		src_value &= mask;
		count &= ( bits == 64 ) ? 0x3F : 0x1F;

		if ( count == 0 )
		{
			return true;
		}

		bool carry = false;
		std::uint64_t result = 0;

		if ( count >= static_cast< std::uint64_t >( bits ) )
		{
			carry = Left ? ( ( dst_value & 1ULL ) != 0 ) : ( ( ( dst_value >> ( bits - 1 ) ) & 1ULL ) != 0 );
			result = src_value;
		}
		else if constexpr ( Left )
		{
			carry = ( ( dst_value >> ( bits - count ) ) & 1ULL ) != 0;
			result = ( ( dst_value << count ) | ( src_value >> ( bits - count ) ) ) & mask;
		}
		else
		{
			carry = ( ( dst_value >> ( count - 1 ) ) & 1ULL ) != 0;
			result = ( ( dst_value >> count ) | ( src_value << ( bits - count ) ) ) & mask;
		}

		const bool msb_dst = ( ( dst_value >> ( bits - 1 ) ) & 1ULL ) != 0;
		const bool msb_res = ( ( result >> ( bits - 1 ) ) & 1ULL ) != 0;

		cpu.set_flag ( cpu_state::flag_cf, carry );
		cpu.set_flag ( cpu_state::flag_of, msb_dst != msb_res );
		cpu.update_flags_zsp ( result, dst.size );

		return detail::write_rm ( cpu, mem, dst, instr, result );
	}

	namespace shld
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return double_shift< true > ( cpu, mem, instr );
		}
	}

	namespace shrd
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return double_shift< false > ( cpu, mem, instr );
		}
	}

	template< bool Leading >
	inline auto bit_scan_count ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
	{
		if ( instr.operand_count < 2 )
		{
			return false;
		}

		const auto& dst = instr.operands[ 0 ];
		const auto& src = instr.operands[ 1 ];

		std::uint64_t value = 0;
		if ( !detail::read_rm ( cpu, mem, src, instr, value ) )
		{
			return false;
		}

		const int bits = static_cast< int >( dst.size ) * 8;
		const auto mask = detail::size_mask ( dst.size );
		value &= mask;

		const bool source_zero = ( value == 0 );
		std::uint64_t result = static_cast< std::uint64_t >( bits );

		if ( !source_zero )
		{
			if constexpr ( Leading )
			{
				for ( int i = bits - 1; i >= 0; i-- )
				{
					if ( ( ( value >> i ) & 1ULL ) != 0 )
					{
						result = static_cast< std::uint64_t >( bits - 1 - i );
						break;
					}
				}
			}
			else
			{
				for ( int i = 0; i < bits; i++ )
				{
					if ( ( ( value >> i ) & 1ULL ) != 0 )
					{
						result = static_cast< std::uint64_t >( i );
						break;
					}
				}
			}
		}

		cpu.set_flag ( cpu_state::flag_cf, source_zero );
		cpu.set_flag ( cpu_state::flag_zf, result == 0 );
		cpu.set_flag ( cpu_state::flag_of, false );
		cpu.set_flag ( cpu_state::flag_sf, false );
		cpu.set_flag ( cpu_state::flag_pf, false );

		return detail::write_rm ( cpu, mem, dst, instr, result );
	}

	namespace lzcnt
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return bit_scan_count< true > ( cpu, mem, instr );
		}
	}

	namespace tzcnt
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return bit_scan_count< false > ( cpu, mem, instr );
		}
	}

	namespace popcnt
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
			if ( !detail::read_rm ( cpu, mem, src, instr, value ) )
			{
				return false;
			}

			const int bits = static_cast< int >( dst.size ) * 8;
			value &= detail::size_mask ( dst.size );

			std::uint64_t result = 0;

			for ( int i = 0; i < bits; i++ )
			{
				if ( ( ( value >> i ) & 1ULL ) != 0 )
				{
					result++;
				}
			}

			cpu.set_flag ( cpu_state::flag_zf, result == 0 );
			cpu.set_flag ( cpu_state::flag_cf, false );
			cpu.set_flag ( cpu_state::flag_of, false );
			cpu.set_flag ( cpu_state::flag_sf, false );
			cpu.set_flag ( cpu_state::flag_af, false );
			cpu.set_flag ( cpu_state::flag_pf, false );

			return detail::write_rm ( cpu, mem, dst, instr, result );
		}
	}

	namespace flags
	{
		inline auto clc ( cpu_state& cpu, const instruction& ) -> bool
		{
			cpu.set_flag ( cpu_state::flag_cf, false );
			return true;
		}

		inline auto stc ( cpu_state& cpu, const instruction& ) -> bool
		{
			cpu.set_flag ( cpu_state::flag_cf, true );
			return true;
		}

		inline auto cmc ( cpu_state& cpu, const instruction& ) -> bool
		{
			cpu.set_flag ( cpu_state::flag_cf, !cpu.get_flag ( cpu_state::flag_cf ) );
			return true;
		}

		inline auto cld ( cpu_state& cpu, const instruction& ) -> bool
		{
			cpu.set_flag ( cpu_state::flag_df, false );
			return true;
		}

		inline auto std_instr ( cpu_state& cpu, const instruction& ) -> bool
		{
			cpu.set_flag ( cpu_state::flag_df, true );
			return true;
		}

		inline auto cli ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			cpu.raise_exception ( instr.address, 13, 0, true );
			return false;
		}

		inline auto sti ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			cpu.raise_exception ( instr.address, 13, 0, true );
			return false;
		}

		inline auto lahf ( cpu_state& cpu, const instruction& ) -> bool
		{
			const std::uint64_t value =
				( cpu.get_flag ( cpu_state::flag_sf ) ? 0x80ULL : 0ULL ) |
				( cpu.get_flag ( cpu_state::flag_zf ) ? 0x40ULL : 0ULL ) |
				( cpu.get_flag ( cpu_state::flag_af ) ? 0x10ULL : 0ULL ) |
				( cpu.get_flag ( cpu_state::flag_pf ) ? 0x04ULL : 0ULL ) |
				0x02ULL |
				( cpu.get_flag ( cpu_state::flag_cf ) ? 0x01ULL : 0ULL );

			cpu.gpr[ 0 ] = ( cpu.gpr[ 0 ] & ~0xFF00ULL ) | ( value << 8 );
			return true;
		}

		inline auto sahf ( cpu_state& cpu, const instruction& ) -> bool
		{
			const auto ah = static_cast< std::uint8_t > ( ( cpu.gpr[ 0 ] >> 8 ) & 0xFF );

			cpu.set_flag ( cpu_state::flag_cf, ( ah & 0x01 ) != 0 );
			cpu.set_flag ( cpu_state::flag_pf, ( ah & 0x04 ) != 0 );
			cpu.set_flag ( cpu_state::flag_af, ( ah & 0x10 ) != 0 );
			cpu.set_flag ( cpu_state::flag_zf, ( ah & 0x40 ) != 0 );
			cpu.set_flag ( cpu_state::flag_sf, ( ah & 0x80 ) != 0 );
			return true;
		}
	}

	namespace cwd
	{
		inline auto execute ( cpu_state& cpu, const instruction& ) -> bool
		{
			const auto ax = cpu.read_gpr ( 0 ) & 0xFFFF;
			const std::uint64_t dx = ( ax & 0x8000 ) != 0 ? 0xFFFFULL : 0ULL;

			cpu.write_gpr_sized ( 2, dx, operand_size::word );
			return true;
		}
	}

	namespace strings
	{
		inline auto execute_one ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			const auto elem = static_cast< std::size_t >( instr.operands[ 0 ].size );
			const auto mask = detail::size_mask ( instr.operands[ 0 ].size );
			const auto delta = cpu.get_flag ( cpu_state::flag_df )
				? -static_cast< std::int64_t >( elem )
				: static_cast< std::int64_t >( elem );

			const bool addr16 = instr.is_32 && instr.has_address_size;
			const bool addr32 = ( instr.is_32 && !instr.has_address_size ) || ( !instr.is_32 && instr.has_address_size );

			auto read_index = [ & ] ( std::uint8_t reg ) -> std::uint64_t
			{
				const auto value = cpu.read_gpr ( reg );
				if ( addr16 )
				{
					return value & 0xFFFFULL;
				}
				return addr32 ? ( value & 0xFFFFFFFFULL ) : value;
			};

			auto write_index = [ & ] ( std::uint8_t reg, std::uint64_t value ) -> void
			{
				if ( addr16 )
				{
					cpu.write_gpr ( reg, ( cpu.read_gpr ( reg ) & ~0xFFFFULL ) | ( value & 0xFFFFULL ) );
					return;
				}
				cpu.write_gpr ( reg, addr32 ? ( value & 0xFFFFFFFFULL ) : value );
			};

			std::uint64_t src_base = 0;
			if ( instr.has_segment_prefix )
			{
				if ( instr.segment_prefix == 0x64 )
				{
					src_base = cpu.fs_base;
				}
				else if ( instr.segment_prefix == 0x65 )
				{
					src_base = cpu.gs_base;
				}
			}

			switch ( instr.type )
			{
				case instruction_type::str_movs:
				{
					std::uint64_t value = 0;
					const auto rsi = read_index ( 6 );
					const auto rdi = read_index ( 7 );

					if ( !mem.read ( rsi + src_base, &value, elem ) || !mem.write ( rdi, &value, elem ) )
					{
						return false;
					}

					write_index ( 6, rsi + delta );
					write_index ( 7, rdi + delta );
					return true;
				}

				case instruction_type::str_stos:
				{
					const auto rdi = read_index ( 7 );
					const auto value = cpu.read_gpr ( 0 ) & mask;

					if ( !mem.write ( rdi, &value, elem ) )
					{
						return false;
					}

					write_index ( 7, rdi + delta );
					return true;
				}

				case instruction_type::str_lods:
				{
					std::uint64_t value = 0;
					const auto rsi = read_index ( 6 );

					if ( !mem.read ( rsi + src_base, &value, elem ) )
					{
						return false;
					}

					cpu.write_gpr_sized ( 0, value, instr.operands[ 0 ].size );
					write_index ( 6, rsi + delta );
					return true;
				}

				case instruction_type::str_cmps:
				case instruction_type::str_scas:
				{
					std::uint64_t a = 0;
					std::uint64_t b = 0;

					if ( instr.type == instruction_type::str_cmps )
					{
						const auto rsi = read_index ( 6 );
						const auto rdi = read_index ( 7 );

						if ( !mem.read ( rsi + src_base, &a, elem ) || !mem.read ( rdi, &b, elem ) )
						{
							return false;
						}

						write_index ( 6, rsi + delta );
						write_index ( 7, rdi + delta );
					}
					else
					{
						const auto rdi = read_index ( 7 );
						a = cpu.read_gpr ( 0 );

						if ( !mem.read ( rdi, &b, elem ) )
						{
							return false;
						}

						write_index ( 7, rdi + delta );
					}

					a &= mask;
					b &= mask;

					const auto result = ( a - b ) & mask;
					const auto sign_bit = ( mask >> 1 ) + 1;

					cpu.update_flags_zsp ( result, instr.operands[ 0 ].size );
					cpu.set_flag ( cpu_state::flag_cf, a < b );
					cpu.set_flag ( cpu_state::flag_of, ( ( a ^ b ) & ( a ^ result ) & sign_bit ) != 0 );
					return true;
				}

				default:
					return false;
			}
		}

		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			const bool repeated = instr.has_rep || instr.has_repne;

			if ( !repeated )
			{
				return execute_one ( cpu, mem, instr );
			}

			auto remaining = cpu.read_gpr ( 1 );

			if ( instr.is_32 && instr.has_address_size )
			{
				remaining &= 0xFFFFULL;
			}
			else if ( instr.is_32 || instr.has_address_size )
			{
				remaining &= 0xFFFFFFFFULL;
			}

			auto write_count = [ & ] ( std::uint64_t value ) -> void
			{
				if ( instr.is_32 && instr.has_address_size )
				{
					cpu.write_gpr ( 1, ( cpu.read_gpr ( 1 ) & ~0xFFFFULL ) | ( value & 0xFFFFULL ) );
					return;
				}
				cpu.write_gpr ( 1, value );
			};

			while ( remaining != 0 )
			{
				if ( !execute_one ( cpu, mem, instr ) )
				{
					write_count ( remaining );
					return false;
				}

				remaining--;
				write_count ( remaining );

				if ( instr.type == instruction_type::str_cmps || instr.type == instruction_type::str_scas )
				{
					const bool zf = cpu.get_flag ( cpu_state::flag_zf );
					const bool stop = instr.has_repne ? zf : !zf;

					if ( stop )
					{
						break;
					}
				}
			}

			return true;
		}
	}

	namespace popfq
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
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
			}
			cpu.write_gpr ( 4, rsp );

			cpu.set_flag ( cpu_state::flag_cf, ( value & ( 1ULL << 0 ) ) != 0 );
			cpu.set_flag ( cpu_state::flag_pf, ( value & ( 1ULL << 2 ) ) != 0 );
			cpu.set_flag ( cpu_state::flag_af, ( value & ( 1ULL << 4 ) ) != 0 );
			cpu.set_flag ( cpu_state::flag_zf, ( value & ( 1ULL << 6 ) ) != 0 );
			cpu.set_flag ( cpu_state::flag_sf, ( value & ( 1ULL << 7 ) ) != 0 );
			cpu.set_flag ( cpu_state::flag_df, ( value & ( 1ULL << 10 ) ) != 0 );
			cpu.set_flag ( cpu_state::flag_of, ( value & ( 1ULL << 11 ) ) != 0 );
			return true;
		}
	}

	namespace movnti
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			if ( src.type != operand_type::reg || dst.type != operand_type::mem )
			{
				return false;
			}

			std::uint64_t value = cpu.read_gpr ( src.reg );
			const auto address = cpu.calculate_memory_address ( dst.mem, instr );
			return mem.write ( address, &value, static_cast< std::size_t > ( dst.size ) );
		}
	}

	namespace xlat
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			auto addr = cpu.read_gpr ( 3 ) + ( cpu.read_gpr ( 0 ) & 0xFF );
			if ( instr.is_32 )
			{
				addr &= 0xFFFFFFFFULL;
			}
			std::uint8_t value = 0;
			if ( !mem.read ( addr, &value, 1 ) )
			{
				return false;
			}

			cpu.write_gpr ( 0, ( cpu.read_gpr ( 0 ) & ~0xFFULL ) | value );
			return true;
		}
	}

	namespace enter
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto alloc = instr.operands[ 0 ].imm & 0xFFFF;
			const auto level = static_cast< std::uint32_t > ( instr.operands[ 1 ].imm ) & 0x1F;

			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			auto rsp = cpu.read_gpr ( 4 );
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}
			auto push_value = [ & ] ( std::uint64_t v ) -> bool
			{
				rsp -= ss;
				if ( instr.is_32 )
				{
					rsp &= 0xFFFFFFFFULL;
				}
				return mem.write ( rsp, &v, ss );
			};

			if ( !push_value ( cpu.read_gpr ( 5 ) ) )
			{
				return false;
			}

			const auto frame = rsp;

			if ( level > 0 )
			{
				auto rbp = cpu.read_gpr ( 5 );
				for ( std::uint32_t i = 1; i < level; i++ )
				{
					rbp -= ss;
					if ( instr.is_32 )
					{
						rbp &= 0xFFFFFFFFULL;
					}
					std::uint64_t v = 0;
					if ( !mem.read ( rbp, &v, ss ) )
					{
						return false;
					}
					if ( !push_value ( v ) )
					{
						return false;
					}
				}
				if ( !push_value ( frame ) )
				{
					return false;
				}
			}

			rsp -= alloc;
			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}

			cpu.write_gpr ( 5, frame );
			cpu.write_gpr ( 4, rsp );
			return true;
		}
	}

	namespace pusha
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			auto rsp = cpu.read_gpr ( 4 );

			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}

			const auto original_rsp = rsp;

			for ( std::uint8_t i = 0; i < 8; i++ )
			{
				const std::uint64_t value = ( i == 4 ) ? original_rsp : cpu.read_gpr ( i );
				rsp -= ss;

				if ( instr.is_32 )
				{
					rsp &= 0xFFFFFFFFULL;
				}

				if ( !mem.write ( rsp, &value, ss ) )
				{
					return false;
				}
			}

			cpu.write_gpr ( 4, rsp );
			return true;
		}
	}

	namespace popa
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			const auto ss = static_cast< std::size_t > ( instr.stack_size );
			auto rsp = cpu.read_gpr ( 4 );

			if ( instr.is_32 )
			{
				rsp &= 0xFFFFFFFFULL;
			}

			for ( std::uint8_t i = 0; i < 8; i++ )
			{
				const auto reg = static_cast< std::uint8_t > ( 7 - i );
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

				if ( reg != 4 )
				{
					cpu.write_gpr ( reg, value );
				}
			}

			cpu.write_gpr ( 4, rsp );
			return true;
		}
	}

	namespace arpl
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			if ( src.type != operand_type::reg )
			{
				return false;
			}

			std::uint64_t value = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg ) & 0xFFFFULL;
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &value, 2 ) )
				{
					return false;
				}
				value &= 0xFFFFULL;
			}
			else
			{
				return false;
			}

			const auto source = cpu.read_gpr ( src.reg ) & 0xF;

			if ( ( value & 0xF ) < source )
			{
				value = ( value & 0xFFF0ULL ) | source;
				cpu.set_flag ( cpu_state::flag_zf, true );

				if ( dst.type == operand_type::reg )
				{
					cpu.write_gpr_sized ( dst.reg, value, operand_size::word );
				}
				else
				{
					const auto address = cpu.calculate_memory_address ( dst.mem, instr );
					if ( !mem.write ( address, &value, 2 ) )
					{
						return false;
					}
				}
			}
			else
			{
				cpu.set_flag ( cpu_state::flag_zf, false );
			}

			return true;
		}
	}
}
