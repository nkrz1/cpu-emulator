#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include "types.hpp"

class cpu_state
{
public:
	cpu_state ( );
	~cpu_state ( ) = default;

	std::array< std::uint64_t, 16 > gpr;
	std::uint64_t rip;
	std::uint64_t fs_base;
	std::uint64_t gs_base;
	std::array< std::array< std::uint8_t, 16 >, 16 > xmm;
	std::array< std::array< std::uint8_t, 32 >, 16 > ymm;
	std::array< std::array< std::uint8_t, 16 >, 16 > ymm_hi;
	std::uint64_t rflags;
	bool is_32;

	bool exception_pending;
	bool exception_has_error_code;
	std::uint8_t exception_vector;
	std::uint64_t exception_error_code;
	std::uint64_t exception_saved_rip;

	instruction instr;

	static constexpr std::uint8_t flag_cf = 0;
	static constexpr std::uint8_t flag_pf = 2;
	static constexpr std::uint8_t flag_af = 4;
	static constexpr std::uint8_t flag_zf = 6;
	static constexpr std::uint8_t flag_sf = 7;
	static constexpr std::uint8_t flag_tf = 8;
	static constexpr std::uint8_t flag_if = 9;
	static constexpr std::uint8_t flag_df = 10;
	static constexpr std::uint8_t flag_of = 11;

	static constexpr std::uint64_t cl_sentinel = 0xFFFFFFFFFFFFFFFF;

	auto read_ymm_hi ( std::uint8_t index ) const -> const std::uint8_t*;
	auto write_ymm_hi ( std::uint8_t index, const std::uint8_t* data ) -> void;
	auto zero_ymm_hi ( std::uint8_t index ) -> void;

	auto get_flag ( std::uint8_t bit ) const -> bool;
	auto set_flag ( std::uint8_t bit, bool value ) -> void;
	auto update_flags_zsp ( std::uint64_t result, operand_size size ) -> void;
	auto update_flags_logic ( std::uint64_t result, operand_size size ) -> void;
	auto update_af_add ( std::uint64_t a, std::uint64_t b, std::uint64_t carry ) -> void;
	auto update_af_sub ( std::uint64_t a, std::uint64_t b, std::uint64_t borrow ) -> void;
	auto raise_exception ( std::uint64_t saved_rip, std::uint8_t vector, std::uint64_t error_code = 0, bool has_error_code = false ) -> void;
	auto read_gpr ( std::uint8_t index ) const -> std::uint64_t;
	auto write_gpr ( std::uint8_t index, std::uint64_t value ) -> void;
	auto write_gpr_sized ( std::uint8_t index, std::uint64_t value, operand_size size ) -> void;
	auto read_xmm ( std::uint8_t index ) const -> const std::uint8_t*;
	auto write_xmm ( std::uint8_t index, const std::uint8_t* data ) -> void;
	auto calculate_effective_address ( const memory_operand& mem, const instruction& instr ) const -> std::uint64_t;
	auto calculate_memory_address ( const memory_operand& mem, const instruction& instr ) const -> std::uint64_t;
	auto reset ( ) -> void;
};

inline cpu_state::cpu_state ( )
	: rip ( 0 ), fs_base ( 0 ), gs_base ( 0 ), rflags ( 0x202 ), is_32 ( false )
{
	this->gpr.fill ( 0 );
	this->exception_pending = false;
	this->exception_has_error_code = false;
	this->exception_vector = 0;
	this->exception_error_code = 0;
	this->exception_saved_rip = 0;

	for ( auto& xmm_reg : this->xmm )
	{
		xmm_reg.fill ( 0 );
	}

	for ( auto& ymm_reg : this->ymm )
	{
		ymm_reg.fill ( 0 );
	}

	for ( auto& hi : this->ymm_hi )
	{
		hi.fill ( 0 );
	}
}

inline auto cpu_state::get_flag ( std::uint8_t bit ) const -> bool
{
	return ( this->rflags >> bit ) & 1;
}

