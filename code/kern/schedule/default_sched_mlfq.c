#include <default_sched.h>
#include <proc.h>
#include <assert.h>

//lab6 challenge1 MLFQ 2413318
static const int quantum[MLFQ_LEVELS] = {2, 4, 8};

static void
mlfq_init(struct run_queue *rq)
{
    for (unsigned int i = 0; i < MLFQ_LEVELS; i++)
        list_init(&rq->mlfq[i]);
    rq->proc_num = rq->mlfq_ticks = 0;
}

static void
mlfq_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    unsigned int level = proc->mlfq_level;
    assert(level < MLFQ_LEVELS && proc->rq == NULL && list_empty(&proc->run_link));
    // Yielding or sleeping does not buy a fresh quantum.
    if (proc->time_slice <= 0 || proc->time_slice > quantum[level])
        proc->time_slice = quantum[level];
    list_add_before(&rq->mlfq[level], &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
mlfq_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && !list_empty(&proc->run_link) && rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
mlfq_pick_next(struct run_queue *rq)
{
    for (unsigned int i = 0; i < MLFQ_LEVELS; i++)
        if (!list_empty(&rq->mlfq[i]))
            return le2proc(list_next(&rq->mlfq[i]), run_link);
    return NULL;
}

static void
mlfq_boost(struct run_queue *rq)
{
    // Visit the top queue first so moved entries are never visited twice.
    for (unsigned int i = 0; i < MLFQ_LEVELS; i++)
    {
        list_entry_t *head = &rq->mlfq[i], *next;
        for (list_entry_t *entry = list_next(head); entry != head; entry = next)
        {
            next = list_next(entry);
            struct proc_struct *p = le2proc(entry, run_link);
            p->mlfq_level = 0;
            p->time_slice = quantum[0];
            if (i != 0)
            {
                list_del(entry);
                list_add_before(&rq->mlfq[0], entry);
            }
        }
    }
}

static void
mlfq_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (++rq->mlfq_ticks == MLFQ_BOOST_TICKS)
    {
        rq->mlfq_ticks = 0;
        mlfq_boost(rq);
        proc->mlfq_level = 0;
        proc->time_slice = quantum[0];
        proc->need_resched = 1;
        return;
    }
    if (proc->time_slice > 0)
        proc->time_slice--;
    if (proc->time_slice == 0)
    {
        if (proc->mlfq_level + 1 < MLFQ_LEVELS)
            proc->mlfq_level++;
        proc->need_resched = 1;
        return;
    }
    struct proc_struct *next = mlfq_pick_next(rq);
    if (next && next->mlfq_level < proc->mlfq_level)
        proc->need_resched = 1;
}

struct sched_class mlfq_sched_class = {
    .name = "mlfq_scheduler",
    .init = mlfq_init,
    .enqueue = mlfq_enqueue,
    .dequeue = mlfq_dequeue,
    .pick_next = mlfq_pick_next,
    .proc_tick = mlfq_proc_tick,
};
