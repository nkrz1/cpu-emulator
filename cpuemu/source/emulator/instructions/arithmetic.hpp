#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include "../state.hpp"
#include "../handler.hpp"
#include "../decoder.hpp"

#if defined(_MSC_VER)
#include <intrin.h>
#if defined(_M_X64) || defined(_M_ARM64)
#pragma intrinsic(_umul128, _mul128)
#else
namespace portable_mul
{
	inline auto umul128 ( std::uint64_t a, std::uint64_t b, std::uint64_t* high ) -> std::uint64_t
	{
		const std::uint64_t a_lo = a & 0xFFFFFFFFULL;
		const std::uint64_t a_hi = a >> 32;
		const std::uint64_t b_lo = b & 0xFFFFFFFFULL;
		const std::uint64_t b_hi = b >> 32;

		const std::uint64_t p0 = a_lo * b_lo;
		const std::uint64_t p1 = a_lo * b_hi;
		const std::uint64_t p2 = a_hi * b_lo;
		const std::uint64_t p3 = a_hi * b_hi;

		const std::uint64_t mid = ( p0 >> 32 ) + ( p1 & 0xFFFFFFFFULL ) + ( p2 & 0xFFFFFFFFULL );
		const std::uint64_t low = ( p0 & 0xFFFFFFFFULL ) | ( mid << 32 );
		const std::uint64_t hi = p3 + ( p1 >> 32 ) + ( p2 >> 32 ) + ( mid >> 32 );

		if ( high != nullptr )
		{
			*high = hi;
		}
		return low;
	}

	inline auto mul128 ( std::int64_t a, std::int64_t b, std::int64_t* high ) -> std::int64_t
	{
		std::uint64_t hi = 0;
		const std::uint64_t low = umul128 ( static_cast< std::uint64_t > ( a ), static_cast< std::uint64_t > ( b ), &hi );

		if ( ( a < 0 ) != ( b < 0 ) )
		{
			const std::uint64_t neg_low = ~low + 1;
			const std::uint64_t neg_hi = ~hi + ( neg_low == 0 ? 1ULL : 0ULL );
			if ( high != nullptr )
			{
				*high = static_cast< std::int64_t > ( neg_hi );
			}
			return static_cast< std::int64_t > ( neg_low );
		}

		if ( high != nullptr )
		{
			*high = static_cast< std::int64_t > ( hi );
		}
		return static_cast< std::int64_t > ( low );
	}
}
#define _umul128 portable_mul::umul128
#define _mul128 portable_mul::mul128
#endif
#endif

namespace math_detail
{
	inline auto udiv128 ( std::uint64_t hi, std::uint64_t lo, std::uint64_t divisor, std::uint64_t* remainder ) -> std::uint64_t
	{
		std::uint64_t quotient = 0;
		std::uint64_t rem = hi;

		for ( int i = 63; i >= 0; --i )
		{
			const std::uint64_t bit = ( lo >> i ) & 1ULL;
			const bool carry = ( rem & 0x8000000000000000ULL ) != 0;
			rem = ( rem << 1 ) | bit;

			if ( carry || rem >= divisor )
			{
				rem -= divisor;
				quotient |= ( 1ULL << i );
			}
		}

		if ( remainder != nullptr )
		{
			*remainder = rem;
		}

		return quotient;
	}
}

