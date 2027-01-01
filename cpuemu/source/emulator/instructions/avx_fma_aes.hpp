#pragma once
#include <cmath>
#include <cstring>
#include <cstdint>

namespace instructions::avxfma
{
	inline auto is_ymm ( const instruction& instr ) -> bool
	{
		return instr.vex_l || instr.operands[ 0 ].size == operand_size::yword;
	}

	template< typename T >
	inline auto fma_packed ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int order, int op, bool alt ) -> bool
	{
		if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ) return false;
		const auto ymm = is_ymm ( instr );
		std::uint8_t d_lo[ 16 ] = { }, d_hi[ 16 ] = { }, b_lo[ 16 ] = { }, b_hi[ 16 ] = { };
		std::uint8_t c_lo[ 16 ] = { }, c_hi[ 16 ] = { }, r_lo[ 16 ] = { }, r_hi[ 16 ] = { };
		const auto* dp = cpu.read_xmm ( instr.operands[ 0 ].xmm );
		const auto* dhp = cpu.read_ymm_hi ( instr.operands[ 0 ].xmm );
		if ( !dp || !dhp ) return false;
		std::memcpy ( d_lo, dp, 16 );
		if ( ymm ) std::memcpy ( d_hi, dhp, 16 );
		if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, b_lo, b_hi ) ) return false;
		if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, c_lo, c_hi ) ) return false;
		auto lane = [ & ] ( const std::uint8_t* d, const std::uint8_t* b, const std::uint8_t* c, std::uint8_t* out, int lane_idx )
		{
			constexpr int n = 16 / static_cast< int > ( sizeof ( T ) );
			T x[ n ], y[ n ], z[ n ], r[ n ];
			std::memcpy ( x, d, 16 );
			std::memcpy ( y, b, 16 );
			std::memcpy ( z, c, 16 );
			for ( int i = 0; i < n; i++ )
			{
				T a, bb, cc;
				if ( order == 132 ) { a = x[ i ]; bb = z[ i ]; cc = y[ i ]; }
				else if ( order == 213 ) { a = y[ i ]; bb = x[ i ]; cc = z[ i ]; }
				else { a = y[ i ]; bb = z[ i ]; cc = x[ i ]; }
				T prod = a * bb;
				if ( alt )
				{
					const bool odd = ( ( lane_idx * n + i ) & 1 ) != 0;
					const bool add = ( op == 0 ) ? odd : !odd;
					r[ i ] = add ? prod + cc : prod - cc;
				}
				else if ( op == 0 ) r[ i ] = prod + cc;
				else if ( op == 1 ) r[ i ] = prod - cc;
				else if ( op == 2 ) r[ i ] = cc - prod;
				else r[ i ] = -( prod + cc );
			}
			std::memcpy ( out, r, 16 );
		};
		lane ( d_lo, b_lo, c_lo, r_lo, 0 );
		if ( ymm ) lane ( d_hi, b_hi, c_hi, r_hi, 1 );
		const std::uint8_t zero[ 16 ] = { };
		if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r_lo, ymm ? r_hi : zero ) ) return false;
		cpu.rip = instr.address + instr.length;
		return true;
	}

	template< typename T >
	inline auto fma_scalar ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int order, int op ) -> bool
	{
		if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm || instr.vex_l ) return false;
		std::uint8_t d[ 16 ] = { }, b[ 16 ] = { }, c[ 16 ] = { }, r[ 16 ] = { };
		const auto* dp = cpu.read_xmm ( instr.operands[ 0 ].xmm );
		if ( !dp ) return false;
		std::memcpy ( d, dp, 16 );
		if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, b, r ) ) return false;
		const auto& op2 = instr.operands[ 2 ];
		if ( op2.type == operand_type::xmm )
		{
			const auto* p = cpu.read_xmm ( op2.xmm );
			if ( !p ) return false;
			std::memcpy ( c, p, sizeof ( T ) );
		}
		else if ( op2.type == operand_type::mem )
		{
			const auto addr = cpu.calculate_memory_address ( op2.mem, instr );
			if ( !mem.read ( addr, c, sizeof ( T ) ) ) return false;
		}
		else return false;
		T x, y, z, out;
		std::memcpy ( &x, d, sizeof ( T ) );
		std::memcpy ( &y, b, sizeof ( T ) );
		std::memcpy ( &z, c, sizeof ( T ) );
		T a, bb, cc;
		if ( order == 132 ) { a = x; bb = z; cc = y; }
		else if ( order == 213 ) { a = y; bb = x; cc = z; }
		else { a = y; bb = z; cc = x; }
		if ( op == 0 ) out = a * bb + cc;
		else if ( op == 1 ) out = a * bb - cc;
		else if ( op == 2 ) out = cc - a * bb;
		else out = -( a * bb + cc );
		std::memcpy ( r, d, 16 );
		std::memcpy ( r, &out, sizeof ( T ) );
		const std::uint8_t zero[ 16 ] = { };
		if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, r, zero ) ) return false;
		cpu.rip = instr.address + instr.length;
		return true;
	}

	inline auto aes_sbox ( std::uint8_t x ) -> std::uint8_t
	{
		static const std::uint8_t box[ 256 ] = {
			0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
			0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
			0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
			0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
			0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
			0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
			0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
			0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
			0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
			0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
			0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
			0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
			0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
			0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
			0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
			0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
		};
		return box[ x ];
	}

	inline auto aes_inv_sbox ( std::uint8_t x ) -> std::uint8_t
	{
		static std::uint8_t inv[ 256 ];
		static bool init = false;
		if ( !init )
		{
			for ( int i = 0; i < 256; i++ ) inv[ aes_sbox ( static_cast< std::uint8_t > ( i ) ) ] = static_cast< std::uint8_t > ( i );
			init = true;
		}
		return inv[ x ];
	}

	inline auto gf_mul ( std::uint8_t a, std::uint8_t b ) -> std::uint8_t
	{
		std::uint8_t p = 0;
		for ( int i = 0; i < 8; i++ )
		{
			if ( b & 1 ) p ^= a;
			const bool hi = ( a & 0x80 ) != 0;
			a = static_cast< std::uint8_t > ( a << 1 );
			if ( hi ) a ^= 0x1b;
			b = static_cast< std::uint8_t > ( b >> 1 );
		}
		return p;
	}

	inline auto aes_sub_shift ( const std::uint8_t* in, std::uint8_t* out, bool inv ) -> void
	{
		for ( int c = 0; c < 4; c++ )
		{
			for ( int r = 0; r < 4; r++ )
			{
				const int sc = inv ? ( ( c - r ) & 3 ) : ( ( c + r ) & 3 );
				std::uint8_t b = in[ sc * 4 + r ];
				out[ c * 4 + r ] = inv ? aes_inv_sbox ( b ) : aes_sbox ( b );
			}
		}
	}

	inline auto aes_mix_columns ( const std::uint8_t* in, std::uint8_t* out, bool inv ) -> void
	{
		for ( int c = 0; c < 4; c++ )
		{
			const std::uint8_t* s = in + c * 4;
			std::uint8_t* d = out + c * 4;
			if ( !inv )
			{
				d[ 0 ] = gf_mul ( s[ 0 ], 2 ) ^ gf_mul ( s[ 1 ], 3 ) ^ s[ 2 ] ^ s[ 3 ];
				d[ 1 ] = s[ 0 ] ^ gf_mul ( s[ 1 ], 2 ) ^ gf_mul ( s[ 2 ], 3 ) ^ s[ 3 ];
				d[ 2 ] = s[ 0 ] ^ s[ 1 ] ^ gf_mul ( s[ 2 ], 2 ) ^ gf_mul ( s[ 3 ], 3 );
				d[ 3 ] = gf_mul ( s[ 0 ], 3 ) ^ s[ 1 ] ^ s[ 2 ] ^ gf_mul ( s[ 3 ], 2 );
			}
			else
			{
				d[ 0 ] = gf_mul ( s[ 0 ], 14 ) ^ gf_mul ( s[ 1 ], 11 ) ^ gf_mul ( s[ 2 ], 13 ) ^ gf_mul ( s[ 3 ], 9 );
				d[ 1 ] = gf_mul ( s[ 0 ], 9 ) ^ gf_mul ( s[ 1 ], 14 ) ^ gf_mul ( s[ 2 ], 11 ) ^ gf_mul ( s[ 3 ], 13 );
				d[ 2 ] = gf_mul ( s[ 0 ], 13 ) ^ gf_mul ( s[ 1 ], 9 ) ^ gf_mul ( s[ 2 ], 14 ) ^ gf_mul ( s[ 3 ], 11 );
				d[ 3 ] = gf_mul ( s[ 0 ], 11 ) ^ gf_mul ( s[ 1 ], 13 ) ^ gf_mul ( s[ 2 ], 9 ) ^ gf_mul ( s[ 3 ], 14 );
			}
		}
	}

	inline auto aes_round ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, int kind ) -> bool
	{
		if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm || instr.vex_l ) return false;
		std::uint8_t state[ 16 ] = { }, key[ 16 ] = { }, tmp[ 16 ] = { }, out[ 16 ] = { };
		const auto* sp = cpu.read_xmm ( instr.operands[ 1 ].xmm );
		if ( !sp ) return false;
		std::memcpy ( state, sp, 16 );
		if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 2 ], instr, key, tmp ) ) return false;
		if ( kind == 0 )
		{
			aes_sub_shift ( state, tmp, false );
			aes_mix_columns ( tmp, out, false );
			for ( int i = 0; i < 16; i++ ) out[ i ] ^= key[ i ];
		}
		else if ( kind == 1 )
		{
			aes_sub_shift ( state, out, false );
			for ( int i = 0; i < 16; i++ ) out[ i ] ^= key[ i ];
		}
		else if ( kind == 2 )
		{
			aes_sub_shift ( state, tmp, true );
			aes_mix_columns ( tmp, out, true );
			for ( int i = 0; i < 16; i++ ) out[ i ] ^= key[ i ];
		}
		else
		{
			aes_sub_shift ( state, out, true );
			for ( int i = 0; i < 16; i++ ) out[ i ] ^= key[ i ];
		}
		const std::uint8_t zero[ 16 ] = { };
		if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, out, zero ) ) return false;
		cpu.rip = instr.address + instr.length;
		return true;
	}

	inline auto aesimc ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
	{
		if ( instr.operand_count < 2 || instr.operands[ 0 ].type != operand_type::xmm || instr.vex_l ) return false;
		std::uint8_t in[ 16 ] = { }, tmp[ 16 ] = { }, out[ 16 ] = { };
		if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, in, tmp ) ) return false;
		aes_mix_columns ( in, out, true );
		const std::uint8_t zero[ 16 ] = { };
		if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, out, zero ) ) return false;
		cpu.rip = instr.address + instr.length;
		return true;
	}

