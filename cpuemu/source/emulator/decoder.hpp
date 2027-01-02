#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include "types.hpp"

class decoder
{
public:
	decoder ( );
	~decoder ( ) = default;

	auto set_32bit ( bool value ) -> void;
	auto decode ( const std::uint8_t* bytes, std::size_t max_length, instruction& instr ) -> bool;

private:
	auto stack_operand_size ( const instruction& instr ) const -> operand_size;

	bool m_is_32;

	auto decode_impl ( const std::uint8_t* bytes, std::size_t max_length, instruction& instr ) -> bool;

	auto validate_lock ( const instruction& instr ) const -> bool;

	auto parse_prefixes ( const std::uint8_t* bytes, std::size_t& offset, instruction& instr ) -> void;

	auto parse_rex ( std::uint8_t byte, instruction& instr ) -> bool;

	auto parse_modrm ( const std::uint8_t* bytes, std::size_t& offset, std::size_t max_length,
					   instruction& instr, operand& op ) -> bool;

	auto parse_sib ( const std::uint8_t* bytes, std::size_t& offset, instruction& instr,
					 memory_operand& mem, std::uint8_t mod ) -> bool;

	auto parse_displacement ( const std::uint8_t* bytes, std::size_t& offset,
							  std::uint8_t mod, memory_operand& mem ) -> void;

	auto parse_immediate ( const std::uint8_t* bytes, std::size_t& offset,
						   operand_size size, std::uint64_t& imm ) -> void;

	auto get_register ( std::uint8_t modrm_field, bool rex_bit ) const -> std::uint8_t;

	auto decode_mov ( const std::uint8_t* bytes, std::size_t& offset,
					  std::size_t max_length, instruction& instr ) -> bool;

	auto decode_lea ( const std::uint8_t* bytes, std::size_t& offset,
					  std::size_t max_length, instruction& instr ) -> bool;

	auto decode_push_pop ( const std::uint8_t* bytes, std::size_t& offset,
						   instruction& instr ) -> bool;

	auto decode_ret ( const std::uint8_t* bytes, std::size_t& offset,
					  instruction& instr ) -> bool;

	auto decode_arithmetic ( const std::uint8_t* bytes, std::size_t& offset,
							 std::size_t max_length, instruction& instr ) -> bool;

	auto decode_jcc ( const std::uint8_t* bytes, std::size_t& offset,
					  instruction& instr ) -> bool;

	auto decode_call ( const std::uint8_t* bytes, std::size_t& offset,
					   std::size_t max_length, instruction& instr ) -> bool;

	auto decode_jmp ( const std::uint8_t* bytes, std::size_t& offset,
					  std::size_t max_length, instruction& instr ) -> bool;

	auto decode_two_byte ( const std::uint8_t* bytes, std::size_t& offset,
						   std::size_t max_length, instruction& instr ) -> bool;

	auto decode_three_byte ( const std::uint8_t* bytes, std::size_t& offset,
							 std::size_t max_length, instruction& instr, std::uint8_t map ) -> bool;

	auto decode_vex ( const std::uint8_t* bytes, std::size_t& offset,
					  std::size_t max_length, instruction& instr ) -> bool;
};

inline decoder::decoder ( )
	: m_is_32 ( false )
{ }

inline auto decoder::set_32bit ( bool value ) -> void
{
	this->m_is_32 = value;
}

inline auto decoder::stack_operand_size ( const instruction& instr ) const -> operand_size
{
	if ( !this->m_is_32 )
	{
		return instr.has_operand_size ? operand_size::word : operand_size::qword;
	}

	return instr.has_operand_size ? operand_size::word : operand_size::dword;
}

inline auto decoder::parse_rex ( std::uint8_t byte, instruction& instr ) -> bool
{
	if ( ( byte & 0xF0 ) != 0x40 )
	{
		return false;
	}

	instr.has_rex = true;
	instr.rex = byte;
	instr.rex_w = ( byte & 0x08 ) != 0;
	instr.rex_r = ( byte & 0x04 ) != 0;
	instr.rex_x = ( byte & 0x02 ) != 0;
	instr.rex_b = ( byte & 0x01 ) != 0;

	return true;
}

inline auto decoder::parse_prefixes ( const std::uint8_t* bytes, std::size_t& offset, instruction& instr ) -> void
{
	while ( offset < 15 )
	{
		const auto byte = bytes[ offset ];

		if ( byte == 0xF0 )
		{
			instr.has_lock = true;
			offset++;
			continue;
		}

		if ( byte == 0x66 )
		{
			instr.has_operand_size = true;
			offset++;
			continue;
		}

		if ( byte == 0x67 )
		{
			instr.has_address_size = true;
			offset++;
			continue;
		}

		if ( byte == 0xF2 )
		{
			instr.has_repne = true;
			offset++;
			continue;
		}

		if ( byte == 0xF3 )
		{
			instr.has_rep = true;
			offset++;
			continue;
		}

		if ( byte == 0x26 || byte == 0x2E || byte == 0x36 || byte == 0x3E )
		{
			offset++;
			continue;
		}

		if ( byte == 0x64 || byte == 0x65 )
		{
			instr.has_segment_prefix = true;
			instr.segment_prefix = byte;
			offset++;
			continue;
		}

		if ( !this->m_is_32 && this->parse_rex ( byte, instr ) )
		{
			offset++;
			continue;
		}

		if ( byte == 0xC5 && !instr.has_rex )
		{
			offset++;
			if ( offset >= 15 )
			{
				break;
			}

			const auto vex1 = bytes[ offset++ ];
			instr.has_vex = true;
			instr.vex_r = !( ( vex1 >> 7 ) & 1 );
			instr.vex_x = false;
			instr.vex_b = false;
			instr.vex_w = false;
			instr.vex_vvvv = ( ~( vex1 >> 3 ) ) & 0xF;
			instr.vex_l = ( vex1 >> 2 ) & 1;
			instr.vex_pp = vex1 & 0x3;
			instr.vex_map = 1;
			instr.rex_r = instr.vex_r;
			instr.rex_x = instr.vex_x;
			instr.rex_b = instr.vex_b;
			instr.rex_w = instr.vex_w;
			break;
		}

		if ( byte == 0xC4 && !instr.has_rex )
		{
			offset++;
			if ( offset + 1 >= 15 )
			{
				break;
			}

			const auto vex1 = bytes[ offset++ ];
			const auto vex2 = bytes[ offset++ ];
			instr.has_vex = true;
			instr.vex_r = !( ( vex1 >> 7 ) & 1 );
			instr.vex_x = !( ( vex1 >> 6 ) & 1 );
			instr.vex_b = !( ( vex1 >> 5 ) & 1 );
			instr.vex_map = vex1 & 0x1F;
			instr.vex_w = ( vex2 >> 7 ) & 1;
			instr.vex_vvvv = ( ~( vex2 >> 3 ) ) & 0xF;
			instr.vex_l = ( vex2 >> 2 ) & 1;
			instr.vex_pp = vex2 & 0x3;
			instr.rex_r = instr.vex_r;
			instr.rex_x = instr.vex_x;
			instr.rex_b = instr.vex_b;
			instr.rex_w = instr.vex_w;
			break;
		}

		break;
	}
}

inline auto decoder::get_register ( std::uint8_t modrm_field, bool rex_bit ) const -> std::uint8_t
{
	if ( this->m_is_32 )
	{
		return modrm_field;
	}

	return modrm_field | ( rex_bit ? 0x08 : 0x00 );
}

inline auto decoder::parse_displacement ( const std::uint8_t* bytes, std::size_t& offset,
										  std::uint8_t mod, memory_operand& mem ) -> void
{
	if ( mod == 0x01 )
	{
		mem.displacement = static_cast< std::int8_t >( bytes[ offset ] );
		offset++;
	}
	else if ( mod == 0x02 )
	{
		std::memcpy ( &mem.displacement, &bytes[ offset ], 4 );
		offset += 4;
	}
}

inline auto decoder::parse_sib ( const std::uint8_t* bytes, std::size_t& offset, instruction& instr,
								 memory_operand& mem, std::uint8_t mod ) -> bool
{
	const auto sib = bytes[ offset++ ];

	const auto scale_bits = ( sib >> 6 ) & 0x03;
	const auto index_bits = ( sib >> 3 ) & 0x07;
	const auto base_bits = ( sib >> 0 ) & 0x07;

	mem.scale = 1 << scale_bits;

	if ( index_bits == 0x04 )
	{
		mem.index = 0xFF;
	}
	else
	{
		mem.index = this->get_register ( index_bits, instr.rex_x );
	}

	if ( mod == 0x00 && base_bits == 0x05 )
	{
		mem.base = 0xFF;
	}
	else
	{
		mem.base = this->get_register ( base_bits, instr.rex_b );
	}

	return true;
}

inline auto decoder::parse_modrm ( const std::uint8_t* bytes, std::size_t& offset, std::size_t max_length,
								   instruction& instr, operand& op ) -> bool
{
	if ( offset >= max_length )
	{
		return false;
	}

	const auto modrm = bytes[ offset++ ];
	instr.modrm_byte = modrm;
	instr.has_modrm = true;

	const auto mod = ( modrm >> 6 ) & 0x03;
	const auto reg = ( modrm >> 3 ) & 0x07;
	const auto rm = ( modrm >> 0 ) & 0x07;

	if ( mod == 0x03 )
	{
		op.type = operand_type::reg;
		op.reg = this->get_register ( rm, instr.rex_b );
	}

	else
	{
		op.type = operand_type::mem;
		op.mem = memory_operand ( );

		if ( this->m_is_32 && instr.has_address_size )
		{
			static constexpr std::uint8_t base_for[ 8 ] = { 3, 3, 5, 5, 0xFF, 0xFF, 5, 3 };
			static constexpr std::uint8_t index_for[ 8 ] = { 6, 7, 6, 7, 6, 7, 0xFF, 0xFF };

			op.mem.addr16 = true;

			if ( mod == 0x00 && rm == 0x06 )
			{
				if ( offset + 2 > max_length )
				{
					return false;
				}

				std::uint16_t disp16 = 0;
				std::memcpy ( &disp16, &bytes[ offset ], 2 );
				offset += 2;
				op.mem.displacement = static_cast< std::int32_t > ( disp16 );
			}
			else
			{
				op.mem.base = base_for[ rm ];
				op.mem.index = index_for[ rm ];

				if ( mod == 0x01 )
				{
					if ( offset >= max_length )
					{
						return false;
					}
					op.mem.displacement = static_cast< std::int8_t > ( bytes[ offset++ ] );
				}
				else if ( mod == 0x02 )
				{
					if ( offset + 2 > max_length )
					{
						return false;
					}

					std::int16_t disp16 = 0;
					std::memcpy ( &disp16, &bytes[ offset ], 2 );
					offset += 2;
					op.mem.displacement = disp16;
				}
			}

			return true;
		}

		if ( mod == 0x00 && rm == 0x05 )
		{
			op.mem.base = this->m_is_32 ? 0xFF : 16;
			op.mem.index = 0xFF;
			op.mem.scale = 1;

			std::int32_t disp32 = 0;
			std::memcpy ( &disp32, &bytes[ offset ], 4 );
			offset += 4;
			op.mem.displacement = disp32;
		}

		else if ( rm == 0x04 )
		{
			if ( offset >= max_length )
			{
				return false;
			}

			this->parse_sib ( bytes, offset, instr, op.mem, mod );

			if ( mod == 0x00 && op.mem.base == 0xFF )
			{
				std::int32_t disp32 = 0;
				std::memcpy ( &disp32, &bytes[ offset ], 4 );
				offset += 4;
				op.mem.displacement = disp32;
			}
			else
			{
				this->parse_displacement ( bytes, offset, mod, op.mem );
			}
		}

		else
		{
			op.mem.base = this->get_register ( rm, instr.rex_b );
			this->parse_displacement ( bytes, offset, mod, op.mem );
		}
	}

	return true;
}

inline auto decoder::parse_immediate ( const std::uint8_t* bytes, std::size_t& offset,
									   operand_size size, std::uint64_t& imm ) -> void
{
	switch ( size )
	{
		case operand_size::byte:
		{
			imm = bytes[ offset ];
			offset += 1;
			break;
		}

		case operand_size::word:
		{
			std::memcpy ( &imm, &bytes[ offset ], 2 );
			offset += 2;
			break;
		}

		case operand_size::dword:
		{
			std::memcpy ( &imm, &bytes[ offset ], 4 );
			offset += 4;
			break;
		}

		case operand_size::qword:
		{
			std::memcpy ( &imm, &bytes[ offset ], 8 );
			offset += 8;
			break;
		}

		default:
		{
			break;
		}
	}
}

inline auto decoder::decode_mov ( const std::uint8_t* bytes, std::size_t& offset,
								  std::size_t max_length, instruction& instr ) -> bool
{
	instr.type = instruction_type::mov;

	switch ( instr.opcode )
	{
		case 0x88:
		case 0x89:
		{
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, instr.operands[ 0 ] ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );

			if ( instr.opcode == 0x88 )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
			}

			instr.operand_count = 2;
			break;
		}

		case 0x8A:
		case 0x8B:
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );

			instr.operands[ 1 ] = rm_operand;

			if ( instr.opcode == 0x8A )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
			}

			instr.operand_count = 2;
			break;
		}

		case 0xB0: case 0xB1: case 0xB2: case 0xB3:
		case 0xB4: case 0xB5: case 0xB6: case 0xB7:
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( instr.opcode & 0x07, instr.rex_b );
			instr.operands[ 0 ].size = operand_size::byte;

			instr.operands[ 1 ].type = operand_type::imm;
			instr.operands[ 1 ].imm = bytes[ offset++ ];
			instr.operands[ 1 ].size = operand_size::byte;

			instr.operand_count = 2;
			break;
		}

		case 0xB8: case 0xB9: case 0xBA: case 0xBB:
		case 0xBC: case 0xBD: case 0xBE: case 0xBF:
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( instr.opcode & 0x07, instr.rex_b );

			const auto mov_imm_size = instr.has_operand_size ? operand_size::word :
				( instr.rex_w ? operand_size::qword : operand_size::dword );

			instr.operands[ 0 ].size = mov_imm_size;
			instr.operands[ 1 ].type = operand_type::imm;
			instr.operands[ 1 ].size = mov_imm_size;

			this->parse_immediate ( bytes, offset, mov_imm_size, instr.operands[ 1 ].imm );

			instr.operand_count = 2;
			break;
		}

		case 0xC6:
		case 0xC7:
		{
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, instr.operands[ 0 ] ) )
			{
				return false;
			}

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0xC6 )
			{
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else if ( instr.has_operand_size && !instr.rex_w )
			{
				std::uint16_t imm16 = 0;
				std::memcpy ( &imm16, &bytes[ offset ], 2 );
				offset += 2;
				instr.operands[ 1 ].imm = imm16;
				instr.operands[ 0 ].size = operand_size::word;
				instr.operands[ 1 ].size = operand_size::word;
			}
			else
			{
				std::int32_t imm32 = 0;
				std::memcpy ( &imm32, &bytes[ offset ], 4 );
				offset += 4;

				if ( instr.rex_w )
				{
					instr.operands[ 1 ].imm = static_cast< std::uint64_t > ( static_cast< std::int64_t > ( imm32 ) );
					instr.operands[ 0 ].size = operand_size::qword;
				}
				else
				{
					instr.operands[ 1 ].imm = static_cast< std::uint32_t > ( imm32 );
					instr.operands[ 0 ].size = operand_size::dword;
				}

				instr.operands[ 1 ].size = operand_size::dword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		default:
		{
			return false;
		}
	}

	instr.length = static_cast< std::uint8_t >( offset );
	return true;
}

inline auto decoder::decode_lea ( const std::uint8_t* bytes, std::size_t& offset,
								  std::size_t max_length, instruction& instr ) -> bool
{

	instr.type = instruction_type::lea;

	operand mem_operand;
	if ( !this->parse_modrm ( bytes, offset, max_length, instr, mem_operand ) )
	{
		return false;
	}

	const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
	instr.operands[ 0 ].type = operand_type::reg;
	instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );

	instr.operands[ 1 ] = mem_operand;

	instr.operand_count = 2;
	instr.length = static_cast< std::uint8_t >( offset );

	return true;
}

inline auto decoder::decode_push_pop ( const std::uint8_t* bytes, std::size_t& offset,
									   instruction& instr ) -> bool
{

	if ( instr.opcode >= 0x50 && instr.opcode <= 0x57 )
	{
		instr.type = instruction_type::push;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( instr.opcode & 0x07, instr.rex_b );
		instr.operand_count = 1;
	}

	else if ( instr.opcode >= 0x58 && instr.opcode <= 0x5F )
	{
		instr.type = instruction_type::pop;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( instr.opcode & 0x07, instr.rex_b );
		instr.operand_count = 1;
	}
	else
	{
		return false;
	}

	instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
	instr.operands[ 0 ].size = this->stack_operand_size ( instr );
	instr.length = static_cast< std::uint8_t >( offset );
	return true;
}

