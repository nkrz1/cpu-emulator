#include "x64emu.h"
#include <cstdio>

int main()
{
	unsigned char code[] = {
		0x48, 0xC7, 0xC0, 0x0A, 0x00, 0x00, 0x00,
		0x48, 0x83, 0xC0, 0x20,
		0xC3
	};

	auto result = x64emu::run_code(code, sizeof(code));

	std::printf("C++ example: ok=%d rip=0x%llx rax=0x%llx\n",
		result.ok ? 1 : 0,
		static_cast<unsigned long long>(result.rip),
		static_cast<unsigned long long>(result.rax));

	return (result.ok && result.rax == 42) ? 0 : 1;
}
