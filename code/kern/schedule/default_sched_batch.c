#include <default_sched.h>
#include <proc.h>
#include <assert.h>

//lab6 challenge1 FIFO 2413318
static void
batch_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
}

static void
batch_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL && list_empty(&proc->run_link));
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
batch_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && !list_empty(&proc->run_link) && rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static void
batch_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // Non-preemptive. Preserve explicit yield and other reschedule requests.
}

static struct proc_struct *
fifo_pick_next(struct run_queue *rq)
{
    return list_empty(&rq->run_list) ? NULL : le2proc(list_next(&rq->run_list), run_link);
}

struct sched_class fifo_sched_class = {
    .name = "fifo_scheduler",
    .init = batch_init,
    .enqueue = batch_enqueue,
    .dequeue = batch_dequeue,
    .pick_next = fifo_pick_next,
    .proc_tick = batch_proc_tick,
};

//lab6 challenge1 SJF 2413318
static struct proc_struct *
sjf_pick_next(struct run_queue *rq)
{
    struct proc_struct *best = NULL;
    list_entry_t *head = &rq->run_list;
    for (list_entry_t *entry = list_next(head); entry != head; entry = list_next(entry))
    {
        struct proc_struct *p = le2proc(entry, run_link);
        // Keep arrival order for ties, including jobs with no estimate.
        if (best == NULL || (p->sjf_hint && (!best->sjf_hint || p->sjf_hint < best->sjf_hint)))
        {
            best = p;
        }
    }
    return best;
}

struct sched_class sjf_sched_class = {
    .name = "sjf_scheduler",
    .init = batch_init,
    .enqueue = batch_enqueue,
    .dequeue = batch_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = batch_proc_tick,
};
