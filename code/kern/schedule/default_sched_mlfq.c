#include <default_sched.h>
#include <proc.h>
#include <assert.h>

//lab6 challenge1 MLFQ 2413318
static const int quantum[MLFQ_LEVELS] = {2, 4, 8};  //3级Level每级有不同长度的时间片，优先级越高，时间片越短。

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
            return le2proc(list_next(&rq->mlfq[i]), run_link); //从最高优先级往下找到第一个对象
    return NULL;
}

//如果不断有新的进程进入最高优先级队列，那么低优先级进程可能长时间无法获得 CPU，来解决饥饿问题。
//每隔 50 个非空闲 CPU tick 就执行一次优先级提升
static void
mlfq_boost(struct run_queue *rq)  //周期性提升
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
                list_del(entry); //如果不是在最顶层则删除在原队列的对象
                list_add_before(&rq->mlfq[0], entry);//加入到最顶层
            }
        }
    }
}

static void
mlfq_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (++rq->mlfq_ticks == MLFQ_BOOST_TICKS)  //每次都会执行ticks++ (一定会执行++)，而且这个mlfq-ticks不属于某一个proc，而是归rq这个对象的，所以
    //它类似于一个全局的记录ticks的，只有当等于MLFQ_BOOST_TICKS时，才发生重置。
    {
        rq->mlfq_ticks = 0;  //先归0
        mlfq_boost(rq);
        proc->mlfq_level = 0;  //因为当前proc已经被摘除了，所以还需要单独对当前的proc进行boost，由于当前的proc大概率依然会是RUNNABLE
        //所以后续schedule()还是会调用endeque函数加入当前的proc
        proc->time_slice = quantum[0];
        proc->need_resched = 1;
        return;
    }
    if (proc->time_slice > 0)
        proc->time_slice--;
    if (proc->time_slice == 0)
    {
        if (proc->mlfq_level + 1 < MLFQ_LEVELS)  //时间片耗尽进行升阶
            proc->mlfq_level++;
        proc->need_resched = 1;
        return;
    }
    //与其他类型的proc_tick不一样，其他的不会进行主动让出，而对于mlfq的实现时，当存在更高优先级的就会进行切换
    struct proc_struct *next = mlfq_pick_next(rq);
    if (next && next->mlfq_level < proc->mlfq_level)  //存在比当前优先级更高的，那么当前就中断，去执行优先级更高的进程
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