namespace instructions
{
	namespace cmpxchg
	{
		inline auto execute ( cpu_state& cpu, memory_handler& memory, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = dst.size;

			std::uint64_t dest_value = 0;
			if ( dst.type == operand_type::reg )
			{
				dest_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !memory.read ( address, &dest_value, static_cast< int >( size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t src_value = 0;
			if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else
			{
				return false;
			}

			std::uint64_t acc_value = cpu.read_gpr ( 0 );

			std::uint64_t mask = 0xFFFFFFFFFFFFFFFF;
			if ( size == operand_size::byte )
			{
				mask = 0xFF;
			}
			else if ( size == operand_size::word )
			{
				mask = 0xFFFF;
			}
			else if ( size == operand_size::dword )
			{
				mask = 0xFFFFFFFF;
			}

			dest_value &= mask;
			src_value &= mask;
			acc_value &= mask;

			const bool equal = ( acc_value == dest_value );

			if ( equal )
			{
				cpu.set_flag ( cpu_state::flag_zf, true );

				if ( dst.type == operand_type::reg )
				{
					if ( size == operand_size::dword || size == operand_size::qword )
					{
						cpu.write_gpr ( dst.reg, src_value );
					}
					else
					{
						std::uint64_t reg_val = cpu.read_gpr ( dst.reg );
						reg_val = ( reg_val & ~mask ) | ( src_value & mask );
						cpu.write_gpr ( dst.reg, reg_val );
					}
				}
				else if ( dst.type == operand_type::mem )
				{
					const auto address = cpu.calculate_memory_address ( dst.mem, instr );
					if ( !memory.write ( address, &src_value, static_cast< int >( size ) ) )
					{
						return false;
					}
				}
			}
			else
			{
				cpu.set_flag ( cpu_state::flag_zf, false );

				if ( size == operand_size::dword || size == operand_size::qword )
				{
					cpu.write_gpr ( 0, dest_value );
				}
				else
				{
					std::uint64_t rax = cpu.read_gpr ( 0 );
					rax = ( rax & ~mask ) | ( dest_value & mask );
					cpu.write_gpr ( 0, rax );
				}
			}

			std::uint64_t result = acc_value - dest_value;
			cpu.update_flags_zsp ( result & mask, size );
			cpu.set_flag ( cpu_state::flag_cf, acc_value < dest_value );

			return true;
		}
	}

	namespace cmpxchg8b
	{
		inline auto execute ( cpu_state& cpu, memory_handler& memory, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 || instr.operands[ 0 ].type != operand_type::mem )
			{
				return false;
			}

			const auto address = cpu.calculate_memory_address ( instr.operands[ 0 ].mem, instr );

			std::uint32_t mem_lo = 0, mem_hi = 0;
			if ( !memory.read ( address, &mem_lo, 4 ) ||
				 !memory.read ( address + 4, &mem_hi, 4 ) )
			{
				return false;
			}

			const auto eax = static_cast< std::uint32_t > ( cpu.read_gpr ( 0 ) );
			const auto ecx = static_cast< std::uint32_t > ( cpu.read_gpr ( 1 ) );
			const auto edx = static_cast< std::uint32_t > ( cpu.read_gpr ( 2 ) );
			const auto ebx = static_cast< std::uint32_t > ( cpu.read_gpr ( 3 ) );

			if ( eax == mem_lo && edx == mem_hi )
			{
				cpu.set_flag ( cpu_state::flag_zf, true );

				if ( !memory.write ( address, &ebx, 4 ) ||
					 !memory.write ( address + 4, &ecx, 4 ) )
				{
					return false;
				}
			}
			else
			{
				cpu.set_flag ( cpu_state::flag_zf, false );
				cpu.write_gpr ( 0, mem_lo );
				cpu.write_gpr ( 2, mem_hi );
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}
	}

	namespace cmpxchg16b
	{
		inline auto execute ( cpu_state& cpu, memory_handler& memory, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 || instr.operands[ 0 ].type != operand_type::mem )
			{
				return false;
			}

			const auto address = cpu.calculate_memory_address ( instr.operands[ 0 ].mem, instr );

			std::uint64_t mem_lo = 0, mem_hi = 0;
			if ( !memory.read ( address, &mem_lo, 8 ) ||
				 !memory.read ( address + 8, &mem_hi, 8 ) )
			{
				return false;
			}

			const std::uint64_t rax = cpu.read_gpr ( 0 );
			const std::uint64_t rcx = cpu.read_gpr ( 1 );
			const std::uint64_t rdx = cpu.read_gpr ( 2 );
			const std::uint64_t rbx = cpu.read_gpr ( 3 );

			if ( rax == mem_lo && rdx == mem_hi )
			{
				cpu.set_flag ( cpu_state::flag_zf, true );

				if ( !memory.write ( address, &rbx, 8 ) ||
					 !memory.write ( address + 8, &rcx, 8 ) )
				{
					return false;
				}
			}
			else
			{
				cpu.set_flag ( cpu_state::flag_zf, false );
				cpu.write_gpr ( 0, mem_lo );
				cpu.write_gpr ( 2, mem_hi );
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}
	}

	namespace inc
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& operand = instr.operands[ 0 ];
			std::uint64_t value = 0;

			if ( operand.type == operand_type::reg )
			{
				value = cpu.read_gpr ( operand.reg );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t result = value + 1;

			if ( operand.size == operand_size::byte )
			{
				result &= 0xFF;
			}
			else if ( operand.size == operand_size::word )
			{
				result &= 0xFFFF;
			}
			else if ( operand.size == operand_size::dword )
			{
				result &= 0xFFFFFFFF;
			}

			cpu.update_flags_zsp ( result, operand.size );
			cpu.update_af_add ( value, 1, 0 );
			{
				const auto mask = ( operand.size == operand_size::byte ) ? 0xFFULL :
					( operand.size == operand_size::word ) ? 0xFFFFULL :
					( operand.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
				const auto sign_max = ( mask >> 1 );
				cpu.set_flag ( cpu_state::flag_of, ( value & mask ) == sign_max );
			}

			if ( operand.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( operand.reg, result, operand.size );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace dec
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& operand = instr.operands[ 0 ];
			std::uint64_t value = 0;

			if ( operand.type == operand_type::reg )
			{
				value = cpu.read_gpr ( operand.reg );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t result = value - 1;

			if ( operand.size == operand_size::byte )
			{
				result &= 0xFF;
			}
			else if ( operand.size == operand_size::word )
			{
				result &= 0xFFFF;
			}
			else if ( operand.size == operand_size::dword )
			{
				result &= 0xFFFFFFFF;
			}

			cpu.update_flags_zsp ( result, operand.size );
			cpu.update_af_sub ( value, 1, 0 );
			{
				const auto mask = ( operand.size == operand_size::byte ) ? 0xFFULL :
					( operand.size == operand_size::word ) ? 0xFFFFULL :
					( operand.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
				const auto sign_min = ( mask >> 1 ) + 1;
				cpu.set_flag ( cpu_state::flag_of, ( value & mask ) == sign_min );
			}

			if ( operand.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( operand.reg, result, operand.size );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace neg
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& operand = instr.operands[ 0 ];
			std::uint64_t value = 0;

			if ( operand.type == operand_type::reg )
			{
				value = cpu.read_gpr ( operand.reg );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto mask = ( operand.size == operand_size::byte ) ? 0xFFULL :
				( operand.size == operand_size::word ) ? 0xFFFFULL :
				( operand.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
			const auto sign_bit = ( mask >> 1 ) + 1;

			const std::uint64_t result = ( ( ~value ) + 1 ) & mask;

			cpu.set_flag ( cpu_state::flag_cf, value != 0 );
			cpu.set_flag ( cpu_state::flag_of, ( value & mask ) == sign_bit );
			cpu.update_flags_zsp ( result, operand.size );
			cpu.update_af_sub ( 0, value, 0 );

			if ( operand.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( operand.reg, result, operand.size );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace add
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t src_value = 0;
			if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, static_cast< std::size_t >( src.size ) ) )
				{
					src_value = 0;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t dst_value = 0;
			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, static_cast< std::size_t >( dst.size ) ) )
				{
					dst_value = 0;
				}
			}
			else
			{
				return false;
			}

			const auto mask = ( dst.size == operand_size::byte ) ? 0xFFULL :
				( dst.size == operand_size::word ) ? 0xFFFFULL :
				( dst.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
			const auto sign_bit = ( mask >> 1 ) + 1;

			const auto a = dst_value & mask;
			const auto b = src_value & mask;

			const auto raw_sum = a + b;
			const bool carry_out = ( mask == 0xFFFFFFFFFFFFFFFFULL ) ? ( raw_sum < a ) : ( raw_sum > mask );
			const std::uint64_t result = raw_sum & mask;

			cpu.update_flags_zsp ( result, dst.size );
			cpu.update_af_add ( a, b, 0 );
			cpu.set_flag ( cpu_state::flag_cf, carry_out );
			cpu.set_flag ( cpu_state::flag_of, ( ( ~( a ^ b ) ) & ( a ^ result ) & sign_bit ) != 0 );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				mem.write ( address, &result, static_cast< std::size_t >( dst.size ) );
			}

			return true;
		}
	}

	namespace adc
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t src_value = 0;
			if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, static_cast< std::size_t >( src.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t dst_value = 0;
			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto mask = ( dst.size == operand_size::byte ) ? 0xFFULL :
				( dst.size == operand_size::word ) ? 0xFFFFULL :
				( dst.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
			const auto sign_bit = ( mask >> 1 ) + 1;

			const auto carry = cpu.get_flag ( cpu_state::flag_cf ) ? 1ULL : 0ULL;
			const auto a = dst_value & mask;
			const auto b = src_value & mask;

			std::uint64_t result = 0;
			bool carry_out = false;

			if ( mask == 0xFFFFFFFFFFFFFFFFULL )
			{
				const auto partial = a + b;
				const auto partial_carry = partial < a;

				result = partial + carry;
				carry_out = partial_carry || ( result < partial );
			}
			else
			{
				const auto raw_sum = a + b + carry;

				result = raw_sum & mask;
				carry_out = raw_sum > mask;
			}

			cpu.update_flags_zsp ( result, dst.size );
			cpu.update_af_add ( a, b, carry );
			cpu.set_flag ( cpu_state::flag_cf, carry_out );
			cpu.set_flag ( cpu_state::flag_of, ( ( ~( a ^ b ) ) & ( a ^ result ) & sign_bit ) != 0 );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace sub
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t src_value = 0;
			if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, static_cast< std::size_t >( src.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t dst_value = 0;
			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto mask = ( dst.size == operand_size::byte ) ? 0xFFULL :
				( dst.size == operand_size::word ) ? 0xFFFFULL :
				( dst.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;

			dst_value &= mask;
			src_value &= mask;

			const std::uint64_t result = ( dst_value - src_value ) & mask;

			cpu.update_flags_zsp ( result, dst.size );
			cpu.update_af_sub ( dst_value, src_value, 0 );

			cpu.set_flag ( cpu_state::flag_cf, dst_value < src_value );

			const bool dst_sign = ( dst_value >> ( size * 8 - 1 ) ) & 1;
			const bool src_sign = ( src_value >> ( size * 8 - 1 ) ) & 1;
			const bool res_sign = ( result >> ( size * 8 - 1 ) ) & 1;
			cpu.set_flag ( cpu_state::flag_of, dst_sign != src_sign && dst_sign != res_sign );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace sbb
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t src_value = 0;
			if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, static_cast< std::size_t >( src.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t dst_value = 0;
			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto mask = ( dst.size == operand_size::byte ) ? 0xFFULL :
				( dst.size == operand_size::word ) ? 0xFFFFULL :
				( dst.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
			const auto sign_bit = ( mask >> 1 ) + 1;

			const auto carry = cpu.get_flag ( cpu_state::flag_cf ) ? 1ULL : 0ULL;
			const auto a = dst_value & mask;
			const auto b = src_value & mask;

			const auto partial = a - b;
			const bool borrow_out = ( a < b ) || ( partial < carry );
			const std::uint64_t result = ( partial - carry ) & mask;

			cpu.update_flags_zsp ( result, dst.size );
			cpu.update_af_sub ( a, b, carry );
			cpu.set_flag ( cpu_state::flag_cf, borrow_out );
			cpu.set_flag ( cpu_state::flag_of, ( ( a ^ b ) & ( a ^ result ) & sign_bit ) != 0 );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace mul
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& src = instr.operands[ 0 ];
			const auto size = static_cast< int > ( src.size );

			std::uint64_t rax_value = cpu.read_gpr ( 0 );
			std::uint64_t src_value = 0;

			if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( size == 1 )
			{
				const auto a = cpu.read_gpr ( 0 ) & 0xFF;
				const auto b = src_value & 0xFF;
				const auto result = a * b;

				cpu.write_gpr_sized ( 0, result, operand_size::word );
				cpu.set_flag ( cpu_state::flag_cf, ( result & 0xFF00 ) != 0 );
				cpu.set_flag ( cpu_state::flag_of, ( result & 0xFF00 ) != 0 );
			}
			else if ( size == 2 )
			{
				const auto a = cpu.read_gpr ( 0 ) & 0xFFFF;
				const auto b = src_value & 0xFFFF;
				const auto result = a * b;

				cpu.write_gpr_sized ( 0, result & 0xFFFF, operand_size::word );
				cpu.write_gpr_sized ( 2, ( result >> 16 ) & 0xFFFF, operand_size::word );
				cpu.set_flag ( cpu_state::flag_cf, ( result >> 16 ) != 0 );
				cpu.set_flag ( cpu_state::flag_of, ( result >> 16 ) != 0 );
			}
			else if ( size == 4 )
			{
				const std::uint64_t result = ( rax_value & 0xFFFFFFFF ) * ( src_value & 0xFFFFFFFF );
				const std::uint32_t low = static_cast< std::uint32_t >( result & 0xFFFFFFFF );
				const std::uint32_t high = static_cast< std::uint32_t >( result >> 32 );

				cpu.write_gpr ( 0, low );
				cpu.write_gpr ( 2, high );

				cpu.set_flag ( cpu_state::flag_cf, high != 0 );
				cpu.set_flag ( cpu_state::flag_of, high != 0 );
			}
			else
			{
				std::uint64_t high = 0;
				std::uint64_t low = _umul128 ( rax_value, src_value, &high );

				cpu.write_gpr ( 0, low );
				cpu.write_gpr ( 2, high );

				cpu.set_flag ( cpu_state::flag_cf, high != 0 );
				cpu.set_flag ( cpu_state::flag_of, high != 0 );
			}

			return true;
		}
	}

	namespace imul
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			if ( instr.operand_count == 2 )
			{
				const auto& dst = instr.operands[ 0 ];
				const auto& src = instr.operands[ 1 ];

				std::int64_t dst_val = static_cast< std::int64_t > ( cpu.read_gpr ( dst.reg ) );
				std::int64_t src_val = 0;

				if ( src.type == operand_type::reg )
				{
					src_val = static_cast< std::int64_t >( cpu.read_gpr ( src.reg ) );
				}
				else if ( src.type == operand_type::mem )
				{
					const auto address = cpu.calculate_memory_address ( src.mem, instr );
					std::uint64_t temp = 0;
					if ( !mem.read ( address, &temp, static_cast< std::size_t >( src.size ) ) )
					{
						return false;
					}
					src_val = static_cast< std::int64_t >( temp );
				}
				else
				{
					return false;
				}

				if ( dst.size == operand_size::dword )
				{
					dst_val = static_cast< std::int32_t >( dst_val );
					src_val = static_cast< std::int32_t >( src_val );

					const std::int64_t full = dst_val * src_val;
					const std::int32_t result = static_cast< std::int32_t >( full );

					cpu.write_gpr ( dst.reg, static_cast< std::uint64_t >( static_cast< std::uint32_t >( result ) ) );

					const bool overflow = ( full != static_cast< std::int64_t >( result ) );
					cpu.set_flag ( cpu_state::flag_cf, overflow );
					cpu.set_flag ( cpu_state::flag_of, overflow );
				}
				else if ( dst.size == operand_size::word )
				{
					const auto a = static_cast< std::int16_t >( dst_val );
					const auto b = static_cast< std::int16_t >( src_val );

					const std::int32_t full = static_cast< std::int32_t >( a ) * b;
					const std::int16_t result = static_cast< std::int16_t >( full );

					cpu.write_gpr_sized ( dst.reg, static_cast< std::uint64_t >( static_cast< std::uint16_t >( result ) ), dst.size );

					const bool overflow = ( full != static_cast< std::int32_t >( result ) );
					cpu.set_flag ( cpu_state::flag_cf, overflow );
					cpu.set_flag ( cpu_state::flag_of, overflow );
				}
				else
				{
					std::int64_t high = 0;
					const std::int64_t low = _mul128 ( dst_val, src_val, &high );
					cpu.write_gpr ( dst.reg, static_cast< std::uint64_t >( low ) );

					const bool overflow = ( high != ( low >> 63 ? -1LL : 0LL ) );
					cpu.set_flag ( cpu_state::flag_cf, overflow );
					cpu.set_flag ( cpu_state::flag_of, overflow );
				}

				return true;
			}

			if ( instr.operand_count == 3 )
			{
				const auto& dst = instr.operands[ 0 ];
				const auto& src = instr.operands[ 1 ];
				const auto& imm = instr.operands[ 2 ];

				std::int64_t src_val = 0;
				if ( src.type == operand_type::reg )
				{
					src_val = static_cast< std::int64_t >( cpu.read_gpr ( src.reg ) );
				}
				else if ( src.type == operand_type::mem )
				{
					const auto addr = cpu.calculate_memory_address ( src.mem, instr );
					std::uint64_t temp = 0;
					if ( !mem.read ( addr, &temp, static_cast< std::size_t >( src.size ) ) )
					{
						return false;
					}
					src_val = static_cast< std::int64_t >( temp );
				}
				else
				{
					return false;
				}

				if ( dst.size == operand_size::word )
				{
					const auto a = static_cast< std::int16_t >( src_val );
					const auto b = static_cast< std::int16_t >( imm.imm );
					const std::int32_t full = static_cast< std::int32_t >( a ) * b;
					const std::int16_t result = static_cast< std::int16_t >( full );
					const bool overflow = ( full != static_cast< std::int32_t >( result ) );

					cpu.write_gpr_sized ( dst.reg, static_cast< std::uint64_t >( static_cast< std::uint16_t >( result ) ), dst.size );
					cpu.set_flag ( cpu_state::flag_cf, overflow );
					cpu.set_flag ( cpu_state::flag_of, overflow );
				}
				else if ( dst.size == operand_size::dword )
				{
					const auto a = static_cast< std::int32_t >( src_val );
					const auto b = static_cast< std::int32_t >( imm.imm );
					const std::int64_t full = static_cast< std::int64_t >( a ) * b;
					const std::int32_t result = static_cast< std::int32_t >( full );
					const bool overflow = ( full != static_cast< std::int64_t >( result ) );

					cpu.write_gpr_sized ( dst.reg, static_cast< std::uint64_t >( static_cast< std::uint32_t >( result ) ), dst.size );
					cpu.set_flag ( cpu_state::flag_cf, overflow );
					cpu.set_flag ( cpu_state::flag_of, overflow );
				}
				else
				{
					std::int64_t high = 0;
					const std::int64_t low = _mul128 ( src_val, static_cast< std::int64_t >( imm.imm ), &high );
					const bool overflow = ( high != ( low >> 63 ? -1LL : 0LL ) );

					cpu.write_gpr ( dst.reg, static_cast< std::uint64_t >( low ) );
					cpu.set_flag ( cpu_state::flag_cf, overflow );
					cpu.set_flag ( cpu_state::flag_of, overflow );
				}

				return true;
			}

			const auto& src = instr.operands[ 0 ];
			const auto size = static_cast< int >( src.size );

			std::int64_t rax_value = static_cast< std::int64_t >( cpu.read_gpr ( 0 ) );
			std::int64_t src_value = 0;

			if ( src.type == operand_type::reg )
			{
				src_value = static_cast< std::int64_t >( cpu.read_gpr ( src.reg ) );
			}
			else if ( src.type == operand_type::mem )
			{
				std::uint64_t temp = 0;
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &temp, size ) )
				{
					return false;
				}
				src_value = static_cast< std::int64_t >( temp );
			}
			else
			{
				return false;
			}

			if ( size == 1 )
			{
				const auto a = static_cast< std::int8_t >( cpu.read_gpr ( 0 ) & 0xFF );
				const auto b = static_cast< std::int8_t >( src_value & 0xFF );
				const std::int16_t full = static_cast< std::int16_t >( a ) * b;
				const std::int8_t low = static_cast< std::int8_t >( full );
				const bool overflow = ( full != static_cast< std::int16_t >( low ) );

				cpu.write_gpr_sized ( 0, static_cast< std::uint64_t >( static_cast< std::uint16_t >( full ) ), operand_size::word );
				cpu.set_flag ( cpu_state::flag_cf, overflow );
				cpu.set_flag ( cpu_state::flag_of, overflow );
			}
			else if ( size == 2 )
			{
				const auto a = static_cast< std::int16_t >( cpu.read_gpr ( 0 ) & 0xFFFF );
				const auto b = static_cast< std::int16_t >( src_value & 0xFFFF );
				const std::int32_t full = static_cast< std::int32_t >( a ) * b;
				const std::int16_t low = static_cast< std::int16_t >( full );
				const bool overflow = ( full != static_cast< std::int32_t >( low ) );

				cpu.write_gpr_sized ( 0, static_cast< std::uint64_t >( static_cast< std::uint16_t >( low ) ), operand_size::word );
				cpu.write_gpr_sized ( 2, static_cast< std::uint64_t >( static_cast< std::uint16_t >( static_cast< std::uint32_t >( full ) >> 16 ) ), operand_size::word );
				cpu.set_flag ( cpu_state::flag_cf, overflow );
				cpu.set_flag ( cpu_state::flag_of, overflow );
			}
			else if ( size == 4 )
			{
				const auto a = static_cast< std::int32_t >( cpu.read_gpr ( 0 ) & 0xFFFFFFFF );
				const auto b = static_cast< std::int32_t >( src_value & 0xFFFFFFFF );
				const std::int64_t full = static_cast< std::int64_t >( a ) * b;
				const std::int32_t low = static_cast< std::int32_t >( full );
				const std::int32_t high = static_cast< std::int32_t >( full >> 32 );
				const bool overflow = ( full != static_cast< std::int64_t >( low ) );

				cpu.write_gpr ( 0, static_cast< std::uint64_t >( static_cast< std::uint32_t >( low ) ) );
				cpu.write_gpr ( 2, static_cast< std::uint64_t >( static_cast< std::uint32_t >( high ) ) );
				cpu.set_flag ( cpu_state::flag_cf, overflow );
				cpu.set_flag ( cpu_state::flag_of, overflow );
			}
			else
			{
				std::int64_t high = 0;
				const std::int64_t low = _mul128 ( rax_value, src_value, &high );
				const bool overflow = ( high != ( low >> 63 ? -1LL : 0LL ) );

				cpu.write_gpr ( 0, static_cast< std::uint64_t >( low ) );
				cpu.write_gpr ( 2, static_cast< std::uint64_t >( high ) );
				cpu.set_flag ( cpu_state::flag_cf, overflow );
				cpu.set_flag ( cpu_state::flag_of, overflow );
			}

			return true;
		}
	}

	namespace div
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& src = instr.operands[ 0 ];
			const auto size = static_cast< int > ( src.size );

			std::uint64_t divisor = 0;
			if ( src.type == operand_type::reg )
			{
				divisor = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &divisor, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( divisor == 0 )
			{
				cpu.raise_exception ( instr.address, 0, 0 );
				return false;
			}

			if ( size == 1 )
			{
				const auto dividend = static_cast< std::uint32_t >( cpu.read_gpr ( 0 ) & 0xFFFF );
				const auto divisor8 = static_cast< std::uint32_t >( divisor & 0xFF );
				if ( divisor8 == 0 )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}
				const auto quotient = dividend / divisor8;
				const auto remainder = dividend % divisor8;

				if ( quotient > 0xFF )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				cpu.gpr[ 0 ] = ( cpu.gpr[ 0 ] & ~0xFFFFULL ) | ( ( remainder & 0xFF ) << 8 ) | ( quotient & 0xFF );
			}
			else if ( size == 2 )
			{
				const auto ax = static_cast< std::uint32_t >( cpu.read_gpr ( 0 ) & 0xFFFF );
				const auto dx = static_cast< std::uint32_t >( cpu.read_gpr ( 2 ) & 0xFFFF );
				const auto dividend = ( dx << 16 ) | ax;
				const auto divisor16 = static_cast< std::uint32_t >( divisor & 0xFFFF );
				if ( divisor16 == 0 )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}
				const auto quotient = dividend / divisor16;
				const auto remainder = dividend % divisor16;

				if ( quotient > 0xFFFF )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				cpu.write_gpr_sized ( 0, quotient, operand_size::word );
				cpu.write_gpr_sized ( 2, remainder, operand_size::word );
			}
			else if ( size == 8 )
			{
				std::uint64_t rax = cpu.read_gpr ( 0 );
				std::uint64_t rdx = cpu.read_gpr ( 2 );

				if ( rdx >= divisor )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				std::uint64_t quotient = rax / divisor;
				std::uint64_t remainder = rax % divisor;

				cpu.write_gpr ( 0, quotient );
				cpu.write_gpr ( 2, remainder );
			}
			else
			{
				std::uint32_t eax = static_cast< std::uint32_t >( cpu.read_gpr ( 0 ) & 0xFFFFFFFF );
				std::uint32_t edx = static_cast< std::uint32_t >( cpu.read_gpr ( 2 ) & 0xFFFFFFFF );
				std::uint32_t divisor32 = static_cast< std::uint32_t >( divisor & 0xFFFFFFFF );

				if ( divisor32 == 0 || edx >= divisor32 )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				std::uint64_t dividend = ( static_cast< std::uint64_t >( edx ) << 32 ) | eax;

				std::uint32_t quotient = static_cast< std::uint32_t >( dividend / divisor32 );
				std::uint32_t remainder = static_cast< std::uint32_t >( dividend % divisor32 );

				cpu.write_gpr ( 0, quotient );
				cpu.write_gpr ( 2, remainder );
			}

			return true;
		}
	}

	namespace idiv
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& src = instr.operands[ 0 ];
			const auto size = static_cast< int > ( src.size );

			std::int64_t divisor = 0;
			if ( src.type == operand_type::reg )
			{
				divisor = static_cast< std::int64_t >( cpu.read_gpr ( src.reg ) );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				std::uint64_t temp = 0;
				if ( !mem.read ( address, &temp, size ) )
				{
					return false;
				}
				divisor = static_cast< std::int64_t >( temp );
			}
			else
			{
				return false;
			}

			if ( size == 4 )
			{
				divisor = static_cast< std::int32_t >( divisor );
			}

			if ( divisor == 0 )
			{
				cpu.raise_exception ( instr.address, 0, 0 );
				return false;
			}

			if ( size == 1 )
			{
				const auto dividend = static_cast< std::int16_t >( cpu.read_gpr ( 0 ) & 0xFFFF );
				const auto divisor8 = static_cast< std::int8_t >( divisor & 0xFF );
				if ( divisor8 == 0 )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}
				const std::int16_t quotient = dividend / divisor8;
				const std::int16_t remainder = dividend % divisor8;

				if ( quotient < -128 || quotient > 127 )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				cpu.gpr[ 0 ] = ( cpu.gpr[ 0 ] & ~0xFFFFULL ) |
					( static_cast< std::uint64_t >( static_cast< std::uint8_t >( remainder ) ) << 8 ) |
					static_cast< std::uint8_t >( quotient );
			}
			else if ( size == 2 )
			{
				const auto ax = static_cast< std::uint32_t >( cpu.read_gpr ( 0 ) & 0xFFFF );
				const auto dx = static_cast< std::uint32_t >( cpu.read_gpr ( 2 ) & 0xFFFF );
				const auto dividend = static_cast< std::int32_t >( ( dx << 16 ) | ax );
				const auto divisor16 = static_cast< std::int16_t >( divisor & 0xFFFF );
				if ( divisor16 == 0 )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}
				const std::int32_t quotient = dividend / divisor16;
				const std::int32_t remainder = dividend % divisor16;

				if ( quotient < -32768 || quotient > 32767 )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				cpu.write_gpr_sized ( 0, static_cast< std::uint64_t >( static_cast< std::uint16_t >( quotient ) ), operand_size::word );
				cpu.write_gpr_sized ( 2, static_cast< std::uint64_t >( static_cast< std::uint16_t >( remainder ) ), operand_size::word );
			}
			else if ( size == 8 )
			{
				const std::uint64_t rax = cpu.read_gpr ( 0 );
				const std::uint64_t rdx = cpu.read_gpr ( 2 );
				const bool neg_dividend = ( rdx & 0x8000000000000000ULL ) != 0;

				std::uint64_t abs_lo = rax;
				std::uint64_t abs_hi = rdx;
				if ( neg_dividend )
				{
					abs_lo = ~rax + 1;
					abs_hi = ~rdx + ( abs_lo == 0 ? 1ULL : 0ULL );
				}

				const bool neg_divisor = divisor < 0;
				const std::uint64_t abs_divisor = neg_divisor ? ( ~static_cast< std::uint64_t >( divisor ) + 1ULL ) : static_cast< std::uint64_t >( divisor );

				if ( abs_hi >= abs_divisor )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				std::uint64_t rem_abs = 0;
				const std::uint64_t q_abs = math_detail::udiv128 ( abs_hi, abs_lo, abs_divisor, &rem_abs );
				const bool neg_result = neg_dividend != neg_divisor;

				if ( neg_result ? ( q_abs > 0x8000000000000000ULL ) : ( q_abs > 0x7FFFFFFFFFFFFFFFULL ) )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				const std::uint64_t quotient = neg_result ? ( ~q_abs + 1ULL ) : q_abs;
				const std::uint64_t remainder = neg_dividend ? ( ~rem_abs + 1ULL ) : rem_abs;

				cpu.write_gpr ( 0, quotient );
				cpu.write_gpr ( 2, remainder );
			}
			else
			{
				const std::int32_t eax = static_cast< std::int32_t >( cpu.read_gpr ( 0 ) & 0xFFFFFFFF );
				const std::int32_t edx = static_cast< std::int32_t >( cpu.read_gpr ( 2 ) & 0xFFFFFFFF );
				const std::int32_t divisor32 = static_cast< std::int32_t >( divisor );

				const std::int64_t dividend = ( static_cast< std::int64_t >( edx ) << 32 ) | static_cast< std::uint32_t >( eax );

				if ( divisor32 == -1 && dividend == INT64_MIN )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}

