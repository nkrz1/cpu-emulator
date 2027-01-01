#pragma once
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cmath>
#include "floating.hpp"

namespace instructions
{
	namespace sse
	{
		inline auto sse_int_read ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, std::uint8_t ( &src )[ 16 ] ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			operand src_op = instr.operands[ 1 ];
			if ( src_op.type == operand_type::reg )
			{
				src_op.type = operand_type::xmm;
			}
			return read_xmm_or_mem ( cpu, mem, instr, src_op, src );
		}

		template< typename T, typename Fn >
		inline auto packed_bin ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, Fn fn ) -> bool
		{
			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			constexpr int lanes = 16 / static_cast< int >( sizeof ( T ) );
			T a[ lanes ], b[ lanes ], r[ lanes ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );
			for ( int i = 0; i < lanes; i++ )
			{
				r[ i ] = fn ( a[ i ], b[ i ] );
			}
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< typename T, typename Fn >
		inline auto packed_fp ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, Fn fn ) -> bool
		{
			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			constexpr int lanes = 16 / static_cast< int >( sizeof ( T ) );
			T a[ lanes ], b[ lanes ], r[ lanes ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );
			for ( int i = 0; i < lanes; i++ )
			{
				r[ i ] = fn ( a[ i ], b[ i ] );
			}
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto addpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_fp< double > ( cpu, mem, instr, [ ] ( double a, double b ) { return a + b; } );
		}

		inline auto subpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_fp< double > ( cpu, mem, instr, [ ] ( double a, double b ) { return a - b; } );
		}

		inline auto mulpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_fp< double > ( cpu, mem, instr, [ ] ( double a, double b ) { return a * b; } );
		}

		inline auto divpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_fp< double > ( cpu, mem, instr, [ ] ( double a, double b ) { return a / b; } );
		}

		inline auto paddb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint8_t > ( cpu, mem, instr, [ ] ( std::uint8_t a, std::uint8_t b ) { return static_cast< std::uint8_t > ( a + b ); } );
		}

		inline auto paddw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return static_cast< std::uint16_t > ( a + b ); } );
		}

		inline auto paddd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a + b; } );
		}

		inline auto paddq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint64_t > ( cpu, mem, instr, [ ] ( std::uint64_t a, std::uint64_t b ) { return a + b; } );
		}

		inline auto psubb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint8_t > ( cpu, mem, instr, [ ] ( std::uint8_t a, std::uint8_t b ) { return static_cast< std::uint8_t > ( a - b ); } );
		}

		inline auto psubw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return static_cast< std::uint16_t > ( a - b ); } );
		}

		inline auto psubd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a - b; } );
		}

		inline auto psubq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint64_t > ( cpu, mem, instr, [ ] ( std::uint64_t a, std::uint64_t b ) { return a - b; } );
		}

		inline auto pcmpeqb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint8_t > ( cpu, mem, instr, [ ] ( std::uint8_t a, std::uint8_t b ) { return a == b ? static_cast< std::uint8_t > ( 0xFF ) : static_cast< std::uint8_t > ( 0 ); } );
		}

		inline auto pcmpeqw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return a == b ? static_cast< std::uint16_t > ( 0xFFFF ) : static_cast< std::uint16_t > ( 0 ); } );
		}

		inline auto pcmpeqd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a == b ? 0xFFFFFFFFu : 0u; } );
		}

		inline auto pandn ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint64_t > ( cpu, mem, instr, [ ] ( std::uint64_t a, std::uint64_t b ) { return ( ~a ) & b; } );
		}

		inline auto pmullw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return static_cast< std::uint16_t > ( static_cast< std::uint32_t > ( a ) * b ); } );
		}

		inline auto pmulhuw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return static_cast< std::uint16_t > ( ( static_cast< std::uint32_t > ( a ) * b ) >> 16 ); } );
		}

		inline auto pmulhw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int16_t > ( cpu, mem, instr, [ ] ( std::int16_t a, std::int16_t b ) { return static_cast< std::int16_t > ( ( static_cast< std::int32_t > ( a ) * b ) >> 16 ); } );
		}

		inline auto pminub ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint8_t > ( cpu, mem, instr, [ ] ( std::uint8_t a, std::uint8_t b ) { return a < b ? a : b; } );
		}

		inline auto pmaxub ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint8_t > ( cpu, mem, instr, [ ] ( std::uint8_t a, std::uint8_t b ) { return a > b ? a : b; } );
		}

		inline auto pminw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int16_t > ( cpu, mem, instr, [ ] ( std::int16_t a, std::int16_t b ) { return a < b ? a : b; } );
		}

		inline auto pmaxw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int16_t > ( cpu, mem, instr, [ ] ( std::int16_t a, std::int16_t b ) { return a > b ? a : b; } );
		}

		inline auto pavgb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint8_t > ( cpu, mem, instr, [ ] ( std::uint8_t a, std::uint8_t b ) { return static_cast< std::uint8_t > ( ( static_cast< std::uint32_t > ( a ) + b + 1 ) >> 1 ); } );
		}

		inline auto pavgw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return static_cast< std::uint16_t > ( ( static_cast< std::uint32_t > ( a ) + b + 1 ) >> 1 ); } );
		}

		inline auto pmuludq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			std::uint32_t a[ 4 ], b[ 4 ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );

			std::uint64_t r[ 2 ];
			r[ 0 ] = static_cast< std::uint64_t > ( a[ 0 ] ) * b[ 0 ];
			r[ 1 ] = static_cast< std::uint64_t > ( a[ 2 ] ) * b[ 2 ];
			std::memcpy ( res, r, 16 );

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto psadbw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			std::uint64_t r[ 2 ] = { 0, 0 };
			for ( int i = 0; i < 16; i++ )
			{
				const int diff = static_cast< int > ( dst[ i ] ) - static_cast< int > ( src[ i ] );
				r[ i / 8 ] += static_cast< std::uint64_t > ( diff < 0 ? -diff : diff );
			}
			std::memcpy ( res, r, 16 );

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pshufb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			for ( int i = 0; i < 16; i++ )
			{
				res[ i ] = ( src[ i ] & 0x80 ) ? 0 : dst[ src[ i ] & 0x0F ];
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pshufhw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 )
			{
				return false;
			}
			std::uint8_t src[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto order = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			std::uint16_t in[ 8 ], out[ 8 ];
			std::memcpy ( in, src, 16 );

			for ( int i = 0; i < 4; i++ )
			{
				out[ i ] = in[ i ];
				out[ 4 + i ] = in[ 4 + ( ( order >> ( 2 * i ) ) & 3 ) ];
			}
			std::memcpy ( res, out, 16 );

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pshuflw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 )
			{
				return false;
			}
			std::uint8_t src[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto order = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			std::uint16_t in[ 8 ], out[ 8 ];
			std::memcpy ( in, src, 16 );

			for ( int i = 0; i < 4; i++ )
			{
				out[ i ] = in[ ( order >> ( 2 * i ) ) & 3 ];
				out[ 4 + i ] = in[ 4 + i ];
			}
			std::memcpy ( res, out, 16 );

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pmulld ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a * b; } );
		}

		inline auto pminb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int8_t > ( cpu, mem, instr, [ ] ( std::int8_t a, std::int8_t b ) { return a < b ? a : b; } );
		}

		inline auto pmaxb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int8_t > ( cpu, mem, instr, [ ] ( std::int8_t a, std::int8_t b ) { return a > b ? a : b; } );
		}

		inline auto pmind ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int32_t > ( cpu, mem, instr, [ ] ( std::int32_t a, std::int32_t b ) { return a < b ? a : b; } );
		}

		inline auto pmaxd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int32_t > ( cpu, mem, instr, [ ] ( std::int32_t a, std::int32_t b ) { return a > b ? a : b; } );
		}

		inline auto pminuw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return a < b ? a : b; } );
		}

		inline auto pmaxuw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint16_t > ( cpu, mem, instr, [ ] ( std::uint16_t a, std::uint16_t b ) { return a > b ? a : b; } );
		}

		inline auto pminud ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a < b ? a : b; } );
		}

		inline auto pmaxud ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint32_t > ( cpu, mem, instr, [ ] ( std::uint32_t a, std::uint32_t b ) { return a > b ? a : b; } );
		}

		inline auto pcmpeqq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::uint64_t > ( cpu, mem, instr, [ ] ( std::uint64_t a, std::uint64_t b ) { return a == b ? 0xFFFFFFFFFFFFFFFFULL : 0ULL; } );
		}

		inline auto pcmpgtq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int64_t > ( cpu, mem, instr, [ ] ( std::int64_t a, std::int64_t b ) { return a > b ? -1LL : 0LL; } );
		}

		template< typename T >
		inline auto pabs ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t data[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, data ) )
			{
				return false;
			}

			T values[ 16 / sizeof ( T ) ];
			std::memcpy ( values, data, 16 );
			for ( auto& v : values )
			{
				if ( v < 0 )
				{
					using U = typename std::make_unsigned< T >::type;
					v = static_cast< T > ( static_cast< U > ( 0 ) - static_cast< U > ( v ) );
				}
			}
			std::memcpy ( data, values, 16 );

			cpu.write_xmm ( instr.operands[ 0 ].xmm, data );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pabsb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pabs< std::int8_t > ( cpu, mem, instr );
		}

		inline auto pabsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pabs< std::int16_t > ( cpu, mem, instr );
		}

		inline auto pabsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pabs< std::int32_t > ( cpu, mem, instr );
		}

		template< typename SrcT, typename DstT, int Count >
		inline auto pmovx ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t data[ 16 ] = { };
			const auto& src = instr.operands[ 1 ];

			if ( src.type == operand_type::xmm || src.type == operand_type::reg )
			{
				std::memcpy ( data, cpu.read_xmm ( src.xmm ), 16 );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, data, Count * sizeof ( SrcT ) ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			SrcT in[ Count ];
			DstT out[ Count ];
			std::memcpy ( in, data, Count * sizeof ( SrcT ) );
			for ( int i = 0; i < Count; i++ )
			{
				out[ i ] = static_cast< DstT > ( in[ i ] );
			}

			std::uint8_t res[ 16 ] = { };
			std::memcpy ( res, out, Count * sizeof ( DstT ) );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pmovzxbw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::uint8_t, std::uint16_t, 8 > ( cpu, mem, instr );
		}

		inline auto pmovzxbd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::uint8_t, std::uint32_t, 4 > ( cpu, mem, instr );
		}

		inline auto pmovzxbq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::uint8_t, std::uint64_t, 2 > ( cpu, mem, instr );
		}

		inline auto pmovzxwd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::uint16_t, std::uint32_t, 4 > ( cpu, mem, instr );
		}

		inline auto pmovzxwq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::uint16_t, std::uint64_t, 2 > ( cpu, mem, instr );
		}

		inline auto pmovzxdq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::uint32_t, std::uint64_t, 2 > ( cpu, mem, instr );
		}

		inline auto pmovsxbw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::int8_t, std::int16_t, 8 > ( cpu, mem, instr );
		}

		inline auto pmovsxbd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::int8_t, std::int32_t, 4 > ( cpu, mem, instr );
		}

		inline auto pmovsxbq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::int8_t, std::int64_t, 2 > ( cpu, mem, instr );
		}

		inline auto pmovsxwd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::int16_t, std::int32_t, 4 > ( cpu, mem, instr );
		}

		inline auto pmovsxwq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::int16_t, std::int64_t, 2 > ( cpu, mem, instr );
		}

		inline auto pmovsxdq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pmovx< std::int32_t, std::int64_t, 2 > ( cpu, mem, instr );
		}

		template< int ElemSize >
		inline auto blend_imm ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			for ( int i = 0; i < 16 / ElemSize; i++ )
			{
				const bool take_src = ( ( imm >> i ) & 1 ) != 0;
				for ( int b = 0; b < ElemSize; b++ )
				{
					res[ i * ElemSize + b ] = take_src ? src[ i * ElemSize + b ] : dst[ i * ElemSize + b ];
				}
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< int ElemSize >
		inline auto blendv ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			std::uint8_t mask[ 16 ] = { };
			std::memcpy ( mask, cpu.read_xmm ( 0 ), 16 );

			for ( int i = 0; i < 16 / ElemSize; i++ )
			{
				const bool take_src = ( mask[ i * ElemSize + ElemSize - 1 ] & 0x80 ) != 0;
				for ( int b = 0; b < ElemSize; b++ )
				{
					res[ i * ElemSize + b ] = take_src ? src[ i * ElemSize + b ] : dst[ i * ElemSize + b ];
				}
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto blendps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return blend_imm< 4 > ( cpu, mem, instr );
		}

		inline auto blendpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return blend_imm< 8 > ( cpu, mem, instr );
		}

		inline auto pblendw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return blend_imm< 2 > ( cpu, mem, instr );
		}

		inline auto blendvps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return blendv< 4 > ( cpu, mem, instr );
		}

		inline auto blendvpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return blendv< 8 > ( cpu, mem, instr );
		}

		inline auto pblendvb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return blendv< 1 > ( cpu, mem, instr );
		}

		inline auto palignr ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			std::uint8_t temp[ 32 ] = { };
			std::memcpy ( temp, src, 16 );
			std::memcpy ( temp + 16, dst, 16 );

			const int shift = static_cast< int > ( instr.operands[ 2 ].imm & 0xFF );
			for ( int i = 0; i < 16; i++ )
			{
				const int index = i + shift;
				res[ i ] = ( index < 32 ) ? temp[ index ] : 0;
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto read_scalar_src ( cpu_state& cpu, const memory_handler& mem, const instruction& instr,
			const operand& src, std::size_t bytes, std::uint64_t& value ) -> bool
		{
			value = 0;

			if ( src.type == operand_type::xmm )
			{
				std::memcpy ( &value, cpu.read_xmm ( src.xmm ), bytes );
				return true;
			}

			if ( src.type == operand_type::reg )
			{
				value = cpu.read_gpr ( src.reg );
				if ( bytes < 8 )
				{
					value &= ( 1ULL << ( bytes * 8 ) ) - 1;
				}
				return true;
			}

			if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				return mem.read ( address, &value, bytes );
			}

			return false;
		}

		inline auto ptest ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			std::uint64_t and_all = 0;
			std::uint64_t andn_all = 0;

			for ( int i = 0; i < 16; i++ )
			{
				and_all |= static_cast< std::uint64_t > ( dst[ i ] & src[ i ] );
				andn_all |= static_cast< std::uint64_t > ( src[ i ] & static_cast< std::uint8_t > ( ~dst[ i ] ) );
			}

			cpu.set_flag ( cpu_state::flag_zf, and_all == 0 );
			cpu.set_flag ( cpu_state::flag_cf, andn_all == 0 );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto packusdw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			std::int32_t a[ 4 ], b[ 4 ];
			std::uint16_t r[ 8 ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );

			auto clamp = [ ] ( std::int32_t v ) -> std::uint16_t
			{
				if ( v < 0 ) return 0;
				if ( v > 65535 ) return 65535;
				return static_cast< std::uint16_t > ( v );
			};

			for ( int i = 0; i < 4; i++ )
			{
				r[ i ] = clamp ( a[ i ] );
				r[ 4 + i ] = clamp ( b[ i ] );
			}

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< bool Sub, bool Saturate >
		inline auto phoriz_word ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			std::int16_t a[ 8 ], b[ 8 ], r[ 8 ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );

			auto sat16 = [ ] ( int v ) -> std::int16_t
			{
				if ( v < -32768 ) return -32768;
				if ( v > 32767 ) return 32767;
				return static_cast< std::int16_t > ( v );
			};

			for ( int i = 0; i < 4; i++ )
			{
				const int sa = Sub ? ( static_cast< int > ( a[ 2 * i ] ) - a[ 2 * i + 1 ] ) : ( static_cast< int > ( a[ 2 * i ] ) + a[ 2 * i + 1 ] );
				const int sb = Sub ? ( static_cast< int > ( b[ 2 * i ] ) - b[ 2 * i + 1 ] ) : ( static_cast< int > ( b[ 2 * i ] ) + b[ 2 * i + 1 ] );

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

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< bool Sub >
		inline auto phoriz_dword ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			std::uint32_t a[ 4 ], b[ 4 ], r[ 4 ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );

			auto op = [ ] ( std::uint32_t x, std::uint32_t y ) -> std::uint32_t
			{
				return Sub ? ( x - y ) : ( x + y );
			};

			r[ 0 ] = op ( a[ 0 ], a[ 1 ] );
			r[ 1 ] = op ( a[ 2 ], a[ 3 ] );
			r[ 2 ] = op ( b[ 0 ], b[ 1 ] );
			r[ 3 ] = op ( b[ 2 ], b[ 3 ] );

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto phaddw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return phoriz_word< false, false > ( cpu, mem, instr );
		}

		inline auto phaddsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return phoriz_word< false, true > ( cpu, mem, instr );
		}

		inline auto phsubw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return phoriz_word< true, false > ( cpu, mem, instr );
		}

		inline auto phsubsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return phoriz_word< true, true > ( cpu, mem, instr );
		}

		inline auto phaddd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return phoriz_dword< false > ( cpu, mem, instr );
		}

		inline auto phsubd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return phoriz_dword< true > ( cpu, mem, instr );
		}

		inline auto pmaddubsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			std::uint8_t a[ 16 ];
			std::int8_t b[ 16 ];
			std::int16_t r[ 8 ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );

			for ( int i = 0; i < 8; i++ )
			{
				const int sum = static_cast< int > ( a[ 2 * i ] ) * static_cast< int > ( b[ 2 * i ] )
					+ static_cast< int > ( a[ 2 * i + 1 ] ) * static_cast< int > ( b[ 2 * i + 1 ] );

				if ( sum < -32768 ) r[ i ] = -32768;
				else if ( sum > 32767 ) r[ i ] = 32767;
				else r[ i ] = static_cast< std::int16_t > ( sum );
			}

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto round_mode_from ( const instruction& instr ) -> int
		{
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ instr.operand_count - 1 ].imm );
			if ( ( imm & 0x08 ) != 0 )
			{
				return 0;
			}
			return imm & 0x03;
		}

		inline auto round_fp ( double v, int mode ) -> double
		{
			switch ( mode )
			{
				case 0: return std::nearbyint ( v );
				case 1: return std::floor ( v );
				case 2: return std::ceil ( v );
				default: return std::trunc ( v );
			}
		}

		inline auto roundps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			float a[ 4 ], r[ 4 ];
			std::memcpy ( a, src, 16 );
			const int mode = round_mode_from ( instr );

			for ( int i = 0; i < 4; i++ )
			{
				r[ i ] = static_cast< float > ( round_fp ( static_cast< double > ( a[ i ] ), mode ) );
			}

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto roundpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			double a[ 2 ], r[ 2 ];
			std::memcpy ( a, src, 16 );
			const int mode = round_mode_from ( instr );

			for ( int i = 0; i < 2; i++ )
			{
				r[ i ] = round_fp ( a[ i ], mode );
			}

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto roundss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint64_t raw = 0;
			if ( !read_scalar_src ( cpu, mem, instr, instr.operands[ 1 ], 4, raw ) )
			{
				return false;
			}

			float f = 0;
			const auto lo = static_cast< std::uint32_t > ( raw );
			std::memcpy ( &f, &lo, 4 );
			f = static_cast< float > ( round_fp ( static_cast< double > ( f ), round_mode_from ( instr ) ) );

			std::uint8_t res[ 16 ];
			std::memcpy ( res, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );
			std::memcpy ( res, &f, 4 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto roundsd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint64_t raw = 0;
			if ( !read_scalar_src ( cpu, mem, instr, instr.operands[ 1 ], 8, raw ) )
			{
				return false;
			}

			double d = 0;
			std::memcpy ( &d, &raw, 8 );
			d = round_fp ( d, round_mode_from ( instr ) );

			std::uint8_t res[ 16 ];
			std::memcpy ( res, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );
			std::memcpy ( res, &d, 8 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto insertps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			const auto& src_op = instr.operands[ 1 ];
			int src_index = 0;

			if ( src_op.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src_op.mem, instr );
				if ( !mem.read ( address, src, 4 ) )
				{
					return false;
				}
			}
			else if ( src_op.type == operand_type::xmm )
			{
				std::memcpy ( src, cpu.read_xmm ( src_op.xmm ), 16 );
				const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
				src_index = ( imm >> 6 ) & 0x03;
			}
			else
			{
				return false;
			}

			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			const int dst_index = ( imm >> 4 ) & 0x03;

			std::uint8_t res[ 16 ];
			std::memcpy ( res, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );
			std::memcpy ( res + dst_index * 4, src + src_index * 4, 4 );

			for ( int i = 0; i < 4; i++ )
			{
				if ( ( imm >> i ) & 1 )
				{
					std::memset ( res + i * 4, 0, 4 );
				}
			}

			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		template< int ElemSize >
		inline auto pinsr ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint64_t value = 0;
			const auto& src = instr.operands[ 1 ];

			if ( src.type == operand_type::reg )
			{
				value = cpu.read_gpr ( src.reg );
			}
			else if ( src.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( src.mem, instr );
				if ( !mem.read ( address, &value, ElemSize ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			std::uint8_t res[ 16 ];
			std::memcpy ( res, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );
			const int index = static_cast< int > ( instr.operands[ 2 ].imm ) & ( 16 / ElemSize - 1 );
			std::memcpy ( res + index * ElemSize, &value, ElemSize );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pinsrb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pinsr< 1 > ( cpu, mem, instr );
		}

		inline auto pinsrw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pinsr< 2 > ( cpu, mem, instr );
		}

		inline auto pinsrd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pinsr< 4 > ( cpu, mem, instr );
		}

		inline auto pinsrq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pinsr< 8 > ( cpu, mem, instr );
		}

		template< int ElemSize >
		inline auto pextr ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 1 ].type != operand_type::xmm )
			{
				return false;
			}

			const auto src = cpu.read_xmm ( instr.operands[ 1 ].xmm );
			const int index = static_cast< int > ( instr.operands[ 2 ].imm ) & ( 16 / ElemSize - 1 );
			std::uint64_t value = 0;
			std::memcpy ( &value, src + index * ElemSize, ElemSize );

			const auto& dst = instr.operands[ 0 ];

			if ( dst.type == operand_type::reg )
			{
				if ( ElemSize <= 4 )
				{
					cpu.write_gpr ( dst.reg, value & 0xFFFFFFFFULL );
				}
				else
				{
					cpu.write_gpr ( dst.reg, value );
				}
			}
			else if ( dst.type == operand_type::mem )
			{
				const auto address = cpu.calculate_memory_address ( dst.mem, instr );
				if ( !mem.write ( address, &value, ElemSize ) )
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto pextrb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pextr< 1 > ( cpu, mem, instr );
		}

		inline auto pextrw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pextr< 2 > ( cpu, mem, instr );
		}

		inline auto pextrd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pextr< 4 > ( cpu, mem, instr );
		}

		inline auto pextrq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pextr< 8 > ( cpu, mem, instr );
		}

		inline auto dpps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			float a[ 4 ], b[ 4 ], r[ 4 ] = { };
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );

			float sum = 0.0f;
			for ( int j = 0; j < 4; j++ )
			{
				if ( ( imm >> ( 4 + j ) ) & 1 )
				{
					sum += a[ j ] * b[ j ];
				}
			}

			for ( int i = 0; i < 4; i++ )
			{
				r[ i ] = ( ( imm >> i ) & 1 ) ? sum : 0.0f;
			}

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto dppd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}

			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			const auto imm = static_cast< std::uint8_t > ( instr.operands[ 2 ].imm );
			double a[ 2 ], b[ 2 ], r[ 2 ] = { };
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );

			double sum = 0.0;
			for ( int j = 0; j < 2; j++ )
			{
				if ( ( imm >> ( 4 + j ) ) & 1 )
				{
					sum += a[ j ] * b[ j ];
				}
			}

			for ( int i = 0; i < 2; i++ )
			{
				r[ i ] = ( ( imm >> i ) & 1 ) ? sum : 0.0;
			}

			std::uint8_t res[ 16 ];
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto psignb ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int8_t > ( cpu, mem, instr, [ ] ( std::int8_t a, std::int8_t b ) -> std::int8_t
			{
				if ( b > 0 ) return a;
				if ( b < 0 ) return static_cast< std::int8_t > ( 0u - static_cast< std::uint8_t > ( a ) );
				return 0;
			} );
		}

		inline auto psignw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int16_t > ( cpu, mem, instr, [ ] ( std::int16_t a, std::int16_t b ) -> std::int16_t
			{
				if ( b > 0 ) return a;
				if ( b < 0 ) return static_cast< std::int16_t > ( 0u - static_cast< std::uint16_t > ( a ) );
				return 0;
			} );
		}

		inline auto psignd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return packed_bin< std::int32_t > ( cpu, mem, instr, [ ] ( std::int32_t a, std::int32_t b ) -> std::int32_t
			{
				if ( b > 0 ) return a;
				if ( b < 0 ) return static_cast< std::int32_t > ( 0u - static_cast< std::uint32_t > ( a ) );
				return 0;
			} );
		}

		inline auto pmulhrsw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			std::uint8_t src[ 16 ] = { }, dst[ 16 ] = { }, res[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			std::memcpy ( dst, cpu.read_xmm ( instr.operands[ 0 ].xmm ), 16 );

			std::int16_t a[ 8 ], b[ 8 ];
			std::uint16_t r[ 8 ];
			std::memcpy ( a, dst, 16 );
			std::memcpy ( b, src, 16 );
			for ( int i = 0; i < 8; i++ )
			{
				const std::int32_t product = static_cast< std::int32_t > ( a[ i ] ) * static_cast< std::int32_t > ( b[ i ] );
				r[ i ] = static_cast< std::uint16_t > ( ( product + 0x4000 ) >> 15 );
			}
			std::memcpy ( res, r, 16 );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto mpsadbw_lane ( const std::uint8_t* a, const std::uint8_t* b, std::uint8_t imm, int lane, std::uint8_t* out ) -> void
		{
			const int off1 = ( lane == 0 ? ( ( imm >> 2 ) & 1 ) : ( ( imm >> 5 ) & 1 ) ) * 4;
			const int off2 = ( lane == 0 ? ( imm & 3 ) : ( ( imm >> 3 ) & 3 ) ) * 4;

			std::uint8_t res[ 16 ] = { };
			for ( int k = 0; k < 8; k++ )
			{
				std::uint32_t sum = 0;
				for ( int j = 0; j < 4; j++ )
				{
					const int d = static_cast< int > ( a[ off1 + k + j ] ) - static_cast< int > ( b[ off2 + j ] );
					sum += static_cast< std::uint32_t > ( d < 0 ? -d : d );
				}
				const auto w = static_cast< std::uint16_t > ( sum );
				std::memcpy ( res + k * 2, &w, 2 );
			}
			std::memcpy ( out, res, 16 );
		}

		inline auto mpsadbw ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			if ( !sse_int_read ( cpu, mem, instr, src ) )
			{
				return false;
			}
			const auto dst = cpu.read_xmm ( instr.operands[ 0 ].xmm );
			std::uint8_t res[ 16 ] = { };
			mpsadbw_lane ( dst, src, static_cast< std::uint8_t > ( instr.operands[ 2 ].imm ), 0, res );
			cpu.write_xmm ( instr.operands[ 0 ].xmm, res );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto movntdqa ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm || instr.operands[ 1 ].type != operand_type::mem )
			{
				return false;
			}

			std::uint8_t src[ 16 ] = { };
			const auto address = cpu.calculate_memory_address ( instr.operands[ 1 ].mem, instr );
			if ( !mem.read ( address, src, 16 ) )
			{
				return false;
			}
			cpu.write_xmm ( instr.operands[ 0 ].xmm, src );
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto crc32 ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::reg )
			{
				return false;
			}

			std::size_t bytes = 4;
			switch ( instr.operands[ 1 ].size )
			{
				case operand_size::byte: bytes = 1; break;
				case operand_size::word: bytes = 2; break;
				case operand_size::dword: bytes = 4; break;
				case operand_size::qword: bytes = 8; break;
				default: break;
			}

			std::uint64_t src = 0;
			if ( !read_scalar_src ( cpu, mem, instr, instr.operands[ 1 ], bytes, src ) )
			{
				return false;
			}

			std::uint32_t crc = static_cast< std::uint32_t > ( cpu.read_gpr ( instr.operands[ 0 ].reg ) );
			for ( std::size_t i = 0; i < bytes; i++ )
			{
				crc ^= static_cast< std::uint32_t > ( ( src >> ( 8 * i ) ) & 0xFF );
				for ( int bit = 0; bit < 8; bit++ )
				{
					crc = ( crc & 1 ) ? ( ( crc >> 1 ) ^ 0x82F63B78u ) : ( crc >> 1 );
				}
			}

			if ( instr.operands[ 0 ].size == operand_size::qword )
			{
				cpu.write_gpr ( instr.operands[ 0 ].reg, static_cast< std::uint64_t > ( crc ) );
			}
			else
			{
				cpu.write_gpr_sized ( instr.operands[ 0 ].reg, crc, operand_size::dword );
			}
			cpu.rip = instr.address + instr.length;
			return true;
		}

		inline auto extractps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
		{
			return pextr< 4 > ( cpu, mem, instr );
		}
	}
}
