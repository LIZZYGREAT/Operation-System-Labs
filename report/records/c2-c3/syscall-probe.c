#include <defs.h>
#include <error.h>
#include <stdio.h>
#include <syscall.h>
#include <ulib.h>
#include <unistd.h>

// This header is generated from the built hello ELF in the temporary test tree.
static const unsigned char target_image[] = {
#include "c2_probe_elf.h"
};

static intptr_t
raw_syscall(uintptr_t number)
{
    register uintptr_t a0 asm("a0") = number;
    asm volatile("ecall" : "+r"(a0) : : "memory");
    return (intptr_t)a0;
}

int
main(void)
{
    assert(raw_syscall(SYS_clone) == -E_INVAL);
    assert(raw_syscall(32) == -E_INVAL);
    assert(raw_syscall((1ULL << 32) + SYS_getpid) == -E_INVAL);
    assert(raw_syscall((uintptr_t)-1) == -E_INVAL);
    assert(raw_syscall(SYS_getpid) == getpid());
    assert(kill(0) == -E_INVAL && kill(1) == -E_INVAL);
    assert(sys_exec(NULL, 1, target_image, sizeof(target_image)) == -E_INVAL);
    assert(exec("invalid", NULL, sizeof(target_image)) == -E_INVAL);

    // The lowest page of the 1 MiB user stack VMA is a guard page.
    const char *guard_edge = (const char *)0x7ff00fff;
    assert(sys_exec(guard_edge, 2, target_image, sizeof(target_image)) == -E_INVAL);
    assert(sys_exec("invalid", 7, (const unsigned char *)guard_edge, 2) == -E_INVAL);
    assert(sys_console_write(NULL, 0) == 0);
    assert(sys_console_write(NULL, 1) == -E_INVAL);
    assert(sys_console_write(guard_edge, 2) == -E_INVAL);
    assert(sys_console_write("x", CONSOLE_WRITE_MAX + 1) == -E_INVAL);
    assert(sys_putc('[') == 0);
    assert(sys_console_write("console batch", 13) == 13);
    assert(cputs("]") == 2);
    assert(cprintf("long:%0*d:end\n", CONSOLE_WRITE_MAX + 1, 1) ==
           10 + CONSOLE_WRITE_MAX + 1);

    int child = fork(), status;
    assert(child >= 0);
    if (child == 0) {
        for (;;) {
            yield();
        }
    }
    assert(kill(child) == 0);
    assert(kill(child) == -E_KILLED);
    assert(waitpid(child, &status) == 0 && status == -E_KILLED);
    assert(kill(child) == -E_INVAL);
    cprintf("c2 syscall and kill checks pass.\n");

    int result = exec("hello", target_image, sizeof(target_image));
    panic("exec returned %d", result);
}