#define CPUEMU_FMA_WRAPPERS( NAME, ORDER, OP, ALT ) \
	inline auto NAME##ps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fma_packed< float > ( cpu, mem, instr, ORDER, OP, ALT ); } \
	inline auto NAME##pd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fma_packed< double > ( cpu, mem, instr, ORDER, OP, ALT ); } \
	inline auto NAME##ss ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fma_scalar< float > ( cpu, mem, instr, ORDER, OP ); } \
	inline auto NAME##sd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fma_scalar< double > ( cpu, mem, instr, ORDER, OP ); }

	CPUEMU_FMA_WRAPPERS( vfmadd132, 132, 0, false )
	CPUEMU_FMA_WRAPPERS( vfmadd213, 213, 0, false )
	CPUEMU_FMA_WRAPPERS( vfmadd231, 231, 0, false )
	CPUEMU_FMA_WRAPPERS( vfmsub132, 132, 1, false )
	CPUEMU_FMA_WRAPPERS( vfmsub213, 213, 1, false )
	CPUEMU_FMA_WRAPPERS( vfmsub231, 231, 1, false )
	CPUEMU_FMA_WRAPPERS( vfnmadd132, 132, 2, false )
	CPUEMU_FMA_WRAPPERS( vfnmadd213, 213, 2, false )
	CPUEMU_FMA_WRAPPERS( vfnmadd231, 231, 2, false )
	CPUEMU_FMA_WRAPPERS( vfnmsub132, 132, 3, false )
	CPUEMU_FMA_WRAPPERS( vfnmsub213, 213, 3, false )
	CPUEMU_FMA_WRAPPERS( vfnmsub231, 231, 3, false )
