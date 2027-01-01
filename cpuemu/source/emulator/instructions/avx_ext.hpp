#pragma once
#include <Windows.h>
#include <cmath>
#include <cstring>
#include <array>
#include <type_traits>
#include "avx.hpp"

namespace instructions
{
	namespace avx256ext
	{
		inline auto is_ymm ( const instruction& instr ) -> bool
		{
			return instr.vex_l != 0;
		}

		inline auto scalar_read ( const cpu_state& cpu, const memory_handler& mem, const instruction& instr,
								  const operand& op, std::uint8_t* out, int bytes ) -> bool
		{
			if ( op.type == operand_type::xmm )
			{
				const auto* p = cpu.read_xmm ( op.xmm );
				if ( !p ) return false;
				std::memcpy ( out, p, bytes );
				return true;
			}
			if ( op.type == operand_type::reg )
			{
				const auto v = cpu.read_gpr ( op.reg );
				std::memcpy ( out, &v, bytes );
				return true;
			}
			if ( op.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( op.mem, instr );
				return mem.read ( addr, out, bytes );
			}
			return false;
		}

		inline auto fp_lane_op ( int op, const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out, bool dbl ) -> void
		{
			if ( dbl )
			{
				double x[ 2 ], y[ 2 ], r[ 2 ];
				std::memcpy ( x, a, 16 );
				std::memcpy ( y, b, 16 );
				for ( int i = 0; i < 2; i++ )
				{
					switch ( op )
					{
						case 0: r[ i ] = x[ i ] + y[ i ]; break;
						case 1: r[ i ] = x[ i ] - y[ i ]; break;
						case 2: r[ i ] = x[ i ] * y[ i ]; break;
						case 3: r[ i ] = x[ i ] / y[ i ]; break;
						case 4: r[ i ] = x[ i ] < y[ i ] ? x[ i ] : y[ i ]; break;
						default: r[ i ] = x[ i ] > y[ i ] ? x[ i ] : y[ i ]; break;
					}
				}
				std::memcpy ( out, r, 16 );
			}
			else
			{
				float x[ 4 ], y[ 4 ], r[ 4 ];
				std::memcpy ( x, a, 16 );
				std::memcpy ( y, b, 16 );
				for ( int i = 0; i < 4; i++ )
				{
					switch ( op )
					{
						case 0: r[ i ] = x[ i ] + y[ i ]; break;
						case 1: r[ i ] = x[ i ] - y[ i ]; break;
						case 2: r[ i ] = x[ i ] * y[ i ]; break;
						case 3: r[ i ] = x[ i ] / y[ i ]; break;
						case 4: r[ i ] = x[ i ] < y[ i ] ? x[ i ] : y[ i ]; break;
						default: r[ i ] = x[ i ] > y[ i ] ? x[ i ] : y[ i ]; break;
					}
				}
				std::memcpy ( out, r, 16 );
			}
		}

