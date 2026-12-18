/*
 * Host-side unit test for code/kern/schedule/default_sched_cfs.c.
 *
 * Compiles the real simplified CFS scheduler source against the same minimal
 * stub headers used by test_stride_unit.c.
 */
#include <defs.h>
#include <list.h>
#include <skew_heap.h>
#include <sched.h>
#include <proc.h>
#include <default_sched_cfs.h>
#include <assert.h>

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
init_proc(struct proc_struct *proc, int pid, uint32_t priority, uint32_t vruntime)
{
    proc->rq = NULL;
    list_init(&proc->run_link);
    proc->time_slice = 0;
    proc->pid = pid;
    proc->need_resched = 0;
    skew_heap_init(&proc->lab6_run_pool);
    proc->lab6_stride = vruntime;
    proc->lab6_priority = priority;
}

static void
test_interface_and_lifecycle(void)
{
    struct sched_class *sc = &cfs_sched_class;
    assert(streq(sc->name, "cfs_scheduler"));
    assert(sc->init && sc->enqueue && sc->dequeue && sc->pick_next && sc->proc_tick);

    struct run_queue rq;
    rq.lab6_run_pool = (skew_heap_entry_t *)1;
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

    /* CFS picks the minimum vruntime without charging at pick time. */
    struct proc_struct *next = sc->pick_next(&rq);
    assert(next == &p1);
    assert(p1.lab6_stride == 0);
    next = sc->pick_next(&rq);
    assert(next == &p1);
    assert(p1.lab6_stride == 0);
    assert(p2.lab6_stride == 100);

    sc->dequeue(&rq, &p1);
    assert(rq.proc_num == 1);
    assert(p1.rq == NULL);
    assert(p1.lab6_run_pool.parent == NULL &&
           p1.lab6_run_pool.left == NULL &&
           p1.lab6_run_pool.right == NULL);

    next = sc->pick_next(&rq);
    assert(next == &p2);

    sc->dequeue(&rq, &p2);
    assert(rq.proc_num == 0);
    assert(rq.lab6_run_pool == NULL);
    assert(p2.rq == NULL);

    assert(sc->pick_next(&rq) == NULL);
}

static void
test_tick_accounting_and_time_slice(void)
{
    struct run_queue rq;
    struct proc_struct p1, p2, p0;
    uint32_t charge1, charge2;

    cfs_sched_class.init(&rq);

    init_proc(&p1, 1, 1, 0);
    init_proc(&p2, 2, 2, 0);
    init_proc(&p0, 3, 0, 0);

    /* Priority zero is normalized to weight 1 on enqueue. */
    cfs_sched_class.enqueue(&rq, &p0);
    assert(p0.lab6_priority == 1);
    cfs_sched_class.dequeue(&rq, &p0);

    cfs_sched_class.enqueue(&rq, &p1);
    cfs_sched_class.enqueue(&rq, &p2);
    assert(p1.time_slice == MAX_TIME_SLICE && p2.time_slice == MAX_TIME_SLICE);

    p1.need_resched = 0;
    p2.need_resched = 0;
    cfs_sched_class.proc_tick(&rq, &p1);
    cfs_sched_class.proc_tick(&rq, &p2);
    charge1 = p1.lab6_stride;
    charge2 = p2.lab6_stride;
    assert(charge1 > 0 && charge2 > 0);
    assert(charge2 * 2 == charge1); /* weight 2 accrues half the vruntime */
    assert(p1.time_slice == MAX_TIME_SLICE - 1 && !p1.need_resched);
    assert(p2.time_slice == MAX_TIME_SLICE - 1 && !p2.need_resched);

    cfs_sched_class.dequeue(&rq, &p1);
    cfs_sched_class.dequeue(&rq, &p2);

    /* Exhaust the whole slice: need_resched must be raised at zero. */
    init_proc(&p0, 3, 1, 0);
    cfs_sched_class.enqueue(&rq, &p0);
    int i;
    for (i = 0; i < MAX_TIME_SLICE; i++)
    {
        cfs_sched_class.proc_tick(&rq, &p0);
    }
    assert(p0.time_slice == 0);
    assert(p0.need_resched == 1);
    uint32_t total = p0.lab6_stride;
    assert(total == charge1 * (uint32_t)MAX_TIME_SLICE);

    /* Invalid remaining slice is reset on enqueue; valid slice preserved. */
    p0.time_slice = 2;
    cfs_sched_class.dequeue(&rq, &p0);
    cfs_sched_class.enqueue(&rq, &p0);
    assert(p0.time_slice == 2);
    cfs_sched_class.dequeue(&rq, &p0);
    p0.time_slice = MAX_TIME_SLICE + 1;
    cfs_sched_class.enqueue(&rq, &p0);
    assert(p0.time_slice == MAX_TIME_SLICE);
    cfs_sched_class.dequeue(&rq, &p0);
}

