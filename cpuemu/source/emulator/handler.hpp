#pragma once
#include <Windows.h>
#include <cstdio>
#include <array>
#include <cstring>
#include <functional>
#include <unordered_map>
#include "types.hpp"

using memory_read_fn = std::function< bool ( std::uint64_t address, void* buffer, std::size_t size ) >;
using memory_write_fn = std::function< bool ( std::uint64_t address, const void* buffer, std::size_t size ) >;
using memory_read_raw_fn = bool ( * )( void* user, std::uint64_t address, void* buffer, std::size_t size );
using memory_write_raw_fn = bool ( * )( void* user, std::uint64_t address, const void* buffer, std::size_t size );

class memory_handler
{
public:
	memory_handler ( memory_read_fn read_callback, memory_write_fn write_callback );
	memory_handler ( memory_read_raw_fn read_callback, memory_write_raw_fn write_callback, void* user );
	~memory_handler ( ) = default;

	auto set_flat_memory ( const std::uint8_t* read_data, std::uint8_t* write_data, std::uint64_t base, std::size_t size ) -> void;
	auto clear_flat_memory ( ) -> void;

	auto read ( std::uint64_t address, void* buffer, std::size_t size ) const -> bool;

	template< typename T >
	auto read ( std::uint64_t address ) const -> T;

	auto write ( std::uint64_t address, const void* buffer, std::size_t size ) const -> bool;

	template< typename T >
	auto write ( std::uint64_t address, const T& value ) const -> bool;

	auto get_last_fault_address ( ) const -> std::uint64_t;
	auto get_last_fault_was_write ( ) const -> bool;
	auto has_last_fault ( ) const -> bool;
	auto clear_fault ( ) const -> void;

private:
	memory_read_fn m_read;
	memory_write_fn m_write;
	memory_read_raw_fn m_read_raw = nullptr;
	memory_write_raw_fn m_write_raw = nullptr;
	void* m_user = nullptr;
	const std::uint8_t* m_flat_read = nullptr;
	std::uint8_t* m_flat_write = nullptr;
	std::uint64_t m_flat_base = 0;
	std::size_t m_flat_size = 0;
	bool m_flat_active = false;

	mutable std::uint64_t m_last_fault_address = 0;
	mutable bool m_last_fault_was_write = false;
	mutable bool m_last_fault_valid = false;
};

inline memory_handler::memory_handler ( memory_read_fn read_callback, memory_write_fn write_callback )
	: m_read ( read_callback ), m_write ( write_callback )
{ }

inline memory_handler::memory_handler ( memory_read_raw_fn read_callback, memory_write_raw_fn write_callback, void* user )
	: m_read_raw ( read_callback ), m_write_raw ( write_callback ), m_user ( user )
{ }

inline auto memory_handler::set_flat_memory ( const std::uint8_t* read_data, std::uint8_t* write_data, std::uint64_t base, std::size_t size ) -> void
{
	this->m_flat_read = read_data;
	this->m_flat_write = write_data;
	this->m_flat_base = base;
	this->m_flat_size = size;
	this->m_flat_active = true;
}

inline auto memory_handler::clear_flat_memory ( ) -> void
{
	this->m_flat_read = nullptr;
	this->m_flat_write = nullptr;
	this->m_flat_base = 0;
	this->m_flat_size = 0;
	this->m_flat_active = false;
}

inline auto memory_handler::read ( std::uint64_t address, void* buffer, std::size_t size ) const -> bool
{
	bool ok = false;

	if ( this->m_flat_active )
	{
		if ( buffer != nullptr && size != 0 && this->m_flat_read != nullptr &&
			address >= this->m_flat_base &&
			( address - this->m_flat_base ) <= this->m_flat_size &&
			size <= this->m_flat_size - ( address - this->m_flat_base ) )
		{
			std::memcpy ( buffer, this->m_flat_read + ( address - this->m_flat_base ), size );
			ok = true;
		}
	}
	else if ( this->m_read_raw != nullptr )
	{
		ok = this->m_read_raw ( this->m_user, address, buffer, size );
	}
	else
	{
		ok = static_cast< bool > ( this->m_read ) && this->m_read ( address, buffer, size );
	}

	if ( !ok )
	{
		this->m_last_fault_address = address;
		this->m_last_fault_was_write = false;
		this->m_last_fault_valid = true;
		return false;
	}

	return true;
}

template< typename T >
inline auto memory_handler::read ( std::uint64_t address ) const -> T
{
	T value{ };
	this->read ( address, &value, sizeof ( T ) );
	return value;
}

inline auto memory_handler::write ( std::uint64_t address, const void* buffer, std::size_t size ) const -> bool
{
	bool ok = false;

	if ( this->m_flat_active )
	{
		if ( buffer != nullptr && size != 0 && this->m_flat_write != nullptr &&
			address >= this->m_flat_base &&
			( address - this->m_flat_base ) <= this->m_flat_size &&
			size <= this->m_flat_size - ( address - this->m_flat_base ) )
		{
			std::memcpy ( this->m_flat_write + ( address - this->m_flat_base ), buffer, size );
			ok = true;
		}
	}
	else if ( this->m_write_raw != nullptr )
	{
		ok = this->m_write_raw ( this->m_user, address, buffer, size );
	}
	else
	{
		ok = static_cast< bool > ( this->m_write ) && this->m_write ( address, buffer, size );
	}

	if ( !ok )
	{
		this->m_last_fault_address = address;
		this->m_last_fault_was_write = true;
		this->m_last_fault_valid = true;
		return false;
	}

	return true;
}

inline auto memory_handler::get_last_fault_address ( ) const -> std::uint64_t
{
	return this->m_last_fault_address;
}

inline auto memory_handler::get_last_fault_was_write ( ) const -> bool
{
	return this->m_last_fault_was_write;
}

inline auto memory_handler::has_last_fault ( ) const -> bool
{
	return this->m_last_fault_valid;
}

inline auto memory_handler::clear_fault ( ) const -> void
{
	this->m_last_fault_address = 0;
	this->m_last_fault_was_write = false;
	this->m_last_fault_valid = false;
}

template< typename T >
inline auto memory_handler::write ( std::uint64_t address, const T& value ) const -> bool
{
	return this->write ( address, &value, sizeof ( T ) );
}