inline auto cpu_state::set_flag ( std::uint8_t bit, bool value ) -> void
{
	if ( value )
	{
		this->rflags |= ( 1ULL << bit );
	}
	else
	{
		this->rflags &= ~( 1ULL << bit );
	}
}

inline auto cpu_state::update_flags_zsp ( std::uint64_t result, operand_size size ) -> void
{
	std::uint64_t masked_result = result;

	if ( size == operand_size::byte )
	{
		masked_result &= 0xFF;
	}
	else if ( size == operand_size::word )
	{
		masked_result &= 0xFFFF;
	}
	else if ( size == operand_size::dword )
	{
		masked_result &= 0xFFFFFFFF;
	}

	this->set_flag ( this->flag_zf, masked_result == 0 );

	bool sign_bit = false;

	if ( size == operand_size::byte )
	{
		sign_bit = ( masked_result & 0x80 ) != 0;
	}
	else if ( size == operand_size::word )
	{
		sign_bit = ( masked_result & 0x8000 ) != 0;
	}
	else if ( size == operand_size::dword )
	{
		sign_bit = ( masked_result & 0x80000000 ) != 0;
	}
	else
	{
		sign_bit = ( masked_result & 0x8000000000000000ULL ) != 0;
	}

	this->set_flag ( this->flag_sf, sign_bit );

	std::uint8_t low_byte = static_cast< std::uint8_t > ( masked_result & 0xFF );
	std::uint8_t parity = 0;

	for ( int i = 0; i < 8; ++i )
	{
		parity ^= ( low_byte >> i ) & 1;
	}

	this->set_flag ( this->flag_pf, parity == 0 );
}

inline auto cpu_state::update_flags_logic ( std::uint64_t result, operand_size size ) -> void
{
	this->set_flag ( this->flag_cf, false );
	this->set_flag ( this->flag_of, false );
	this->update_flags_zsp ( result, size );
}

inline auto cpu_state::update_af_add ( std::uint64_t a, std::uint64_t b, std::uint64_t carry ) -> void
{
	this->set_flag ( this->flag_af, ( ( a & 0xF ) + ( b & 0xF ) + carry ) > 0xF );
}

inline auto cpu_state::update_af_sub ( std::uint64_t a, std::uint64_t b, std::uint64_t borrow ) -> void
{
	this->set_flag ( this->flag_af, ( a & 0xF ) < ( ( b & 0xF ) + borrow ) );
}

inline auto cpu_state::raise_exception ( std::uint64_t saved_rip, std::uint8_t vector, std::uint64_t error_code, bool has_error_code ) -> void
{
	this->exception_pending = true;
	this->exception_has_error_code = has_error_code;
	this->exception_vector = vector;
	this->exception_error_code = error_code;
	this->exception_saved_rip = saved_rip;
}

inline auto cpu_state::read_gpr ( std::uint8_t index ) const -> std::uint64_t
{
	if ( index >= 16 && index < 20 )
	{
		return ( this->gpr[ index - 16 ] >> 8 ) & 0xFFULL;
	}

	if ( index >= 20 )
	{
		return 0;
	}

	return this->gpr[ index ];
}

inline auto cpu_state::write_gpr ( std::uint8_t index, std::uint64_t value ) -> void
{
	if ( index >= 16 && index < 20 )
	{
		const auto parent = static_cast< std::size_t > ( index - 16 );
		this->gpr[ parent ] = ( this->gpr[ parent ] & ~0xFF00ULL ) | ( ( value & 0xFFULL ) << 8 );
		return;
	}

	if ( index >= 20 )
	{
		return;
	}

	this->gpr[ index ] = value;
}

inline auto cpu_state::write_gpr_sized ( std::uint8_t index, std::uint64_t value, operand_size size ) -> void
{
	if ( index >= 16 && index < 20 )
	{
		const auto parent = static_cast< std::uint8_t > ( index - 16 );
		if ( size == operand_size::byte )
		{
			this->write_gpr ( index, value );
		}
		else
		{
			this->write_gpr_sized ( parent, value, size );
		}
		return;
	}

	if ( index >= 20 )
	{
		return;
	}

	if ( size == operand_size::byte )
	{
		value = ( this->gpr[ index ] & ~0xFFULL ) | ( value & 0xFFULL );
	}
	else if ( size == operand_size::word )
	{
		value = ( this->gpr[ index ] & ~0xFFFFULL ) | ( value & 0xFFFFULL );
	}
	else if ( size == operand_size::dword )
	{
		value &= 0xFFFFFFFFULL;
	}

	this->gpr[ index ] = value;
}

