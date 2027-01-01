#include "cpuemu.h"
#include <stdio.h>

int main(void)
{
	const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };

	cpuemu_run_result result = cpuemu_run_code(
		code, sizeof(code),
		0,
		100000,
		0,
		0,
		0,
		0x7FFF00000000ULL);

	printf("C example: ok=%d rip=0x%llx rax=0x%llx\n",
		result.ok,
		(unsigned long long)result.rip,
		(unsigned long long)result.rax);

	return (result.ok && result.rax == 42) ? 0 : 1;
}