		inline auto fp_bin_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl, int op ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}
			const auto ymm = is_ymm ( instr );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			fp_lane_op ( op, a_lo, b_lo, r_lo, dbl );
			if ( ymm ) fp_lane_op ( op, a_hi, b_hi, r_hi, dbl );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto fp_scalar_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl, int op ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm || instr.operands[ 1 ].type != operand_type::xmm )
			{
				return false;
			}
			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) return false;
			std::uint8_t base[ 16 ] = { }, raw[ 8 ] = { }, zero[ 16 ] = { };
			std::memcpy ( base, p, 16 );
			const int bytes = dbl ? 8 : 4;
			if ( !scalar_read ( cpu, mem, instr, instr.operands[ 2 ], raw, bytes ) ) return false;

			if ( dbl )
			{
				double a = 0.0, b = 0.0, r = 0.0;
				std::memcpy ( &a, base, 8 );
				std::memcpy ( &b, raw, 8 );
				if ( op == 7 ) r = std::sqrt ( b );
				else if ( op == 0 ) r = a + b;
				else if ( op == 1 ) r = a - b;
				else if ( op == 2 ) r = a * b;
				else if ( op == 3 ) r = a / b;
				else if ( op == 4 ) r = a < b ? a : b;
				else r = a > b ? a : b;
				std::memcpy ( base, &r, 8 );
			}
			else
			{
				float a = 0.0f, b = 0.0f, r = 0.0f;
				std::memcpy ( &a, base, 4 );
				std::memcpy ( &b, raw, 4 );
				if ( op == 7 ) r = std::sqrt ( b );
				else if ( op == 0 ) r = a + b;
				else if ( op == 1 ) r = a - b;
				else if ( op == 2 ) r = a * b;
				else if ( op == 3 ) r = a / b;
				else if ( op == 4 ) r = a < b ? a : b;
				else r = a > b ? a : b;
				std::memcpy ( base, &r, 4 );
			}

			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, base, zero ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto fp_sqrt_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* in, std::uint8_t* out )
			{
				if ( dbl )
				{
					double x[ 2 ], r[ 2 ];
					std::memcpy ( x, in, 16 );
					for ( int i = 0; i < 2; i++ ) r[ i ] = std::sqrt ( x[ i ] );
					std::memcpy ( out, r, 16 );
				}
				else
				{
					float x[ 4 ], r[ 4 ];
					std::memcpy ( x, in, 16 );
					for ( int i = 0; i < 4; i++ ) r[ i ] = std::sqrt ( x[ i ] );
					std::memcpy ( out, r, 16 );
				}
			};
			lane ( s_lo, r_lo );
			if ( ymm ) lane ( s_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto bit_bin_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int op ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out )
			{
				for ( int i = 0; i < 16; i++ )
				{
					if ( op == 0 ) out[ i ] = a[ i ] & b[ i ];
					else if ( op == 1 ) out[ i ] = static_cast< std::uint8_t > ( ~a[ i ] ) & b[ i ];
					else if ( op == 2 ) out[ i ] = a[ i ] | b[ i ];
					else out[ i ] = a[ i ] ^ b[ i ];
				}
			};
			lane ( a_lo, b_lo, r_lo );
			if ( ymm ) lane ( a_hi, b_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto addsub_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out )
			{
				if ( dbl )
				{
					double x[ 2 ], y[ 2 ], r[ 2 ];
					std::memcpy ( x, a, 16 ); std::memcpy ( y, b, 16 );
					for ( int i = 0; i < 2; i++ ) r[ i ] = ( i == 0 ) ? x[ i ] - y[ i ] : x[ i ] + y[ i ];
					std::memcpy ( out, r, 16 );
				}
				else
				{
					float x[ 4 ], y[ 4 ], r[ 4 ];
					std::memcpy ( x, a, 16 ); std::memcpy ( y, b, 16 );
					for ( int i = 0; i < 4; i++ ) r[ i ] = ( ( i & 1 ) == 0 ) ? x[ i ] - y[ i ] : x[ i ] + y[ i ];
					std::memcpy ( out, r, 16 );
				}
			};
			lane ( a_lo, b_lo, r_lo );
			if ( ymm ) lane ( a_hi, b_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto shuf_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out, int l )
			{
				if ( dbl )
				{
					const std::uint64_t* qa = reinterpret_cast< const std::uint64_t* > ( a );
					const std::uint64_t* qb = reinterpret_cast< const std::uint64_t* > ( b );
					std::uint64_t* qo = reinterpret_cast< std::uint64_t* > ( out );
					const int base = l * 2;
					qo[ 0 ] = qa[ ( ( imm >> ( base + 0 ) ) & 1 ) ];
					qo[ 1 ] = qb[ ( ( imm >> ( base + 1 ) ) & 1 ) ];
				}
				else
				{
					const std::uint32_t* da = reinterpret_cast< const std::uint32_t* > ( a );
					const std::uint32_t* db = reinterpret_cast< const std::uint32_t* > ( b );
					std::uint32_t* dout = reinterpret_cast< std::uint32_t* > ( out );
					dout[ 0 ] = da[ ( imm >> 0 ) & 3 ];
					dout[ 1 ] = da[ ( imm >> 2 ) & 3 ];
					dout[ 2 ] = db[ ( imm >> 4 ) & 3 ];
					dout[ 3 ] = db[ ( imm >> 6 ) & 3 ];
				}
			};
			lane ( a_lo, b_lo, r_lo, 0 );
			if ( ymm ) lane ( a_hi, b_hi, r_hi, 1 );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto unpck_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl, bool high ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out )
			{
				if ( dbl )
				{
					const std::uint64_t* qa = reinterpret_cast< const std::uint64_t* > ( a );
					const std::uint64_t* qb = reinterpret_cast< const std::uint64_t* > ( b );
					std::uint64_t* qo = reinterpret_cast< std::uint64_t* > ( out );
					const int base = high ? 1 : 0;
					qo[ 0 ] = qa[ base ];
					qo[ 1 ] = qb[ base ];
				}
				else
				{
					const std::uint32_t* da = reinterpret_cast< const std::uint32_t* > ( a );
					const std::uint32_t* db = reinterpret_cast< const std::uint32_t* > ( b );
					std::uint32_t* dout = reinterpret_cast< std::uint32_t* > ( out );
					const int base = high ? 2 : 0;
					dout[ 0 ] = da[ base ];
					dout[ 1 ] = db[ base ];
					dout[ 2 ] = da[ base + 1 ];
					dout[ 3 ] = db[ base + 1 ];
				}
			};
			lane ( a_lo, b_lo, r_lo );
			if ( ymm ) lane ( a_hi, b_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto fp_cmp_mask ( double a, double b, int imm ) -> bool
		{
			const int p = imm & 7;
			const bool unord = std::isnan ( a ) || std::isnan ( b );
			switch ( p )
			{
				case 0: return a == b;
				case 1: return a < b;
				case 2: return a <= b;
				case 3: return unord;
				case 4: return !( a == b );
				case 5: return !( a < b );
				case 6: return !( a <= b );
				default: return !unord;
			}
		}

		inline auto cmp_packed_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out )
			{
				if ( dbl )
				{
					double x[ 2 ], y[ 2 ];
					std::memcpy ( x, a, 16 ); std::memcpy ( y, b, 16 );
					for ( int i = 0; i < 2; i++ )
					{
						const std::uint64_t m = fp_cmp_mask ( x[ i ], y[ i ], imm ) ? ~0ULL : 0ULL;
						std::memcpy ( out + i * 8, &m, 8 );
					}
				}
				else
				{
					float x[ 4 ], y[ 4 ];
					std::memcpy ( x, a, 16 ); std::memcpy ( y, b, 16 );
					for ( int i = 0; i < 4; i++ )
					{
						const std::uint32_t m = fp_cmp_mask ( x[ i ], y[ i ], imm ) ? ~0u : 0u;
						std::memcpy ( out + i * 4, &m, 4 );
					}
				}
			};
			lane ( a_lo, b_lo, r_lo );
			if ( ymm ) lane ( a_hi, b_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cmp_scalar_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm || instr.operands[ 1 ].type != operand_type::xmm ) return false;
			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) return false;
			std::uint8_t base[ 16 ] = { }, raw[ 8 ] = { }, zero[ 16 ] = { };
			std::memcpy ( base, p, 16 );
			const int bytes = dbl ? 8 : 4;
			if ( !scalar_read ( cpu, mem, instr, instr.operands[ 2 ], raw, bytes ) ) return false;
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			if ( dbl )
			{
				double a = 0.0, b = 0.0;
				std::memcpy ( &a, base, 8 );
				std::memcpy ( &b, raw, 8 );
				const std::uint64_t m = fp_cmp_mask ( a, b, imm ) ? ~0ULL : 0ULL;
				std::memcpy ( base, &m, 8 );
			}
			else
			{
				float a = 0.0f, b = 0.0f;
				std::memcpy ( &a, base, 4 );
				std::memcpy ( &b, raw, 4 );
				const std::uint32_t m = fp_cmp_mask ( a, b, imm ) ? ~0u : 0u;
				std::memcpy ( base, &m, 4 );
			}
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, base, zero ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto movmsk_impl ( cpu_state& cpu, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::reg || instr.operands[ 1 ].type != operand_type::xmm ) return false;
			std::uint8_t lo[ 16 ] = { }, hi[ 16 ] = { };
			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) return false;
			std::memcpy ( lo, p, 16 );
			const auto ymm = is_ymm ( instr );
			if ( ymm )
			{
				const auto* q = cpu.read_ymm_hi ( instr.operands[ 1 ].xmm );
				if ( !q ) return false;
				std::memcpy ( hi, q, 16 );
			}
			const int elem = dbl ? 8 : 4;
			std::uint32_t mask = 0;
			for ( int i = 0; i < 16 / elem; i++ )
			{
				if ( lo[ i * elem + elem - 1 ] & 0x80 ) mask |= ( 1u << i );
			}
			if ( ymm )
			{
				for ( int i = 0; i < 16 / elem; i++ )
				{
					if ( hi[ i * elem + elem - 1 ] & 0x80 ) mask |= ( 1u << ( i + 16 / elem ) );
				}
			}
			cpu.write_gpr ( instr.operands[ 0 ].reg, mask );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cvt_dq2ps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			auto lane = [ ] ( const std::uint8_t* in, std::uint8_t* out )
			{
				std::int32_t x[ 4 ]; float r[ 4 ];
				std::memcpy ( x, in, 16 );
				for ( int i = 0; i < 4; i++ ) r[ i ] = static_cast< float > ( x[ i ] );
				std::memcpy ( out, r, 16 );
			};
			lane ( s_lo, r_lo );
			if ( ymm ) lane ( s_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cvt_ps2dq_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool trunc ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			auto lane = [ trunc ] ( const std::uint8_t* in, std::uint8_t* out )
			{
				float x[ 4 ]; std::int32_t r[ 4 ];
				std::memcpy ( x, in, 16 );
				for ( int i = 0; i < 4; i++ )
				{
					r[ i ] = trunc ? static_cast< std::int32_t > ( x[ i ] )
						: static_cast< std::int32_t > ( std::nearbyint ( static_cast< double > ( x[ i ] ) ) );
				}
				std::memcpy ( out, r, 16 );
			};
			lane ( s_lo, r_lo );
			if ( ymm ) lane ( s_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto read_half_src ( const cpu_state& cpu, const memory_handler& mem, const instruction& instr,
									const operand& op, std::uint8_t* out, int bytes ) -> bool
		{
			if ( op.type == operand_type::xmm )
			{
				const auto* p = cpu.read_xmm ( op.xmm );
				if ( !p ) return false;
				std::memcpy ( out, p, bytes );
				return true;
			}
			if ( op.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( op.mem, instr );
				return mem.read ( addr, out, bytes );
			}
			return false;
		}

		inline auto cvt_dq2pd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const int count = ymm ? 4 : 2;
			std::uint8_t raw[ 16 ] = { }, res[ 32 ] = { };
			if ( !read_half_src ( cpu, mem, instr, instr.operands[ 1 ], raw, count * 4 ) ) return false;
			const auto* d = reinterpret_cast< const std::int32_t* > ( raw );
			auto* out = reinterpret_cast< double* > ( res );
			for ( int i = 0; i < count; i++ ) out[ i ] = static_cast< double > ( d[ i ] );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res, res + 16 ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cvt_pd2dq_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool trunc ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, res[ 16 ] = { }, zero[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			const int count = ymm ? 4 : 2;
			double x[ 4 ] = { };
			std::memcpy ( x, s_lo, 16 );
			if ( ymm ) std::memcpy ( x + 2, s_hi, 16 );
			std::int32_t r[ 4 ] = { };
			for ( int i = 0; i < count; i++ )
			{
				r[ i ] = trunc ? static_cast< std::int32_t > ( x[ i ] )
					: static_cast< std::int32_t > ( std::nearbyint ( x[ i ] ) );
			}
			std::memcpy ( res, r, count * 4 );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res, zero ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cvt_ps2pd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const int count = ymm ? 4 : 2;
			std::uint8_t raw[ 16 ] = { }, res[ 32 ] = { };
			if ( !read_half_src ( cpu, mem, instr, instr.operands[ 1 ], raw, count * 4 ) ) return false;
			const auto* f = reinterpret_cast< const float* > ( raw );
			auto* out = reinterpret_cast< double* > ( res );
			for ( int i = 0; i < count; i++ ) out[ i ] = static_cast< double > ( f[ i ] );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res, res + 16 ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cvt_pd2ps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, res[ 16 ] = { }, zero[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			const int count = ymm ? 4 : 2;
			double x[ 4 ] = { };
			std::memcpy ( x, s_lo, 16 );
			if ( ymm ) std::memcpy ( x + 2, s_hi, 16 );
			float r[ 4 ] = { };
			for ( int i = 0; i < count; i++ ) r[ i ] = static_cast< float > ( x[ i ] );
			std::memcpy ( res, r, count * 4 );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res, zero ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cvtsi2fp_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm || instr.operands[ 1 ].type != operand_type::xmm ) return false;
			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) return false;
			std::uint8_t base[ 16 ] = { }, raw[ 8 ] = { }, zero[ 16 ] = { };
			std::memcpy ( base, p, 16 );
			const int bytes = instr.operands[ 2 ].size == operand_size::qword ? 8 : 4;
			if ( !scalar_read ( cpu, mem, instr, instr.operands[ 2 ], raw, bytes ) ) return false;
			std::int64_t v = 0;
			if ( bytes == 8 ) std::memcpy ( &v, raw, 8 );
			else { std::int32_t t = 0; std::memcpy ( &t, raw, 4 ); v = t; }
			if ( dbl )
			{
				const double r = static_cast< double > ( v );
				std::memcpy ( base, &r, 8 );
			}
			else
			{
				const float r = static_cast< float > ( v );
				std::memcpy ( base, &r, 4 );
			}
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, base, zero ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto fp2si_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl, bool trunc ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::reg ) return false;
			std::uint8_t raw[ 8 ] = { };
			if ( !scalar_read ( cpu, mem, instr, instr.operands[ 1 ], raw, dbl ? 8 : 4 ) ) return false;
			std::int64_t r = 0;
			if ( dbl )
			{
				double x = 0.0;
				std::memcpy ( &x, raw, 8 );
				r = trunc ? static_cast< std::int64_t > ( x ) : static_cast< std::int64_t > ( std::nearbyint ( x ) );
			}
			else
			{
				float x = 0.0f;
				std::memcpy ( &x, raw, 4 );
				r = trunc ? static_cast< std::int64_t > ( x ) : static_cast< std::int64_t > ( std::nearbyint ( static_cast< double > ( x ) ) );
			}
			if ( instr.operands[ 0 ].size == operand_size::dword ) r &= 0xFFFFFFFFLL;
			cpu.write_gpr ( instr.operands[ 0 ].reg, static_cast< std::uint64_t > ( r ) );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto cvt_scalar_fp_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool to_double ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm || instr.operands[ 1 ].type != operand_type::xmm ) return false;
			const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			if ( !p ) return false;
			std::uint8_t base[ 16 ] = { }, raw[ 8 ] = { }, zero[ 16 ] = { };
			std::memcpy ( base, p, 16 );
			if ( !scalar_read ( cpu, mem, instr, instr.operands[ 2 ], raw, to_double ? 4 : 8 ) ) return false;
			if ( to_double )
			{
				float f = 0.0f;
				std::memcpy ( &f, raw, 4 );
				const double d = static_cast< double > ( f );
				std::memcpy ( base, &d, 8 );
			}
			else
			{
				double d = 0.0;
				std::memcpy ( &d, raw, 8 );
				const float f = static_cast< float > ( d );
				std::memcpy ( base, &f, 4 );
			}
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, base, zero ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto shift_bytes_lane ( int kind, int count, const std::uint8_t* in, std::uint8_t* out ) -> void
		{
			std::memset ( out, 0, 16 );
			if ( count >= 16 ) return;
			for ( int i = 0; i < 16; i++ )
			{
				if ( kind == 0 )
				{
					if ( i + count < 16 ) out[ i ] = in[ i + count ];
				}
				else
				{
					if ( i - count >= 0 ) out[ i ] = in[ i - count ];
				}
			}
		}

		template< typename T >
		inline auto shift_elems_lane ( int kind, std::uint64_t count, const std::uint8_t* in, std::uint8_t* out ) -> void
		{
			constexpr int bits = static_cast< int > ( sizeof ( T ) ) * 8;
			constexpr int n = 16 / static_cast< int > ( sizeof ( T ) );
			T x[ n ], r[ n ];
			std::memcpy ( x, in, 16 );
			for ( int i = 0; i < n; i++ )
			{
				if ( kind == 2 )
				{
					const auto s = static_cast< std::int64_t > ( x[ i ] );
					if ( count >= static_cast< std::uint64_t > ( bits ) ) r[ i ] = static_cast< T > ( s < 0 ? -1 : 0 );
					else r[ i ] = static_cast< T > ( s >> count );
				}
				else if ( kind == 0 )
				{
					const auto u = static_cast< std::uint64_t > ( static_cast< std::make_unsigned_t< T > > ( x[ i ] ) );
					r[ i ] = count >= static_cast< std::uint64_t > ( bits ) ? 0 : static_cast< T > ( u << count );
				}
				else
				{
					const auto u = static_cast< std::uint64_t > ( static_cast< std::make_unsigned_t< T > > ( x[ i ] ) );
					r[ i ] = count >= static_cast< std::uint64_t > ( bits ) ? 0 : static_cast< T > ( u >> count );
				}
			}
			std::memcpy ( out, r, 16 );
		}

		template< typename T >
		inline auto shift_handler_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int kind ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			std::uint64_t count = 0;
			if ( instr.operands[ 2 ].type == operand_type::imm )
			{
				count = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			}
			else if ( instr.operands[ 2 ].type == operand_type::xmm )
			{
				const auto* p = cpu.read_xmm ( instr.operands[ 2 ].xmm );
				if ( !p ) return false;
				std::memcpy ( &count, p, 8 );
			}
			else if ( instr.operands[ 2 ].type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( instr.operands[ 2 ].mem, instr );
				if ( !mem.read ( addr, &count, 8 ) ) return false;
			}
			else return false;
			shift_elems_lane< T > ( kind, count, s_lo, r_lo );
			if ( ymm ) shift_elems_lane< T > ( kind, count, s_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto shift_byte_handler ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int kind ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			if ( instr.operands[ 2 ].type != operand_type::imm ) return false;
			const int count = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			shift_bytes_lane ( kind, count, s_lo, r_lo );
			if ( ymm ) shift_bytes_lane ( kind, count, s_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pshuf_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int mode ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* in, std::uint8_t* out )
			{
				if ( mode == 0 )
				{
					const auto* d = reinterpret_cast< const std::uint32_t* > ( in );
					auto* o = reinterpret_cast< std::uint32_t* > ( out );
					for ( int i = 0; i < 4; i++ ) o[ i ] = d[ ( imm >> ( 2 * i ) ) & 3 ];
				}
				else
				{
					const auto* w = reinterpret_cast< const std::uint16_t* > ( in );
					auto* o = reinterpret_cast< std::uint16_t* > ( out );
					std::memcpy ( out, in, 16 );
					const int base = ( mode == 1 ) ? 4 : 0;
					for ( int i = 0; i < 4; i++ ) o[ base + i ] = w[ base + ( ( imm >> ( 2 * i ) ) & 3 ) ];
				}
			};
			lane ( s_lo, r_lo );
			if ( ymm ) lane ( s_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpalignr ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out )
			{
				std::uint8_t tmp[ 32 ] = { };
				std::memcpy ( tmp, b, 16 );
				std::memcpy ( tmp + 16, a, 16 );
				std::memset ( out, 0, 16 );
				for ( int i = 0; i < 16; i++ )
				{
					if ( imm + i < 32 ) out[ i ] = tmp[ imm + i ];
				}
			};
			lane ( a_lo, b_lo, r_lo );
			if ( ymm ) lane ( a_hi, b_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vptest ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 0 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, b_lo, b_hi ) ) return false;
			bool zf = true, cf = true;
			const int n = ymm ? 2 : 1;
			for ( int l = 0; l < n; l++ )
			{
				const auto* a = l == 0 ? a_lo : a_hi;
				const auto* b = l == 0 ? b_lo : b_hi;
				for ( int i = 0; i < 16; i++ )
				{
					if ( ( a[ i ] & b[ i ] ) != 0 ) zf = false;
					if ( ( static_cast< std::uint8_t > ( ~a[ i ] ) & b[ i ] ) != 0 ) cf = false;
				}
			}
			cpu.set_flag ( cpu_state::flag_zf, zf );
			cpu.set_flag ( cpu_state::flag_cf, cf );
			cpu.set_flag ( cpu_state::flag_af, false );
			cpu.set_flag ( cpu_state::flag_of, false );
			cpu.set_flag ( cpu_state::flag_pf, false );
			cpu.set_flag ( cpu_state::flag_sf, false );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto qword_cmp_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool greater ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out )
			{
				std::uint64_t x[ 2 ], y[ 2 ];
				std::memcpy ( x, a, 16 );
				std::memcpy ( y, b, 16 );
				for ( int i = 0; i < 2; i++ )
				{
					bool c;
					if ( greater ) c = static_cast< std::int64_t > ( x[ i ] ) > static_cast< std::int64_t > ( y[ i ] );
					else c = x[ i ] == y[ i ];
					const std::uint64_t m = c ? ~0ULL : 0ULL;
					std::memcpy ( out + i * 8, &m, 8 );
				}
			};
			lane ( a_lo, b_lo, r_lo );
			if ( ymm ) lane ( a_hi, b_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpblendd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 4 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 3 ].imm );
			std::uint8_t a_lo[ 16 ] = { }, a_hi[ 16 ] = { };
			std::uint8_t b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, a_lo, a_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, b_lo, b_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t* out, int l )
			{
				const auto* da = reinterpret_cast< const std::uint32_t* > ( a );
				const auto* db = reinterpret_cast< const std::uint32_t* > ( b );
				auto* dout = reinterpret_cast< std::uint32_t* > ( out );
				for ( int i = 0; i < 4; i++ ) dout[ i ] = ( ( imm >> ( l * 4 + i ) ) & 1 ) ? db[ i ] : da[ i ];
			};
			lane ( a_lo, b_lo, r_lo, 0 );
			if ( ymm ) lane ( a_hi, b_hi, r_hi, 1 );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpermq_imm ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			if ( !is_ymm ( instr ) ) return false;
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			std::uint64_t src[ 4 ] = { };
			std::memcpy ( src, s_lo, 16 );
			std::memcpy ( src + 2, s_hi, 16 );
			std::uint64_t out[ 4 ] = { };
			for ( int i = 0; i < 4; i++ ) out[ i ] = src[ ( imm >> ( 2 * i ) ) & 3 ];
			std::memcpy ( r_lo, out, 16 );
			std::memcpy ( r_hi, out + 2, 16 );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpermil_imm ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			std::uint8_t s_lo[ 16 ] = { }, s_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, s_lo, s_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* in, std::uint8_t* out, int l )
			{
				if ( dbl )
				{
					const auto* q = reinterpret_cast< const std::uint64_t* > ( in );
					auto* o = reinterpret_cast< std::uint64_t* > ( out );
					o[ 0 ] = q[ ( imm >> ( l * 2 + 0 ) ) & 1 ];
					o[ 1 ] = q[ ( imm >> ( l * 2 + 1 ) ) & 1 ];
				}
				else
				{
					const auto* d = reinterpret_cast< const std::uint32_t* > ( in );
					auto* o = reinterpret_cast< std::uint32_t* > ( out );
					for ( int i = 0; i < 4; i++ ) o[ i ] = d[ ( imm >> ( 2 * i ) ) & 3 ];
				}
			};
			lane ( s_lo, r_lo, 0 );
			if ( ymm ) lane ( s_hi, r_hi, 1 );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpermil_var ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool dbl ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t d_lo[ 16 ] = { }, d_hi[ 16 ] = { };
			std::uint8_t c_lo[ 16 ] = { }, c_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, d_lo, d_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, c_lo, c_hi ) ) return false;
			auto lane = [ & ] ( const std::uint8_t* d, const std::uint8_t* c, std::uint8_t* out )
			{
				if ( dbl )
				{
					const auto* qd = reinterpret_cast< const std::uint64_t* > ( d );
					const auto* qc = reinterpret_cast< const std::uint64_t* > ( c );
					auto* o = reinterpret_cast< std::uint64_t* > ( out );
					for ( int i = 0; i < 2; i++ ) o[ i ] = qd[ ( ( qc[ i ] & 1 ) != 0 ) ? 1 : 0 ];
				}
				else
				{
					const auto* dd = reinterpret_cast< const std::uint32_t* > ( d );
					const auto* dc = reinterpret_cast< const std::uint32_t* > ( c );
					auto* o = reinterpret_cast< std::uint32_t* > ( out );
					for ( int i = 0; i < 4; i++ ) o[ i ] = dd[ dc[ i ] & 3 ];
				}
			};
			lane ( d_lo, c_lo, r_lo );
			if ( ymm ) lane ( d_hi, c_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vextracti128 ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 1 ].type != operand_type::xmm ) return false;
			const auto* lo = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			const auto* hi = cpu.read_ymm_hi ( instr.operands[ 1 ].xmm );
			if ( !lo || !hi ) return false;
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			const auto* sel = ( imm & 1 ) ? hi : lo;
			const auto& dst = instr.operands[ 0 ];
			if ( dst.type == operand_type::xmm )
			{
				cpu.write_xmm ( dst.xmm, sel );
				cpu.zero_ymm_hi ( dst.xmm );
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto addr = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( addr, sel, 16 ) ) return false;
			}
			else return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpbroadcast_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int elem ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t raw[ 8 ] = { };
			if ( !scalar_read ( cpu, mem, instr, instr.operands[ 1 ], raw, elem ) && instr.operands[ 1 ].type != operand_type::xmm ) return false;
			if ( instr.operands[ 1 ].type == operand_type::xmm )
			{
				const auto* p = cpu.read_xmm ( instr.operands[ 1 ].xmm );
				if ( !p ) return false;
				std::memcpy ( raw, p, elem );
			}
			std::uint8_t res[ 16 ] = { }, zero[ 16 ] = { };
			for ( int i = 0; i < 16; i += elem ) std::memcpy ( res + i, raw, elem );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, res, ymm ? res : zero ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vpermd_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			if ( !is_ymm ( instr ) ) return false;
			std::uint8_t idx_lo[ 16 ] = { }, idx_hi[ 16 ] = { };
			std::uint8_t tab_lo[ 16 ] = { }, tab_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, idx_lo, idx_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, tab_lo, tab_hi ) ) return false;
			const auto* ti = reinterpret_cast< const std::uint32_t* > ( idx_lo );
			const auto* th = reinterpret_cast< const std::uint32_t* > ( idx_hi );
			std::uint32_t tab[ 8 ] = { };
			std::memcpy ( tab, tab_lo, 16 );
			std::memcpy ( tab + 4, tab_hi, 16 );
			std::uint32_t out[ 8 ] = { };
			for ( int i = 0; i < 4; i++ ) out[ i ] = tab[ ti[ i ] & 7 ];
			for ( int i = 0; i < 4; i++ ) out[ 4 + i ] = tab[ th[ i ] & 7 ];
			std::memcpy ( r_lo, out, 16 );
			std::memcpy ( r_hi, out + 4, 16 );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< typename T >
		inline auto varshift_handler ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int kind ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
			const auto ymm = is_ymm ( instr );
			std::uint8_t d_lo[ 16 ] = { }, d_hi[ 16 ] = { };
			std::uint8_t c_lo[ 16 ] = { }, c_hi[ 16 ] = { };
			std::uint8_t r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, d_lo, d_hi ) ) return false;
			if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, c_lo, c_hi ) ) return false;
			constexpr int bits = static_cast< int > ( sizeof ( T ) ) * 8;
			auto lane = [ & ] ( const std::uint8_t* d, const std::uint8_t* c, std::uint8_t* out )
			{
				constexpr int n = 16 / static_cast< int > ( sizeof ( T ) );
				T x[ n ], r[ n ];
				std::make_unsigned_t< T > cnt[ n ];
				std::memcpy ( x, d, 16 );
				std::memcpy ( cnt, c, 16 );
				for ( int i = 0; i < n; i++ )
				{
					const auto count = static_cast< std::uint64_t > ( cnt[ i ] );
					if ( kind == 2 )
					{
						const auto s = static_cast< std::int64_t > ( x[ i ] );
						if ( count >= static_cast< std::uint64_t > ( bits ) ) r[ i ] = static_cast< T > ( s < 0 ? -1 : 0 );
						else r[ i ] = static_cast< T > ( s >> count );
					}
					else if ( kind == 0 )
					{
						const auto u = static_cast< std::uint64_t > ( static_cast< std::make_unsigned_t< T > > ( x[ i ] ) );
						r[ i ] = count >= static_cast< std::uint64_t > ( bits ) ? 0 : static_cast< T > ( u << count );
					}
					else
					{
						const auto u = static_cast< std::uint64_t > ( static_cast< std::make_unsigned_t< T > > ( x[ i ] ) );
						r[ i ] = count >= static_cast< std::uint64_t > ( bits ) ? 0 : static_cast< T > ( u >> count );
					}
				}
				std::memcpy ( out, r, 16 );
			};
			lane ( d_lo, c_lo, r_lo );
			if ( ymm ) lane ( d_hi, c_hi, r_hi );
			if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, r_hi ) ) return false;
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto vaddps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, false, 0 ); }
		inline auto vaddpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, true, 0 ); }
		inline auto vaddss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, false, 0 ); }
		inline auto vaddsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, true, 0 ); }
		inline auto vsubps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, false, 1 ); }
		inline auto vsubpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, true, 1 ); }
		inline auto vsubss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, false, 1 ); }
		inline auto vsubsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, true, 1 ); }
		inline auto vmulps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, false, 2 ); }
		inline auto vmulpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, true, 2 ); }
		inline auto vmulss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, false, 2 ); }
		inline auto vmulsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, true, 2 ); }
		inline auto vdivps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, false, 3 ); }
		inline auto vdivpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, true, 3 ); }
		inline auto vdivss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, false, 3 ); }
		inline auto vdivsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, true, 3 ); }
		inline auto vminps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, false, 4 ); }
		inline auto vminpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, true, 4 ); }
		inline auto vminss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, false, 4 ); }
		inline auto vminsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, true, 4 ); }
		inline auto vmaxps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, false, 5 ); }
		inline auto vmaxpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_bin_impl ( cpu, mem, instr, true, 5 ); }
		inline auto vmaxss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, false, 5 ); }
		inline auto vmaxsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, true, 5 ); }
		inline auto vsqrtps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_sqrt_impl ( cpu, mem, instr, false ); }
		inline auto vsqrtpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_sqrt_impl ( cpu, mem, instr, true ); }
		inline auto vsqrtss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, false, 7 ); }
		inline auto vsqrtsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp_scalar_impl ( cpu, mem, instr, true, 7 ); }
		inline auto vandps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 0 ); }
		inline auto vandpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 0 ); }
		inline auto vandnps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 1 ); }
		inline auto vandnpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 1 ); }
		inline auto vorps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 2 ); }
		inline auto vorpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 2 ); }
		inline auto vxorps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 3 ); }
		inline auto vxorpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return bit_bin_impl ( cpu, mem, instr, 3 ); }
		inline auto vaddsubps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return addsub_impl ( cpu, mem, instr, false ); }
		inline auto vaddsubpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return addsub_impl ( cpu, mem, instr, true ); }
		inline auto vshufps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shuf_impl ( cpu, mem, instr, false ); }
		inline auto vshufpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shuf_impl ( cpu, mem, instr, true ); }
		inline auto vunpcklps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return unpck_impl ( cpu, mem, instr, false, false ); }
		inline auto vunpckhps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return unpck_impl ( cpu, mem, instr, false, true ); }
		inline auto vunpcklpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return unpck_impl ( cpu, mem, instr, true, false ); }
		inline auto vunpckhpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return unpck_impl ( cpu, mem, instr, true, true ); }
		inline auto vcmpps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cmp_packed_impl ( cpu, mem, instr, false ); }
		inline auto vcmppd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cmp_packed_impl ( cpu, mem, instr, true ); }
		inline auto vcmpss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cmp_scalar_impl ( cpu, mem, instr, false ); }
		inline auto vcmpsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cmp_scalar_impl ( cpu, mem, instr, true ); }
		inline auto vmovmskps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return movmsk_impl ( cpu, instr, false ); }
		inline auto vmovmskpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return movmsk_impl ( cpu, instr, true ); }
		inline auto vcvtdq2ps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_dq2ps ( cpu, mem, instr ); }
		inline auto vcvtps2dq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_ps2dq_impl ( cpu, mem, instr, false ); }
		inline auto vcvttps2dq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_ps2dq_impl ( cpu, mem, instr, true ); }
		inline auto vcvtdq2pd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_dq2pd ( cpu, mem, instr ); }
		inline auto vcvtpd2dq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_pd2dq_impl ( cpu, mem, instr, false ); }
		inline auto vcvttpd2dq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_pd2dq_impl ( cpu, mem, instr, true ); }
		inline auto vcvtps2pd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_ps2pd ( cpu, mem, instr ); }
		inline auto vcvtpd2ps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_pd2ps ( cpu, mem, instr ); }
		inline auto vcvtsi2ss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvtsi2fp_impl ( cpu, mem, instr, false ); }
		inline auto vcvtsi2sd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvtsi2fp_impl ( cpu, mem, instr, true ); }
		inline auto vcvttss2si ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp2si_impl ( cpu, mem, instr, false, true ); }
		inline auto vcvttsd2si ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp2si_impl ( cpu, mem, instr, true, true ); }
		inline auto vcvtss2si ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp2si_impl ( cpu, mem, instr, false, false ); }
		inline auto vcvtsd2si ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fp2si_impl ( cpu, mem, instr, true, false ); }
		inline auto vcvtss2sd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_scalar_fp_impl ( cpu, mem, instr, true ); }
		inline auto vcvtsd2ss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return cvt_scalar_fp_impl ( cpu, mem, instr, false ); }
		inline auto vpsllw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::uint16_t > ( cpu, mem, instr, 0 ); }
		inline auto vpslld ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::uint32_t > ( cpu, mem, instr, 0 ); }
		inline auto vpsllq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::uint64_t > ( cpu, mem, instr, 0 ); }
		inline auto vpsrlw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::uint16_t > ( cpu, mem, instr, 1 ); }
		inline auto vpsrld ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::uint32_t > ( cpu, mem, instr, 1 ); }
		inline auto vpsrlq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::uint64_t > ( cpu, mem, instr, 1 ); }
		inline auto vpsraw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::int16_t > ( cpu, mem, instr, 2 ); }
		inline auto vpsrad ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_handler_impl< std::int32_t > ( cpu, mem, instr, 2 ); }
		inline auto vpslldq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_byte_handler ( cpu, mem, instr, 1 ); }
		inline auto vpsrldq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return shift_byte_handler ( cpu, mem, instr, 0 ); }
		inline auto vpshufd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return pshuf_impl ( cpu, mem, instr, 0 ); }
		inline auto vpshufhw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return pshuf_impl ( cpu, mem, instr, 1 ); }
		inline auto vpshuflw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return pshuf_impl ( cpu, mem, instr, 2 ); }
		inline auto vpcmpeqq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return qword_cmp_impl ( cpu, mem, instr, false ); }
		inline auto vpcmpgtq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return qword_cmp_impl ( cpu, mem, instr, true ); }
		inline auto vpermilps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count >= 3 && instr.operands[ 2 ].type == operand_type::imm ) return vpermil_imm ( cpu, mem, instr, false );
			return vpermil_var ( cpu, mem, instr, false );
		}
		inline auto vpermilpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count >= 3 && instr.operands[ 2 ].type == operand_type::imm ) return vpermil_imm ( cpu, mem, instr, true );
			return vpermil_var ( cpu, mem, instr, true );
		}
		inline auto vpbroadcastb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpbroadcast_impl ( cpu, mem, instr, 1 ); }
		inline auto vpbroadcastw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpbroadcast_impl ( cpu, mem, instr, 2 ); }
		inline auto vpbroadcastd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpbroadcast_impl ( cpu, mem, instr, 4 ); }
		inline auto vpbroadcastq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpbroadcast_impl ( cpu, mem, instr, 8 ); }
		inline auto vpermd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpermd_impl ( cpu, mem, instr ); }
		inline auto vpermps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpermd_impl ( cpu, mem, instr ); }
		inline auto vpermq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpermq_imm ( cpu, mem, instr ); }
		inline auto vpermpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return vpermq_imm ( cpu, mem, instr ); }
		inline auto vpsllvd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return varshift_handler< std::uint32_t > ( cpu, mem, instr, 0 ); }
		inline auto vpsllvq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return varshift_handler< std::uint64_t > ( cpu, mem, instr, 0 ); }
		inline auto vpsrlvd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return varshift_handler< std::uint32_t > ( cpu, mem, instr, 1 ); }
		inline auto vpsrlvq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return varshift_handler< std::uint64_t > ( cpu, mem, instr, 1 ); }
		inline auto vpsravd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return varshift_handler< std::int32_t > ( cpu, mem, instr, 2 ); }
	}
}
