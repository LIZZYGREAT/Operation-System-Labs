#include <default_sched.h>
#include <proc.h>
#include <assert.h>

static void
prepare(struct proc_struct *p, uint32_t hint)
{
    *p = (struct proc_struct){.sjf_hint = hint};
    list_init(&p->run_link);
}

static void
take(struct sched_class *sc, struct run_queue *rq, struct proc_struct *p)
{
    unsigned int count = rq->proc_num;
    assert(sc->pick_next(rq) == p && p->rq == rq);
    sc->dequeue(rq, p);
    assert(!p->rq && list_empty(&p->run_link) && rq->proc_num == count - 1);
}

static void
test_batch(struct sched_class *sc, const int order[])
{
    struct run_queue rq;
    struct proc_struct jobs[6];
    const uint32_t hints[] = {0, 9, 2, 2, 0, 0xffffffffu};
    sc->init(&rq);
    assert(!sc->pick_next(&rq) && !rq.proc_num);
    for (int i = 0; i < 6; i++)
    {
        prepare(&jobs[i], hints[i]);
        sc->enqueue(&rq, &jobs[i]);
    }
    assert(rq.proc_num == 6);
    for (int i = 0; i < 6; i++)
        take(sc, &rq, &jobs[order[i]]);
    assert(!sc->pick_next(&rq) && !rq.proc_num);
    for (int i = 0; i < 100; i++)
    {
        sc->enqueue(&rq, &jobs[2]);
        sc->enqueue(&rq, &jobs[3]);
        take(sc, &rq, &jobs[2]);
        for (int tick = 0; tick < 20; tick++)
            sc->proc_tick(&rq, &jobs[2]);
        assert(!jobs[2].need_resched);
        jobs[2].need_resched = 1;
        sc->proc_tick(&rq, &jobs[2]);
        assert(jobs[2].need_resched);
        jobs[2].need_resched = 0;
        sc->enqueue(&rq, &jobs[2]);
        take(sc, &rq, &jobs[3]);
        take(sc, &rq, &jobs[2]);
    }
    printf("%s: ordering, yield, non-preemption and lifecycle PASS\n", sc->name);
}

static void
test_mlfq(void)
{
    struct run_queue rq;
    struct proc_struct a, b;
    struct sched_class *sc = &mlfq_sched_class;
    sc->init(&rq);
    prepare(&a, 99);
    prepare(&b, 1);
    assert(!sc->pick_next(&rq) && !rq.proc_num);
    sc->enqueue(&rq, &a);
    sc->enqueue(&rq, &b);
    take(sc, &rq, &a);
    assert(a.time_slice == 2);
    sc->proc_tick(&rq, &a);
    sc->enqueue(&rq, &a);
    take(sc, &rq, &b);
    take(sc, &rq, &a);
    assert(a.time_slice == 1 && !a.need_resched);
    sc->proc_tick(&rq, &a);
    assert(a.need_resched && a.mlfq_level == 1);
    a.need_resched = 0;
    sc->enqueue(&rq, &a);
    take(sc, &rq, &a);
    assert(a.time_slice == 4);
    sc->enqueue(&rq, &b);
    sc->proc_tick(&rq, &a);
    assert(a.need_resched && a.time_slice == 3 && a.mlfq_level == 1);
    a.need_resched = 0;
    sc->enqueue(&rq, &a);
    take(sc, &rq, &b);
    take(sc, &rq, &a);
    for (int i = 0; i < 3; i++)
        sc->proc_tick(&rq, &a);
    assert(a.need_resched && a.mlfq_level == 2);
    a.need_resched = 0;
    sc->enqueue(&rq, &a);
    take(sc, &rq, &a);
    assert(a.time_slice == 8);
    for (int i = 0; i < 8; i++)
        sc->proc_tick(&rq, &a);
    assert(a.need_resched && a.mlfq_level == 2);
    sc->enqueue(&rq, &a);
    b.mlfq_level = 1;
    b.time_slice = 3;
    rq.mlfq_ticks = MLFQ_BOOST_TICKS - 1;
    sc->proc_tick(&rq, &b);
    assert(b.need_resched && b.mlfq_level == 0 && b.time_slice == 2);
    assert(!rq.mlfq_ticks && a.mlfq_level == 0 && a.time_slice == 2);
    sc->enqueue(&rq, &b);
    take(sc, &rq, &a);
    take(sc, &rq, &b);
    assert(!sc->pick_next(&rq) && !rq.proc_num);
    printf("mlfq_scheduler: RR, budget, demotion, preemption and boost PASS\n");
}

int
main(int argc, char **argv)
{
    if (argc == 3)
    {
        struct sched_class *sc = argv[1][0] == 'f' ? &fifo_sched_class :
                                 argv[1][0] == 's' ? &sjf_sched_class : &mlfq_sched_class;
        struct run_queue rq;
        struct proc_struct p;
        prepare(&p, 1);
        sc->init(&rq);
        if (argv[2][0] == 'd')
            sc->enqueue(&rq, &p);
        else
            sc->dequeue(&rq, &p);
        sc->enqueue(&rq, &p);
        return 0;
    }
    test_mlfq();
    test_batch(&fifo_sched_class, (int[]){0, 1, 2, 3, 4, 5});
    test_batch(&sjf_sched_class, (int[]){2, 3, 1, 5, 0, 4});
    return 0;
}
