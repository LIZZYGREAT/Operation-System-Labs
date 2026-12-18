/*
 * Host-side unit test for code/kern/schedule/default_sched_stride.c.
 *
 * It compiles the real scheduler source against minimal stub headers (see
 * stubs/) and exercises the public stride_sched_class interface directly.
 */
#include <defs.h>
#include <list.h>
#include <skew_heap.h>
#include <sched.h>
#include <proc.h>
#include <default_sched.h>
#include <assert.h>

#define HOST_BIG_STRIDE 0x7FFFFFFFu

static int
streq(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

static void
init_proc(struct proc_struct *proc, int pid, uint32_t priority, uint32_t stride)
{
    proc->rq = NULL;
    list_init(&proc->run_link);
    proc->time_slice = 0;
    proc->pid = pid;
    proc->need_resched = 0;
    skew_heap_init(&proc->lab6_run_pool);
    proc->lab6_stride = stride;
    proc->lab6_priority = priority;
}

static void
test_interface_and_lifecycle(void)
{
    struct sched_class *sc = &stride_sched_class;
    assert(streq(sc->name, "stride_scheduler"));
    assert(sc->init && sc->enqueue && sc->dequeue && sc->pick_next && sc->proc_tick);

    struct run_queue rq;
    rq.lab6_run_pool = (skew_heap_entry_t *)1; /* dirty memory must be reset */
    rq.proc_num = 99;
    sc->init(&rq);
    assert(rq.lab6_run_pool == NULL);
    assert(rq.proc_num == 0);
    assert(rq.max_time_slice == MAX_TIME_SLICE);
    assert(sc->pick_next(&rq) == NULL);

    struct proc_struct p1, p2;
    init_proc(&p1, 101, 1, 0);
    init_proc(&p2, 102, 2, 100);

    sc->enqueue(&rq, &p1);
    assert(rq.proc_num == 1);
    assert(rq.lab6_run_pool == &p1.lab6_run_pool);
    assert(p1.rq == &rq);
    assert(p1.time_slice == MAX_TIME_SLICE);

    sc->enqueue(&rq, &p2);
    assert(rq.proc_num == 2);
    assert(p2.rq == &rq);
    assert(p2.time_slice == MAX_TIME_SLICE);

    struct proc_struct *next = sc->pick_next(&rq);
    assert(next == &p1);
    assert(p1.lab6_stride == HOST_BIG_STRIDE);

    /* Stride increment is not applied twice by pick_next's caller. */
    next = sc->pick_next(&rq);
    assert(next == &p1);
    assert(p1.lab6_stride == (uint32_t)(2u * HOST_BIG_STRIDE));

    sc->dequeue(&rq, &p1);
    assert(rq.proc_num == 1);
    assert(p1.rq == NULL);
    assert(p1.lab6_run_pool.parent == NULL &&
           p1.lab6_run_pool.left == NULL &&
           p1.lab6_run_pool.right == NULL);

    next = sc->pick_next(&rq);
    assert(next == &p2);
    assert(p2.lab6_stride == 100 + HOST_BIG_STRIDE / 2);

    sc->dequeue(&rq, &p2);
    assert(rq.proc_num == 0);
    assert(rq.lab6_run_pool == NULL);
    assert(p2.rq == NULL);
}

static void
test_priority_zero_and_time_slice(void)
{
    struct run_queue rq;
    stride_sched_class.init(&rq);

    struct proc_struct p;
    init_proc(&p, 1, 0, 0);
    p.time_slice = 3;
    stride_sched_class.enqueue(&rq, &p);
    assert(p.lab6_priority == 1);
    assert(p.time_slice == 3); /* valid remaining slice is preserved */

    p.time_slice = MAX_TIME_SLICE + 1;
    stride_sched_class.init(&rq);
    init_proc(&p, 1, 0, 0);
    stride_sched_class.enqueue(&rq, &p);
    assert(p.time_slice == MAX_TIME_SLICE);

    struct proc_struct *next = stride_sched_class.pick_next(&rq);
    assert(next == &p);
    assert(p.lab6_stride == HOST_BIG_STRIDE);

    p.time_slice = 2;
    p.need_resched = 0;
    stride_sched_class.proc_tick(&rq, &p);
    assert(p.time_slice == 1 && p.need_resched == 0);
    stride_sched_class.proc_tick(&rq, &p);
    assert(p.time_slice == 0 && p.need_resched == 1);
    stride_sched_class.proc_tick(&rq, &p);
    assert(p.time_slice == 0 && p.need_resched == 1);
}

/* Signed wrapped stride comparison must handle values across UINT32_MAX. */
static void
test_wrap_ordering(void)
{
    struct run_queue rq;
    struct proc_struct p1, p2;

    /* 0xFFFFFF00 is 256 behind 0x00000100 in modular order. */
    stride_sched_class.init(&rq);
    init_proc(&p1, 1, 1, 0);
    init_proc(&p2, 2, 1, 0x00000100u);
    stride_sched_class.enqueue(&rq, &p1);
    p1.lab6_stride = 0xFFFFFF00u;
    stride_sched_class.enqueue(&rq, &p2);
    assert(stride_sched_class.pick_next(&rq) == &p1);

    /* 0xFFFFFF00 is before 0x00000000 in modular order. */
    stride_sched_class.init(&rq);
    init_proc(&p1, 1, 1, 0);
    init_proc(&p2, 2, 1, 0);
    stride_sched_class.enqueue(&rq, &p1);
    p1.lab6_stride = 0x00000000u;
    p2.lab6_stride = 0xFFFFFF00u;
    stride_sched_class.enqueue(&rq, &p2);
    assert(stride_sched_class.pick_next(&rq) == &p2);
}

static void
test_wrap_update(void)
{
    struct run_queue rq;
    struct proc_struct p;

    stride_sched_class.init(&rq);
    init_proc(&p, 1, 1, 0);
    stride_sched_class.enqueue(&rq, &p);
    p.lab6_stride = 0xFFFFFF00u;
    assert(stride_sched_class.pick_next(&rq) == &p);
    assert(p.lab6_stride == (uint32_t)(0xFFFFFF00u + HOST_BIG_STRIDE));

    stride_sched_class.init(&rq);
    init_proc(&p, 1, 5, 0);
    stride_sched_class.enqueue(&rq, &p);
    p.lab6_stride = 0xFFFFFFF0u;
    assert(stride_sched_class.pick_next(&rq) == &p);
    assert(p.lab6_stride == (uint32_t)(0xFFFFFFF0u + HOST_BIG_STRIDE / 5));
}

/* Each pick grants one equal-size time slice; pick counts must follow priority. */
static void
test_proportional_picks(void)
{
    enum { NR_PROC = 5, ROUNDS = 15000 };
    struct run_queue rq;
    struct proc_struct procs[NR_PROC];
    int picked[NR_PROC];
    int i;

    stride_sched_class.init(&rq);
    for (i = 0; i < NR_PROC; i++)
    {
        picked[i] = 0;
        init_proc(&procs[i], i + 1, i + 1, 0);
        stride_sched_class.enqueue(&rq, &procs[i]);
    }
    assert(rq.proc_num == NR_PROC);

    for (i = 0; i < ROUNDS; i++)
    {
        struct proc_struct *proc = stride_sched_class.pick_next(&rq);
        assert(proc != NULL);
        picked[proc->pid - 1]++;
        stride_sched_class.dequeue(&rq, proc);
        stride_sched_class.enqueue(&rq, proc);
        assert(rq.proc_num == NR_PROC);
    }

    /* Priorities are 1..5, so expected picks are ROUNDS * priority / 15. */
    for (i = 0; i < NR_PROC; i++)
    {
        int expected = ROUNDS * (i + 1) / 15;
        int diff = picked[i] - expected;
        if (diff < 0)
        {
            diff = -diff;
        }
        printf("priority %d: picked %d (expected ~%d)\n", i + 1, picked[i], expected);
        assert(diff <= 30);
    }
}

int
main(void)
{
    test_interface_and_lifecycle();
    test_priority_zero_and_time_slice();
    test_wrap_ordering();
    test_wrap_update();
    test_proportional_picks();
    printf("[Test Stride host unit] PASS\n");
    return 0;
}
