#include <error.h>
#include <stdio.h>
#include <ulib.h>

//2412700: Keep the wait destination on a page separate from the active stack.
static int status __attribute__((aligned(4096))) = -123;

int main(void)
{
    int peer = fork();
    assert(peer >= 0);
    if (peer == 0)
    {
        const volatile int *observed = &status;
        for (;;)
        {
            // A distinct exit code makes an isolation failure visible to the parent.
            if (*observed != -123)
            {
                exit(99);
            }
            yield();
        }
    }

    int child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        exit(37);
    }

    assert(waitpid(child, &status) == 0 && status == 37);
    yield();
    assert(kill(peer) == 0);
    assert(waitpid(peer, &status) == 0 && status == -E_KILLED);
    cprintf("cow wait pass.\n");
    return 0;
}