inline auto decoder::decode_arithmetic ( const std::uint8_t* bytes, std::size_t& offset,
										 std::size_t max_length, instruction& instr ) -> bool
{

	if ( instr.opcode == 0x08 || instr.opcode == 0x0A )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::or_instr;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x08 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operands[ 0 ].size = operand_size::byte;
		instr.operands[ 1 ].size = operand_size::byte;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x3C )
	{
		instr.type = instruction_type::cmp;

		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = 0;
		instr.operands[ 0 ].size = operand_size::byte;

		instr.operands[ 1 ].type = operand_type::imm;
		instr.operands[ 1 ].imm = bytes[ offset++ ];
		instr.operands[ 1 ].size = operand_size::byte;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x38 || instr.opcode == 0x3A )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::cmp;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x38 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = operand_size::byte;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ].size = operand_size::byte;
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 0 ].size = operand_size::byte;
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::byte;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	}

	if ( instr.opcode == 0x18 || instr.opcode == 0x19 ||
		 instr.opcode == 0x1A || instr.opcode == 0x1B )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::sbb;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x18 || instr.opcode == 0x19 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		if ( instr.opcode == 0x18 || instr.opcode == 0x1A )
		{
			instr.operands[ 0 ].size = operand_size::byte;
			instr.operands[ 1 ].size = operand_size::byte;
		}
		else
		{
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
			instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x39 || instr.opcode == 0x3B )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::cmp;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x39 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0xFE || instr.opcode == 0xFF )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg_field = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( reg_field == 0 )
		{
			instr.type = instruction_type::inc;
		}
		else if ( reg_field == 1 )
		{
			instr.type = instruction_type::dec;
		}
		else
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = ( instr.opcode == 0xFE ) ? operand_size::byte :
			( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );
		instr.operand_count = 1;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x09 || instr.opcode == 0x0B )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::or_instr;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x09 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x30 || instr.opcode == 0x32 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::xor_instr;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x30 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operands[ 0 ].size = operand_size::byte;
		instr.operands[ 1 ].size = operand_size::byte;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	}

	if ( instr.opcode == 0x31 || instr.opcode == 0x33 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::xor_instr;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x31 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x20 || instr.opcode == 0x22 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::and_instr;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x20 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operands[ 0 ].size = operand_size::byte;
		instr.operands[ 1 ].size = operand_size::byte;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x21 || instr.opcode == 0x23 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::and_instr;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x21 )
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}
		else
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x28 || instr.opcode == 0x29 ||
		 instr.opcode == 0x2A || instr.opcode == 0x2B )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::sub;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x2A || instr.opcode == 0x2B )
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}
		else
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}

		if ( instr.opcode == 0x28 || instr.opcode == 0x2A )
		{
			instr.operands[ 0 ].size = operand_size::byte;
			instr.operands[ 1 ].size = operand_size::byte;
		}
		else
		{
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
			instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x84 || instr.opcode == 0x85 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::test;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 1 ].type = operand_type::reg;
		instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );

		if ( instr.opcode == 0x84 )
		{
			instr.operands[ 0 ].size = operand_size::byte;
			instr.operands[ 1 ].size = operand_size::byte;
		}
		else
		{
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
			instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0xF6 || instr.opcode == 0xF7 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg_field = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( reg_field == 0 )
		{
			instr.type = instruction_type::test;
			instr.operands[ 0 ] = rm_operand;

			instr.operands[ 1 ].type = operand_type::imm;
			if ( instr.opcode == 0xF6 )
			{
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else if ( instr.has_operand_size && !instr.rex_w )
			{
				std::uint16_t imm16 = 0;
				std::memcpy ( &imm16, &bytes[ offset ], 2 );
				offset += 2;
				instr.operands[ 1 ].imm = imm16;
				instr.operands[ 0 ].size = operand_size::word;
				instr.operands[ 1 ].size = operand_size::word;
			}
			else
			{
				std::int32_t imm32 = 0;
				std::memcpy ( &imm32, &bytes[ offset ], 4 );
				offset += 4;
				instr.operands[ 1 ].imm = imm32;
				instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 1 ].size = operand_size::dword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		else if ( reg_field == 2 )
		{
			instr.type = instruction_type::not_instr;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = ( instr.opcode == 0xF6 ) ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		else if ( reg_field == 3 )
		{
			instr.type = instruction_type::neg;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = ( instr.opcode == 0xF6 ) ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		else if ( reg_field == 4 )
		{
			instr.type = instruction_type::mul;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = ( instr.opcode == 0xF6 ) ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		else if ( reg_field == 5 )
		{
			instr.type = instruction_type::imul;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = ( instr.opcode == 0xF6 ) ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		else if ( reg_field == 6 )
		{
			instr.type = instruction_type::div;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = ( instr.opcode == 0xF6 ) ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		else if ( reg_field == 7 )
		{
			instr.type = instruction_type::idiv;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = ( instr.opcode == 0xF6 ) ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		return false;
	}

	if ( instr.opcode == 0xC0 || instr.opcode == 0xC1 ||
		 instr.opcode == 0xD0 || instr.opcode == 0xD1 ||
		 instr.opcode == 0xD2 || instr.opcode == 0xD3 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg_field = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( reg_field == 0 )
		{
			instr.type = instruction_type::rol;
		}
		else if ( reg_field == 1 )
		{
			instr.type = instruction_type::ror;
		}
		else if ( reg_field == 2 )
		{
			instr.type = instruction_type::rcl;
		}
		else if ( reg_field == 3 )
		{
			instr.type = instruction_type::rcr;
		}
		else if ( reg_field == 4 )
		{
			instr.type = instruction_type::shl;
		}
		else if ( reg_field == 5 )
		{
			instr.type = instruction_type::shr;
		}
		else if ( reg_field == 7 )
		{
			instr.type = instruction_type::sar;
		}
		else
		{
			return false;
		}

		const bool is_byte = ( instr.opcode == 0xC0 || instr.opcode == 0xD0 || instr.opcode == 0xD2 );

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = is_byte ? operand_size::byte :
			( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );

		instr.operands[ 1 ].type = operand_type::imm;
		instr.operands[ 1 ].size = operand_size::byte;

		if ( instr.opcode == 0xC0 || instr.opcode == 0xC1 )
		{
			if ( offset >= max_length )
			{
				return false;
			}

			instr.operands[ 1 ].imm = bytes[ offset++ ];
		}
		else if ( instr.opcode == 0xD0 || instr.opcode == 0xD1 )
		{
			instr.operands[ 1 ].imm = 1;
		}
		else
		{
			instr.operands[ 1 ].imm = cpu_state::cl_sentinel;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	}

	if ( instr.opcode == 0x10 || instr.opcode == 0x11 ||
		 instr.opcode == 0x12 || instr.opcode == 0x13 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::adc;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x12 || instr.opcode == 0x13 )
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}
		else
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}

		if ( instr.opcode == 0x10 || instr.opcode == 0x12 )
		{
			instr.operands[ 0 ].size = operand_size::byte;
			instr.operands[ 1 ].size = operand_size::byte;
		}
		else
		{
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
			instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x80 || ( instr.opcode == 0x82 && instr.is_32 ) )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto operation = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( operation == 0 )
		{
			instr.type = instruction_type::add;
		}
		else if ( operation == 1 )
		{
			instr.type = instruction_type::or_instr;
		}
		else if ( operation == 2 )
		{
			instr.type = instruction_type::adc;
		}
		else if ( operation == 3 )
		{
			instr.type = instruction_type::sbb;
		}
		else if ( operation == 4 )
		{
			instr.type = instruction_type::and_instr;
		}
		else if ( operation == 5 )
		{
			instr.type = instruction_type::sub;
		}
		else if ( operation == 6 )
		{
			instr.type = instruction_type::xor_instr;
		}
		else if ( operation == 7 )
		{
			instr.type = instruction_type::cmp;
		}
		else
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = operand_size::byte;

		instr.operands[ 1 ].type = operand_type::imm;
		instr.operands[ 1 ].imm = bytes[ offset++ ];
		instr.operands[ 1 ].size = operand_size::byte;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x81 || instr.opcode == 0x83 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto operation = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( operation == 0 )
		{
			instr.type = instruction_type::add;
		}
		else if ( operation == 1 )
		{
			instr.type = instruction_type::or_instr;
		}
		else if ( operation == 2 )
		{
			instr.type = instruction_type::adc;
		}
		else if ( operation == 3 )
		{
			instr.type = instruction_type::sbb;
		}
		else if ( operation == 4 )
		{
			instr.type = instruction_type::and_instr;
		}
		else if ( operation == 5 )
		{
			instr.type = instruction_type::sub;
		}
		else if ( operation == 6 )
		{
			instr.type = instruction_type::xor_instr;
		}
		else if ( operation == 7 )
		{
			instr.type = instruction_type::cmp;
		}
		else
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ].type = operand_type::imm;
		if ( instr.opcode == 0x83 )
		{
			std::int8_t imm8 = static_cast< std::int8_t >( bytes[ offset++ ] );
			instr.operands[ 1 ].imm = static_cast< std::int64_t >( imm8 );
		}
		else if ( instr.has_operand_size && !instr.rex_w )
		{
			std::uint16_t imm16 = 0;
			std::memcpy ( &imm16, &bytes[ offset ], 2 );
			offset += 2;
			instr.operands[ 1 ].imm = imm16;
			instr.operands[ 1 ].size = operand_size::word;
		}
		else
		{
			std::int32_t imm32 = 0;
			std::memcpy ( &imm32, &bytes[ offset ], 4 );
			offset += 4;
			instr.operands[ 1 ].imm = imm32;
			instr.operands[ 1 ].size = operand_size::dword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0x00 || instr.opcode == 0x01 ||
		 instr.opcode == 0x02 || instr.opcode == 0x03 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::add;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( instr.opcode == 0x02 || instr.opcode == 0x03 )
		{
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ] = rm_operand;
		}
		else
		{
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		}

		if ( instr.opcode == 0x00 || instr.opcode == 0x02 )
		{
			instr.operands[ 0 ].size = operand_size::byte;
			instr.operands[ 1 ].size = operand_size::byte;
		}
		else
		{
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
			instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	return false;
}

inline auto decoder::decode_ret ( const std::uint8_t* bytes, std::size_t& offset,
								  instruction& instr ) -> bool
{
	instr.type = instruction_type::ret;
	instr.operand_count = 0;

	if ( instr.opcode == 0xC2 )
	{
		std::uint16_t imm16 = 0;
		std::memcpy ( &imm16, &bytes[ offset ], 2 );
		offset += 2;

		instr.operands[ 0 ].type = operand_type::imm;
		instr.operands[ 0 ].imm = imm16;
		instr.operand_count = 1;
	}

	instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
	instr.length = static_cast< std::uint8_t >( offset );
	return true;
}

inline auto decoder::decode_jcc ( const std::uint8_t* bytes, std::size_t& offset,
								  instruction& instr ) -> bool
{

	switch ( instr.opcode )
	{
		case 0x70: instr.type = instruction_type::jo; break;
		case 0x71: instr.type = instruction_type::jno; break;
		case 0x72: instr.type = instruction_type::jb; break;
		case 0x73: instr.type = instruction_type::jae; break;
		case 0x74: instr.type = instruction_type::je; break;
		case 0x75: instr.type = instruction_type::jne; break;
		case 0x76: instr.type = instruction_type::jbe; break;
		case 0x77: instr.type = instruction_type::ja; break;
		case 0x78: instr.type = instruction_type::js; break;
		case 0x79: instr.type = instruction_type::jns; break;
		case 0x7A: instr.type = instruction_type::jp; break;
		case 0x7B: instr.type = instruction_type::jnp; break;
		case 0x7C: instr.type = instruction_type::jl; break;
		case 0x7D: instr.type = instruction_type::jge; break;
		case 0x7E: instr.type = instruction_type::jle; break;
		case 0x7F: instr.type = instruction_type::jg; break;
		default: return false;
	}

	std::int8_t rel8 = static_cast< std::int8_t >( bytes[ offset++ ] );

	instr.operands[ 0 ].type = operand_type::imm;
	instr.operands[ 0 ].imm = static_cast< std::int64_t >( rel8 );
	instr.operand_count = 1;

	instr.length = static_cast< std::uint8_t >( offset );
	return true;
}

inline auto decoder::decode_call ( const std::uint8_t* bytes, std::size_t& offset,
								   std::size_t max_length, instruction& instr ) -> bool
{
	instr.type = instruction_type::call;

	if ( instr.opcode == 0xE8 )
	{
		std::int32_t rel32 = 0;
		std::memcpy ( &rel32, &bytes[ offset ], 4 );
		offset += 4;

		instr.operands[ 0 ].type = operand_type::imm;
		instr.operands[ 0 ].imm = static_cast< std::int64_t >( rel32 );
		instr.operand_count = 1;
		instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );

		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0xFF )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg_field = ( instr.modrm_byte >> 3 ) & 0x07;
		if ( reg_field != 2 )
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = this->stack_operand_size ( instr );
		instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
		instr.operand_count = 1;

		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	return false;
}

inline auto decoder::decode_jmp ( const std::uint8_t* bytes, std::size_t& offset,
								  std::size_t max_length, instruction& instr ) -> bool
{
	instr.type = instruction_type::jmp;

	if ( instr.opcode == 0xEB )
	{
		std::int8_t rel8 = static_cast< std::int8_t >( bytes[ offset++ ] );
		instr.operands[ 0 ].type = operand_type::imm;
		instr.operands[ 0 ].imm = static_cast< std::int64_t >( rel8 );
		instr.operand_count = 1;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0xE9 )
	{
		std::int32_t rel32 = 0;
		std::memcpy ( &rel32, &bytes[ offset ], 4 );
		offset += 4;
		instr.operands[ 0 ].type = operand_type::imm;
		instr.operands[ 0 ].imm = static_cast< std::int64_t >( rel32 );
		instr.operand_count = 1;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.opcode == 0xFF )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg_field = ( instr.modrm_byte >> 3 ) & 0x07;
		if ( reg_field != 4 )
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = this->stack_operand_size ( instr );
		instr.operand_count = 1;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	return false;
}

inline auto decoder::decode_two_byte ( const std::uint8_t* bytes, std::size_t& offset,
									   std::size_t max_length, instruction& instr ) -> bool
{
	if ( offset >= max_length )
	{
		return false;
	}

	const auto second_byte = bytes[ offset++ ];

	if ( second_byte == 0x38 || second_byte == 0x3A )
	{
		return this->decode_three_byte ( bytes, offset, max_length, instr, second_byte );
	}

	if ( second_byte == 0x0B )
	{
		instr.type = instruction_type::ud2;
		instr.operand_count = 0;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x01 )
	{
		if ( offset >= max_length )
		{
			return false;
		}

		const auto third_byte = bytes[ offset++ ];

		if ( third_byte == 0xF9 )
		{
			instr.type = instruction_type::rdtscp;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		return false;
	}

	if ( second_byte == 0x05 )
	{
		instr.type = instruction_type::syscall;
		instr.operand_count = 0;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xC7 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( reg == 1 )
		{
			instr.type = instr.rex_w ? instruction_type::cmpxchg16b : instruction_type::cmpxchg8b;

			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::oword : operand_size::qword;
			instr.operand_count = 1;
		}
		else
		{
			instr.type = instruction_type::nop;
			instr.operand_count = 0;
		}

		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x2E || second_byte == 0x2F )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instr.has_operand_size
			? ( second_byte == 0x2E ? instruction_type::ucomisd : instruction_type::comisd )
			: ( second_byte == 0x2E ? instruction_type::ucomiss : instruction_type::comiss );

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::qword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::qword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::qword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xEF )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::pxor;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xDB )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::pand;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xEB )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::por;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x5B )
	{
		instr.type = instr.has_operand_size
			? instruction_type::cvtps2dq
			: instr.has_rep
			? instruction_type::cvttps2dq
			: instruction_type::cvtdq2ps;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( rm_operand.type == operand_type::reg )
		{
			rm_operand.type = operand_type::xmm;
			rm_operand.xmm = rm_operand.reg;
			rm_operand.size = operand_size::oword;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;
		instr.operands[ 1 ] = rm_operand;
		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	}

	if ( second_byte == 0x5D )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::minss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::minsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::minpd;
		}
		else
		{
			instr.type = instruction_type::minps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::qword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::qword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::qword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x5F )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::maxss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::maxsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::maxpd;
		}
		else
		{
			instr.type = instruction_type::maxps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::qword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::qword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::qword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x70 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_operand_size )
		{
			instr.type = instruction_type::pshufd;
		}
		else if ( instr.has_rep )
		{
			instr.type = instruction_type::pshufhw;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::pshuflw;
		}
		else
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x71 || second_byte == 0x72 || second_byte == 0x73 )
	{
		if ( offset >= max_length )
		{
			return false;
		}

		const auto modrm = bytes[ offset++ ];
		instr.modrm_byte = modrm;
		instr.has_modrm = true;

		const auto reg_field = ( modrm >> 3 ) & 0x07;
		const auto rm = modrm & 0x07;

		if ( second_byte == 0x71 )
		{
			if ( reg_field == 2 ) 
			{
				instr.type = instruction_type::psrlw;
			}
			else if ( reg_field == 4 ) 
			{
				instr.type = instruction_type::psraw;
			}
			else if ( reg_field == 6 ) 
			{
				instr.type = instruction_type::psllw;
			}
			else return false;
		}
		else if ( second_byte == 0x72 )
		{
			if ( reg_field == 2 )
			{
				instr.type = instruction_type::psrld;
			}
			else if ( reg_field == 4 )
			{
				instr.type = instruction_type::psrad;
			}
			else if ( reg_field == 6 )
			{
				instr.type = instruction_type::pslld;
			}
			else return false;
		}
		else
		{
			if ( reg_field == 2 ) 
			{
				instr.type = instruction_type::psrlq;
			}
			else if ( reg_field == 3 ) 
			{
				instr.type = instruction_type::psrldq;
			}
			else if ( reg_field == 6 ) 
			{
				instr.type = instruction_type::pslldq;
			}
			else if ( reg_field == 7 ) 
			{
				instr.type = instruction_type::psllq;
			}
			else return false;
		}

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( rm, instr.rex_b );
		instr.operands[ 0 ].size = operand_size::oword;

		instr.operands[ 1 ].type = operand_type::imm;
		instr.operands[ 1 ].imm = bytes[ offset++ ];

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xAE )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( reg == 3 )
		{
			instr.type = instruction_type::stmxcsr;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = operand_size::dword;
			instr.operand_count = 1;
		}
		else if ( reg == 5 )
		{
			instr.type = instruction_type::sfence;
			instr.operand_count = 0;
		}
		else if ( reg == 6 )
		{
			instr.type = instruction_type::lfence;
			instr.operand_count = 0;
		}
		else if ( reg == 7 )
		{
			instr.type = instruction_type::mfence;
			instr.operand_count = 0;
		}
		else
		{
			instr.type = instruction_type::nop;
			instr.operand_count = 0;
		}

		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xC0 || second_byte == 0xC1 )
	{
		instr.type = instruction_type::xadd;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = ( second_byte == 0xC0 ) ? operand_size::byte :
			( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );

		instr.operands[ 1 ].type = operand_type::reg;
		instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 1 ].size = instr.operands[ 0 ].size;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xB0 || second_byte == 0xB1 )
	{
		instr.type = instruction_type::cmpxchg;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = ( second_byte == 0xB0 ) ? operand_size::byte :
			( instr.rex_w ? operand_size::qword : operand_size::dword );

		instr.operands[ 1 ].type = operand_type::reg;
		instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 1 ].size = instr.operands[ 0 ].size;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xBA )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg_field = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( reg_field == 4 )
		{
			instr.type = instruction_type::bt;
		}
		else if ( reg_field == 5 )
		{
			instr.type = instruction_type::bts;
		}
		else if ( reg_field == 6 )
		{
			instr.type = instruction_type::btr;
		}
		else if ( reg_field == 7 )
		{
			instr.type = instruction_type::btc;
		}
		else
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ].type = operand_type::imm;
		instr.operands[ 1 ].imm = bytes[ offset++ ];
		instr.operands[ 1 ].size = operand_size::byte;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x1F )
	{
		instr.type = instruction_type::nop;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.operand_count = 0;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x31 )
	{
		instr.type = instruction_type::rdtsc;
		instr.operand_count = 0;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xA2 )
	{
		instr.type = instruction_type::cpuid;
		instr.operand_count = 0;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte >= 0x80 && second_byte <= 0x8F )
	{

		switch ( second_byte )
		{
			case 0x80: instr.type = instruction_type::jo; break;
			case 0x81: instr.type = instruction_type::jno; break;
			case 0x82: instr.type = instruction_type::jb; break;
			case 0x83: instr.type = instruction_type::jae; break;
			case 0x84: instr.type = instruction_type::je; break;
			case 0x85: instr.type = instruction_type::jne; break;
			case 0x86: instr.type = instruction_type::jbe; break;
			case 0x87: instr.type = instruction_type::ja; break;
			case 0x88: instr.type = instruction_type::js; break;
			case 0x89: instr.type = instruction_type::jns; break;
			case 0x8A: instr.type = instruction_type::jp; break;
			case 0x8B: instr.type = instruction_type::jnp; break;
			case 0x8C: instr.type = instruction_type::jl; break;
			case 0x8D: instr.type = instruction_type::jge; break;
			case 0x8E: instr.type = instruction_type::jle; break;
			case 0x8F: instr.type = instruction_type::jg; break;
			default: return false;
		}

		if ( offset + 4 > max_length )
		{
			return false;
		}

		const auto rel32 = *reinterpret_cast< const std::int32_t* >( &bytes[ offset ] );
		offset += 4;

		instr.operands[ 0 ].type = operand_type::imm;
		instr.operands[ 0 ].imm = static_cast< std::uint64_t >( static_cast< std::int64_t >( rel32 ) );
		instr.operand_count = 1;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte >= 0x90 && second_byte <= 0x9F )
	{

		switch ( second_byte )
		{
			case 0x90: instr.type = instruction_type::seto; break;
			case 0x91: instr.type = instruction_type::setno; break;
			case 0x92: instr.type = instruction_type::setb; break;
			case 0x93: instr.type = instruction_type::setae; break;
			case 0x94: instr.type = instruction_type::sete; break;
			case 0x95: instr.type = instruction_type::setne; break;
			case 0x96: instr.type = instruction_type::setbe; break;
			case 0x97: instr.type = instruction_type::seta; break;
			case 0x98: instr.type = instruction_type::sets; break;
			case 0x99: instr.type = instruction_type::setns; break;
			case 0x9A: instr.type = instruction_type::setp; break;
			case 0x9B: instr.type = instruction_type::setnp; break;
			case 0x9C: instr.type = instruction_type::setl; break;
			case 0x9D: instr.type = instruction_type::setge; break;
			case 0x9E: instr.type = instruction_type::setle; break;
			case 0x9F: instr.type = instruction_type::setg; break;
			default: return false;
		}

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = operand_size::byte;
		instr.operand_count = 1;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte >= 0x40 && second_byte <= 0x4F )
	{

		switch ( second_byte )
		{
			case 0x40: instr.type = instruction_type::cmovo; break;
			case 0x41: instr.type = instruction_type::cmovno; break;
			case 0x42: instr.type = instruction_type::cmovb; break;
			case 0x43: instr.type = instruction_type::cmovae; break;
			case 0x44: instr.type = instruction_type::cmove; break;
			case 0x45: instr.type = instruction_type::cmovne; break;
			case 0x46: instr.type = instruction_type::cmovbe; break;
			case 0x47: instr.type = instruction_type::cmova; break;
			case 0x48: instr.type = instruction_type::cmovs; break;
			case 0x49: instr.type = instruction_type::cmovns; break;
			case 0x4A: instr.type = instruction_type::cmovp; break;
			case 0x4B: instr.type = instruction_type::cmovnp; break;
			case 0x4C: instr.type = instruction_type::cmovl; break;
			case 0x4D: instr.type = instruction_type::cmovge; break;
			case 0x4E: instr.type = instruction_type::cmovle; break;
			case 0x4F: instr.type = instruction_type::cmovg; break;
			default: return false;
		}

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x7E || second_byte == 0x7F )
	{
		if ( instr.has_rep )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			if ( second_byte == 0x7F )
			{
				instr.type = instruction_type::movdqu;
				instr.operands[ 0 ] = rm_operand;
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = this->get_register ( reg, instr.rex_r );
			}
			else
			{
				instr.type = instruction_type::movq;
				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = this->get_register ( reg, instr.rex_r );
				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 1 ].type = operand_type::xmm;
					instr.operands[ 1 ].xmm = rm_operand.reg;
				}
				else
				{
					instr.operands[ 1 ] = rm_operand;
				}
			}

			instr.operands[ 0 ].size = operand_size::oword;
			instr.operands[ 1 ].size = operand_size::oword;
			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}
	}

	if ( second_byte == 0xBE || second_byte == 0xBF )
	{
		instr.type = instruction_type::movsx;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = ( second_byte == 0xBE ) ? operand_size::byte : operand_size::word;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xB6 || second_byte == 0xB7 )
	{
		instr.type = instruction_type::movzx;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = ( second_byte == 0xB6 ) ? operand_size::byte : operand_size::word;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xAF )
	{
		instr.type = instruction_type::imul;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xA3 || second_byte == 0xAB ||
		 second_byte == 0xB3 || second_byte == 0xBB )
	{
		if ( second_byte == 0xA3 )
		{
			instr.type = instruction_type::bt;
		}
		else if ( second_byte == 0xAB )
		{
			instr.type = instruction_type::bts;
		}
		else if ( second_byte == 0xB3 )
		{
			instr.type = instruction_type::btr;
		}
		else
		{
			instr.type = instruction_type::btc;
		}

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ].type = operand_type::reg;
		instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte >= 0xC8 && second_byte <= 0xCF )
	{
		instr.type = instruction_type::bswap;

		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( second_byte & 0x07, instr.rex_b );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 1;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xA4 || second_byte == 0xA5 || second_byte == 0xAC || second_byte == 0xAD )
	{
		instr.type = ( second_byte == 0xA4 || second_byte == 0xA5 ) ? instruction_type::shld : instruction_type::shrd;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto op_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = op_size;

		instr.operands[ 1 ].type = operand_type::reg;
		instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 1 ].size = op_size;

		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].size = operand_size::byte;

		if ( second_byte == 0xA4 || second_byte == 0xAC )
		{
			instr.operands[ 2 ].imm = bytes[ offset++ ];
		}
		else
		{
			instr.operands[ 2 ].imm = cpu_state::cl_sentinel;
		}

		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xB8 )
	{
		instr.type = instruction_type::popcnt;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto op_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = op_size;

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = op_size;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xBC || second_byte == 0xBD )
	{
		if ( instr.has_rep )
		{
			instr.type = ( second_byte == 0xBC ) ? instruction_type::tzcnt : instruction_type::lzcnt;
		}
		else
		{
			instr.type = ( second_byte == 0xBC ) ? instruction_type::bsf : instruction_type::bsr;
		}

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x2A )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_repne )
		{
			instr.type = instruction_type::cvtsi2sd;
		}
		else if ( instr.has_rep )
		{
			instr.type = instruction_type::cvtsi2ss;
		}
		else
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x5A )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_repne )
		{
			instr.type = instruction_type::cvtsd2ss;
		}
		else if ( instr.has_rep )
		{
			instr.type = instruction_type::cvtss2sd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::cvtpd2ps;
		}
		else
		{
			instr.type = instruction_type::cvtps2pd;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto xmm_reg = this->get_register ( reg, instr.rex_r );

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = xmm_reg;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x2C || second_byte == 0x2D )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_repne )
		{
			instr.type = instruction_type::cvttsd2si;
		}
		else if ( instr.has_rep )
		{
			instr.type = instruction_type::cvttss2si;
		}
		else
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ] = rm_operand;
		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x55 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_operand_size )
		{
			instr.type = instruction_type::andnpd;
		}
		else
		{
			instr.type = instruction_type::andnps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x58 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::addss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::addsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::addpd;
		}
		else
		{
			instr.type = instruction_type::addps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x59 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::mulss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::mulsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::mulpd;
		}
		else
		{
			instr.type = instruction_type::mulps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x5C )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::subss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::subsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::subpd;
		}
		else
		{
			instr.type = instruction_type::subps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x5E )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::divss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::divsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::divpd;
		}
		else
		{
			instr.type = instruction_type::divps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x51 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::sqrtss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::sqrtsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::sqrtpd;
		}
		else
		{
			instr.type = instruction_type::sqrtps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x52 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::rsqrtss;
		}
		else
		{
			instr.type = instruction_type::rsqrtps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto src_size = ( instr.type == instruction_type::rsqrtss )
			? operand_size::dword
			: operand_size::oword;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = src_size;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = src_size;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	}

	if ( second_byte == 0x53 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::rcpss;
		}
		else
		{
			instr.type = instruction_type::rcpps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto src_size = ( instr.type == instruction_type::rcpss )
			? operand_size::dword
			: operand_size::oword;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = src_size;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = src_size;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x10 || second_byte == 0x11 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::movss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::movsd;
		}
		else if ( !instr.has_operand_size )
		{
			instr.type = instruction_type::movups;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::movapd;
		}
		else
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto xmm_reg = this->get_register ( reg, instr.rex_r );

		if ( second_byte == 0x10 )
		{
			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = xmm_reg;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
			}
		}
		else
		{
			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = rm_operand.reg;
			}
			else
			{
				instr.operands[ 0 ] = rm_operand;
			}

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = xmm_reg;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x28 || second_byte == 0x29 )
	{
		instr.type = instruction_type::movaps;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto xmm_reg = this->get_register ( reg, instr.rex_r );

		if ( second_byte == 0x28 )
		{
			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = xmm_reg;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
			}
		}
		else
		{
			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = rm_operand.reg;
			}
			else
			{
				instr.operands[ 0 ] = rm_operand;
			}

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = xmm_reg;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte >= 0x60 && second_byte <= 0x6D )
	{
		if ( !instr.has_operand_size )
		{
			return false;
		}

		instruction_type type;

		switch ( second_byte )
		{
			case 0x60: type = instruction_type::punpcklbw;  break;
			case 0x61: type = instruction_type::punpcklwd;  break;
			case 0x62: type = instruction_type::punpckldq;  break;
			case 0x63: type = instruction_type::packsswb;   break;
			case 0x64: type = instruction_type::pcmpgtb;    break;
			case 0x65: type = instruction_type::pcmpgtw;    break;
			case 0x66: type = instruction_type::pcmpgtd;    break;
			case 0x67: type = instruction_type::packuswb;   break;
			case 0x68: type = instruction_type::punpckhbw;  break;
			case 0x69: type = instruction_type::punpckhwd;  break;
			case 0x6A: type = instruction_type::punpckhdq;  break;
			case 0x6B: type = instruction_type::packssdw;   break;
			case 0x6C: type = instruction_type::punpcklqdq; break;
			case 0x6D: type = instruction_type::punpckhqdq; break;
			default:   return false;
		}

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.type = type;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( instr.has_operand_size )
	{
		instruction_type int_type = instruction_type::unknown;

		switch ( second_byte )
		{
			case 0x74: int_type = instruction_type::pcmpeqb; break;
			case 0x75: int_type = instruction_type::pcmpeqw; break;
			case 0x76: int_type = instruction_type::pcmpeqd; break;
			case 0xD1: int_type = instruction_type::psrlw; break;
			case 0xD2: int_type = instruction_type::psrld; break;
			case 0xD3: int_type = instruction_type::psrlq; break;
			case 0xD4: int_type = instruction_type::paddq; break;
			case 0xD5: int_type = instruction_type::pmullw; break;
			case 0xDA: int_type = instruction_type::pminub; break;
			case 0xDE: int_type = instruction_type::pmaxub; break;
			case 0xDF: int_type = instruction_type::pandn; break;
			case 0xE0: int_type = instruction_type::pavgb; break;
			case 0xE1: int_type = instruction_type::psraw; break;
			case 0xE2: int_type = instruction_type::psrad; break;
			case 0xE3: int_type = instruction_type::pavgw; break;
			case 0xE4: int_type = instruction_type::pmulhuw; break;
			case 0xE5: int_type = instruction_type::pmulhw; break;
			case 0xEA: int_type = instruction_type::pminw; break;
			case 0xEE: int_type = instruction_type::pmaxw; break;
			case 0xF1: int_type = instruction_type::psllw; break;
			case 0xF2: int_type = instruction_type::pslld; break;
			case 0xF3: int_type = instruction_type::psllq; break;
			case 0xF4: int_type = instruction_type::pmuludq; break;
			case 0xF6: int_type = instruction_type::psadbw; break;
			case 0xF8: int_type = instruction_type::psubb; break;
			case 0xF9: int_type = instruction_type::psubw; break;
			case 0xFA: int_type = instruction_type::psubd; break;
			case 0xFB: int_type = instruction_type::psubq; break;
			case 0xFC: int_type = instruction_type::paddb; break;
			case 0xFD: int_type = instruction_type::paddw; break;
			case 0xFE: int_type = instruction_type::paddd; break;
			default: break;
		}

		if ( int_type != instruction_type::unknown )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.type = int_type;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.rex_r );
			instr.operands[ 0 ].size = operand_size::oword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
				instr.operands[ 1 ].size = operand_size::oword;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
				instr.operands[ 1 ].size = operand_size::oword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}
	}

	if ( second_byte == 0x6F || second_byte == 0x7F )
	{
		if ( !instr.has_operand_size && !instr.has_rep )
		{
			return false;
		}

		instr.type = instr.has_rep ? instruction_type::movdqu : instruction_type::movdqa;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto xmm_reg = this->get_register ( reg, instr.rex_r );

		if ( second_byte == 0x6F )
		{
			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = xmm_reg;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
			}
		}
		else
		{
			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = rm_operand.reg;
			}
			else
			{
				instr.operands[ 0 ] = rm_operand;
			}

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = xmm_reg;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x7E )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto xmm_reg = this->get_register ( reg, instr.rex_r );

		if ( instr.has_rep )
		{
			instr.type = instruction_type::movq;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = xmm_reg;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
			}
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::movd;

			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : operand_size::dword;
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = xmm_reg;
		}
		else
		{
			return false;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x6E )
	{
		if ( !instr.has_operand_size )
		{
			return false;
		}

		instr.type = instruction_type::movd;

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto src_size = instr.rex_w ? operand_size::qword : operand_size::dword;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = src_size;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = src_size;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x50 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_operand_size )
		{
			instr.type = instruction_type::movmskpd;
		}
		else
		{
			instr.type = instruction_type::movmskps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = rm_operand.reg;
		instr.operands[ 1 ].size = operand_size::qword;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xD7 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		instr.type = instruction_type::pmovmskb;

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = rm_operand.reg;
		instr.operands[ 1 ].size = operand_size::qword;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x57 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_operand_size )
		{
			instr.type = instruction_type::xorpd;
		}
		else
		{
			instr.type = instruction_type::xorps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 0 ].size = operand_size::oword;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].reg = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x54 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_operand_size )
		{
			instr.type = instruction_type::andpd;
		}
		else
		{
			instr.type = instruction_type::andps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x56 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_operand_size )
		{
			instr.type = instruction_type::orpd;
		}
		else
		{
			instr.type = instruction_type::orps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xC2 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( instr.has_rep )
		{
			instr.type = instruction_type::cmpss;
		}
		else if ( instr.has_repne )
		{
			instr.type = instruction_type::cmpsd;
		}
		else if ( instr.has_operand_size )
		{
			instr.type = instruction_type::cmppd;
		}
		else
		{
			instr.type = instruction_type::cmpps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto xmm_reg = this->get_register ( reg, instr.rex_r );

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = xmm_reg;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		if ( offset >= max_length )
		{
			return false;
		}

		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];

		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xC4 || second_byte == 0xC5 )
	{
		if ( !instr.has_operand_size )
		{
			return false;
		}

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		if ( second_byte == 0xC4 )
		{
			instr.type = instruction_type::pinsrw;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.rex_r );
			instr.operands[ 0 ].size = operand_size::oword;

			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::word;
		}
		else
		{
			if ( instr.modrm_byte < 0xC0 )
			{
				return false;
			}

			instr.type = instruction_type::pextrw;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 0 ].size = operand_size::dword;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
			instr.operands[ 1 ].size = operand_size::oword;
		}

		if ( offset >= max_length )
		{
			return false;
		}

		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];

		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xC6 )
	{
		if ( instr.has_operand_size )
		{
			instr.type = instruction_type::shufpd;
		}
		else
		{
			instr.type = instruction_type::shufps;
		}

		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto xmm_reg = this->get_register ( reg, instr.rex_r );

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = xmm_reg;

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		if ( offset >= max_length )
		{
			return false;
		}

		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];

		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x12 || second_byte == 0x16 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( second_byte == 0x12 )
		{
			instr.type = instruction_type::movlps;
		}
		else
		{
			instr.type = instruction_type::movhps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.rex_r );

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x14 || second_byte == 0x15 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( second_byte == 0x14 )
		{
			instr.type = instr.has_operand_size ? instruction_type::unpcklpd : instruction_type::unpcklps;
		}
		else
		{
			instr.type = instr.has_operand_size ? instruction_type::unpckhpd : instruction_type::unpckhps;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.rex_r );

		if ( rm_operand.type == operand_type::reg )
		{
			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
		}
		else
		{
			instr.operands[ 1 ] = rm_operand;
		}

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0x0C || second_byte == 0x0D ||
		 second_byte == 0x18 ||
		 ( second_byte >= 0x19 && second_byte <= 0x1E ) )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		instr.type = instruction_type::nop;
		instr.operand_count = 0;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	if ( second_byte == 0xC3 )
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}

		if ( rm_operand.type != operand_type::mem )
		{
			return false;
		}

		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto op_size = instr.rex_w ? operand_size::qword : operand_size::dword;

		instr.type = instruction_type::movnti;

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = op_size;

		instr.operands[ 1 ].type = operand_type::reg;
		instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
		instr.operands[ 1 ].size = op_size;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	return false;
}

