#include <stdio.h>
#include <ulib.h>

//2412700
static volatile unsigned char data[2 * 4096] __attribute__((aligned(4096)));

int main(void)
{
    volatile int stack_value = 20;
    data[4095] = 11;
    data[4096] = 12;
    int parent = getpid();
    int pid = fork();
    assert(pid >= 0);
    if (pid == 0)
    {
        assert(getpid() != parent);
        assert(data[4095] == 11 && data[4096] == 12 && stack_value == 20);
        data[4095] = 31;
        data[4096] = 32;
        stack_value = 30;
        assert(data[4095] == 31 && data[4096] == 32 && stack_value == 30);
        exit(37);
    }

    assert(pid != parent && getpid() == parent);
    assert(data[4095] == 11 && data[4096] == 12 && stack_value == 20);
    data[4095] = 41;
    stack_value = 40;
    int code = 0;
    assert(waitpid(pid, &code) == 0 && code == 37);
    assert(data[4095] == 41 && data[4096] == 12 && stack_value == 40);
    assert(waitpid(pid, &code) != 0);
    cprintf("fork isolation pass.\n");
    return 0;
}