#undef CPUEMU_FMA_WRAPPERS

#define CPUEMU_FMA_ALT_WRAPPERS( NAME, ORDER, OP ) \
	inline auto NAME##ps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fma_packed< float > ( cpu, mem, instr, ORDER, OP, true ); } \
	inline auto NAME##pd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return fma_packed< double > ( cpu, mem, instr, ORDER, OP, true ); }

	CPUEMU_FMA_ALT_WRAPPERS( vfmaddsub132, 132, 0 )
	CPUEMU_FMA_ALT_WRAPPERS( vfmaddsub213, 213, 0 )
	CPUEMU_FMA_ALT_WRAPPERS( vfmaddsub231, 231, 0 )
	CPUEMU_FMA_ALT_WRAPPERS( vfmsubadd132, 132, 1 )
	CPUEMU_FMA_ALT_WRAPPERS( vfmsubadd213, 213, 1 )
	CPUEMU_FMA_ALT_WRAPPERS( vfmsubadd231, 231, 1 )
#undef CPUEMU_FMA_ALT_WRAPPERS



	inline auto gather_impl ( cpu_state& cpu, const memory_handler& mem, const instruction& instr, bool idx64, bool data64 ) -> bool
	{
		if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm ||
			 instr.operands[ 1 ].type != operand_type::mem || instr.operands[ 2 ].type != operand_type::xmm ) return false;
		const bool L = instr.vex_l;
		const int data_b = data64 ? 8 : 4;
		const int idx_b = idx64 ? 8 : 4;
		const int n = ( idx64 && !data64 ) ? ( L ? 4 : 2 ) : ( ( L ? 32 : 16 ) / data_b );
		const int dest_bytes = ( idx64 && !data64 ) ? 16 : ( L ? 32 : 16 );
		std::uint8_t dstbuf[ 32 ] = { }, maskbuf[ 32 ] = { }, idxbuf[ 32 ] = { };
		const auto dst_reg = instr.operands[ 0 ].xmm;
		const auto mask_reg = instr.operands[ 2 ].xmm;
		const auto* dlo = cpu.read_xmm ( dst_reg );
		const auto* dhi = cpu.read_ymm_hi ( dst_reg );
		const auto* mlo = cpu.read_xmm ( mask_reg );
		const auto* mhi = cpu.read_ymm_hi ( mask_reg );
		if ( !dlo || !dhi || !mlo || !mhi ) return false;
		std::memcpy ( dstbuf, dlo, 16 );
		std::memcpy ( maskbuf, mlo, 16 );
		if ( dest_bytes == 32 )
		{
			std::memcpy ( dstbuf + 16, dhi, 16 );
			std::memcpy ( maskbuf + 16, mhi, 16 );
		}
		const int idx_reg = instr.operands[ 1 ].mem.index & 0x0F;
		const auto* ilo = cpu.read_xmm ( idx_reg );
		const auto* ihi = cpu.read_ymm_hi ( idx_reg );
		if ( !ilo || !ihi ) return false;
		const int idx_bytes = n * idx_b;
		std::memcpy ( idxbuf, ilo, 16 );
		if ( idx_bytes > 16 ) std::memcpy ( idxbuf + 16, ihi, 16 );
		const auto& mo = instr.operands[ 1 ].mem;
		std::uint64_t base = ( mo.base == 0xFF ) ? 0 : cpu.read_gpr ( mo.base );
		if ( instr.has_segment_prefix )
		{
			if ( instr.segment_prefix == 0x64 ) base += cpu.fs_base;
			else if ( instr.segment_prefix == 0x65 ) base += cpu.gs_base;
		}
		for ( int i = 0; i < n; i++ )
		{
			std::uint64_t m = 0;
			std::memcpy ( &m, maskbuf + i * data_b, data_b );
			const bool active = data64 ? ( ( m >> 63 ) & 1 ) != 0 : ( ( m >> 31 ) & 1 ) != 0;
			if ( !active ) continue;
			std::int64_t idx = 0;
			if ( idx64 )
			{
				std::uint64_t u = 0;
				std::memcpy ( &u, idxbuf + i * 8, 8 );
				idx = static_cast< std::int64_t > ( u );
			}
			else
			{
				std::int32_t v = 0;
				std::memcpy ( &v, idxbuf + i * 4, 4 );
				idx = static_cast< std::int64_t > ( v );
			}
			const std::uint64_t addr = base + static_cast< std::uint64_t > ( idx * static_cast< std::int64_t > ( mo.scale ) + mo.displacement );
			std::uint8_t tmp[ 8 ] = { };
			if ( !mem.read ( addr, tmp, data_b ) ) break;
			std::memcpy ( dstbuf + i * data_b, tmp, data_b );
			std::memset ( maskbuf + i * data_b, 0, data_b );
		}
		if ( n * data_b < dest_bytes )
		{
			std::memset ( dstbuf + n * data_b, 0, dest_bytes - n * data_b );
			std::memset ( maskbuf + n * data_b, 0, dest_bytes - n * data_b );
		}
		cpu.write_xmm ( dst_reg, dstbuf );
		cpu.write_xmm ( mask_reg, maskbuf );
		if ( dest_bytes == 32 )
		{
			cpu.write_ymm_hi ( dst_reg, dstbuf + 16 );
			cpu.write_ymm_hi ( mask_reg, maskbuf + 16 );
		}
		else
		{
			cpu.zero_ymm_hi ( dst_reg );
			cpu.zero_ymm_hi ( mask_reg );
		}
		cpu.rip = instr.address + instr.length;
		return true;
	}

	inline auto vaeskeygenassist ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool
	{
		if ( instr.operand_count < 3 || instr.operands[ 0 ].type != operand_type::xmm || instr.vex_l ) return false;
		std::uint8_t in[ 16 ] = { }, tmp[ 16 ] = { }, out[ 16 ] = { };
		if ( !instructions::avx256::read_src ( cpu, mem, instr.operands[ 1 ], instr, in, tmp ) ) return false;
		const auto imm = static_cast< std::uint32_t > ( static_cast< std::uint8_t > ( instr.operands[ 2 ].imm ) );
		auto subword = [ & ] ( std::uint32_t w ) -> std::uint32_t
		{
			std::uint32_t r = 0;
			for ( int i = 0; i < 4; i++ ) r |= static_cast< std::uint32_t > ( aes_sbox ( static_cast< std::uint8_t > ( ( w >> ( 8 * i ) ) & 0xFF ) ) ) << ( 8 * i );
			return r;
		};
		auto rotword = [ & ] ( std::uint32_t w ) -> std::uint32_t
		{
			return ( w >> 8 ) | ( w << 24 );
		};
		std::uint32_t x1 = 0, x3 = 0;
		std::memcpy ( &x1, in + 4, 4 );
		std::memcpy ( &x3, in + 12, 4 );
		const std::uint32_t r1 = subword ( x1 );
		const std::uint32_t r3 = subword ( x3 );
		const std::uint32_t d0 = r1;
		const std::uint32_t d1 = rotword ( r1 ) ^ imm;
		const std::uint32_t d2 = r3;
		const std::uint32_t d3 = rotword ( r3 ) ^ imm;
		std::memcpy ( out + 0, &d0, 4 );
		std::memcpy ( out + 4, &d1, 4 );
		std::memcpy ( out + 8, &d2, 4 );
		std::memcpy ( out + 12, &d3, 4 );
		const std::uint8_t zero[ 16 ] = { };
		if ( !instructions::avx256::write_dst ( cpu, mem, instr.operands[ 0 ], instr, out, zero ) ) return false;
		cpu.rip = instr.address + instr.length;
		return true;
	}

	inline auto vaesimc ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return aesimc ( cpu, mem, instr ); }
	inline auto vaesenc ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return aes_round ( cpu, mem, instr, 0 ); }
	inline auto vaesenclast ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return aes_round ( cpu, mem, instr, 1 ); }
	inline auto vaesdec ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return aes_round ( cpu, mem, instr, 2 ); }
	inline auto vaesdeclast ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return aes_round ( cpu, mem, instr, 3 ); }
	inline auto vgatherdps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, false, false ); }
	inline auto vgatherdpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, false, true ); }
	inline auto vgatherqps ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, true, false ); }
	inline auto vgatherqpd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, true, true ); }
	inline auto vpgatherdd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, false, false ); }
	inline auto vpgatherdq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, false, true ); }
	inline auto vpgatherqd ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, true, false ); }
	inline auto vpgatherqq ( cpu_state& cpu, const memory_handler& mem, const instruction& instr ) -> bool { return gather_impl ( cpu, mem, instr, true, true ); }

}