inline auto decoder::decode_three_byte ( const std::uint8_t* bytes, std::size_t& offset,
										 std::size_t max_length, instruction& instr, std::uint8_t map ) -> bool
{
	if ( offset >= max_length || offset >= 15 )
	{
		return false;
	}

	if ( !instr.has_operand_size && !instr.has_repne )
	{
		return false;
	}

	const auto op3 = bytes[ offset++ ];
	instr.opcode = op3;

	instruction_type type = instruction_type::unknown;
	bool with_imm = false;
	bool extract = false;
	bool reg_as_gpr = false;
	operand_size rm_size = operand_size::oword;

	if ( map == 0x38 )
	{
		switch ( op3 )
		{

			if ( instr.has_repne && op3 != 0xF0 && op3 != 0xF1 )
			{
				return false;
			}
			case 0x00: type = instruction_type::pshufb; break;
			case 0x01: type = instruction_type::phaddw; break;
			case 0x02: type = instruction_type::phaddd; break;
			case 0x03: type = instruction_type::phaddsw; break;
			case 0x04: type = instruction_type::pmaddubsw; break;
			case 0x05: type = instruction_type::phsubw; break;
			case 0x06: type = instruction_type::phsubd; break;
			case 0x07: type = instruction_type::phsubsw; break;
			case 0x08: type = instruction_type::psignb; break;
			case 0x09: type = instruction_type::psignw; break;
			case 0x0A: type = instruction_type::psignd; break;
			case 0x0B: if ( instr.has_repne ) return false; type = instruction_type::pmulhrsw; break;
			case 0x10: type = instruction_type::pblendvb; break;
			case 0x14: type = instruction_type::blendvps; break;
			case 0x15: type = instruction_type::blendvpd; break;
			case 0x17: type = instruction_type::ptest; break;
			case 0x1C: type = instruction_type::pabsb; break;
			case 0x1D: type = instruction_type::pabsw; break;
			case 0x1E: type = instruction_type::pabsd; break;
			case 0x20: type = instruction_type::pmovsxbw; break;
			case 0x21: type = instruction_type::pmovsxbd; break;
			case 0x22: type = instruction_type::pmovsxbq; break;
			case 0x23: type = instruction_type::pmovsxwd; break;
			case 0x24: type = instruction_type::pmovsxwq; break;
			case 0x25: type = instruction_type::pmovsxdq; break;
			case 0x29: type = instruction_type::pcmpeqq; break;
			case 0x2A: if ( instr.has_repne ) return false; type = instruction_type::movntdqa; break;
			case 0x2B: type = instruction_type::packusdw; break;
			case 0x30: type = instruction_type::pmovzxbw; break;
			case 0x31: type = instruction_type::pmovzxbd; break;
			case 0x32: type = instruction_type::pmovzxbq; break;
			case 0x33: type = instruction_type::pmovzxwd; break;
			case 0x34: type = instruction_type::pmovzxwq; break;
			case 0x35: type = instruction_type::pmovzxdq; break;
			case 0x37: type = instruction_type::pcmpgtq; break;
			case 0x38: type = instruction_type::pminb; break;
			case 0x39: type = instruction_type::pmind; break;
			case 0x3A: type = instruction_type::pminuw; break;
			case 0x3B: type = instruction_type::pminud; break;
			case 0x3C: type = instruction_type::pmaxb; break;
			case 0x3D: type = instruction_type::pmaxd; break;
			case 0x3E: type = instruction_type::pmaxuw; break;
			case 0x3F: type = instruction_type::pmaxud; break;
			case 0x40: type = instruction_type::pmulld; break;
			case 0xF0:
			{
				if ( !instr.has_repne || instr.has_operand_size )
				{
					return false;
				}
				type = instruction_type::crc32;
				rm_size = operand_size::byte;
				break;
			}
			case 0xF1:
			{
				if ( !instr.has_repne )
				{
					return false;
				}
				type = instruction_type::crc32;
				rm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				break;
			}
			default: return false;
		}
	}
	else
	{
		if ( instr.has_repne )
		{
			return false;
		}

		switch ( op3 )
		{
			case 0x08: type = instruction_type::roundps; with_imm = true; break;
			case 0x09: type = instruction_type::roundpd; with_imm = true; break;
			case 0x0A: type = instruction_type::roundss; with_imm = true; rm_size = operand_size::dword; break;
			case 0x0B: type = instruction_type::roundsd; with_imm = true; rm_size = operand_size::qword; break;
			case 0x0C: type = instruction_type::blendps; with_imm = true; break;
			case 0x0D: type = instruction_type::blendpd; with_imm = true; break;
			case 0x0E: type = instruction_type::pblendw; with_imm = true; break;
			case 0x0F: type = instruction_type::palignr; with_imm = true; break;
			case 0x14: type = instruction_type::pextrb; extract = true; rm_size = operand_size::byte; break;
			case 0x15: type = instruction_type::pextrw; extract = true; rm_size = operand_size::word; break;
			case 0x16: type = instr.rex_w ? instruction_type::pextrq : instruction_type::pextrd; extract = true;
				rm_size = instr.rex_w ? operand_size::qword : operand_size::dword; break;
			case 0x17: type = instruction_type::extractps; extract = true; rm_size = operand_size::dword; break;
			case 0x20: type = instruction_type::pinsrb; with_imm = true; reg_as_gpr = true; rm_size = operand_size::byte; break;
			case 0x21: type = instruction_type::insertps; with_imm = true; rm_size = operand_size::dword; break;
			case 0x22: type = instr.rex_w ? instruction_type::pinsrq : instruction_type::pinsrd; with_imm = true;
				reg_as_gpr = true; rm_size = instr.rex_w ? operand_size::qword : operand_size::dword; break;
			case 0x40: type = instruction_type::dpps; with_imm = true; break;
			case 0x41: type = instruction_type::dppd; with_imm = true; break;
			case 0x42: type = instruction_type::mpsadbw; with_imm = true; break;
			default: return false;
		}
	}

	operand rm_operand;
	if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
	{
		return false;
	}

	const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
	const auto xmm_reg = this->get_register ( reg, instr.rex_r );

	instr.type = type;

	if ( type == instruction_type::crc32 )
	{
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = xmm_reg;
		instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : operand_size::dword;

		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = rm_size;

		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	}

	if ( type == instruction_type::movntdqa && rm_operand.type != operand_type::mem )
	{
		return false;
	}

	if ( extract )
	{
		if ( offset >= max_length )
		{
			return false;
		}

		instr.operands[ 0 ] = rm_operand;
		instr.operands[ 0 ].size = rm_size;

		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = xmm_reg;
		instr.operands[ 1 ].size = operand_size::oword;

		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];

		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t >( offset );
		return true;
	}

	instr.operands[ 0 ].type = operand_type::xmm;
	instr.operands[ 0 ].xmm = xmm_reg;
	instr.operands[ 0 ].size = operand_size::oword;

	if ( rm_operand.type == operand_type::reg && !reg_as_gpr )
	{
		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = rm_operand.reg;
		instr.operands[ 1 ].size = operand_size::oword;
	}
	else
	{
		instr.operands[ 1 ] = rm_operand;
		instr.operands[ 1 ].size = rm_size;
	}

	instr.operand_count = 2;

	if ( with_imm )
	{
		if ( offset >= max_length )
		{
			return false;
		}
		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];
		instr.operand_count = 3;
	}

	instr.length = static_cast< std::uint8_t >( offset );
	return true;
}

