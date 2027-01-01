#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include "../state.hpp"
#include "../handler.hpp"
#include "../decoder.hpp"

namespace instructions
{
	namespace vzeroupper
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			for ( std::uint8_t i = 0; i < 16; i++ )
			{
				cpu.zero_ymm_hi ( i );
			}

			return true;
		}
	}

	namespace vzeroall
	{
		inline auto execute ( cpu_state& cpu, const instruction& instr ) -> bool
		{
			std::uint8_t zero[ 16 ] = { };
			for ( std::uint8_t i = 0; i < 16; i++ )
			{
				cpu.write_xmm ( i, zero );
				cpu.zero_ymm_hi ( i );
			}

			return true;
		}
	}

	namespace vbroadcastss
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			const auto& src = instr.operands[ 1 ];

			std::uint8_t dword_bytes[ 4 ] = { };

			if ( src.type == operand_type::xmm || src.type == operand_type::reg )
			{
				std::memcpy ( dword_bytes, cpu.read_xmm ( src.xmm ), 4 );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( addr, dword_bytes, 4 ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint8_t result[ 16 ] = { };
			for ( int i = 0; i < 4; i++ )
			{
				std::memcpy ( result + i * 4, dword_bytes, 4 );
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, result );
			if ( is_ymm )
			{
				cpu.write_ymm_hi ( instr.operands[ 0 ].xmm, result );
			}
			else
			{
				cpu.zero_ymm_hi ( instr.operands[ 0 ].xmm );
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}
	}

	namespace vperm2f128
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };

			const auto* p = cpu.read_xmm ( instr.vex_vvvv );
			const auto* q = cpu.read_ymm_hi ( instr.vex_vvvv );
			if ( !p || !q )
			{
				return false;
			}
			std::memcpy ( src1_lo, p, 16 );
			std::memcpy ( src1_hi, q, 16 );

			const auto& src2 = instr.operands[ 1 ];
			if ( src2.type == operand_type::xmm || src2.type == operand_type::reg )
			{
				const auto* r = cpu.read_xmm ( src2.xmm );
				const auto* s = cpu.read_ymm_hi ( src2.xmm );
				if ( !r || !s )
				{
					return false;
				}
				std::memcpy ( src2_lo, r, 16 );
				std::memcpy ( src2_hi, s, 16 );
			}
			else if ( src2.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( src2.mem, instr );
				if ( !mem.read ( addr, src2_lo, 16 ) || !mem.read ( addr + 16, src2_hi, 16 ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };

			auto choose = [ & ] ( int sel, std::uint8_t* out )
			{
				const std::uint8_t* src = nullptr;
				switch ( sel )
				{
					case 0: src = src1_lo; break;
					case 1: src = src1_hi; break;
					case 2: src = src2_lo; break;
					default: src = src2_hi; break;
				}
				std::memcpy ( out, src, 16 );
			};

			if ( ( imm & 0x08 ) == 0 )
			{
				choose ( imm & 3, res_lo );
			}
			if ( ( imm & 0x80 ) == 0 )
			{
				choose ( ( imm >> 4 ) & 3, res_hi );
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res_lo );
			if ( instr.operands[ 0 ].size == operand_size::yword )
			{
				cpu.write_ymm_hi ( instr.operands[ 0 ].xmm, res_hi );
			}
			else
			{
				cpu.zero_ymm_hi ( instr.operands[ 0 ].xmm );
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}
	}

	namespace vinsertf128
	{
		inline auto execute ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 )
			{
				return false;
			}

			const auto& dst = instr.operands[ 0 ];
			const auto& src2 = instr.operands[ 1 ];
			const auto  imm8 = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );

			std::uint8_t src2_data[ 16 ] = { };

			if ( src2.type == operand_type::xmm )
			{
				const auto* p = cpu.read_xmm ( src2.xmm );
				if ( p )
				{
					std::memcpy ( src2_data, p, 16 );
				}
			}
			else if ( src2.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( src2.mem, instr );
				mem.read ( addr, src2_data, 16 );
			}
			else
			{
				return false;
			}

			std::uint8_t result_lo[ 16 ] = { };
			std::uint8_t result_hi[ 16 ] = { };

			const auto* src1_lo = cpu.read_xmm ( instr.vex_vvvv );
			const auto* src1_hi = cpu.read_ymm_hi ( instr.vex_vvvv );

			if ( src1_lo )
			{
				std::memcpy ( result_lo, src1_lo, 16 );
			}

			if ( src1_hi )
			{
				std::memcpy ( result_hi, src1_hi, 16 );
			}

			if ( imm8 & 1 )
			{
				std::memcpy ( result_hi, src2_data, 16 );
			}
			else
			{
				std::memcpy ( result_lo, src2_data, 16 );
			}

			cpu.write_xmm ( dst.xmm, result_lo );
			cpu.write_ymm_hi ( dst.xmm, result_hi );

			return true;
		}
	}

	namespace avx256
	{
		inline auto read_src ( const cpu_state& cpu, const memory_handler& mem,
							   const operand& op, const instruction& instr,
							   std::uint8_t* lo, std::uint8_t* hi ) -> bool
		{
			if ( op.type == operand_type::xmm )
			{
				const auto* p = cpu.read_xmm ( op.xmm );
				const auto* q = cpu.read_ymm_hi ( op.xmm );

				if ( !p || !q )
				{
					return false;
				}

				std::memcpy ( lo, p, 16 );
				if ( instr.vex_l )
				{
					std::memcpy ( hi, q, 16 );
				}
				else
				{
					std::memset ( hi, 0, 16 );
				}
				return true;
			}

			if ( op.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( op.mem, instr );
				if ( !mem.read ( addr, lo, 16 ) )
				{
					return false;
				}

				if ( instr.vex_l || op.size == operand_size::yword )
				{
					return mem.read ( addr + 16, hi, 16 );
				}

				std::memset ( hi, 0, 16 );
				return true;
			}

			return false;
		}

		inline auto write_dst ( cpu_state& cpu, const memory_handler& mem,
								const operand& op, const instruction& instr,
								const std::uint8_t* lo, const std::uint8_t* hi ) -> bool
		{
			if ( op.type == operand_type::xmm )
			{
				cpu.write_xmm ( op.xmm, lo );
				cpu.write_ymm_hi ( op.xmm, hi );
				return true;
			}

			if ( op.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( op.mem, instr );
				if ( instr.vex_l || op.size == operand_size::yword )
				{
					std::uint8_t old_hi[ 16 ] = { };
					if ( !mem.read ( addr + 16, old_hi, 16 ) )
					{
						return false;
					}
					if ( !mem.write ( addr + 16, hi, 16 ) )
					{
						return false;
					}
					if ( !mem.write ( addr, lo, 16 ) )
					{
						mem.write ( addr + 16, old_hi, 16 );
						return false;
					}
					return true;
				}

				return mem.write ( addr, lo, 16 );
			}

			return false;
		}

		inline auto execute_move ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 )
			{
				return false;
			}

			std::uint8_t lo[ 16 ] = { };
			std::uint8_t hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, lo, hi ) )
			{
				return false;
			}

			return instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, lo, hi );
		}

		inline auto vpshufb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src1_lo, src1_hi ) )
			{
				return false;
			}

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, src2_lo, src2_hi ) )
			{
				return false;
			}

			std::uint8_t result_lo[ 16 ] = { }, result_hi[ 16 ] = { };

			for ( std::int32_t index = 0; index < 16; index++ )
			{
				const auto selector = src2_lo[ index ];

				result_lo[ index ] = ( selector & 0x80 ) != 0 ? 0 : src1_lo[ selector & 0x0F ];
			}

			if ( is_ymm )
			{
				for ( std::int32_t index = 0; index < 16; index++ )
				{
					const auto selector = src2_hi[ index ];

					result_hi[ index ] = ( selector & 0x80 ) != 0 ? 0 : src1_hi[ selector & 0x0F ];
				}
			}

			return instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, result_lo, result_hi );
		}

		inline auto vpxor ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };

			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) 
			{
				return false;
			}
			std::memcpy ( src1_lo, p, 16 );

			if ( is_ymm )
			{
				const auto* q = cpu.read_ymm_hi ( instr.operands[ 1 ].xmm );
				if ( q ) 
				{
					std::memcpy ( src1_hi, q, 16 );
				}
			}

			if ( instr.operands[ 2 ].type == operand_type::xmm )
			{
				const auto* r = cpu.read_xmm ( instr.operands[ 2 ].xmm );
				if ( !r )
				{
					return false;
				}
				std::memcpy ( src2_lo, r, 16 );

				if ( is_ymm )
				{
					const auto* s = cpu.read_ymm_hi ( instr.operands[ 2 ].xmm );
					if ( s ) 
					{
						std::memcpy ( src2_hi, s, 16 );
					}
				}
			}
			else if ( instr.operands[ 2 ].type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( instr.operands[ 2 ].mem, instr );
				if ( !mem.read ( addr, src2_lo, 16 ) ) 
				{
					return false;
				}
				if ( is_ymm && !mem.read ( addr + 16, src2_hi, 16 ) ) 
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint8_t result_lo[ 16 ], result_hi[ 16 ] = { };
			for ( int i = 0; i < 16; i++ ) 
			{
				result_lo[ i ] = src1_lo[ i ] ^ src2_lo[ i ];
			}

			if ( is_ymm )
			{
				for ( int i = 0; i < 16; i++ ) 
				{
					result_hi[ i ] = src1_hi[ i ] ^ src2_hi[ i ];
				}
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, result_lo );
			if ( is_ymm ) 
			{
				cpu.write_ymm_hi ( instr.operands[ 0 ].xmm, result_hi );
			}
			else 
			{
				cpu.zero_ymm_hi ( instr.operands[ 0 ].xmm );
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< typename T >
		inline auto vpcmpeq_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			const auto elem_count = is_ymm ? ( 32 / sizeof ( T ) ) : ( 16 / sizeof ( T ) );

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };

			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) 
			{
				return false;
			}
			std::memcpy ( src1_lo, p, 16 );

			if ( is_ymm )
			{
				const auto* q = cpu.read_ymm_hi ( instr.operands[ 1 ].xmm );
				if ( q ) 
				{
					std::memcpy ( src1_hi, q, 16 );
				}
			}

			if ( instr.operands[ 2 ].type == operand_type::xmm )
			{
				const auto* r = cpu.read_xmm ( instr.operands[ 2 ].xmm );
				if ( !r ) 
				{
					return false;
				}
				std::memcpy ( src2_lo, r, 16 );

				if ( is_ymm )
				{
					const auto* s = cpu.read_ymm_hi ( instr.operands[ 2 ].xmm );
					if ( s ) 
					{
						std::memcpy ( src2_hi, s, 16 );
					}
				}
			}
			else if ( instr.operands[ 2 ].type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( instr.operands[ 2 ].mem, instr );
				if ( !mem.read ( addr, src2_lo, 16 ) ) 
				{
					return false;
				}
				if ( is_ymm && !mem.read ( addr + 16, src2_hi, 16 ) ) 
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint8_t src1_full[ 32 ] = { }, src2_full[ 32 ] = { }, result[ 32 ] = { };
			std::memcpy ( src1_full, src1_lo, 16 );
			std::memcpy ( src1_full + 16, src1_hi, 16 );
			std::memcpy ( src2_full, src2_lo, 16 );
			std::memcpy ( src2_full + 16, src2_hi, 16 );

			const std::size_t bytes = is_ymm ? 32 : 16;
			for ( std::size_t i = 0; i < bytes / sizeof ( T ); i++ )
			{
				T a, b;
				std::memcpy ( &a, src1_full + i * sizeof ( T ), sizeof ( T ) );
				std::memcpy ( &b, src2_full + i * sizeof ( T ), sizeof ( T ) );
				const T mask = ( a == b ) ? static_cast< T > ( -1 ) : static_cast< T > ( 0 );
				std::memcpy ( result + i * sizeof ( T ), &mask, sizeof ( T ) );
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, result );
			if ( is_ymm ) 
			{
				cpu.write_ymm_hi ( instr.operands[ 0 ].xmm, result + 16 );
			}
			else
			{
				cpu.zero_ymm_hi ( instr.operands[ 0 ].xmm );
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpcmpeqb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return instructions::avx256::vpcmpeq_impl< std::uint8_t > ( cpu, mem, instr );
		}

		inline auto vpcmpeqw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return instructions::avx256::vpcmpeq_impl< std::uint16_t > ( cpu, mem, instr );
		}

		inline auto vpcmpeqd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return instructions::avx256::vpcmpeq_impl< std::uint32_t > ( cpu, mem, instr );
		}

		inline auto vpmovmskb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::reg
				 || instr.operands[ 1 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 1 ].size == operand_size::yword;

			std::uint8_t lo[ 16 ] = { }, hi[ 16 ] = { };

			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) 
			{
				return false;
			}
			std::memcpy ( lo, p, 16 );

			if ( is_ymm )
			{
				const auto* q = cpu.read_ymm_hi ( instr.operands[ 1 ].xmm );
				if ( q ) 
				{
					std::memcpy ( hi, q, 16 );
				}
			}

			std::uint32_t mask = 0;
			for ( int i = 0; i < 16; i++ )
			{
				if ( lo[ i ] & 0x80 ) 
				{
					mask |= ( 1u << i );
				}
			}


			if ( is_ymm )
			{
				for ( int i = 0; i < 16; i++ )
				{
					if ( hi[ i ] & 0x80 ) 
					{
						mask |= ( 1u << ( i + 16 ) );
					}
				}
			}

			cpu.write_gpr ( instr.operands[ 0 ].reg, static_cast< std::uint64_t > ( mask ) );
			cpu.rip = instr.address + instr.length;
			return true;
		}
		template< typename LaneFn >
		inline auto lane_binary ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, LaneFn fn ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src1_lo, src1_hi ) )
			{
				return false;
			}

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, src2_lo, src2_hi ) )
			{
				return false;
			}

			fn ( src1_lo, src2_lo, res_lo );

			if ( is_ymm )
			{
				fn ( src1_hi, src2_hi, res_hi );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res_lo, res_hi ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< typename T, typename Fn >
		inline auto lane_pack_fn ( Fn fn ) -> auto
		{
			return [ fn ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out )
			{
				constexpr int lanes = 16 / static_cast< int >( sizeof ( T ) );
				T x[ lanes ], y[ lanes ], r[ lanes ];
				std::memcpy ( x, a, 16 );
				std::memcpy ( y, b, 16 );
				for ( int i = 0; i < lanes; i++ )
				{
					r[ i ] = fn ( x[ i ], y[ i ] );
				}
				std::memcpy ( out, r, 16 );
			};
		}

		template< bool Sub, bool Saturate >
		inline auto phoriz_word_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out ) -> void
		{
			std::int16_t x[ 8 ], y[ 8 ], r[ 8 ];
			std::memcpy ( x, a, 16 );
			std::memcpy ( y, b, 16 );

			auto sat16 = [ ] ( int v ) -> std::int16_t
			{
				if ( v < -32768 ) return -32768;
				if ( v > 32767 ) return 32767;
				return static_cast< std::int16_t > ( v );
			};

			for ( int i = 0; i < 4; i++ )
			{
				const int sa = Sub ? ( static_cast< int > ( x[ 2 * i ] ) - x[ 2 * i + 1 ] ) : ( static_cast< int > ( x[ 2 * i ] ) + x[ 2 * i + 1 ] );
				const int sb = Sub ? ( static_cast< int > ( y[ 2 * i ] ) - y[ 2 * i + 1 ] ) : ( static_cast< int > ( y[ 2 * i ] ) + y[ 2 * i + 1 ] );

				if ( Saturate )
				{
					r[ i ] = sat16 ( sa );
					r[ 4 + i ] = sat16 ( sb );
				}
				else
				{
					r[ i ] = static_cast< std::int16_t > ( static_cast< std::uint16_t > ( sa ) );
					r[ 4 + i ] = static_cast< std::int16_t > ( static_cast< std::uint16_t > ( sb ) );
				}
			}

			std::memcpy ( out, r, 16 );
		}

		template< bool Sub >
		inline auto phoriz_dword_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out ) -> void
		{
			std::uint32_t x[ 4 ], y[ 4 ], r[ 4 ];
			std::memcpy ( x, a, 16 );
			std::memcpy ( y, b, 16 );

			auto op = [ ] ( std::uint32_t p, std::uint32_t q ) -> std::uint32_t
			{
				return Sub ? ( p - q ) : ( p + q );
			};

			r[ 0 ] = op ( x[ 0 ], x[ 1 ] );
			r[ 1 ] = op ( x[ 2 ], x[ 3 ] );
			r[ 2 ] = op ( y[ 0 ], y[ 1 ] );
			r[ 3 ] = op ( y[ 2 ], y[ 3 ] );
			std::memcpy ( out, r, 16 );
		}

		inline auto pmaddubsw_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out ) -> void
		{
			std::uint8_t x[ 16 ];
			std::int8_t y[ 16 ];
			std::int16_t r[ 8 ];
			std::memcpy ( x, a, 16 );
			std::memcpy ( y, b, 16 );

			for ( int i = 0; i < 8; i++ )
			{
				const int sum = static_cast< int > ( x[ 2 * i ] ) * static_cast< int > ( y[ 2 * i ] )
					+ static_cast< int > ( x[ 2 * i + 1 ] ) * static_cast< int > ( y[ 2 * i + 1 ] );

				if ( sum < -32768 ) r[ i ] = -32768;
				else if ( sum > 32767 ) r[ i ] = 32767;
				else r[ i ] = static_cast< std::int16_t > ( sum );
			}

			std::memcpy ( out, r, 16 );
		}

		inline auto vphaddw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, phoriz_word_lane< false, false > );
		}

		inline auto vphaddd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, phoriz_dword_lane< false > );
		}

		inline auto vphaddsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, phoriz_word_lane< false, true > );
		}

		inline auto vphsubw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, phoriz_word_lane< true, false > );
		}

		inline auto vphsubd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, phoriz_dword_lane< true > );
		}

		inline auto vphsubsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, phoriz_word_lane< true, true > );
		}

		inline auto vpmaddubsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, pmaddubsw_lane );
		}

		inline auto vpsignb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			auto fn = lane_pack_fn< std::int8_t > ( [ ] ( std::int8_t a, std::int8_t b ) -> std::int8_t
			{
				if ( b > 0 ) return a;
				if ( b < 0 ) return static_cast< std::int8_t > ( 0u - static_cast< std::uint8_t > ( a ) );
				return 0;
			} );
			return lane_binary ( cpu, mem, instr, fn );
		}

		inline auto vpsignw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			auto fn = lane_pack_fn< std::int16_t > ( [ ] ( std::int16_t a, std::int16_t b ) -> std::int16_t
			{
				if ( b > 0 ) return a;
				if ( b < 0 ) return static_cast< std::int16_t > ( 0u - static_cast< std::uint16_t > ( a ) );
				return 0;
			} );
			return lane_binary ( cpu, mem, instr, fn );
		}

		inline auto vpsignd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			auto fn = lane_pack_fn< std::int32_t > ( [ ] ( std::int32_t a, std::int32_t b ) -> std::int32_t
			{
				if ( b > 0 ) return a;
				if ( b < 0 ) return static_cast< std::int32_t > ( 0u - static_cast< std::uint32_t > ( a ) );
				return 0;
			} );
			return lane_binary ( cpu, mem, instr, fn );
		}

		inline auto pmulhrsw_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out ) -> void
		{
			std::int16_t x[ 8 ], y[ 8 ];
			std::uint16_t r[ 8 ];
			std::memcpy ( x, a, 16 );
			std::memcpy ( y, b, 16 );
			for ( int i = 0; i < 8; i++ )
			{
				const std::int32_t product = static_cast< std::int32_t > ( x[ i ] ) * static_cast< std::int32_t > ( y[ i ] );
				r[ i ] = static_cast< std::uint16_t > ( ( product + 0x4000 ) >> 15 );
			}
			std::memcpy ( out, r, 16 );
		}

		inline auto vpmulhrsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, pmulhrsw_lane );
		}

		inline auto vmpsadbw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src1_lo, src1_hi ) )
			{
				return false;
			}
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, src2_lo, src2_hi ) )
			{
				return false;
			}

			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			instructions::sse::mpsadbw_lane ( src1_lo, src2_lo, imm, 0, res_lo );
			if ( is_ymm )
			{
				instructions::sse::mpsadbw_lane ( src1_hi, src2_hi, imm, 1, res_hi );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res_lo, res_hi ) )
			{
				return false;
			}
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vmovntdqa ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm || instr.operands[ 1 ].type != operand_type::mem )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			std::uint8_t lo[ 16 ] = { }, hi[ 16 ] = { };
			const auto addr = cpu.calculate_memory_address ( instr.operands[ 1 ].mem, instr );
			if ( !mem.read ( addr, lo, 16 ) )
			{
				return false;
			}
			if ( is_ymm && !mem.read ( addr + 16, hi, 16 ) )
			{
				return false;
			}
			return instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, lo, hi );
		}
		template< typename T >
		inline auto vpabs_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			std::uint8_t src_lo[ 16 ] = { }, src_hi[ 16 ] = { };
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src_lo, src_hi ) )
			{
				return false;
			}

			auto lane = [ ] ( const std::uint8_t* src, std::uint8_t* out )
			{
				constexpr int count = 16 / static_cast< int > ( sizeof ( T ) );
				T a[ count ], r[ count ];
				std::memcpy ( a, src, 16 );
				for ( int i = 0; i < count; i++ )
				{
					r[ i ] = a[ i ] < 0 ? static_cast< T > ( -static_cast< long long > ( a[ i ] ) ) : a[ i ];
				}
				std::memcpy ( out, r, 16 );
			};

			lane ( src_lo, res_lo );
			if ( is_ymm )
			{
				lane ( src_hi, res_hi );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res_lo, res_hi ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpabsb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpabs_impl< std::int8_t > ( cpu, mem, instr );
		}

		inline auto vpabsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpabs_impl< std::int16_t > ( cpu, mem, instr );
		}

		inline auto vpabsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpabs_impl< std::int32_t > ( cpu, mem, instr );
		}

		inline auto vround_lane_impl ( const std::uint8_t* src, std::uint8_t* out, int mode, bool is_double ) -> void
		{
			if ( is_double )
			{
				double a[ 2 ], r[ 2 ];
				std::memcpy ( a, src, 16 );
				for ( int i = 0; i < 2; i++ )
				{
					r[ i ] = instructions::sse::round_fp ( a[ i ], mode );
				}
				std::memcpy ( out, r, 16 );
			}
			else
			{
				float a[ 4 ], r[ 4 ];
				std::memcpy ( a, src, 16 );
				for ( int i = 0; i < 4; i++ )
				{
					r[ i ] = static_cast< float > ( instructions::sse::round_fp ( static_cast< double > ( a[ i ] ), mode ) );
				}
				std::memcpy ( out, r, 16 );
			}
		}

		inline auto vround_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool is_double ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			const int mode = ( imm & 0x08 ) != 0 ? 0 : ( imm & 0x03 );

			std::uint8_t src_lo[ 16 ] = { }, src_hi[ 16 ] = { };
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src_lo, src_hi ) )
			{
				return false;
			}

			vround_lane_impl ( src_lo, res_lo, mode, is_double );
			if ( is_ymm )
			{
				vround_lane_impl ( src_hi, res_hi, mode, is_double );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res_lo, res_hi ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vroundps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vround_impl ( cpu, mem, instr, false );
		}

		inline auto vroundpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vround_impl ( cpu, mem, instr, true );
		}

		inline auto vround_scalar_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool is_double ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm || instr.operands[ 1 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p )
			{
				return false;
			}

			std::uint8_t upper[ 16 ] = { }, raw[ 8 ] = { }, zero[ 16 ] = { };
			std::memcpy ( upper, p, 16 );

			const auto& src = instr.operands[ 2 ];
			const int bytes = is_double ? 8 : 4;
			if ( src.type == operand_type::xmm )
			{
				const auto* q = cpu.read_xmm ( src.xmm );
				if ( !q )
				{
					return false;
				}
				std::memcpy ( raw, q, bytes );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( addr, raw, bytes ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			const int mode = ( imm & 0x08 ) != 0 ? 0 : ( imm & 0x03 );

			if ( is_double )
			{
				double d = 0.0;
				std::memcpy ( &d, raw, 8 );
				d = instructions::sse::round_fp ( d, mode );
				std::memcpy ( upper, &d, 8 );
			}
			else
			{
				float f = 0.0f;
				std::memcpy ( &f, raw, 4 );
				f = static_cast< float > ( instructions::sse::round_fp ( static_cast< double > ( f ), mode ) );
				std::memcpy ( upper, &f, 4 );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, upper, zero ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vroundss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vround_scalar_impl ( cpu, mem, instr, false );
		}

		inline auto vroundsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vround_scalar_impl ( cpu, mem, instr, true );
		}

		template< typename T >
		inline auto vblend_imm_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool per_lane ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			constexpr int elems = 16 / static_cast< int > ( sizeof ( T ) );

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src1_lo, src1_hi ) )
			{
				return false;
			}
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, src2_lo, src2_hi ) )
			{
				return false;
			}

			auto blend_lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out, int lane )
			{
				T x[ elems ], y[ elems ], r[ elems ];
				std::memcpy ( x, a, 16 );
				std::memcpy ( y, b, 16 );
				for ( int i = 0; i < elems; i++ )
				{
					const int bit = per_lane ? i : ( lane * elems + i );
					r[ i ] = ( ( imm >> bit ) & 1 ) != 0 ? y[ i ] : x[ i ];
				}
				std::memcpy ( out, r, 16 );
			};

			blend_lane ( src1_lo, src2_lo, res_lo, 0 );
			if ( is_ymm )
			{
				blend_lane ( src1_hi, src2_hi, res_hi, 1 );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res_lo, res_hi ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vblendps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vblend_imm_impl< std::uint32_t > ( cpu, mem, instr, false );
		}

		inline auto vblendpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vblend_imm_impl< std::uint64_t > ( cpu, mem, instr, false );
		}

		inline auto vpblendw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vblend_imm_impl< std::uint16_t > ( cpu, mem, instr, true );
		}

		template< typename T >
		inline auto vblendv_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			const int elems = 16 / static_cast< int > ( sizeof ( T ) );

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };
			std::uint8_t mask_lo[ 16 ] = { }, mask_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src1_lo, src1_hi ) )
			{
				return false;
			}
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, src2_lo, src2_hi ) )
			{
				return false;
			}

			const auto mask_reg = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm ) >> 4;
			const auto* mp = cpu.read_xmm ( mask_reg );
			if ( !mp )
			{
				return false;
			}
			std::memcpy ( mask_lo, mp, 16 );
			if ( is_ymm )
			{
				const auto* mh = cpu.read_ymm_hi ( mask_reg );
				if ( !mh )
				{
					return false;
				}
				std::memcpy ( mask_hi, mh, 16 );
			}

			auto blend_lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, const std::uint8_t* m, std::uint8_t* out )
			{
				T x[ 16 ], y[ 16 ], r[ 16 ];
				std::memcpy ( x, a, 16 );
				std::memcpy ( y, b, 16 );
				for ( int i = 0; i < elems; i++ )
				{
					const int last = ( i + 1 ) * static_cast< int > ( sizeof ( T ) ) - 1;
					r[ i ] = ( m[ last ] & 0x80 ) != 0 ? y[ i ] : x[ i ];
				}
				std::memcpy ( out, r, 16 );
			};

			blend_lane ( src1_lo, src2_lo, mask_lo, res_lo );
			if ( is_ymm )
			{
				blend_lane ( src1_hi, src2_hi, mask_hi, res_hi );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res_lo, res_hi ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vblendvps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vblendv_impl< std::uint32_t > ( cpu, mem, instr );
		}

		inline auto vblendvpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vblendv_impl< std::uint64_t > ( cpu, mem, instr );
		}

		inline auto vpblendvb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vblendv_impl< std::uint8_t > ( cpu, mem, instr );
		}

		template< typename SrcT, typename DstT >
		inline auto vpmovx_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			const int count = ( is_ymm ? 32 : 16 ) / static_cast< int > ( sizeof ( DstT ) );

			std::uint8_t raw[ 16 ] = { };
			const auto& src = instr.operands[ 1 ];
			if ( src.type == operand_type::xmm )
			{
				const auto* p = cpu.read_xmm ( src.xmm );
				if ( !p )
				{
					return false;
				}
				std::memcpy ( raw, p, 16 );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( addr, raw, count * static_cast< int > ( sizeof ( SrcT ) ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			SrcT in[ 16 ] = { };
			DstT out[ 16 ] = { };
			std::memcpy ( in, raw, count * static_cast< int > ( sizeof ( SrcT ) ) );
			for ( int i = 0; i < count; i++ )
			{
				out[ i ] = static_cast< DstT > ( in[ i ] );
			}

			std::uint8_t res[ 32 ] = { };
			std::memcpy ( res, out, count * static_cast< int > ( sizeof ( DstT ) ) );

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res, res + 16 ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpmovsxbw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::int8_t, std::int16_t > ( cpu, mem, instr );
		}

		inline auto vpmovsxbd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::int8_t, std::int32_t > ( cpu, mem, instr );
		}

		inline auto vpmovsxbq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::int8_t, std::int64_t > ( cpu, mem, instr );
		}

		inline auto vpmovsxwd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::int16_t, std::int32_t > ( cpu, mem, instr );
		}

		inline auto vpmovsxwq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::int16_t, std::int64_t > ( cpu, mem, instr );
		}

		inline auto vpmovsxdq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::int32_t, std::int64_t > ( cpu, mem, instr );
		}

		inline auto vpmovzxbw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::uint8_t, std::uint16_t > ( cpu, mem, instr );
		}

		inline auto vpmovzxbd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::uint8_t, std::uint32_t > ( cpu, mem, instr );
		}

		inline auto vpmovzxbq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::uint8_t, std::uint64_t > ( cpu, mem, instr );
		}

		inline auto vpmovzxwd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::uint16_t, std::uint32_t > ( cpu, mem, instr );
		}

		inline auto vpmovzxwq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::uint16_t, std::uint64_t > ( cpu, mem, instr );
		}

		inline auto vpmovzxdq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vpmovx_impl< std::uint32_t, std::uint64_t > ( cpu, mem, instr );
		}

		template< typename T, typename Fn >
		inline auto vminmax_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, Fn fn ) -> bool
		{
			return lane_binary ( cpu, mem, instr, lane_pack_fn< T > ( fn ) );
		}

		inline auto vpminb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::int8_t > ( cpu, mem, instr, [ ] ( std::int8_t a, std::int8_t b ) { return a < b ? a : b; } );
		}

		inline auto vpmind ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::int32_t > ( cpu, mem, instr, [ ] ( std::int32_t a, std::int32_t b ) { return a < b ? a : b; } );
		}

		inline auto vpminuw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return a < b ? a : b; } );
		}

		inline auto vpminud ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a < b ? a : b; } );
		}

		inline auto vpmaxb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::int8_t > ( cpu, mem, instr, [ ] ( std::int8_t a, std::int8_t b ) { return a > b ? a : b; } );
		}

		inline auto vpmaxd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::int32_t > ( cpu, mem, instr, [ ] ( std::int32_t a, std::int32_t b ) { return a > b ? a : b; } );
		}

		inline auto vpmaxuw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return a > b ? a : b; } );
		}

		inline auto vpmaxud ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return vminmax_impl< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a > b ? a : b; } );
		}

		inline auto vpmulld ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			auto fn = lane_pack_fn< std::uint32_t > ( [ ] ( std::uint32_t a, std::uint32_t b ) { return static_cast< std::uint32_t > ( a * b ); } );
			return lane_binary ( cpu, mem, instr, fn );
		}

		inline auto vpackusdw_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out ) -> void
		{
			std::int32_t x[ 4 ], y[ 4 ];
			std::uint16_t r[ 8 ];
			std::memcpy ( x, a, 16 );
			std::memcpy ( y, b, 16 );

			auto sat = [ ] ( std::int32_t v ) -> std::uint16_t
			{
				if ( v < 0 ) return 0;
				if ( v > 65535 ) return 65535;
				return static_cast< std::uint16_t > ( v );
			};

			for ( int i = 0; i < 4; i++ )
			{
				r[ i ] = sat ( x[ i ] );
				r[ 4 + i ] = sat ( y[ i ] );
			}
			std::memcpy ( out, r, 16 );
		}

		inline auto vpackusdw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return lane_binary ( cpu, mem, instr, vpackusdw_lane );
		}

		inline auto vdpps_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out, std::uint8_t imm ) -> void
		{
			float x[ 4 ], y[ 4 ], r[ 4 ];
			std::memcpy ( x, a, 16 );
			std::memcpy ( y, b, 16 );

			float sum = 0.0f;
			for ( int j = 0; j < 4; j++ )
			{
				if ( ( imm >> ( 4 + j ) ) & 1 )
				{
					sum += x[ j ] * y[ j ];
				}
			}

			for ( int i = 0; i < 4; i++ )
			{
				r[ i ] = ( ( imm >> i ) & 1 ) != 0 ? sum : 0.0f;
			}
			std::memcpy ( out, r, 16 );
		}

		inline auto vdpps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto is_ymm = instr.operands[ 0 ].size == operand_size::yword;
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );

			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };
			std::uint8_t res_lo[ 16 ] = { }, res_hi[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src1_lo, src1_hi ) )
			{
				return false;
			}
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, src2_lo, src2_hi ) )
			{
				return false;
			}

			vdpps_lane ( src1_lo, src2_lo, res_lo, imm );
			if ( is_ymm )
			{
				vdpps_lane ( src1_hi, src2_hi, res_hi, imm );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res_lo, res_hi ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vdppd_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out, std::uint8_t imm ) -> void
		{
			double x[ 2 ], y[ 2 ], r[ 2 ];
			std::memcpy ( x, a, 16 );
			std::memcpy ( y, b, 16 );

			double sum = 0.0;
			for ( int j = 0; j < 2; j++ )
			{
				if ( ( imm >> ( 4 + j ) ) & 1 )
				{
					sum += x[ j ] * y[ j ];
				}
			}

			for ( int i = 0; i < 2; i++ )
			{
				r[ i ] = ( ( imm >> i ) & 1 ) != 0 ? sum : 0.0;
			}
			std::memcpy ( out, r, 16 );
		}

		inline auto vdppd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			std::uint8_t src1_lo[ 16 ] = { }, src1_hi[ 16 ] = { };
			std::uint8_t src2_lo[ 16 ] = { }, src2_hi[ 16 ] = { };
			std::uint8_t res[ 16 ] = { }, zero[ 16 ] = { };

			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, src1_lo, src1_hi ) )
			{
				return false;
			}
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, src2_lo, src2_hi ) )
			{
				return false;
			}

			vdppd_lane ( src1_lo, src2_lo, res, imm );

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res, zero ) )
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}
	}
}
