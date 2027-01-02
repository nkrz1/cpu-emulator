#define CPUEMU_USE_DLL
#include "cpuemu.h"
#include <stdio.h>
#include <string.h>

int main(void)
{
    const unsigned char code[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
    cpuemu_run_result r;
    const char* version = cpuemu_version();

    if (version == NULL || strncmp(version, "1.", 2) != 0)
    {
        printf("unexpected version\n");
        return 1;
    }

    r = cpuemu_run_code(code, sizeof(code), 0, 100, 0, 0, 0, 0);
    if (r.ok != 1 || r.rax != 42 || r.executed != 2)
    {
        printf("run_code failed: ok=%d rax=%llu executed=%llu\n",
            r.ok, (unsigned long long)r.rax, (unsigned long long)r.executed);
        return 1;
    }

    printf("dll ok: version=%s rax=%llu executed=%llu\n",
        version, (unsigned long long)r.rax, (unsigned long long)r.executed);
    return 0;
}
