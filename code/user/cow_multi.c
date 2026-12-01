#include <stdio.h>
#include <ulib.h>

//2412700
static volatile int value = 17;

int main(void)
{
    int child = fork(), status = 0;
    assert(child >= 0);
    if (child == 0)
    {
        int grandchild = fork();
        assert(grandchild >= 0);
        if (grandchild == 0)
        {
            assert(value == 17);
            value = 31;
            assert(value == 31);
            exit(3);
        }
        value = 23;
        assert(waitpid(grandchild, &status) == 0 && status == 3);
        assert(value == 23);
        exit(2);
    }

    assert(waitpid(child, &status) == 0 && status == 2);
    assert(value == 17);
    value = 47;
    for (int i = 0; i < 16; i++)
    {
        child = fork();
        assert(child >= 0);
        if (child == 0)
        {
            assert(value == 47);
            if (i % 2 == 0)
            {
                value = i;
                assert(value == i);
            }
            exit(i);
        }
        assert(waitpid(child, &status) == 0 && status == i);
        assert(value == 47);
    }
    cprintf("cow multi and reclaim pass.\n");
    return 0;
}
