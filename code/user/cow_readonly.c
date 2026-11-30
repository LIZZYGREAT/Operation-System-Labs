#include <error.h>
#include <stdio.h>
#include <ulib.h>

//2412700: _start resides in the executable LOAD segment.
extern void _start(void);

int main(void)
{
    uintptr_t text = (uintptr_t)_start;
    unsigned char original = *(const volatile unsigned char *)text;
    int pid = fork(), status = 0;
    assert(pid >= 0);
    if (pid == 0)
    {
        asm volatile("sb zero, 0(%0)" : : "r"(text) : "memory");
        exit(99);
    }
    assert(waitpid(pid, &status) == 0 && status == -E_KILLED);
    assert(*(const volatile unsigned char *)text == original);
    cprintf("cow readonly pass.\n");
    return 0;
}