inline auto cpu_state::read_xmm ( std::uint8_t index ) const -> const std::uint8_t*
{
	if ( index >= 16 )
	{
		return nullptr;
	}

	return this->xmm[ index ].data ( );
}

inline auto cpu_state::write_xmm ( std::uint8_t index, const std::uint8_t* data ) -> void
{
	if ( index >= 16 || !data )
	{
		return;
	}

	std::memcpy ( this->xmm[ index ].data ( ), data, 16 );
}

inline auto cpu_state::read_ymm_hi ( std::uint8_t index ) const -> const std::uint8_t*
{
	if ( index >= 16 )
	{
		return nullptr;
	}

	return this->ymm_hi[ index ].data ( );
}

inline auto cpu_state::write_ymm_hi ( std::uint8_t index, const std::uint8_t* data ) -> void
{
	if ( index >= 16 || !data )
	{
		return;
	}

	std::memcpy ( this->ymm_hi[ index ].data ( ), data, 16 );
}

inline auto cpu_state::zero_ymm_hi ( std::uint8_t index ) -> void
{
	if ( index >= 16 )
	{
		return;
	}

	this->ymm_hi[ index ].fill ( 0 );
}

inline auto cpu_state::calculate_effective_address ( const memory_operand& mem, const instruction& instr ) const -> std::uint64_t
{
	if ( mem.has_absolute )
	{
		if ( instr.is_32 || instr.has_address_size )
		{
			return mem.absolute & 0xFFFFFFFFULL;
		}

		return mem.absolute;
	}

	if ( mem.addr16 )
	{
		std::uint64_t address = 0;

		if ( mem.base != 0xFF )
		{
			address += this->read_gpr ( mem.base ) & 0xFFFFULL;
		}

		if ( mem.index != 0xFF )
		{
			address += ( this->read_gpr ( mem.index ) & 0xFFFFULL ) * mem.scale;
		}

		address += static_cast< std::int64_t > ( mem.displacement );
		return address & 0xFFFFULL;
	}

	const auto next_rip = instr.address + instr.length;
	std::uint64_t address = 0;

	if ( mem.base == 16 )
	{
		address = next_rip;
	}
	else if ( mem.base != 0xFF )
	{
		address = read_gpr ( mem.base );
	}

	if ( mem.index != 0xFF )
	{
		address += read_gpr ( mem.index ) * mem.scale;
	}

	address += mem.displacement;

	if ( instr.is_32 || instr.has_address_size )
	{
		address &= 0xFFFFFFFFULL;
	}

	return address;
}

inline auto cpu_state::calculate_memory_address ( const memory_operand& mem, const instruction& instr ) const -> std::uint64_t
{
	auto address = this->calculate_effective_address ( mem, instr );

	if ( instr.has_segment_prefix )
	{
		if ( instr.segment_prefix == 0x64 )
		{
			address += this->fs_base;
		}
		else if ( instr.segment_prefix == 0x65 )
		{
			address += this->gs_base;
		}
	}

	return address;
}

inline auto cpu_state::reset ( ) -> void
{
	this->gpr.fill ( 0 );
	this->rip = 0;
	this->rflags = 0x202;
	this->exception_pending = false;
	this->exception_has_error_code = false;
	this->exception_vector = 0;
	this->exception_error_code = 0;
	this->exception_saved_rip = 0;

	for ( auto& xmm_reg : this->xmm )
	{
		xmm_reg.fill ( 0 );
	}

	for ( auto& ymm_reg : this->ymm )
	{
		ymm_reg.fill ( 0 );
	}

	for ( auto& hi : this->ymm_hi )
	{
		hi.fill ( 0 );
	}
}