inline auto decoder::decode_vex ( const std::uint8_t* bytes, std::size_t& offset,
								  std::size_t max_length, instruction& instr ) -> bool
{
	if ( offset >= max_length )
	{
		return false;
	}

	instr.opcode = bytes[ offset++ ];

	auto vex_width = [ & ] ( ) -> operand_size
	{
		return instr.vex_l ? operand_size::yword : operand_size::oword;
	};

	auto put_rm = [ & ] ( operand& dst, const operand& rm, operand_size size )
	{
		if ( rm.type == operand_type::reg )
		{
			dst.type = operand_type::xmm;
			dst.xmm = rm.reg;
			dst.size = size;
		}
		else
		{
			dst = rm;
			dst.size = size;
		}
	};

	auto emit3 = [ & ] ( instruction_type type, bool scalar, operand_size scalar_size ) -> bool
	{
		if ( scalar && instr.vex_l )
		{
			return false;
		}
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto width = scalar ? operand_size::oword : ( instr.vex_l ? operand_size::yword : operand_size::oword );
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = width;
		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = instr.vex_vvvv;
		instr.operands[ 1 ].size = width;
		put_rm ( instr.operands[ 2 ], rm_operand, scalar ? scalar_size : width );
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit3_imm = [ & ] ( instruction_type type, bool scalar, operand_size scalar_size ) -> bool
	{
		if ( !emit3 ( type, scalar, scalar_size ) )
		{
			return false;
		}
		if ( offset >= max_length )
		{
			return false;
		}
		instr.operands[ 3 ].type = operand_type::imm;
		instr.operands[ 3 ].imm = bytes[ offset++ ];
		instr.operands[ 3 ].size = operand_size::byte;
		instr.operand_count = 4;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit2 = [ & ] ( instruction_type type ) -> bool
	{
		if ( instr.vex_vvvv != 0 )
		{
			return false;
		}
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = width;
		put_rm ( instr.operands[ 1 ], rm_operand, width );
		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit2_imm = [ & ] ( instruction_type type ) -> bool
	{
		if ( !emit2 ( type ) )
		{
			return false;
		}
		if ( offset >= max_length )
		{
			return false;
		}
		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];
		instr.operands[ 2 ].size = operand_size::byte;
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_cvtsi2 = [ & ] ( instruction_type type ) -> bool
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto gsize = instr.vex_w ? operand_size::qword : operand_size::dword;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = operand_size::oword;
		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = instr.vex_vvvv;
		instr.operands[ 1 ].size = operand_size::oword;
		instr.operands[ 2 ] = rm_operand;
		instr.operands[ 2 ].size = gsize;
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_fp2si = [ & ] ( instruction_type type, bool dbl ) -> bool
	{
		if ( instr.vex_vvvv != 0 )
		{
			return false;
		}
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto dsize = instr.vex_w ? operand_size::qword : operand_size::dword;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = dsize;
		put_rm ( instr.operands[ 1 ], rm_operand, dbl ? operand_size::qword : operand_size::dword );
		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_movmsk = [ & ] ( instruction_type type ) -> bool
	{
		if ( instr.vex_vvvv != 0 )
		{
			return false;
		}
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		if ( rm_operand.type != operand_type::reg )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::reg;
		instr.operands[ 0 ].reg = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = operand_size::dword;
		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = rm_operand.reg;
		instr.operands[ 1 ].size = width;
		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_shift_imm = [ & ] ( instruction_type type ) -> bool
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		if ( offset >= max_length )
		{
			return false;
		}
		const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = instr.vex_vvvv;
		instr.operands[ 0 ].size = width;
		put_rm ( instr.operands[ 1 ], rm_operand, width );
		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];
		instr.operands[ 2 ].size = operand_size::byte;
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_broadcast = [ & ] ( instruction_type type, operand_size elem ) -> bool
	{
		if ( instr.vex_vvvv != 0 )
		{
			return false;
		}
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = width;
		put_rm ( instr.operands[ 1 ], rm_operand, elem );
		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_vtest = [ & ] ( instruction_type type ) -> bool
	{
		if ( instr.vex_vvvv != 0 )
		{
			return false;
		}
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = width;
		put_rm ( instr.operands[ 1 ], rm_operand, width );
		instr.operand_count = 2;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_insert128 = [ & ] ( instruction_type type ) -> bool
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		if ( offset >= max_length )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = operand_size::oword;
		put_rm ( instr.operands[ 1 ], rm_operand, operand_size::oword );
		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];
		instr.operands[ 2 ].size = operand_size::byte;
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_extract128 = [ & ] ( instruction_type type ) -> bool
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		if ( offset >= max_length )
		{
			return false;
		}
		instr.type = type;
		put_rm ( instr.operands[ 0 ], rm_operand, operand_size::oword );
		instr.operands[ 1 ].type = operand_type::xmm;
		instr.operands[ 1 ].xmm = instr.vex_vvvv;
		instr.operands[ 1 ].size = operand_size::yword;
		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];
		instr.operands[ 2 ].size = operand_size::byte;
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	auto emit_perm2 = [ & ] ( instruction_type type ) -> bool
	{
		operand rm_operand;
		if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
		{
			return false;
		}
		if ( offset >= max_length )
		{
			return false;
		}
		const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
		instr.operands[ 0 ].size = operand_size::yword;
		put_rm ( instr.operands[ 1 ], rm_operand, operand_size::yword );
		instr.operands[ 2 ].type = operand_type::imm;
		instr.operands[ 2 ].imm = bytes[ offset++ ];
		instr.operands[ 2 ].size = operand_size::byte;
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};


	auto emit_gather = [ & ] ( instruction_type type ) -> bool
	{
		if ( instr.vex_pp != 1 || offset >= max_length ) return false;
		const auto modrm = bytes[ offset++ ];
		instr.modrm_byte = modrm;
		instr.has_modrm = true;
		const int mod = ( modrm >> 6 ) & 0x03;
		const int reg = ( modrm >> 3 ) & 0x07;
		const int rm = modrm & 0x07;
		if ( mod == 0x03 || rm != 0x04 || offset >= max_length ) return false;
		const auto sib = bytes[ offset++ ];
		const int scale = 1 << ( ( sib >> 6 ) & 0x03 );
		const int index_bits = ( sib >> 3 ) & 0x07;
		const int base_bits = sib & 0x07;
		operand memop;
		memop.type = operand_type::mem;
		memop.mem = memory_operand ( );
		memop.mem.scale = static_cast< std::uint8_t > ( scale );
		const auto index_reg = this->get_register ( static_cast< std::uint8_t > ( index_bits ), instr.vex_x );
		memop.mem.index = static_cast< std::uint8_t > ( 0x80 | index_reg );
		bool has_disp32 = false;
		if ( mod == 0x00 && base_bits == 0x05 )
		{
			memop.mem.base = 0xFF;
			has_disp32 = true;
		}
		else
		{
			memop.mem.base = this->get_register ( static_cast< std::uint8_t > ( base_bits ), instr.vex_b );
		}
		if ( has_disp32 )
		{
			if ( offset + 4 > max_length ) return false;
			std::int32_t disp = 0;
			std::memcpy ( &disp, &bytes[ offset ], 4 );
			offset += 4;
			memop.mem.displacement = disp;
		}
		else if ( mod == 0x01 )
		{
			if ( offset >= max_length ) return false;
			memop.mem.displacement = static_cast< std::int8_t > ( bytes[ offset++ ] );
		}
		else if ( mod == 0x02 )
		{
			if ( offset + 4 > max_length ) return false;
			std::int32_t disp = 0;
			std::memcpy ( &disp, &bytes[ offset ], 4 );
			offset += 4;
			memop.mem.displacement = disp;
		}
		const auto dst_reg = this->get_register ( static_cast< std::uint8_t > ( reg ), instr.vex_r );
		if ( dst_reg == instr.vex_vvvv || dst_reg == index_reg || instr.vex_vvvv == index_reg ) return false;
		const bool idx64 = type == instruction_type::vgatherqps || type == instruction_type::vgatherqpd || type == instruction_type::vpgatherqd || type == instruction_type::vpgatherqq;
		const bool data64 = type == instruction_type::vgatherdpd || type == instruction_type::vgatherqpd || type == instruction_type::vpgatherdq || type == instruction_type::vpgatherqq;
		const bool narrow = idx64 && !data64;
		const auto width = ( ( !narrow && instr.vex_l ) ? operand_size::yword : operand_size::oword );
		instr.type = type;
		instr.operands[ 0 ].type = operand_type::xmm;
		instr.operands[ 0 ].xmm = dst_reg;
		instr.operands[ 0 ].size = width;
		instr.operands[ 1 ] = memop;
		instr.operands[ 1 ].size = width;
		instr.operands[ 2 ].type = operand_type::xmm;
		instr.operands[ 2 ].xmm = instr.vex_vvvv;
		instr.operands[ 2 ].size = width;
		instr.operand_count = 3;
		instr.length = static_cast< std::uint8_t > ( offset );
		return true;
	};

	if ( instr.vex_map == 1 )
	{
		if ( instr.opcode == 0x6E )
		{
			if ( instr.vex_pp != 1 )
			{
				return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.type = instruction_type::movd;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = operand_size::oword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::reg;
				instr.operands[ 1 ].reg = rm_operand.reg;
				instr.operands[ 1 ].size = instr.vex_w ? operand_size::qword : operand_size::dword;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
				instr.operands[ 1 ].size = instr.vex_w ? operand_size::qword : operand_size::dword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.opcode == 0x68 ) { }
		if ( instr.opcode == 0x58 || instr.opcode == 0x59 || instr.opcode == 0x5C || instr.opcode == 0x5D || instr.opcode == 0x5E || instr.opcode == 0x5F )
		{
			instruction_type type;
			if ( instr.opcode == 0x58 ) type = instr.vex_pp == 0 ? instruction_type::vaddps : instr.vex_pp == 1 ? instruction_type::vaddpd : instr.vex_pp == 2 ? instruction_type::vaddss : instruction_type::vaddsd;
			else if ( instr.opcode == 0x59 ) type = instr.vex_pp == 0 ? instruction_type::vmulps : instr.vex_pp == 1 ? instruction_type::vmulpd : instr.vex_pp == 2 ? instruction_type::vmulss : instruction_type::vmulsd;
			else if ( instr.opcode == 0x5C ) type = instr.vex_pp == 0 ? instruction_type::vsubps : instr.vex_pp == 1 ? instruction_type::vsubpd : instr.vex_pp == 2 ? instruction_type::vsubss : instruction_type::vsubsd;
			else if ( instr.opcode == 0x5D ) type = instr.vex_pp == 0 ? instruction_type::vminps : instr.vex_pp == 1 ? instruction_type::vminpd : instr.vex_pp == 2 ? instruction_type::vminss : instruction_type::vminsd;
			else if ( instr.opcode == 0x5E ) type = instr.vex_pp == 0 ? instruction_type::vdivps : instr.vex_pp == 1 ? instruction_type::vdivpd : instr.vex_pp == 2 ? instruction_type::vdivss : instruction_type::vdivsd;
			else type = instr.vex_pp == 0 ? instruction_type::vmaxps : instr.vex_pp == 1 ? instruction_type::vmaxpd : instr.vex_pp == 2 ? instruction_type::vmaxss : instruction_type::vmaxsd;
			const bool scalar = instr.vex_pp >= 2;
			return emit3 ( type, scalar, instr.vex_pp == 2 ? operand_size::dword : operand_size::qword );
		}

		if ( instr.opcode == 0x51 )
		{
			if ( instr.vex_pp == 0 ) return emit2 ( instruction_type::vsqrtps );
			if ( instr.vex_pp == 1 ) return emit2 ( instruction_type::vsqrtpd );
			if ( instr.vex_pp == 2 ) return emit3 ( instruction_type::vsqrtss, true, operand_size::dword );
			return emit3 ( instruction_type::vsqrtsd, true, operand_size::qword );
		}

		if ( instr.opcode == 0x54 || instr.opcode == 0x55 || instr.opcode == 0x56 || instr.opcode == 0x57 )
		{
			if ( instr.vex_pp > 1 ) return false;
			instruction_type type;
			if ( instr.opcode == 0x54 ) type = instr.vex_pp == 0 ? instruction_type::vandps : instruction_type::vandpd;
			else if ( instr.opcode == 0x55 ) type = instr.vex_pp == 0 ? instruction_type::vandnps : instruction_type::vandnpd;
			else if ( instr.opcode == 0x56 ) type = instr.vex_pp == 0 ? instruction_type::vorps : instruction_type::vorpd;
			else type = instr.vex_pp == 0 ? instruction_type::vxorps : instruction_type::vxorpd;
			return emit3 ( type, false, operand_size::oword );
		}

		if ( instr.opcode == 0xD0 )
		{
			if ( instr.vex_pp == 0 ) return emit3 ( instruction_type::vaddsubps, false, operand_size::oword );
			if ( instr.vex_pp == 1 ) return emit3 ( instruction_type::vaddsubpd, false, operand_size::oword );
			return false;
		}

		if ( instr.opcode == 0xC6 )
		{
			if ( instr.vex_pp == 0 ) return emit3_imm ( instruction_type::vshufps, false, operand_size::oword );
			if ( instr.vex_pp == 1 ) return emit3_imm ( instruction_type::vshufpd, false, operand_size::oword );
			return false;
		}

		if ( instr.opcode == 0x14 || instr.opcode == 0x15 )
		{
			if ( instr.vex_pp > 1 ) return false;
			instruction_type type;
			if ( instr.opcode == 0x14 ) type = instr.vex_pp == 0 ? instruction_type::vunpcklps : instruction_type::vunpcklpd;
			else type = instr.vex_pp == 0 ? instruction_type::vunpckhps : instruction_type::vunpckhpd;
			return emit3 ( type, false, operand_size::oword );
		}

		if ( instr.opcode == 0xC2 )
		{
			if ( instr.vex_pp == 0 ) return emit3_imm ( instruction_type::vcmpps, false, operand_size::oword );
			if ( instr.vex_pp == 1 ) return emit3_imm ( instruction_type::vcmppd, false, operand_size::oword );
			if ( instr.vex_pp == 2 ) return emit3_imm ( instruction_type::vcmpss, true, operand_size::dword );
			return emit3_imm ( instruction_type::vcmpsd, true, operand_size::qword );
		}

		if ( instr.opcode == 0x50 )
		{
			if ( instr.vex_pp == 0 ) return emit_movmsk ( instruction_type::vmovmskps );
			if ( instr.vex_pp == 1 ) return emit_movmsk ( instruction_type::vmovmskpd );
			return false;
		}

		if ( instr.opcode == 0x5B )
		{
			if ( instr.vex_pp == 0 ) return emit2 ( instruction_type::vcvtdq2ps );
			if ( instr.vex_pp == 1 ) return emit2 ( instruction_type::vcvtps2dq );
			if ( instr.vex_pp == 2 ) return emit2 ( instruction_type::vcvttps2dq );
			return false;
		}

		if ( instr.opcode == 0xE6 )
		{
			if ( instr.vex_pp == 1 ) return emit2 ( instruction_type::vcvttpd2dq );
			if ( instr.vex_pp == 2 ) return emit2 ( instruction_type::vcvtdq2pd );
			if ( instr.vex_pp == 3 ) return emit2 ( instruction_type::vcvtpd2dq );
			return false;
		}

		if ( instr.opcode == 0x5A )
		{
			if ( instr.vex_pp == 0 ) return emit2 ( instruction_type::vcvtps2pd );
			if ( instr.vex_pp == 1 ) return emit2 ( instruction_type::vcvtpd2ps );
			if ( instr.vex_pp == 2 ) return emit3 ( instruction_type::vcvtss2sd, true, operand_size::dword );
			return emit3 ( instruction_type::vcvtsd2ss, true, operand_size::qword );
		}

		if ( instr.opcode == 0x2A )
		{
			if ( instr.vex_pp == 2 ) return emit_cvtsi2 ( instruction_type::vcvtsi2ss );
			if ( instr.vex_pp == 3 ) return emit_cvtsi2 ( instruction_type::vcvtsi2sd );
			return false;
		}

		if ( instr.opcode == 0x2C )
		{
			if ( instr.vex_pp == 2 ) return emit_fp2si ( instruction_type::vcvttss2si, false );
			if ( instr.vex_pp == 3 ) return emit_fp2si ( instruction_type::vcvttsd2si, true );
			return false;
		}

		if ( instr.opcode == 0x2D )
		{
			if ( instr.vex_pp == 2 ) return emit_fp2si ( instruction_type::vcvtss2si, false );
			if ( instr.vex_pp == 3 ) return emit_fp2si ( instruction_type::vcvtsd2si, true );
			return false;
		}

		if ( instr.opcode == 0x70 && instr.vex_pp >= 1 )
		{
			if ( instr.vex_pp == 1 ) return emit2_imm ( instruction_type::vpshufd );
			if ( instr.vex_pp == 2 ) return emit2_imm ( instruction_type::vpshufhw );
			return emit2_imm ( instruction_type::vpshuflw );
		}

		if ( ( instr.opcode == 0x71 || instr.opcode == 0x72 || instr.opcode == 0x73 ) && instr.vex_pp == 1 )
		{
			if ( offset >= max_length ) return false;
			const auto digit = ( bytes[ offset ] >> 3 ) & 0x07;
			instruction_type type;
			if ( instr.opcode == 0x71 )
			{
				if ( digit == 2 ) type = instruction_type::vpsrlw;
				else if ( digit == 4 ) type = instruction_type::vpsraw;
				else if ( digit == 6 ) type = instruction_type::vpsllw;
				else return false;
			}
			else if ( instr.opcode == 0x72 )
			{
				if ( digit == 2 ) type = instruction_type::vpsrld;
				else if ( digit == 4 ) type = instruction_type::vpsrad;
				else if ( digit == 6 ) type = instruction_type::vpslld;
				else return false;
			}
			else
			{
				if ( digit == 2 ) type = instruction_type::vpsrlq;
				else if ( digit == 3 ) type = instruction_type::vpsrldq;
				else if ( digit == 6 ) type = instruction_type::vpsllq;
				else if ( digit == 7 ) type = instruction_type::vpslldq;
				else return false;
			}
			return emit_shift_imm ( type );
		}

		if ( instr.vex_pp == 1 && ( instr.opcode == 0xD1 || instr.opcode == 0xD2 || instr.opcode == 0xD3 || instr.opcode == 0xE1 || instr.opcode == 0xE2 || instr.opcode == 0xF1 || instr.opcode == 0xF2 || instr.opcode == 0xF3 ) )
		{
			instruction_type type;
			if ( instr.opcode == 0xD1 ) type = instruction_type::vpsrlw;
			else if ( instr.opcode == 0xD2 ) type = instruction_type::vpsrld;
			else if ( instr.opcode == 0xD3 ) type = instruction_type::vpsrlq;
			else if ( instr.opcode == 0xE1 ) type = instruction_type::vpsraw;
			else if ( instr.opcode == 0xE2 ) type = instruction_type::vpsrad;
			else if ( instr.opcode == 0xF1 ) type = instruction_type::vpsllw;
			else if ( instr.opcode == 0xF2 ) type = instruction_type::vpslld;
			else type = instruction_type::vpsllq;
			return emit3 ( type, false, operand_size::oword );
		}

		if ( instr.opcode == 0xEF )
		{
			if ( instr.vex_pp != 1 )
			{
				return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.type = instruction_type::vpxor;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.opcode == 0x74 || instr.opcode == 0x75 || instr.opcode == 0x76 )
		{
			if ( instr.vex_pp != 1 )
			{
				return false;
			}

			instruction_type type;
			switch ( instr.opcode )
			{
				case 0x74: type = instruction_type::vpcmpeqb; break;
				case 0x75: type = instruction_type::vpcmpeqw; break;
				case 0x76: type = instruction_type::vpcmpeqd; break;
				default:   return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.type = type;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.opcode == 0xD7 )
		{
			if ( instr.vex_pp != 1 )
			{
				return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.type = instruction_type::vpmovmskb;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = operand_size::dword;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = rm_operand.reg;
			instr.operands[ 1 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.opcode == 0x77 )
		{
			instr.type = instr.vex_l ? instruction_type::vzeroall : instruction_type::vzeroupper;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x6F || instr.opcode == 0x7F )
		{
			if ( instr.vex_pp == 1 )
			{
				instr.type = instruction_type::vmovdqa256;
			}
			else if ( instr.vex_pp == 2 )
			{
				instr.type = instruction_type::vmovdqu256;
			}
			else
			{
				return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto xmm_reg = this->get_register ( reg, instr.vex_r );

			if ( instr.opcode == 0x6F )
			{
				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = xmm_reg;
				instr.operands[ 0 ].size = operand_size::oword;

				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 1 ].type = operand_type::xmm;
					instr.operands[ 1 ].xmm = rm_operand.reg;
					instr.operands[ 1 ].size = operand_size::oword;
				}
				else
				{
					instr.operands[ 1 ] = rm_operand;
					instr.operands[ 1 ].size = operand_size::oword;
				}
			}
			else
			{
				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 0 ].type = operand_type::xmm;
					instr.operands[ 0 ].xmm = rm_operand.reg;
					instr.operands[ 0 ].size = operand_size::oword;
				}
				else
				{
					instr.operands[ 0 ] = rm_operand;
					instr.operands[ 0 ].size = operand_size::oword;
				}

				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = xmm_reg;
				instr.operands[ 1 ].size = operand_size::oword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x28 || instr.opcode == 0x29 )
		{
			if ( instr.vex_pp == 0 )
			{
				instr.type = instruction_type::vmovaps256;
			}
			else if ( instr.vex_pp == 1 )
			{
				instr.type = instruction_type::vmovapd256;
			}
			else
			{
				return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto xmm_reg = this->get_register ( reg, instr.vex_r );

			if ( instr.opcode == 0x28 )
			{
				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = xmm_reg;
				instr.operands[ 0 ].size = operand_size::oword;

				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 1 ].type = operand_type::xmm;
					instr.operands[ 1 ].xmm = rm_operand.reg;
					instr.operands[ 1 ].size = operand_size::oword;
				}
				else
				{
					instr.operands[ 1 ] = rm_operand;
					instr.operands[ 1 ].size = operand_size::oword;
				}
			}
			else
			{
				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 0 ].type = operand_type::xmm;
					instr.operands[ 0 ].xmm = rm_operand.reg;
					instr.operands[ 0 ].size = operand_size::oword;
				}
				else
				{
					instr.operands[ 0 ] = rm_operand;
					instr.operands[ 0 ].size = operand_size::oword;
				}

				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = xmm_reg;
				instr.operands[ 1 ].size = operand_size::oword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x10 || instr.opcode == 0x11 )
		{
			if ( instr.vex_pp == 0 )
			{
				instr.type = instruction_type::vmovups256;
			}
			else if ( instr.vex_pp == 1 )
			{
				instr.type = instruction_type::vmovupd256;
			}
			else
			{
				return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto xmm_reg = this->get_register ( reg, instr.vex_r );

			if ( instr.opcode == 0x10 )
			{
				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = xmm_reg;
				instr.operands[ 0 ].size = operand_size::oword;

				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 1 ].type = operand_type::xmm;
					instr.operands[ 1 ].xmm = rm_operand.reg;
					instr.operands[ 1 ].size = operand_size::oword;
				}
				else
				{
					instr.operands[ 1 ] = rm_operand;
					instr.operands[ 1 ].size = operand_size::oword;
				}
			}
			else
			{
				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 0 ].type = operand_type::xmm;
					instr.operands[ 0 ].xmm = rm_operand.reg;
					instr.operands[ 0 ].size = operand_size::oword;
				}
				else
				{
					instr.operands[ 0 ] = rm_operand;
					instr.operands[ 0 ].size = operand_size::oword;
				}

				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = xmm_reg;
				instr.operands[ 1 ].size = operand_size::oword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x7E )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto xmm_reg = this->get_register ( reg, instr.vex_r );

			if ( instr.vex_pp == 1 )
			{
				instr.type = instruction_type::movd;

				instr.operands[ 0 ] = rm_operand;
				instr.operands[ 0 ].size = instr.vex_w ? operand_size::qword : operand_size::dword;

				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = xmm_reg;
				instr.operands[ 1 ].size = operand_size::oword;
			}
			else if ( instr.vex_pp == 2 )
			{
				instr.type = instruction_type::movq;

				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = xmm_reg;
				instr.operands[ 0 ].size = operand_size::oword;

				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 1 ].type = operand_type::xmm;
					instr.operands[ 1 ].xmm = rm_operand.reg;
					instr.operands[ 1 ].size = operand_size::qword;
				}
				else
				{
					instr.operands[ 1 ] = rm_operand;
					instr.operands[ 1 ].size = operand_size::qword;
				}
			}
			else
			{
				return false;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.opcode == 0x5A )
		{
			if ( instr.vex_pp == 2 )
			{
				instr.type = instruction_type::vcvtss2sd;
			}
			else if ( instr.vex_pp == 3 )
			{
				instr.type = instruction_type::vcvtsd2ss;
			}
			else
			{
				return false;
			}

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto xmm_reg = this->get_register ( reg, instr.vex_r );

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = xmm_reg;
			instr.operands[ 0 ].size = operand_size::oword;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = operand_size::oword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = instr.vex_pp == 3 ? operand_size::qword : operand_size::dword;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = instr.vex_pp == 3 ? operand_size::qword : operand_size::dword;
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0xE7 )
		{
			instr.type = instruction_type::vmovdqu256;

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = operand_size::oword;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 1 ].size = operand_size::oword;

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}
	}

	if ( instr.vex_map == 2 )
	{
		if ( instr.opcode == 0x00 && instr.vex_pp == 1 )
		{
			operand rm_operand;

			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instruction_type::vpshufb;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.opcode >= 0x01 && instr.opcode <= 0x0A && instr.vex_pp == 1 )
		{
			instruction_type type;

			switch ( instr.opcode )
			{
				case 0x01: type = instruction_type::vphaddw; break;
				case 0x02: type = instruction_type::vphaddd; break;
				case 0x03: type = instruction_type::vphaddsw; break;
				case 0x04: type = instruction_type::vpmaddubsw; break;
				case 0x05: type = instruction_type::vphsubw; break;
				case 0x06: type = instruction_type::vphsubd; break;
				case 0x07: type = instruction_type::vphsubsw; break;
				case 0x08: type = instruction_type::vpsignb; break;
				case 0x09: type = instruction_type::vpsignw; break;
				default: type = instruction_type::vpsignd; break;
			}

			operand rm_operand;

			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = type;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.opcode == 0x0B && instr.vex_pp == 1 )
		{
			operand rm_operand;

			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instruction_type::vpmulhrsw;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x2A && instr.vex_pp == 1 )
		{
			operand rm_operand;

			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( rm_operand.type != operand_type::mem )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instruction_type::vmovntdqa;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = width;

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode >= 0x1C && instr.opcode <= 0x1E && instr.vex_pp == 1 )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instr.opcode == 0x1C ? instruction_type::vpabsb
				: instr.opcode == 0x1D ? instruction_type::vpabsw : instruction_type::vpabsd;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
				instr.operands[ 1 ].size = width;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
				instr.operands[ 1 ].size = width;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.vex_pp == 1 && ( ( instr.opcode >= 0x20 && instr.opcode <= 0x25 ) || ( instr.opcode >= 0x30 && instr.opcode <= 0x35 ) ) )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			switch ( instr.opcode )
			{
				case 0x20: instr.type = instruction_type::vpmovsxbw; break;
				case 0x21: instr.type = instruction_type::vpmovsxbd; break;
				case 0x22: instr.type = instruction_type::vpmovsxbq; break;
				case 0x23: instr.type = instruction_type::vpmovsxwd; break;
				case 0x24: instr.type = instruction_type::vpmovsxwq; break;
				case 0x25: instr.type = instruction_type::vpmovsxdq; break;
				case 0x30: instr.type = instruction_type::vpmovzxbw; break;
				case 0x31: instr.type = instruction_type::vpmovzxbd; break;
				case 0x32: instr.type = instruction_type::vpmovzxbq; break;
				case 0x33: instr.type = instruction_type::vpmovzxwd; break;
				case 0x34: instr.type = instruction_type::vpmovzxwq; break;
				default: instr.type = instruction_type::vpmovzxdq; break;
			}

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
				instr.operands[ 1 ].size = operand_size::oword;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
				instr.operands[ 1 ].size = operand_size::oword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.vex_pp == 1 && ( instr.opcode == 0x2B || ( instr.opcode >= 0x38 && instr.opcode <= 0x40 ) ) )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			switch ( instr.opcode )
			{
				case 0x2B: instr.type = instruction_type::vpackusdw; break;
				case 0x38: instr.type = instruction_type::vpminb; break;
				case 0x39: instr.type = instruction_type::vpmind; break;
				case 0x3A: instr.type = instruction_type::vpminuw; break;
				case 0x3B: instr.type = instruction_type::vpminud; break;
				case 0x3C: instr.type = instruction_type::vpmaxb; break;
				case 0x3D: instr.type = instruction_type::vpmaxd; break;
				case 0x3E: instr.type = instruction_type::vpmaxuw; break;
				case 0x3F: instr.type = instruction_type::vpmaxud; break;
				default: instr.type = instruction_type::vpmulld; break;
			}

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x18 && instr.vex_pp == 1 )
		{
			operand rm_operand;

			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.type = instruction_type::vbroadcastss;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = instr.vex_l ? operand_size::yword : operand_size::oword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
				instr.operands[ 1 ].size = operand_size::dword;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
				instr.operands[ 1 ].size = operand_size::dword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.vex_pp == 1 && ( instr.opcode == 0x0E || instr.opcode == 0x0F || instr.opcode == 0x17 ) )
		{
			return emit_vtest ( instruction_type::vptest );
		}

		if ( instr.vex_pp == 1 && instr.opcode == 0x29 ) return emit3 ( instruction_type::vpcmpeqq, false, operand_size::oword );
		if ( instr.vex_pp == 1 && instr.opcode == 0x37 ) return emit3 ( instruction_type::vpcmpgtq, false, operand_size::oword );
		if ( instr.vex_pp == 1 && instr.opcode == 0x0C ) return emit3 ( instruction_type::vpermilps, false, operand_size::oword );
		if ( instr.vex_pp == 1 && instr.opcode == 0x0D ) return emit3 ( instruction_type::vpermilpd, false, operand_size::oword );

		if ( instr.vex_pp == 1 && ( instr.opcode == 0x16 || instr.opcode == 0x36 ) )
		{
			if ( !instr.vex_l ) return false;
			return emit3 ( instr.opcode == 0x16 ? instruction_type::vpermps : instruction_type::vpermd, false, operand_size::oword );
		}

		if ( instr.vex_pp == 1 && ( instr.opcode == 0x45 || instr.opcode == 0x46 || instr.opcode == 0x47 ) )
		{
			instruction_type type;
			if ( instr.opcode == 0x45 ) type = instr.vex_w ? instruction_type::vpsrlvq : instruction_type::vpsrlvd;
			else if ( instr.opcode == 0x46 ) { if ( instr.vex_w ) return false; type = instruction_type::vpsravd; }
			else type = instr.vex_w ? instruction_type::vpsllvq : instruction_type::vpsllvd;
			return emit3 ( type, false, operand_size::oword );
		}

		if ( instr.vex_pp == 1 && ( instr.opcode == 0x58 || instr.opcode == 0x59 || instr.opcode == 0x78 || instr.opcode == 0x79 ) )
		{
			if ( instr.opcode == 0x78 ) return emit_broadcast ( instruction_type::vpbroadcastb, operand_size::byte );
			if ( instr.opcode == 0x79 ) return emit_broadcast ( instruction_type::vpbroadcastw, operand_size::word );
			if ( instr.opcode == 0x58 ) return emit_broadcast ( instruction_type::vpbroadcastd, operand_size::dword );
			return emit_broadcast ( instruction_type::vpbroadcastq, operand_size::qword );
		}

		if ( instr.vex_pp == 1 && instr.opcode == 0x96 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmaddsub132pd : instruction_type::vfmaddsub132ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x97 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsubadd132pd : instruction_type::vfmsubadd132ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x98 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmadd132pd : instruction_type::vfmadd132ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x99 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmadd132sd : instruction_type::vfmadd132ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x9A )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsub132pd : instruction_type::vfmsub132ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x9B )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsub132sd : instruction_type::vfmsub132ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x9C )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmadd132pd : instruction_type::vfnmadd132ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x9D )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmadd132sd : instruction_type::vfnmadd132ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x9E )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmsub132pd : instruction_type::vfnmsub132ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x9F )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmsub132sd : instruction_type::vfnmsub132ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xA6 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmaddsub213pd : instruction_type::vfmaddsub213ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xA7 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsubadd213pd : instruction_type::vfmsubadd213ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xA8 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmadd213pd : instruction_type::vfmadd213ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xA9 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmadd213sd : instruction_type::vfmadd213ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xAA )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsub213pd : instruction_type::vfmsub213ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xAB )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsub213sd : instruction_type::vfmsub213ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xAC )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmadd213pd : instruction_type::vfnmadd213ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xAD )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmadd213sd : instruction_type::vfnmadd213ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xAE )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmsub213pd : instruction_type::vfnmsub213ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xAF )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmsub213sd : instruction_type::vfnmsub213ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xB6 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmaddsub231pd : instruction_type::vfmaddsub231ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xB7 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsubadd231pd : instruction_type::vfmsubadd231ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xB8 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmadd231pd : instruction_type::vfmadd231ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xB9 )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmadd231sd : instruction_type::vfmadd231ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xBA )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsub231pd : instruction_type::vfmsub231ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xBB )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfmsub231sd : instruction_type::vfmsub231ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xBC )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmadd231pd : instruction_type::vfnmadd231ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xBD )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmadd231sd : instruction_type::vfnmadd231ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xBE )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmsub231pd : instruction_type::vfnmsub231ps, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xBF )
		{
			return emit3 ( instr.vex_w ? instruction_type::vfnmsub231sd : instruction_type::vfnmsub231ss, true, instr.vex_w ? operand_size::qword : operand_size::dword );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0xDB )
		{
			if ( instr.vex_l ) return false;
			return emit2 ( instruction_type::vaesimc );
		}
		if ( instr.vex_pp == 1 && instr.opcode >= 0xDC && instr.opcode <= 0xDF )
		{
			if ( instr.vex_l ) return false;
			instruction_type type = instr.opcode == 0xDC ? instruction_type::vaesenc : instr.opcode == 0xDD ? instruction_type::vaesenclast : instr.opcode == 0xDE ? instruction_type::vaesdec : instruction_type::vaesdeclast;
			return emit3 ( type, false, operand_size::oword );
		}
		if ( instr.vex_pp == 1 && instr.opcode >= 0x90 && instr.opcode <= 0x93 )
		{
			instruction_type type;
			if ( instr.opcode == 0x90 ) type = instr.vex_w ? instruction_type::vpgatherdq : instruction_type::vpgatherdd;
			else if ( instr.opcode == 0x91 ) type = instr.vex_w ? instruction_type::vpgatherqq : instruction_type::vpgatherqd;
			else if ( instr.opcode == 0x92 ) type = instr.vex_w ? instruction_type::vgatherdpd : instruction_type::vgatherdps;
			else type = instr.vex_w ? instruction_type::vgatherqpd : instruction_type::vgatherqps;
			return emit_gather ( type );
		}
		return false;
	}

	if ( instr.vex_map == 3 )
	{
		if ( instr.opcode == 0x19 && instr.vex_pp == 1 )
		{
			return emit_extract128 ( instruction_type::vextractf128 );
		}

		if ( instr.opcode == 0x18 )
		{
			instr.type = instruction_type::vinsertf128;

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( offset >= max_length )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = operand_size::oword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
				instr.operands[ 1 ].size = operand_size::oword;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
				instr.operands[ 1 ].size = operand_size::oword;
			}

			instr.operands[ 2 ].type = operand_type::imm;
			instr.operands[ 2 ].imm = bytes[ offset++ ];
			instr.operands[ 2 ].size = operand_size::byte;

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x06 && instr.vex_pp == 1 )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( offset >= max_length )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.type = instruction_type::vperm2f128;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = operand_size::yword;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = rm_operand.reg;
				instr.operands[ 1 ].size = operand_size::yword;
			}
			else
			{
				instr.operands[ 1 ] = rm_operand;
				instr.operands[ 1 ].size = operand_size::yword;
			}

			instr.operands[ 2 ].type = operand_type::imm;
			instr.operands[ 2 ].imm = bytes[ offset++ ];
			instr.operands[ 2 ].size = operand_size::byte;

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.opcode == 0x42 && instr.vex_pp == 1 )
		{
			operand rm_operand;

			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( offset >= max_length )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instruction_type::vmpsadbw;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operands[ 3 ].type = operand_type::imm;
			instr.operands[ 3 ].imm = bytes[ offset++ ];
			instr.operands[ 3 ].size = operand_size::byte;

			instr.operand_count = 4;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		if ( instr.vex_pp == 1 && instr.opcode >= 0x08 && instr.opcode <= 0x0B )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( offset >= max_length )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			if ( instr.opcode == 0x08 || instr.opcode == 0x09 )
			{
				instr.type = instr.opcode == 0x08 ? instruction_type::vroundps : instruction_type::vroundpd;

				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
				instr.operands[ 0 ].size = width;

				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 1 ].type = operand_type::xmm;
					instr.operands[ 1 ].xmm = rm_operand.reg;
					instr.operands[ 1 ].size = width;
				}
				else
				{
					instr.operands[ 1 ] = rm_operand;
					instr.operands[ 1 ].size = width;
				}

				instr.operands[ 2 ].type = operand_type::imm;
				instr.operands[ 2 ].imm = bytes[ offset++ ];
				instr.operands[ 2 ].size = operand_size::byte;

				instr.operand_count = 3;
			}
			else
			{
				if ( instr.vex_l )
				{
					return false;
				}

				const auto scalar = instr.opcode == 0x0A ? operand_size::dword : operand_size::qword;
				instr.type = instr.opcode == 0x0A ? instruction_type::vroundss : instruction_type::vroundsd;

				instr.operands[ 0 ].type = operand_type::xmm;
				instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
				instr.operands[ 0 ].size = operand_size::oword;

				instr.operands[ 1 ].type = operand_type::xmm;
				instr.operands[ 1 ].xmm = instr.vex_vvvv;
				instr.operands[ 1 ].size = operand_size::oword;

				if ( rm_operand.type == operand_type::reg )
				{
					instr.operands[ 2 ].type = operand_type::xmm;
					instr.operands[ 2 ].xmm = rm_operand.reg;
					instr.operands[ 2 ].size = scalar;
				}
				else
				{
					instr.operands[ 2 ] = rm_operand;
					instr.operands[ 2 ].size = scalar;
				}

				instr.operands[ 3 ].type = operand_type::imm;
				instr.operands[ 3 ].imm = bytes[ offset++ ];
				instr.operands[ 3 ].size = operand_size::byte;

				instr.operand_count = 4;
			}

			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.vex_pp == 1 && instr.opcode >= 0x0C && instr.opcode <= 0x0E )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( offset >= max_length )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instr.opcode == 0x0C ? instruction_type::vblendps
				: instr.opcode == 0x0D ? instruction_type::vblendpd : instruction_type::vpblendw;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operands[ 3 ].type = operand_type::imm;
			instr.operands[ 3 ].imm = bytes[ offset++ ];
			instr.operands[ 3 ].size = operand_size::byte;

			instr.operand_count = 4;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.vex_pp == 1 && instr.opcode >= 0x4A && instr.opcode <= 0x4C )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( offset >= max_length )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instr.opcode == 0x4A ? instruction_type::vblendvps
				: instr.opcode == 0x4B ? instruction_type::vblendvpd : instruction_type::vpblendvb;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operands[ 3 ].type = operand_type::imm;
			instr.operands[ 3 ].imm = bytes[ offset++ ];
			instr.operands[ 3 ].size = operand_size::byte;

			instr.operand_count = 4;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		if ( instr.vex_pp == 1 && ( instr.opcode == 0x40 || instr.opcode == 0x41 ) )
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			if ( offset >= max_length )
			{
				return false;
			}

			if ( instr.opcode == 0x41 && instr.vex_l )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			const auto width = instr.vex_l ? operand_size::yword : operand_size::oword;

			instr.type = instr.opcode == 0x40 ? instruction_type::vdpps : instruction_type::vdppd;

			instr.operands[ 0 ].type = operand_type::xmm;
			instr.operands[ 0 ].xmm = this->get_register ( reg, instr.vex_r );
			instr.operands[ 0 ].size = width;

			instr.operands[ 1 ].type = operand_type::xmm;
			instr.operands[ 1 ].xmm = instr.vex_vvvv;
			instr.operands[ 1 ].size = width;

			if ( rm_operand.type == operand_type::reg )
			{
				instr.operands[ 2 ].type = operand_type::xmm;
				instr.operands[ 2 ].xmm = rm_operand.reg;
				instr.operands[ 2 ].size = width;
			}
			else
			{
				instr.operands[ 2 ] = rm_operand;
				instr.operands[ 2 ].size = width;
			}

			instr.operands[ 3 ].type = operand_type::imm;
			instr.operands[ 3 ].imm = bytes[ offset++ ];
			instr.operands[ 3 ].size = operand_size::byte;

			instr.operand_count = 4;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x02 )
		{
			if ( instr.vex_w ) return false;
			return emit3_imm ( instruction_type::vpblendd, false, operand_size::oword );
		}

		if ( instr.vex_pp == 1 && ( instr.opcode == 0x00 || instr.opcode == 0x01 ) )
		{
			if ( !instr.vex_l ) return false;
			if ( instr.opcode == 0x00 ) return emit2_imm ( instruction_type::vpermq );
			return emit2_imm ( instruction_type::vpermpd );
		}

		if ( instr.vex_pp == 1 && instr.opcode == 0x04 ) return emit2_imm ( instruction_type::vpermilps );
		if ( instr.vex_pp == 1 && instr.opcode == 0x05 ) return emit2_imm ( instruction_type::vpermilpd );
		if ( instr.vex_pp == 1 && instr.opcode == 0x0F ) return emit3_imm ( instruction_type::vpalignr, false, operand_size::oword );
		if ( instr.vex_pp == 1 && instr.opcode == 0xDF )
		{
			if ( instr.vex_l ) return false;
			return emit2_imm ( instruction_type::vaeskeygenassist );
		}
		if ( instr.vex_pp == 1 && instr.opcode == 0x38 ) return emit_insert128 ( instruction_type::vinserti128 );
		if ( instr.vex_pp == 1 && instr.opcode == 0x39 ) return emit_extract128 ( instruction_type::vextracti128 );
		if ( instr.vex_pp == 1 && instr.opcode == 0x46 ) return emit_perm2 ( instruction_type::vperm2i128 );

	}

	return false;
}


