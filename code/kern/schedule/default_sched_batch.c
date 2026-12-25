#include <default_sched.h>
#include <proc.h>
#include <assert.h>

//lab6 challenge1 FIFO 2413318
//非抢占式sfj最短工作优先，算法优化空间：
//这种算法按道理不会被ticks打断(首先就没有计算ticks)
//作业长度估计	依赖用户预先提供固定的 sjf_hint
//剩余工作量	进程执行之后不更新 （动态更新进度，在proc里面引入新变量即可，estimated_ticks,remaining_ticks,executed_ticks）
//动态更新是指，如果发生比如IO操作，或者主动让出时，可以进行动态更新remaining-ticks
//最短作业选择	每次遍历整个运行队列 (可以复用skew_heap)
//还可以实现抢占式SRTJ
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
batch_proc_tick(struct run_queue *rq, struct proc_struct *proc)  //无需tick时钟
{
    // Non-preemptive. Preserve explicit yield and other reschedule requests.
    /*一个进程获得 CPU 后，可以一直运行，直到调用 exit() 结束进程，调用 wait() 等进入阻塞状态，调用 yield() 主动请求重新调度，触发其他已有的重新调度条件。*/
}

static struct proc_struct *
fifo_pick_next(struct run_queue *rq)
{
    return list_empty(&rq->run_list) ? NULL : le2proc(list_next(&rq->run_list), run_link);  //fifo不为空就选下一个即可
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
//非抢占式 SJF，没有实现基于剩余时间动态选择和抢占的 SRTF
//进程预计需要运行 10 tick，实际已经运行了 8 tick 后主动让出 CPU ,sfj_hint 不会变成 2。
static struct proc_struct *
sjf_pick_next(struct run_queue *rq)
{
    struct proc_struct *best = NULL;
    list_entry_t *head = &rq->run_list;
    for (list_entry_t *entry = list_next(head); entry != head; entry = list_next(entry))
    {
        struct proc_struct *p = le2proc(entry, run_link);
        // Keep arrival order for ties, including jobs with no estimate.
        if (best == NULL || (p->sjf_hint && (!best->sjf_hint || p->sjf_hint < best->sjf_hint)))  //SJF 每次优先选择预计执行时间(hint)最短的进程。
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