static void
test_wrap_ordering_and_accounting(void)
{
    struct run_queue rq;
    struct proc_struct p1, p2;

    /* 0xFFFFFF00 is 256 behind 0x00000100 in modular order. */
    cfs_sched_class.init(&rq);
    init_proc(&p1, 1, 1, 0);
    init_proc(&p2, 2, 1, 0);
    cfs_sched_class.enqueue(&rq, &p1);
    p1.lab6_stride = 0xFFFFFF00u;
    p2.lab6_stride = 0x00000100u;
    cfs_sched_class.enqueue(&rq, &p2);
    assert(cfs_sched_class.pick_next(&rq) == &p1);

    /* 0xFFFFFF00 is before 0x00000000 in modular order. */
    cfs_sched_class.dequeue(&rq, &p1);
    cfs_sched_class.dequeue(&rq, &p2);
    cfs_sched_class.init(&rq);
    init_proc(&p1, 1, 1, 0);
    init_proc(&p2, 2, 1, 0);
    cfs_sched_class.enqueue(&rq, &p1);
    p1.lab6_stride = 0x00000000u;
    p2.lab6_stride = 0xFFFFFF00u;
    cfs_sched_class.enqueue(&rq, &p2);
    assert(cfs_sched_class.pick_next(&rq) == &p2);
    cfs_sched_class.dequeue(&rq, &p1);
    cfs_sched_class.dequeue(&rq, &p2);

    /* Tick charge uses unsigned wrap as well. */
    uint32_t delta;
    init_proc(&p1, 1, 1, 0);
    cfs_sched_class.proc_tick(&rq, &p1);
    delta = p1.lab6_stride;
    p1.lab6_stride = 0xFFFFFF00u;
    cfs_sched_class.proc_tick(&rq, &p1);
    assert(p1.lab6_stride == (uint32_t)(0xFFFFFF00u + delta));
}

static void
test_proportional_picks(void)
{
    enum { NR_PROC = 5, ROUNDS = 15000 };
    struct run_queue rq;
    struct proc_struct procs[NR_PROC];
    int picked[NR_PROC];
    int i, t;

    cfs_sched_class.init(&rq);
    for (i = 0; i < NR_PROC; i++)
    {
        picked[i] = 0;
        init_proc(&procs[i], i + 1, i + 1, 0);
        cfs_sched_class.enqueue(&rq, &procs[i]);
    }
    assert(rq.proc_num == NR_PROC);

    for (i = 0; i < ROUNDS; i++)
    {
        struct proc_struct *proc = cfs_sched_class.pick_next(&rq);
        assert(proc != NULL);
        picked[proc->pid - 1]++;
        cfs_sched_class.dequeue(&rq, proc);

        proc->need_resched = 0;
        for (t = 0; t < MAX_TIME_SLICE; t++)
        {
            cfs_sched_class.proc_tick(&rq, proc);
        }
        assert(proc->time_slice == 0 && proc->need_resched == 1);

        cfs_sched_class.enqueue(&rq, proc);
        assert(rq.proc_num == NR_PROC);
    }

    for (i = 0; i < NR_PROC; i++)
    {
        int expected = ROUNDS * (i + 1) / 15;
        int diff = picked[i] - expected;
        if (diff < 0)
        {
            diff = -diff;
        }
        printf("weight %d: picked %d (expected ~%d)\n", i + 1, picked[i], expected);
        assert(diff <= 50);
    }
}

int
main(void)
{
    test_interface_and_lifecycle();
    test_tick_accounting_and_time_slice();
    test_wrap_ordering_and_accounting();
    test_proportional_picks();
    printf("[Test CFS host unit] PASS\n");
    return 0;
}