inline auto decoder::decode ( const std::uint8_t* bytes, std::size_t max_length, instruction& instr ) -> bool
{
	if ( !this->decode_impl ( bytes, max_length, instr ) )
	{
		return false;
	}

	if ( !this->validate_lock ( instr ) )
	{
		return false;
	}

	// Byte registers 4..7 are AH/CH/DH/BH (high byte of rax/rcx/rdx/rbx)
	// when there is no REX prefix (always in x32 mode). They are mapped to
	// pseudo registers 16..19, where 16..19 are the high bytes of gpr 0..3.
	if ( !instr.has_rex )
	{
		for ( std::uint8_t i = 0; i < instr.operand_count; i++ )
		{
			auto& op = instr.operands[ i ];
			if ( op.type == operand_type::reg && op.size == operand_size::byte && op.reg >= 4 && op.reg <= 7 )
			{
				op.reg = static_cast< std::uint8_t > ( 16 + ( op.reg - 4 ) );
			}
		}
	}

	return true;
}

inline auto decoder::validate_lock ( const instruction& instr ) const -> bool
{
	if ( !instr.has_lock )
	{
		return true;
	}

	if ( instr.has_vex || instr.operand_count < 1 || instr.operands[ 0 ].type != operand_type::mem )
	{
		return false;
	}

	switch ( instr.type )
	{
		case instruction_type::add:
		case instruction_type::adc:
		case instruction_type::sub:
		case instruction_type::sbb:
		case instruction_type::and_instr:
		case instruction_type::or_instr:
		case instruction_type::xor_instr:
		case instruction_type::inc:
		case instruction_type::dec:
		case instruction_type::neg:
		case instruction_type::not_instr:
		case instruction_type::xchg:
		case instruction_type::xadd:
		case instruction_type::cmpxchg:
		case instruction_type::cmpxchg8b:
		case instruction_type::cmpxchg16b:
		case instruction_type::bts:
		case instruction_type::btr:
		case instruction_type::btc:
			return true;

		default:
			return false;
	}
}

