#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

//lab6 challenge2 2412700

/*
 * Simplified CFS (Completely Fair Scheduler) for ucore's single-hart
 * scheduling framework, reusing the skew heap as a min-heap ordered by
 * virtual runtime.
 *
 * The existing Lab 6 process fields are reused without changing proc_struct:
 *   proc->lab6_stride   -> virtual runtime (vruntime)
 *   proc->lab6_priority -> scheduling weight (larger weight gets more CPU)
 *   proc->lab6_run_pool -> skew heap node
 *
 * Compared with Linux CFS, this is intentionally simplified:
 *   - a fixed MAX_TIME_SLICE tick quantum is still used to bound preemption;
 *   - each tick charges vruntime by CFS_SCALE / weight, so a process with
 *     weight W accrues virtual time W times slower than weight 1 and is thus
 *     selected roughly W times as often;
 *   - pick_next selects the heap minimum but does not charge vruntime, since
 *     charging is done per actual tick in cfs_proc_tick.
 *
 * As in Stride, vruntime is an unsigned 32-bit counter that may wrap; heap
 * comparison uses the signed difference of two vruntimes, valid while the
 * spread between runnable tasks is below 2^31.
 */
#define CFS_SCALE (1u << 24)

/*
 * cfs_vruntime_comp_f - compare the vruntimes of two processes in the heap
 * Returns -1 if a is earlier (smaller vruntime), 0 if equal, 1 otherwise.
 */

//进一步优化方案：通过rq进行维护
//uint64_t min_vruntime;
//uint64_t total_weight; 实现根据权重动态分片
//
static int
cfs_vruntime_comp_f(void *a, void *b)  //复用stride-compare的逻辑
{
    struct proc_struct *p = le2proc(a, lab6_run_pool);
    struct proc_struct *q = le2proc(b, lab6_run_pool);
    int32_t diff = (int32_t)(p->lab6_stride - q->lab6_stride);
    if (diff > 0)
    {
        return 1;
    }
    if (diff < 0)
    {
        return -1;
    }
    return 0;
}

/*
 * cfs_tick_charge - virtual runtime charged for one CPU tick
 * @proc: process that consumed the tick
 *
 * A zero priority is treated as weight 1. The charge is capped to at least 1
 * so that very large weights still make progress.
 */
static inline uint32_t
cfs_tick_charge(struct proc_struct *proc)  //cfs的pass的计算
{
    uint32_t weight = proc->lab6_priority;
    if (weight == 0)
    {
        weight = 1;
    }
    uint32_t charge = CFS_SCALE / weight;
    if (charge == 0)
    {
        charge = 1;
    }
    return charge;
}

static void
cfs_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
}

static void
cfs_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->lab6_run_pool.parent == NULL &&
           proc->lab6_run_pool.left == NULL &&
           proc->lab6_run_pool.right == NULL);
    assert(proc->rq == NULL);

    if (proc->lab6_priority == 0)
    {
        proc->lab6_priority = 1;
    }

    /*
     * Start from vruntime 0 when the run queue was empty. Otherwise keep the
     * process's accumulated vruntime so preempted tasks retain their history.
     */
    if (rq->lab6_run_pool == NULL)
    {
        proc->lab6_stride = 0;  //这里存在一点问题，如果run_pool为空就把vruntime设置为0，那么对于已经跑了很久的但是此刻是
        //未运行状态比如sleeping之类的进程不公平，这些进程再次入队时比新到的proc远远更大。
        //可以通过rq进行维护min_vruntime，实现创建新进程时：proc->vruntime = rq->min_vruntime;
        //然后同时考虑当前运行进程的 vruntime，与就绪队列中最小的 vruntime，即堆顶的值 进行更新min_vruntime, min_vruntime = max(min_vruntime, candidate)
    }

    if (proc->time_slice == 0 || proc->time_slice > rq->max_time_slice)
    {
        proc->time_slice = rq->max_time_slice;
    }
    proc->rq = rq;
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         cfs_vruntime_comp_f);
    rq->proc_num++;
}

static void
cfs_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->lab6_run_pool != NULL);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         cfs_vruntime_comp_f);
    skew_heap_init(&(proc->lab6_run_pool));
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
cfs_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
    {
        return NULL;
    }
    /* The heap root has the smallest vruntime; charging happens on ticks. */
    return le2proc(rq->lab6_run_pool, lab6_run_pool);
}

static void
cfs_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    /* Charge the current process for one tick of CPU time it just received. */
    proc->lab6_stride += cfs_tick_charge(proc);  //由tick进行 ++ charge
    if (proc->time_slice > 0)
    {
        proc->time_slice--;
    }
    if (proc->time_slice == 0)
    {
        proc->need_resched = 1;
    }
}

struct sched_class cfs_sched_class = {
    .name = "cfs_scheduler",
    .init = cfs_init,
    .enqueue = cfs_enqueue,
    .dequeue = cfs_dequeue,
    .pick_next = cfs_pick_next,
    .proc_tick = cfs_proc_tick,
};
