#include <ulib.h>
#include <stdio.h>

//lab6 challenge1 benchmark 2413318
// Fixed work, independent of elapsed wall time and the selected scheduler.
static int
spawn(unsigned int units, unsigned int yield_every)
{
    int pid = fork_with_hint(units);
    assert(pid >= 0);
    if (pid == 0)
    {
        volatile unsigned int value = 1;
        for (unsigned int i = 1; i <= units; i++)
        {
            for (unsigned int j = 0; j < 2000000; j++)
                value = value * 1664525u + 1013904223u;
            if (yield_every && i < units && i % yield_every == 0)
                yield();
        }
        exit(0);
    }
    return pid;
}

static void
reap(int pid)
{
    int status = -1;
    assert(waitpid(pid, &status) == 0 && status == 0);
}

static void
batch(const char *name, const unsigned int units[], int interactive)
{
    int pids[5];
    cprintf("BEGIN %s\n", name);
    for (int i = 0; i < 5; i++)
        pids[i] = spawn(units[i], interactive && i >= 2 ? 1 : 0);
    for (int i = 0; i < 5; i++)
        reap(pids[i]);
    cprintf("END %s\n", name);
}

int
main(void)
{
    batch("equal", (unsigned int[]){24, 24, 24, 24, 24}, 0);
    batch("mixed", (unsigned int[]){60, 16, 4, 12, 8}, 0);
    batch("interactive", (unsigned int[]){40, 40, 10, 10, 10}, 1);

    // Completion-driven arrivals: each pair releases the following pair.
    cprintf("BEGIN stream\n");
    // Give the short-lived producer a hint too, or SJF defers all later waves.
    int producer = fork_with_hint(1);
    assert(producer >= 0);
    if (producer == 0)
    {
        int long_pid = spawn(120, 8);
        for (int wave = 0; wave < 4; wave++)
        {
            int a = spawn(4, 0);
            int b = spawn(4, 0);
            reap(a);
            reap(b);
        }
        reap(long_pid);
        exit(0);
    }
    reap(producer);
    cprintf("END stream\n");
    return 0;
}
