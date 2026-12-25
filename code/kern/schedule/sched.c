#include <list.h>
#include <sync.h>
#include <proc.h>
#include <sched.h>
#include <stdio.h>
#include <assert.h>
#include <default_sched.h>

#ifdef SCHED_BENCH
#include <clock.h>
//lab6 challenge1 instrumentation 2413318
// The first workload is the equal-job fairness test. Count worker ticks only.
static unsigned int window_left = 25;
#endif

// the list of timer
static list_entry_t timer_list;

static struct sched_class *sched_class;

static struct run_queue *rq;

static inline void
sched_class_enqueue(struct proc_struct *proc) //外层封装即可
{
    if (proc != idleproc)
    {
#ifdef SCHED_BENCH
        if (proc->sjf_hint)
        {
            proc->bench.queued = ticks;
            if (!proc->runs)
                proc->bench.arrival = ticks;
        }
#endif
        sched_class->enqueue(rq, proc);
    }
}

static inline void
sched_class_dequeue(struct proc_struct *proc)
{
#ifdef SCHED_BENCH
    if (proc->sjf_hint)
    {
        unsigned int delay = ticks - proc->bench.queued;
        proc->bench.wait += delay;
        if (delay > proc->bench.max_wait)
            proc->bench.max_wait = delay;
        if (!proc->runs)
            proc->bench.first = ticks;
        if (proc != current)
            proc->bench.switches++;
    }
#endif
    sched_class->dequeue(rq, proc);
}

static inline struct proc_struct *
sched_class_pick_next(void)
{
    return sched_class->pick_next(rq);
}

void sched_class_proc_tick(struct proc_struct *proc)
{
    if (proc != idleproc)
    {
#ifdef SCHED_BENCH
        if (proc->sjf_hint)
        {
            proc->bench.cpu++;
            if (window_left)
            {
                window_left--;
                proc->bench.window++;
            }
        }
#endif
        sched_class->proc_tick(rq, proc);
    }
    else
    {
        proc->need_resched = 1;
    }
}

static struct run_queue __rq;

void sched_init(void)
{
    list_init(&timer_list);

//lab6 sched_class switch macro: 2412712
//lab6 challenge2 cfs switch macro: 2412700
//lab6 challenge1 scheduler integration 2413318
//通过宏定义实现多种调度方案，多态
#if defined(USE_FIFO_SCHED)
    sched_class = &fifo_sched_class;
#elif defined(USE_SJF_SCHED)
    sched_class = &sjf_sched_class;
#elif defined(USE_MLFQ_SCHED)
    sched_class = &mlfq_sched_class;
#elif defined(USE_CFS_SCHED)
    sched_class = &cfs_sched_class;
#elif defined(USE_STRIDE_SCHED)
    sched_class = &stride_sched_class;
#else
    sched_class = &default_sched_class;
#endif

    rq = &__rq;
    rq->max_time_slice = MAX_TIME_SLICE;
    sched_class->init(rq);

    cprintf("sched class: %s\n", sched_class->name);
}

void wakeup_proc(struct proc_struct *proc)
{
    assert(proc->state != PROC_ZOMBIE);
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        if (proc->state != PROC_RUNNABLE)
        {
            proc->state = PROC_RUNNABLE;
            proc->wait_state = 0;
            if (proc != current)  //这很重要，对于唤醒的进程要及时进行入队，否则就被丢掉了（）
            {
                sched_class_enqueue(proc);
            }
        }
        else
        {
            warn("wakeup runnable process.\n");
        }
    }
    local_intr_restore(intr_flag);
}

//lab6 schedule framework compat: 2412712
void schedule(void)
{
    bool intr_flag;
    struct proc_struct *next;
    local_intr_save(intr_flag);
    {
        current->need_resched = 0;
        if (current->state == PROC_RUNNABLE) //当前current还为RUNNABLE时，继续加入可调度队列，只要是在running的，那么一定不在running-pool或者链表里面
        //每次选中一个进行进程执行时都会摘除对应的proc
        {
            sched_class_enqueue(current);
        }
        if ((next = sched_class_pick_next()) != NULL)
        {
            sched_class_dequeue(next);//从队列里面移除next
        }
        if (next == NULL)
        {
            next = idleproc;
        }
        next->runs++;
        if (next != current) //如果next == current说明不需要重新调度进行发生上下文切换等
        {
            proc_run(next);
        }
    }
    local_intr_restore(intr_flag);
}