inline auto decoder::decode_impl ( const std::uint8_t* bytes, std::size_t max_length, instruction& instr ) -> bool
{
	if ( !bytes || max_length < 2 )
	{
		return false;
	}

	std::size_t offset = 0;
	instr = instruction ( );
	instr.is_32 = this->m_is_32;

	this->parse_prefixes ( bytes, offset, instr );

	if ( offset >= max_length )
	{
		return false;
	}
	if ( instr.has_vex )
	{
		if ( !this->decode_vex ( bytes, offset, max_length, instr ) )
		{
			return false;
		}
		if ( instr.vex_vvvv != 0 )
		{
			switch ( instr.type )
			{
			case instruction_type::vpabsb:
			case instruction_type::vpabsw:
			case instruction_type::vpabsd:
			case instruction_type::vpmovsxbw:
			case instruction_type::vpmovsxbd:
			case instruction_type::vpmovsxbq:
			case instruction_type::vpmovsxwd:
			case instruction_type::vpmovsxwq:
			case instruction_type::vpmovsxdq:
			case instruction_type::vpmovzxbw:
			case instruction_type::vpmovzxbd:
			case instruction_type::vpmovzxbq:
			case instruction_type::vpmovzxwd:
			case instruction_type::vpmovzxwq:
			case instruction_type::vpmovzxdq:
			case instruction_type::vroundps:
			case instruction_type::vroundpd:
			case instruction_type::vbroadcastss:
			case instruction_type::vmovdqu256:
			case instruction_type::vmovdqa256:
			case instruction_type::vmovups256:
			case instruction_type::vmovupd256:
			case instruction_type::vmovaps256:
			case instruction_type::vmovapd256:
			case instruction_type::vpmovmskb:
				return false;
			default: break;
			}
		}
		if ( instr.vex_l )
		{
			switch ( instr.type )
			{
			case instruction_type::vaddss:
			case instruction_type::vaddsd:
			case instruction_type::vsubss:
			case instruction_type::vsubsd:
			case instruction_type::vmulss:
			case instruction_type::vmulsd:
			case instruction_type::vdivss:
			case instruction_type::vdivsd:
			case instruction_type::vminss:
			case instruction_type::vminsd:
			case instruction_type::vmaxss:
			case instruction_type::vmaxsd:
			case instruction_type::vsqrtss:
			case instruction_type::vsqrtsd:
			case instruction_type::vcmpss:
			case instruction_type::vcmpsd:
			case instruction_type::vcvtss2sd:
			case instruction_type::vcvtsd2ss:
			case instruction_type::vcvtsi2ss:
			case instruction_type::vcvtsi2sd:
			case instruction_type::vcvtss2si:
			case instruction_type::vcvtsd2si:
			case instruction_type::vcvttss2si:
			case instruction_type::vcvttsd2si:
			case instruction_type::vroundss:
			case instruction_type::vroundsd:
				return false;
			default: break;
			}
		}
		return true;
	}

	instr.opcode = bytes[ offset++ ];

	if ( offset >= max_length )
	{
		return false;
	}

	switch ( instr.opcode )
	{
		case 0x04:
		case 0x05:
		{
			instr.type = instruction_type::add;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0x04 )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				const auto imm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 0 ].size = imm_size;
				if ( imm_size == operand_size::word )
				{
					std::uint16_t imm16 = 0;
					std::memcpy ( &imm16, &bytes[ offset ], 2 );
					offset += 2;
					instr.operands[ 1 ].imm = imm16;
					instr.operands[ 1 ].size = operand_size::word;
				}
				else
				{
					std::uint32_t imm32;
					std::memcpy ( &imm32, &bytes[ offset ], 4 );
					offset += 4;
					instr.operands[ 1 ].imm = imm32;
					instr.operands[ 1 ].size = operand_size::dword;
				}
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x14:
		case 0x15:
		{
			instr.type = instruction_type::adc;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0x14 )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				const auto imm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 0 ].size = imm_size;
				if ( imm_size == operand_size::word )
				{
					std::uint16_t imm16 = 0;
					std::memcpy ( &imm16, &bytes[ offset ], 2 );
					offset += 2;
					instr.operands[ 1 ].imm = imm16;
					instr.operands[ 1 ].size = operand_size::word;
				}
				else
				{
					std::int32_t imm32 = 0;
					std::memcpy ( &imm32, &bytes[ offset ], 4 );
					offset += 4;
					instr.operands[ 1 ].imm = static_cast< std::int64_t > ( imm32 );
					instr.operands[ 1 ].size = operand_size::dword;
				}
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x1C:
		case 0x1D:
		{
			instr.type = instruction_type::sbb;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0x1C )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				const auto imm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 0 ].size = imm_size;
				if ( imm_size == operand_size::word )
				{
					std::uint16_t imm16 = 0;
					std::memcpy ( &imm16, &bytes[ offset ], 2 );
					offset += 2;
					instr.operands[ 1 ].imm = imm16;
					instr.operands[ 1 ].size = operand_size::word;
				}
				else
				{
					std::int32_t imm32 = 0;
					std::memcpy ( &imm32, &bytes[ offset ], 4 );
					offset += 4;
					instr.operands[ 1 ].imm = static_cast< std::int64_t > ( imm32 );
					instr.operands[ 1 ].size = operand_size::dword;
				}
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x0C:
		case 0x0D:
		{
			instr.type = instruction_type::or_instr;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0x0C )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				const auto imm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 0 ].size = imm_size;
				if ( imm_size == operand_size::word )
				{
					std::uint16_t imm16 = 0;
					std::memcpy ( &imm16, &bytes[ offset ], 2 );
					offset += 2;
					instr.operands[ 1 ].imm = imm16;
					instr.operands[ 1 ].size = operand_size::word;
				}
				else
				{
					std::uint32_t imm32;
					std::memcpy ( &imm32, &bytes[ offset ], 4 );
					offset += 4;
					instr.operands[ 1 ].imm = imm32;
					instr.operands[ 1 ].size = operand_size::dword;
				}
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x2C:
		case 0x2D:
		{
			instr.type = instruction_type::sub;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0x2C )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				const auto imm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 0 ].size = imm_size;
				if ( imm_size == operand_size::word )
				{
					std::uint16_t imm16 = 0;
					std::memcpy ( &imm16, &bytes[ offset ], 2 );
					offset += 2;
					instr.operands[ 1 ].imm = imm16;
					instr.operands[ 1 ].size = operand_size::word;
				}
				else
				{
					std::uint32_t imm32;
					std::memcpy ( &imm32, &bytes[ offset ], 4 );
					offset += 4;
					instr.operands[ 1 ].imm = imm32;
					instr.operands[ 1 ].size = operand_size::dword;
				}
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x34:
		case 0x35:
		{
			instr.type = instruction_type::xor_instr;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0x34 )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				const auto imm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 0 ].size = imm_size;
				if ( imm_size == operand_size::word )
				{
					std::uint16_t imm16 = 0;
					std::memcpy ( &imm16, &bytes[ offset ], 2 );
					offset += 2;
					instr.operands[ 1 ].imm = imm16;
					instr.operands[ 1 ].size = operand_size::word;
				}
				else
				{
					std::uint32_t imm32;
					std::memcpy ( &imm32, &bytes[ offset ], 4 );
					offset += 4;
					instr.operands[ 1 ].imm = imm32;
					instr.operands[ 1 ].size = operand_size::dword;
				}
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x3D:
		{
			instr.type = instruction_type::cmp;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

			instr.operands[ 1 ].type = operand_type::imm;
			if ( instr.has_operand_size && !instr.rex_w )
			{
				std::uint16_t imm16 = 0;
				std::memcpy ( &imm16, &bytes[ offset ], 2 );
				offset += 2;
				instr.operands[ 1 ].imm = imm16;
				instr.operands[ 1 ].size = operand_size::word;
			}
			else
			{
				std::uint32_t imm32;
				std::memcpy ( &imm32, &bytes[ offset ], 4 );
				offset += 4;
				instr.operands[ 1 ].imm = imm32;
				instr.operands[ 1 ].size = operand_size::dword;
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x24:
		case 0x25:
		{
			instr.type = instruction_type::and_instr;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;

			instr.operands[ 1 ].type = operand_type::imm;

			if ( instr.opcode == 0x24 )
			{
				instr.operands[ 0 ].size = operand_size::byte;
				instr.operands[ 1 ].imm = bytes[ offset++ ];
				instr.operands[ 1 ].size = operand_size::byte;
			}
			else
			{
				const auto imm_size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );
				instr.operands[ 0 ].size = imm_size;
				if ( imm_size == operand_size::word )
				{
					std::uint16_t imm16 = 0;
					std::memcpy ( &imm16, &bytes[ offset ], 2 );
					offset += 2;
					instr.operands[ 1 ].imm = imm16;
					instr.operands[ 1 ].size = operand_size::word;
				}
				else
				{
					std::uint32_t imm32;
					std::memcpy ( &imm32, &bytes[ offset ], 4 );
					offset += 4;
					instr.operands[ 1 ].imm = imm32;
					instr.operands[ 1 ].size = operand_size::dword;
				}
			}

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x0F:
		{
			return this->decode_two_byte ( bytes, offset, max_length, instr );
		}

		case 0x88: case 0x89: case 0x8A: case 0x8B:
		case 0xB0: case 0xB1: case 0xB2: case 0xB3:
		case 0xB4: case 0xB5: case 0xB6: case 0xB7:
		case 0xB8: case 0xB9: case 0xBA: case 0xBB:
		case 0xBC: case 0xBD: case 0xBE: case 0xBF:
		case 0xC6: case 0xC7:
		{
			return this->decode_mov ( bytes, offset, max_length, instr );
		}

		case 0x8D:
		{
			return this->decode_lea ( bytes, offset, max_length, instr );
		}

		case 0x90:
		{
			instr.type = instr.has_rep ? instruction_type::pause : instruction_type::nop;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x40: case 0x41: case 0x42: case 0x43:
		case 0x44: case 0x45: case 0x46: case 0x47:
		case 0x48: case 0x49: case 0x4A: case 0x4B:
		case 0x4C: case 0x4D: case 0x4E: case 0x4F:
		{
			if ( !instr.is_32 )
			{
				return false;
			}

			instr.type = ( instr.opcode < 0x48 ) ? instruction_type::inc : instruction_type::dec;
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = instr.opcode & 0x07;
			instr.operands[ 0 ].size = instr.has_operand_size ? operand_size::word : operand_size::dword;
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x50: case 0x51: case 0x52: case 0x53:
		case 0x54: case 0x55: case 0x56: case 0x57:
		case 0x58: case 0x59: case 0x5A: case 0x5B:
		case 0x5C: case 0x5D: case 0x5E: case 0x5F:
		{
			return this->decode_push_pop ( bytes, offset, instr );
		}

		case 0xCC:
		{
			instr.type = instruction_type::int_instr;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xCD:
		{
			instr.type = instruction_type::int_instr;
			instr.operands[ 0 ].type = operand_type::imm;
			instr.operands[ 0 ].imm = bytes[ offset++ ];
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xCE:
		{
			instr.type = instruction_type::into_instr;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xE4: case 0xE5: case 0xE6: case 0xE7:
		{
			if ( offset >= max_length )
			{
				return false;
			}

			instr.type = ( instr.opcode == 0xE4 || instr.opcode == 0xE5 ) ? instruction_type::in_instr : instruction_type::out_instr;
			instr.operand_count = 0;
			offset += 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xEC: case 0xED: case 0xEE: case 0xEF:
		{
			instr.type = ( instr.opcode == 0xEC || instr.opcode == 0xED ) ? instruction_type::in_instr : instruction_type::out_instr;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xF4:
		{
			instr.type = instruction_type::hlt;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x6A:
		{
			instr.type = instruction_type::push;
			instr.operands[ 0 ].type = operand_type::imm;
			instr.operands[ 0 ].size = this->stack_operand_size ( instr );
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			instr.operands[ 0 ].imm = static_cast< std::uint64_t >( static_cast< std::int64_t >( static_cast< std::int8_t >( bytes[ offset++ ] ) ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x68:
		{
			instr.type = instruction_type::push;
			instr.operands[ 0 ].type = operand_type::imm;
			instr.operands[ 0 ].size = this->stack_operand_size ( instr );
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			if ( instr.stack_size == 2 )
			{
				std::uint16_t imm16 = 0;
				std::memcpy ( &imm16, &bytes[ offset ], 2 );
				offset += 2;
				instr.operands[ 0 ].imm = imm16;
			}
			else
			{
				std::int32_t imm32 = 0;
				std::memcpy ( &imm32, &bytes[ offset ], 4 );
				offset += 4;
				instr.operands[ 0 ].imm = static_cast< std::uint64_t > ( static_cast< std::int64_t > ( imm32 ) );
			}
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xC9:
		{
			instr.type = instruction_type::leave;
			instr.operand_count = 0;
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x63:
		{
			if ( instr.is_32 )
			{
				operand rm_operand;
				if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
				{
					return false;
				}

				const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
				instr.type = instruction_type::arpl;
				instr.operands[ 0 ] = rm_operand;
				instr.operands[ 0 ].size = operand_size::word;
				instr.operands[ 1 ].type = operand_type::reg;
				instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
				instr.operands[ 1 ].size = operand_size::word;
				instr.operand_count = 2;
				instr.length = static_cast< std::uint8_t >( offset );
				return true;
			}

			instr.type = instruction_type::movsxd;

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : operand_size::dword;

			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = operand_size::dword;

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x86:
		case 0x87:
		{
			instr.type = instruction_type::xchg;

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = ( instr.opcode == 0x86 ) ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : operand_size::dword );

			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 1 ].size = instr.operands[ 0 ].size;

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x00: case 0x01: case 0x02: case 0x03:
		case 0x08: case 0x0A:
		case 0x09: case 0x0B:
		case 0x10: case 0x11: case 0x12: case 0x13:
		case 0x18: case 0x19: case 0x1A: case 0x1B:
		case 0x20: case 0x21: case 0x22: case 0x23:
		case 0x28: case 0x29: case 0x2A: case 0x2B:
		case 0x30: case 0x31: case 0x32: case 0x33:
		case 0x38:
		case 0x3A: case 0x39: case 0x3B:
		case 0x3C:
		case 0x80: case 0x82:
		case 0x81: case 0x83:
		case 0x84: case 0x85:
		case 0xC0: case 0xC1: case 0xD1:
		case 0xD0: case 0xD2: case 0xD3:
		case 0xF6: case 0xF7:
		case 0xFE:
		{
			return this->decode_arithmetic ( bytes, offset, max_length, instr );
		}

		case 0xD9:
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;

			if ( reg == 7 )
			{
				instr.type = instruction_type::fstcw;
				instr.operands[ 0 ] = rm_operand;
				instr.operands[ 0 ].size = operand_size::word;
				instr.operand_count = 1;
				instr.length = static_cast< std::uint8_t >( offset );
				return true;
			}

			return false;
		}

		case 0x8C:
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			instr.type = instruction_type::nop;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x60:
		case 0x61:
		{
			if ( !instr.is_32 )
			{
				return false;
			}

			instr.type = ( instr.opcode == 0x60 ) ? instruction_type::pusha : instruction_type::popa;
			instr.operand_count = 0;
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x9C:
		{
			instr.type = instruction_type::pushfq;
			instr.operand_count = 0;
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x9D:
		{
			instr.type = instruction_type::popfq;
			instr.operand_count = 0;
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xD7:
		{
			instr.type = instruction_type::xlat;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xC8:
		{
			if ( offset + 3 > max_length )
			{
				return false;
			}

			instr.type = instruction_type::enter;
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			instr.operands[ 0 ].type = operand_type::imm;
			instr.operands[ 0 ].imm = static_cast< std::uint64_t > ( bytes[ offset ] ) |
				( static_cast< std::uint64_t > ( bytes[ offset + 1 ] ) << 8 );
			instr.operands[ 0 ].size = operand_size::word;
			instr.operands[ 1 ].type = operand_type::imm;
			instr.operands[ 1 ].imm = bytes[ offset + 2 ];
			instr.operands[ 1 ].size = operand_size::byte;
			offset += 3;
			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xA8:
		{
			instr.type = instruction_type::test;
			instr.operand_count = 2;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;
			instr.operands[ 0 ].size = operand_size::byte;

			instr.operands[ 1 ].type = operand_type::imm;
			instr.operands[ 1 ].imm = bytes[ offset ];
			instr.operands[ 1 ].size = operand_size::byte;
			offset += 1;

			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		case 0xA9:
		{
			instr.type = instruction_type::test;
			instr.operand_count = 2;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

			instr.operands[ 1 ].type = operand_type::imm;
			if ( instr.operands[ 0 ].size == operand_size::word )
			{
				std::uint16_t imm16 = 0;
				std::memcpy ( &imm16, &bytes[ offset ], 2 );
				offset += 2;
				instr.operands[ 1 ].imm = imm16;
			}
			else
			{
				std::int32_t imm32 = 0;
				std::memcpy ( &imm32, &bytes[ offset ], 4 );
				offset += 4;
				instr.operands[ 1 ].imm = static_cast< std::uint64_t > ( static_cast< std::int64_t > ( imm32 ) );
			}
			instr.operands[ 1 ].size = instr.operands[ 0 ].size;

			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		case 0x69:
		case 0x6B:
		{
			instr.type = instruction_type::imul;

			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg = ( instr.modrm_byte >> 3 ) & 0x07;
			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = this->get_register ( reg, instr.rex_r );
			instr.operands[ 0 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

			instr.operands[ 1 ] = rm_operand;
			instr.operands[ 1 ].size = instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword );

			instr.operands[ 2 ].type = operand_type::imm;
			if ( instr.opcode == 0x6B )
			{
				std::int8_t imm8 = static_cast< std::int8_t >( bytes[ offset++ ] );
				instr.operands[ 2 ].imm = static_cast< std::int64_t >( imm8 );
			}
			else if ( instr.has_operand_size && !instr.rex_w )
			{
				std::uint16_t imm16 = 0;
				std::memcpy ( &imm16, &bytes[ offset ], 2 );
				offset += 2;
				instr.operands[ 2 ].imm = imm16;
			}
			else
			{
				std::int32_t imm32 = 0;
				std::memcpy ( &imm32, &bytes[ offset ], 4 );
				offset += 4;
				instr.operands[ 2 ].imm = static_cast< std::int64_t >( imm32 );
			}

			instr.operand_count = 3;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x98:
		{
			if ( instr.has_operand_size )
			{
				instr.type = instruction_type::cbw;
			}
			else if ( instr.rex_w )
			{
				instr.type = instruction_type::cdqe;
			}
			else
			{
				instr.type = instruction_type::cwde;
			}

			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x99:
		{
			if ( instr.has_operand_size )
			{
				instr.type = instruction_type::cwd;
			}
			else if ( instr.rex_w )
			{
				instr.type = instruction_type::cqo;
			}
			else
			{
				instr.type = instruction_type::cdq;
			}

			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x9E:
		{
			instr.type = instruction_type::sahf;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x9F:
		{
			instr.type = instruction_type::lahf;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xF5:
		{
			instr.type = instruction_type::cmc;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xF8:
		{
			instr.type = instruction_type::clc;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xF9:
		{
			instr.type = instruction_type::stc;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xFA:
		{
			instr.type = instruction_type::cli;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xFB:
		{
			instr.type = instruction_type::sti;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xFC:
		{
			instr.type = instruction_type::cld;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xFD:
		{
			instr.type = instruction_type::std_instr;
			instr.operand_count = 0;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x91: case 0x92: case 0x93: case 0x94:
		case 0x95: case 0x96: case 0x97:
		{
			instr.type = instruction_type::xchg;

			const auto op_size = instr.is_32
				? ( instr.has_operand_size ? operand_size::word : operand_size::dword )
				: ( instr.has_operand_size ? operand_size::word : operand_size::qword );

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].reg = 0;
			instr.operands[ 0 ].size = op_size;

			instr.operands[ 1 ].type = operand_type::reg;
			instr.operands[ 1 ].reg = this->get_register ( instr.opcode & 0x07, instr.rex_b );
			instr.operands[ 1 ].size = op_size;

			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0x8F:
		{
			operand rm_operand;
			if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
			{
				return false;
			}

			const auto reg_field = ( instr.modrm_byte >> 3 ) & 0x07;
			if ( reg_field != 0 )
			{
				return false;
			}

			instr.type = instruction_type::pop;
			instr.operands[ 0 ] = rm_operand;
			instr.operands[ 0 ].size = this->stack_operand_size ( instr );
			instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xE0:
		case 0xE1:
		case 0xE2:
		{
			if ( offset >= max_length )
			{
				return false;
			}

			instr.type = ( instr.opcode == 0xE0 ) ? instruction_type::loopne :
				( instr.opcode == 0xE1 ) ? instruction_type::loope : instruction_type::loop;

			const auto rel8 = static_cast< std::int8_t >( bytes[ offset++ ] );

			instr.operands[ 0 ].type = operand_type::imm;
			instr.operands[ 0 ].imm = static_cast< std::int64_t >( rel8 );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xE3:
		{
			instr.type = instr.is_32
				? ( instr.has_address_size ? instruction_type::jcxz : instruction_type::jecxz )
				: ( instr.has_address_size ? instruction_type::jecxz : instruction_type::jrcxz );

			const auto rel8 = static_cast< std::int8_t >( bytes[ offset++ ] );

			instr.operands[ 0 ].type = operand_type::imm;
			instr.operands[ 0 ].imm = static_cast< std::int64_t >( rel8 );
			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xA0: case 0xA1: case 0xA2: case 0xA3:
		{
			const bool is_byte = ( instr.opcode == 0xA0 || instr.opcode == 0xA2 );
			const bool is_store = ( instr.opcode == 0xA2 || instr.opcode == 0xA3 );

			std::size_t addr_size = 8;

			if ( instr.is_32 )
			{
				addr_size = instr.has_address_size ? 2 : 4;
			}
			else if ( instr.has_address_size )
			{
				addr_size = 4;
			}

			if ( offset + addr_size > max_length )
			{
				return false;
			}

			std::uint64_t absolute = 0;
			std::memcpy ( &absolute, &bytes[ offset ], addr_size );
			offset += addr_size;

			const auto op_size = is_byte ? operand_size::byte
				: ( instr.is_32
					? ( instr.has_operand_size ? operand_size::word : operand_size::dword )
					: ( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) ) );

			operand mem_operand;
			mem_operand.type = operand_type::mem;
			mem_operand.mem = memory_operand ( );
			mem_operand.mem.has_absolute = true;
			mem_operand.mem.absolute = absolute;
			mem_operand.size = op_size;

			operand acc;
			acc.type = operand_type::reg;
			acc.reg = 0;
			acc.size = op_size;

			instr.type = instruction_type::mov;
			instr.operands[ 0 ] = is_store ? mem_operand : acc;
			instr.operands[ 1 ] = is_store ? acc : mem_operand;
			instr.operand_count = 2;
			instr.length = static_cast< std::uint8_t > ( offset );
			return true;
		}

		case 0xA4: case 0xA5: case 0xA6: case 0xA7:
		case 0xAA: case 0xAB: case 0xAC: case 0xAD:
		case 0xAE: case 0xAF:
		{
			const bool is_byte = ( instr.opcode == 0xA4 || instr.opcode == 0xA6 || instr.opcode == 0xAA ||
				instr.opcode == 0xAC || instr.opcode == 0xAE );

			if ( instr.opcode == 0xA4 || instr.opcode == 0xA5 ) instr.type = instruction_type::str_movs;
			else if ( instr.opcode == 0xA6 || instr.opcode == 0xA7 ) instr.type = instruction_type::str_cmps;
			else if ( instr.opcode == 0xAA || instr.opcode == 0xAB ) instr.type = instruction_type::str_stos;
			else if ( instr.opcode == 0xAC || instr.opcode == 0xAD ) instr.type = instruction_type::str_lods;
			else instr.type = instruction_type::str_scas;

			instr.operands[ 0 ].type = operand_type::reg;
			instr.operands[ 0 ].size = is_byte ? operand_size::byte :
				( instr.rex_w ? operand_size::qword : ( instr.has_operand_size ? operand_size::word : operand_size::dword ) );

			instr.operand_count = 1;
			instr.length = static_cast< std::uint8_t >( offset );
			return true;
		}

		case 0xC2:
		case 0xC3:
		{
			return this->decode_ret ( bytes, offset, instr );
		}

		case 0x70: case 0x71: case 0x72: case 0x73:
		case 0x74: case 0x75: case 0x76: case 0x77:
		case 0x78: case 0x79: case 0x7A: case 0x7B:
		case 0x7C: case 0x7D: case 0x7E: case 0x7F:
		{
			return this->decode_jcc ( bytes, offset, instr );
		}

		case 0xE8:
		{
			return this->decode_call ( bytes, offset, max_length, instr );
		}

		case 0xE9:
		case 0xEB:
		{
			return this->decode_jmp ( bytes, offset, max_length, instr );
		}

		case 0xFF:
		{
			if ( offset >= max_length )
			{
				return false;
			}

			const auto modrm = bytes[ offset ];
			const auto reg_field = ( modrm >> 3 ) & 0x07;

			if ( reg_field == 0 || reg_field == 1 )
			{
				return this->decode_arithmetic ( bytes, offset, max_length, instr );
			}

			else if ( reg_field == 2 )
			{
				return this->decode_call ( bytes, offset, max_length, instr );
			}

			else if ( reg_field == 4 )
			{
				return this->decode_jmp ( bytes, offset, max_length, instr );
			}

			else if ( reg_field == 6 )
			{
				operand rm_operand;
				if ( !this->parse_modrm ( bytes, offset, max_length, instr, rm_operand ) )
				{
					return false;
				}

				instr.type = instruction_type::push;
				instr.operands[ 0 ] = rm_operand;
				instr.operands[ 0 ].size = this->stack_operand_size ( instr );
				instr.stack_size = static_cast< std::uint8_t > ( this->stack_operand_size ( instr ) );
				instr.operand_count = 1;
				instr.length = static_cast< std::uint8_t >( offset );
				return true;
			}
			else
			{
				return false;
			}
		}

		default:
		{
			instr.length = static_cast< std::uint8_t >( offset );
			return false;
		}
	}
}