				const std::int64_t quotient64 = dividend / divisor32;
				if ( quotient64 < INT32_MIN || quotient64 > INT32_MAX )
				{
					cpu.raise_exception ( instr.address, 0, 0 );
					return false;
				}
				const std::int64_t remainder64 = dividend % divisor32;

				cpu.write_gpr ( 0, static_cast< std::uint32_t >( static_cast< std::int32_t >( quotient64 ) ) );
				cpu.write_gpr ( 2, static_cast< std::uint32_t >( static_cast< std::int32_t >( remainder64 ) ) );
			}

			return true;
		}
	}

	namespace and_instr
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t src_value = 0;
			if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, static_cast< std::size_t >( src.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t dst_value = 0;
			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t result = dst_value & src_value;

			if ( dst.size == operand_size::byte )
			{
				result &= 0xFF;
			}
			else if ( dst.size == operand_size::word )
			{
				result &= 0xFFFF;
			}
			else if ( dst.size == operand_size::dword )
			{
				result &= 0xFFFFFFFF;
			}

			cpu.update_flags_logic ( result, dst.size );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace or_instr
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t dst_value = 0;
			std::uint64_t src_value = 0;

			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( size == 4 )
			{
				dst_value &= 0xFFFFFFFF;
				src_value &= 0xFFFFFFFF;
			}

			std::uint64_t result = dst_value | src_value;

			if ( size == 4 )
			{
				result &= 0xFFFFFFFF;
			}

			cpu.update_flags_logic ( result, dst.size );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace xor_instr
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t dst_value = 0;
			std::uint64_t src_value = 0;

			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( size == 4 )
			{
				dst_value &= 0xFFFFFFFF;
				src_value &= 0xFFFFFFFF;
			}

			std::uint64_t result = dst_value ^ src_value;

			if ( size == 4 )
			{
				result &= 0xFFFFFFFF;
			}

			cpu.update_flags_logic ( result, dst.size );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace not_instr
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& operand = instr.operands[ 0 ];
			std::uint64_t value = 0;

			if ( operand.type == operand_type::reg )
			{
				value = cpu.read_gpr ( operand.reg );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t result = ~value;

			if ( operand.size == operand_size::byte )
			{
				result &= 0xFF;
			}
			else if ( operand.size == operand_size::word )
			{
				result &= 0xFFFF;
			}
			else if ( operand.size == operand_size::dword )
			{
				result &= 0xFFFFFFFF;
			}

			if ( operand.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( operand.reg, result, operand.size );
			}
			else if ( operand.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( operand.mem, instr );
				const auto size = static_cast< std::size_t >( operand.size );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace test
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t dst_value = 0;
			std::uint64_t src_value = 0;


			if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else
			{
				return false;
			}

			if ( src_value == 0 )
			{
				cpu.update_flags_logic ( 0, dst.size );
				cpu.rip = instr.address + instr.length;
				return true;
			}

			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto result = dst_value & src_value;
			cpu.update_flags_logic ( result, dst.size );
			cpu.rip = instr.address + instr.length;
			return true;
		}
	}

	namespace cmp
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t dst_value = 0;
			std::uint64_t src_value = 0;

			if ( dst.type == operand_type::reg )
			{
				dst_value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &dst_value, size ) )
				{
					dst_value = 0;
				}
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::reg )
			{
				src_value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::imm )
			{
				src_value = src.imm;
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &src_value, size ) )
				{
					src_value = 0;
				}
			}
			else
			{
				return false;
			}

			const auto mask = ( dst.size == operand_size::byte ) ? 0xFFULL :
				( dst.size == operand_size::word ) ? 0xFFFFULL :
				( dst.size == operand_size::dword ) ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;

			dst_value &= mask;
			src_value &= mask;

			const std::uint64_t result = ( dst_value - src_value ) & mask;

			cpu.update_flags_zsp ( result, dst.size );
			cpu.update_af_sub ( dst_value, src_value, 0 );

			cpu.set_flag ( cpu_state::flag_cf, dst_value < src_value );

			const bool dst_sign = ( dst_value >> ( size * 8 - 1 ) ) & 1;
			const bool src_sign = ( src_value >> ( size * 8 - 1 ) ) & 1;
			const bool res_sign = ( result >> ( size * 8 - 1 ) ) & 1;
			cpu.set_flag ( cpu_state::flag_of, dst_sign != src_sign && dst_sign != res_sign );

			return true;
		}
	}

	namespace shl
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t value = 0;
			std::uint64_t count = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::imm )
			{
				count = ( src.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : src.imm;
			}
			else
			{
				return false;
			}

			const int bits = size * 8;
			const std::uint64_t mask = ( bits == 64 ) ? ~0ULL : ( ( 1ULL << bits ) - 1ULL );

			value &= mask;
			count &= ( bits == 64 ) ? 0x3F : 0x1F;

			std::uint64_t result = value;

			if ( count != 0 )
			{
				bool carry = false;

				if ( count <= static_cast< std::uint64_t >( bits ) )
				{
					carry = ( ( value >> ( bits - count ) ) & 1ULL ) != 0;
				}

				result = ( count >= static_cast< std::uint64_t >( bits ) ) ? 0ULL : ( ( value << count ) & mask );

				const bool msb = ( ( result >> ( bits - 1 ) ) & 1ULL ) != 0;

				cpu.set_flag ( cpu_state::flag_cf, carry );
				cpu.set_flag ( cpu_state::flag_of, msb != carry );
				cpu.update_flags_zsp ( result, dst.size );
			}

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace shr
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t value = 0;
			std::uint64_t count = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::imm )
			{
				count = ( src.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : src.imm;
			}
			else
			{
				return false;
			}

			const int bits = size * 8;
			const std::uint64_t mask = ( bits == 64 ) ? ~0ULL : ( ( 1ULL << bits ) - 1ULL );

			value &= mask;
			count &= ( bits == 64 ) ? 0x3F : 0x1F;

			std::uint64_t result = value;

			if ( count != 0 )
			{
				bool carry = false;

				if ( count <= static_cast< std::uint64_t >( bits ) )
				{
					carry = ( ( value >> ( count - 1 ) ) & 1ULL ) != 0;
				}

				result = ( count >= static_cast< std::uint64_t >( bits ) ) ? 0ULL : ( ( value >> count ) & mask );

				const bool of = ( count == 1 ) && ( ( ( value >> ( bits - 1 ) ) & 1ULL ) != 0 );

				cpu.set_flag ( cpu_state::flag_cf, carry );
				cpu.set_flag ( cpu_state::flag_of, of );
				cpu.update_flags_zsp ( result, dst.size );
			}

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace sar
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::int64_t value = 0;
			std::uint64_t count = 0;

			if ( dst.type == operand_type::reg )
			{
				value = static_cast< std::int64_t >( cpu.read_gpr ( dst.reg ) );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				std::uint64_t temp = 0;
				if ( !mem.read ( address, &temp, size ) )
				{
					return false;
				}
				value = static_cast< std::int64_t >( temp );
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::imm )
			{
				count = ( src.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : src.imm;
			}
			else
			{
				return false;
			}

			const int bits = size * 8;
			const std::uint64_t mask = ( bits == 64 ) ? ~0ULL : ( ( 1ULL << bits ) - 1ULL );

			const std::uint64_t raw_value = static_cast< std::uint64_t >( value ) & mask;
			std::int64_t signed_value = 0;

			if ( bits == 64 )
			{
				signed_value = static_cast< std::int64_t >( raw_value );
			}
			else if ( bits == 32 )
			{
				signed_value = static_cast< std::int32_t >( raw_value );
			}
			else if ( bits == 16 )
			{
				signed_value = static_cast< std::int16_t >( raw_value );
			}
			else
			{
				signed_value = static_cast< std::int8_t >( raw_value );
			}

			count &= ( bits == 64 ) ? 0x3F : 0x1F;

			std::uint64_t unsigned_result = raw_value;

			if ( count != 0 )
			{
				bool carry = false;

				if ( count <= static_cast< std::uint64_t >( bits ) )
				{
					carry = ( ( raw_value >> ( count - 1 ) ) & 1ULL ) != 0;
				}

				const int shift_amount = ( count >= static_cast< std::uint64_t >( bits ) ) ? ( bits - 1 ) : static_cast< int >( count );

				unsigned_result = static_cast< std::uint64_t >( signed_value >> shift_amount ) & mask;

				cpu.set_flag ( cpu_state::flag_cf, carry );
				cpu.set_flag ( cpu_state::flag_of, false );
				cpu.update_flags_zsp ( unsigned_result, dst.size );
			}

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, unsigned_result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &unsigned_result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace rol
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t value = 0;
			std::uint64_t count = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::imm )
			{
				count = ( src.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : src.imm;
			}
			else
			{
				return false;
			}

			if ( count == 0 )
			{
				return true;
			}

			const int bits = size * 8;
			const std::uint64_t mask = ( bits == 64 ) ? ~0ULL : ( ( 1ULL << bits ) - 1ULL );

			value &= mask;
			count &= ( bits == 64 ) ? 0x3F : 0x1F;
			count = count % bits;

			std::uint64_t result = ( ( value << count ) | ( value >> ( bits - count ) ) ) & mask;

			const bool lsb = ( result & 1ULL ) != 0;
			cpu.set_flag ( cpu_state::flag_cf, lsb );

			if ( count == 1 )
			{
				const bool msb = ( ( result >> ( bits - 1 ) ) & 1ULL ) != 0;
				cpu.set_flag ( cpu_state::flag_of, msb != lsb );
			}

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace ror
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];
			const auto size = static_cast< int > ( dst.size );

			std::uint64_t value = 0;
			std::uint64_t count = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &value, size ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( src.type == operand_type::imm )
			{
				count = ( src.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : src.imm;
			}
			else
			{
				return false;
			}

			if ( count == 0 )
			{
				return true;
			}

			const int bits = size * 8;
			const std::uint64_t mask = ( bits == 64 ) ? ~0ULL : ( ( 1ULL << bits ) - 1ULL );

			value &= mask;
			count &= ( bits == 64 ) ? 0x3F : 0x1F;
			count = count % bits;

			std::uint64_t result = ( ( value >> count ) | ( value << ( bits - count ) ) ) & mask;

			const bool msb = ( ( result >> ( bits - 1 ) ) & 1ULL ) != 0;
			cpu.set_flag ( cpu_state::flag_cf, msb );

			if ( count == 1 )
			{
				const bool second = ( ( result >> ( bits - 2 ) ) & 1ULL ) != 0;
				cpu.set_flag ( cpu_state::flag_of, msb != second );
			}

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, result, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &result, size ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace rcl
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
			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t count = 0;
			if ( src.type == operand_type::imm )
			{
				count = ( src.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : src.imm;
			}
			else
			{
				return false;
			}

			const int bits = static_cast< int >( dst.size ) * 8;
			const std::uint64_t mask = ( bits == 64 ) ? ~0ULL : ( ( 1ULL << bits ) - 1ULL );
			value &= mask;
			count &= ( bits == 64 ) ? 0x3F : 0x1F;

			if ( count != 0 )
			{
				count %= static_cast< std::uint64_t >( bits + 1 );

				bool carry = cpu.get_flag ( cpu_state::flag_cf );
				std::uint64_t result = value;

				for ( std::uint64_t i = 0; i < count; i++ )
				{
					const bool msb = ( ( result >> ( bits - 1 ) ) & 1ULL ) != 0;
					result = ( ( result << 1 ) & mask ) | ( carry ? 1ULL : 0ULL );
					carry = msb;
				}

				cpu.set_flag ( cpu_state::flag_cf, carry );

				if ( count == 1 )
				{
					const bool msb = ( ( result >> ( bits - 1 ) ) & 1ULL ) != 0;
					cpu.set_flag ( cpu_state::flag_of, msb != carry );
				}

				value = result;
			}

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, value, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace rcr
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
			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.read ( address, &value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint64_t count = 0;
			if ( src.type == operand_type::imm )
			{
				count = ( src.imm == cpu_state::cl_sentinel ) ? ( cpu.read_gpr ( 1 ) & 0xFF ) : src.imm;
			}
			else
			{
				return false;
			}

			const int bits = static_cast< int >( dst.size ) * 8;
			const std::uint64_t mask = ( bits == 64 ) ? ~0ULL : ( ( 1ULL << bits ) - 1ULL );
			value &= mask;
			count &= ( bits == 64 ) ? 0x3F : 0x1F;

			if ( count != 0 )
			{
				count %= static_cast< std::uint64_t >( bits + 1 );

				bool carry = cpu.get_flag ( cpu_state::flag_cf );
				std::uint64_t result = value;

				for ( std::uint64_t i = 0; i < count; i++ )
				{
					const bool lsb = ( result & 1ULL ) != 0;
					result = ( result >> 1 ) | ( carry ? ( 1ULL << ( bits - 1 ) ) : 0ULL );
					carry = lsb;
				}

				cpu.set_flag ( cpu_state::flag_cf, carry );

				if ( count == 1 )
				{
					const bool msb = ( ( result >> ( bits - 1 ) ) & 1ULL ) != 0;
					const bool second = ( ( result >> ( bits - 2 ) ) & 1ULL ) != 0;
					cpu.set_flag ( cpu_state::flag_of, msb != second );
				}

				value = result;
			}

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, value, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &value, static_cast< std::size_t >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace bit_util
	{
		inline auto memory_bit_location ( const cpu_state& cpu, const memory_operand& mem, const instruction& instr,
			std::uint64_t raw_index, operand_size index_size, operand_size element_size,
			std::uint64_t& address, int& bit ) -> void
		{
			std::int64_t index = 0;

			if ( index_size == operand_size::byte )
			{
				index = static_cast< std::int8_t > ( raw_index & 0xFFULL );
			}
			else if ( index_size == operand_size::word )
			{
				index = static_cast< std::int16_t > ( raw_index & 0xFFFFULL );
			}
			else if ( index_size == operand_size::dword )
			{
				index = static_cast< std::int32_t > ( raw_index & 0xFFFFFFFFULL );
			}
			else
			{
				index = static_cast< std::int64_t > ( raw_index );
			}

			const int bits = static_cast< int >( element_size ) * 8;
			std::int64_t element = index / bits;
			int bit_in_element = static_cast< int > ( index % bits );

			if ( bit_in_element < 0 )
			{
				bit_in_element += bits;
				element -= 1;
			}

			std::uint64_t target = cpu.calculate_memory_address ( mem, instr ) +
				static_cast< std::uint64_t > ( element * static_cast< std::int64_t >( element_size ) );

			if ( instr.is_32 || instr.has_address_size )
			{
				target &= 0xFFFFFFFFULL;
			}

			address = target;
			bit = bit_in_element;
		}
	}

	namespace bt
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t bit_index = 0;
			if ( src.type == operand_type::imm )
			{
				bit_index = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				bit_index = cpu.read_gpr ( src.reg );
			}
			else
			{
				return false;
			}

			const int bits = static_cast< int >( dst.size ) * 8;
			std::uint64_t value = 0;
			std::uint64_t address = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
				bit_index %= static_cast< std::uint64_t >( bits );
			}
			else if ( dst.type == operand_type::mem )
			{
				int bit = 0;

				if ( src.type == operand_type::imm )
				{
					address = cpu.calculate_memory_address ( dst.mem, instr );
					bit = static_cast< int > ( bit_index % static_cast< std::uint64_t >( bits ) );
				}
				else
				{
					bit_util::memory_bit_location ( cpu, dst.mem, instr, bit_index, src.size, dst.size, address, bit );
				}

				if ( !mem.read ( address, &value, static_cast< int >( dst.size ) ) )
				{
					return false;
				}

				bit_index = static_cast< std::uint64_t >( bit );
			}
			else
			{
				return false;
			}

			const bool bit_value = ( value >> bit_index ) & 1;
			cpu.set_flag ( cpu_state::flag_cf, bit_value );

			return true;
		}
	}

	namespace bts
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t bit_index = 0;
			if ( src.type == operand_type::imm )
			{
				bit_index = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				bit_index = cpu.read_gpr ( src.reg );
			}
			else
			{
				return false;
			}

			const int bits = static_cast< int >( dst.size ) * 8;
			std::uint64_t value = 0;
			std::uint64_t address = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
				bit_index %= static_cast< std::uint64_t >( bits );
			}
			else if ( dst.type == operand_type::mem )
			{
				int bit = 0;

				if ( src.type == operand_type::imm )
				{
					address = cpu.calculate_memory_address ( dst.mem, instr );
					bit = static_cast< int > ( bit_index % static_cast< std::uint64_t >( bits ) );
				}
				else
				{
					bit_util::memory_bit_location ( cpu, dst.mem, instr, bit_index, src.size, dst.size, address, bit );
				}

				if ( !mem.read ( address, &value, static_cast< int >( dst.size ) ) )
				{
					return false;
				}

				bit_index = static_cast< std::uint64_t >( bit );
			}
			else
			{
				return false;
			}

			const bool bit_value = ( value >> bit_index ) & 1;
			cpu.set_flag ( cpu_state::flag_cf, bit_value );

			value |= ( 1ULL << bit_index );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, value, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				if ( !mem.write ( address, &value, static_cast< int >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace btr
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t bit_index = 0;
			if ( src.type == operand_type::imm )
			{
				bit_index = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				bit_index = cpu.read_gpr ( src.reg );
			}
			else
			{
				return false;
			}

			const int bits = static_cast< int >( dst.size ) * 8;
			std::uint64_t value = 0;
			std::uint64_t address = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
				bit_index %= static_cast< std::uint64_t >( bits );
			}
			else if ( dst.type == operand_type::mem )
			{
				int bit = 0;

				if ( src.type == operand_type::imm )
				{
					address = cpu.calculate_memory_address ( dst.mem, instr );
					bit = static_cast< int > ( bit_index % static_cast< std::uint64_t >( bits ) );
				}
				else
				{
					bit_util::memory_bit_location ( cpu, dst.mem, instr, bit_index, src.size, dst.size, address, bit );
				}

				if ( !mem.read ( address, &value, static_cast< int >( dst.size ) ) )
				{
					return false;
				}

				bit_index = static_cast< std::uint64_t >( bit );
			}
			else
			{
				return false;
			}

			const bool bit_value = ( value >> bit_index ) & 1;
			cpu.set_flag ( cpu_state::flag_cf, bit_value );

			value &= ~( 1ULL << bit_index );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, value, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				if ( !mem.write ( address, &value, static_cast< int >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace btc
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			std::uint64_t bit_index = 0;
			if ( src.type == operand_type::imm )
			{
				bit_index = src.imm;
			}
			else if ( src.type == operand_type::reg )
			{
				bit_index = cpu.read_gpr ( src.reg );
			}
			else
			{
				return false;
			}

			const int bits = static_cast< int >( dst.size ) * 8;
			std::uint64_t value = 0;
			std::uint64_t address = 0;

			if ( dst.type == operand_type::reg )
			{
				value = cpu.read_gpr ( dst.reg );
				bit_index %= static_cast< std::uint64_t >( bits );
			}
			else if ( dst.type == operand_type::mem )
			{
				int bit = 0;

				if ( src.type == operand_type::imm )
				{
					address = cpu.calculate_memory_address ( dst.mem, instr );
					bit = static_cast< int > ( bit_index % static_cast< std::uint64_t >( bits ) );
				}
				else
				{
					bit_util::memory_bit_location ( cpu, dst.mem, instr, bit_index, src.size, dst.size, address, bit );
				}

				if ( !mem.read ( address, &value, static_cast< int >( dst.size ) ) )
				{
					return false;
				}

				bit_index = static_cast< std::uint64_t >( bit );
			}
			else
			{
				return false;
			}

			const bool bit_value = ( value >> bit_index ) & 1;
			cpu.set_flag ( cpu_state::flag_cf, bit_value );

			value ^= ( 1ULL << bit_index );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr_sized ( dst.reg, value, dst.size );
			}
			else if ( dst.type == operand_type::mem )
			{
				if ( !mem.write ( address, &value, static_cast< int >( dst.size ) ) )
				{
					return false;
				}
			}

			return true;
		}
	}

	namespace bsf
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
				if ( !mem.read ( address, &value, static_cast< int >( src.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( value == 0 )
			{
				cpu.set_flag ( cpu_state::flag_zf, true );
				return true;
			}

			std::uint64_t index = 0;
			for ( int i = 0; i < 64; i++ )
			{
				if ( value & ( 1ULL << i ) )
				{
					index = i;
					break;
				}
			}

			cpu.set_flag ( cpu_state::flag_zf, false );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr ( dst.reg, index );
			}

			return true;
		}
	}

	namespace bsr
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
				if ( !mem.read ( address, &value, static_cast< int >( src.size ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if ( value == 0 )
			{
				cpu.set_flag ( cpu_state::flag_zf, true );
				return true;
			}

			std::uint64_t index = 0;
			for ( int i = 63; i >= 0; i-- )
			{
				if ( value & ( 1ULL << i ) )
				{
					index = i;
					break;
				}
			}

			cpu.set_flag ( cpu_state::flag_zf, false );

			if ( dst.type == operand_type::reg )
			{
				cpu.write_gpr ( dst.reg, index );
			}

			return true;
		}
	}

	namespace bswap
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];

			if ( dst.type != operand_type::reg )
			{
				return false;
			}

			const auto value = cpu.read_gpr ( dst.reg );

			if ( dst.size == operand_size::qword )
			{
				const auto swapped =
					( ( value & 0x00000000000000FFull ) << 56 ) |
					( ( value & 0x000000000000FF00ull ) << 40 ) |
					( ( value & 0x0000000000FF0000ull ) << 24 ) |
					( ( value & 0x00000000FF000000ull ) << 8 ) |
					( ( value & 0x000000FF00000000ull ) >> 8 ) |
					( ( value & 0x0000FF0000000000ull ) >> 24 ) |
					( ( value & 0x00FF000000000000ull ) >> 40 ) |
					( ( value & 0xFF00000000000000ull ) >> 56 );

				cpu.write_gpr ( dst.reg, swapped );

				return true;
			}

			const auto lower = static_cast< std::uint32_t > ( value );

			const auto swapped =
				( ( lower & 0x000000FFu ) << 24 ) |
				( ( lower & 0x0000FF00u ) << 8 ) |
				( ( lower & 0x00FF0000u ) >> 8 ) |
				( ( lower & 0xFF000000u ) >> 24 );

			cpu.write_gpr ( dst.reg, static_cast< std::uint64_t > ( swapped ) );

			return true;
		}
	}

	namespace cmov
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src = instr.operands[ 1 ];

			const auto zf = cpu.get_flag ( cpu_state::flag_zf );
			const auto sf = cpu.get_flag ( cpu_state::flag_sf );
			const auto of = cpu.get_flag ( cpu_state::flag_of );
			const auto cf = cpu.get_flag ( cpu_state::flag_cf );

			bool condition = false;
			switch ( instr.type )
			{
				case instruction_type::cmove:
					condition = zf;
					break;
				case instruction_type::cmovne:
					condition = !zf;
					break;
				case instruction_type::cmovg:
					condition = !zf && ( sf == of );
					break;
				case instruction_type::cmovge:
					condition = sf == of;
					break;
				case instruction_type::cmovl:
					condition = sf != of;
					break;
				case instruction_type::cmovle:
					condition = zf || ( sf != of );
					break;
				case instruction_type::cmova:
					condition = !cf && !zf;
					break;
				case instruction_type::cmovae:
					condition = !cf;
					break;
				case instruction_type::cmovb:
					condition = cf;
					break;
				case instruction_type::cmovbe:
					condition = cf || zf;
					break;
				case instruction_type::cmovs:
					condition = sf;
					break;
				case instruction_type::cmovns:
					condition = !sf;
					break;
				case instruction_type::cmovo:
					condition = of;
					break;
				case instruction_type::cmovno:
					condition = !of;
					break;
				case instruction_type::cmovp:
					condition = cpu.get_flag ( cpu_state::flag_pf );
					break;
				case instruction_type::cmovnp:
					condition = !cpu.get_flag ( cpu_state::flag_pf );
					break;
				default:
					return false;
			}

			if ( !condition )
			{
				if ( dst.type == operand_type::reg )
				{
					cpu.write_gpr_sized ( dst.reg, cpu.read_gpr ( dst.reg ), dst.size );
				}

				return true;
			}

			std::uint64_t value = 0;
			if ( src.type == operand_type::reg )
			{
				value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &value, static_cast< int >( src.size ) ) )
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
				cpu.write_gpr_sized ( dst.reg, value, dst.size );
			}
			else
			{
				return false;
			}

			return true;
		}
	}

	namespace setcc
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 1 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];

			const auto zf = cpu.get_flag ( cpu_state::flag_zf );
			const auto sf = cpu.get_flag ( cpu_state::flag_sf );
			const auto of = cpu.get_flag ( cpu_state::flag_of );
			const auto cf = cpu.get_flag ( cpu_state::flag_cf );

			bool condition = false;
			switch ( instr.type )
			{
				case instruction_type::sete:
					condition = zf;
					break;
				case instruction_type::setne:
					condition = !zf;
					break;
				case instruction_type::setg:
					condition = !zf && ( sf == of );
					break;
				case instruction_type::setge:
					condition = sf == of;
					break;
				case instruction_type::setl:
					condition = sf != of;
					break;
				case instruction_type::setle:
					condition = zf || ( sf != of );
					break;
				case instruction_type::seta:
					condition = !cf && !zf;
					break;
				case instruction_type::setae:
					condition = !cf;
					break;
				case instruction_type::setb:
					condition = cf;
					break;
				case instruction_type::setbe:
					condition = cf || zf;
					break;
				case instruction_type::sets:
					condition = sf;
					break;
				case instruction_type::setns:
					condition = !sf;
					break;
				case instruction_type::seto:
					condition = of;
					break;
				case instruction_type::setno:
					condition = !of;
					break;
				case instruction_type::setp:
					condition = cpu.get_flag ( cpu_state::flag_pf );
					break;
				case instruction_type::setnp:
					condition = !cpu.get_flag ( cpu_state::flag_pf );
					break;
				default:
					return false;
			}

			const std::uint8_t value = condition ? 1 : 0;

			if ( dst.type == operand_type::reg )
			{
				const auto old = cpu.read_gpr ( dst.reg );
				cpu.write_gpr ( dst.reg, ( old & ~0xFFULL ) | static_cast< std::uint64_t >( value ) );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &value, 1 ) )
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

	namespace rdtsc
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const std::uint64_t timestamp = 0x1234567890ABCDEF;
			cpu.write_gpr ( 0, timestamp & 0xFFFFFFFF );
			cpu.write_gpr ( 2, timestamp >> 32 );
			return true;
		}
	}

	namespace rdtscp
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const std::uint64_t timestamp = 0x1234567890ABCDEF;
			cpu.write_gpr ( 0, timestamp & 0xFFFFFFFF );
			cpu.write_gpr ( 2, timestamp >> 32 );
			cpu.write_gpr ( 1, 0 );
			return true;
		}
	}

	namespace cpuid
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const auto leaf = cpu.read_gpr ( 0 );

			switch ( leaf )
			{
				case 0:
					cpu.write_gpr ( 0, 0x16 );
					cpu.write_gpr ( 1, 0x756E6547 );
					cpu.write_gpr ( 2, 0x6C65746E );
					cpu.write_gpr ( 3, 0x49656E69 );
					break;
				case 1:
					cpu.write_gpr ( 0, 0x000806E9 );
					cpu.write_gpr ( 1, 0x00000000 );
					cpu.write_gpr ( 2, 0x7FFAFBBF );
					cpu.write_gpr ( 3, 0xBFEBFBFF );
					break;
				default:
					cpu.write_gpr ( 0, 0 );
					cpu.write_gpr ( 1, 0 );
					cpu.write_gpr ( 2, 0 );
					cpu.write_gpr ( 3, 0 );
					break;
			}

			return true;
		}
	}

	namespace cdq
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const auto eax = static_cast< std::int32_t >( cpu.read_gpr ( 0 ) & 0xFFFFFFFF );
			const auto edx = ( eax < 0 ) ? 0xFFFFFFFF : 0;
			cpu.write_gpr ( 2, edx );
			return true;
		}
	}

	namespace cqo
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const auto rax = static_cast< std::int64_t > ( cpu.read_gpr ( 0 ) );
			const auto rdx = ( rax < 0 ) ? 0xFFFFFFFFFFFFFFFF : 0;
			cpu.write_gpr ( 2, rdx );
			return true;
		}
	}

	namespace cbw
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const auto al = static_cast< std::int8_t > ( cpu.read_gpr ( 0 ) & 0xFF );
			const auto ax = static_cast< std::int16_t >( al );
			cpu.write_gpr ( 0, static_cast< std::uint16_t >( ax ) );
			return true;
		}
	}

	namespace cwde
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const auto ax = static_cast< std::int16_t >( cpu.read_gpr ( 0 ) & 0xFFFF );
			const auto eax = static_cast< std::int32_t >( ax );
			cpu.write_gpr ( 0, static_cast< std::uint32_t >( eax ) );
			return true;
		}
	}

	namespace cdqe
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			const auto eax = static_cast< std::int32_t >( cpu.read_gpr ( 0 ) & 0xFFFFFFFF );
			const auto rax = static_cast< std::int64_t >( eax );
			cpu.write_gpr ( 0, static_cast< std::uint64_t >( rax ) );
			return true;
		}
	}
}
