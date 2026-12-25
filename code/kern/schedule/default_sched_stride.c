#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

//lab6 function3 2412700

/*
 * Stride scheduling with a skew heap as the run queue.
 *
 * Each runnable process has a stride and a pass:
 *   pass   = BIG_STRIDE / priority
 *   stride += pass when the process is picked
 * The process with the smallest stride is always picked first.
 *
 * lab6_stride is an unsigned 32-bit counter and is allowed to wrap around.
 * Ordering is therefore determined by the signed difference of two strides:
 * if |stride_a - stride_b| <= BIG_STRIDE <= 2^31 - 1, the wrapped unsigned
 * difference still has the correct sign when interpreted as int32_t.
 */
#define BIG_STRIDE 0x7FFFFFFFu //2^31-1

/*
 * proc_stride_comp_f - compare the strides of two processes in the skew heap
 * @a, @b: pointers to the processes' lab6_run_pool entries
 *
 * Returns -1 if a's stride is smaller (a has higher priority), 0 if equal,
 * and 1 if a's stride is larger.
 */
static int
proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *p = le2proc(a, lab6_run_pool);
    struct proc_struct *q = le2proc(b, lab6_run_pool);
    int32_t diff = (int32_t)(p->lab6_stride - q->lab6_stride); //利用uint的范围为0-2^32-1,而int为-2^31 - (2^31-1)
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
 * stride_pass - compute the stride increment of a process
 * @proc: process whose priority determines the pass
 *
 * A zero priority is treated as 1 so that the division is always valid and
 * the process still makes progress. Very large priorities are capped so that
 * pass never becomes zero (which would leave stride unchanged forever).
 */
static inline uint32_t
stride_pass(struct proc_struct *proc)
{
    uint32_t priority = proc->lab6_priority;
    if (priority == 0)
    {
        priority = 1;
    }
    uint32_t pass = BIG_STRIDE / priority;
    if (pass == 0)
    {
        pass = 1;
    }
    return pass;
}

static void
stride_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
}

static void
stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->lab6_run_pool.parent == NULL &&
           proc->lab6_run_pool.left == NULL &&
           proc->lab6_run_pool.right == NULL);
    assert(proc->rq == NULL);
    //从这里的assert就能推断出来，一个没有插入pool或者任何运行队列之类的proc，是不会拥有rq的，每次加入需要进行赋值，每次拿出需要进行init设为空。

    /* Normalize a zero priority as soon as the process becomes runnable. */
    if (proc->lab6_priority == 0)
    {
        proc->lab6_priority = 1;
    }

    /* Start from a clean stride when the run queue was empty. */
    if (rq->lab6_run_pool == NULL)
    {
        proc->lab6_stride = 0;
    }

    if (proc->time_slice == 0 || proc->time_slice > rq->max_time_slice)
    {
        proc->time_slice = rq->max_time_slice;
    }
    proc->rq = rq;   //关键赋值点
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         proc_stride_comp_f); //提供比较函数，进行实现插入
    rq->proc_num++; //rq的proc_num的变量也表明了，是加入进入rq的proc_num，那么只有这些proc才能拥有rq
}

static void
stride_dequeue(struct run_queue *rq, struct proc_struct *proc)  //摘除需要传入*proc也是有原因的，因为不总是一定只可以摘除根节点
{
    assert(proc->rq == rq && rq->lab6_run_pool != NULL);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                         &(proc->lab6_run_pool),
                                         proc_stride_comp_f);
    /* skew_heap_remove leaves stale links in proc->lab6_run_pool. */
    skew_heap_init(&(proc->lab6_run_pool));   //摘下来的时候就需要进行init将左右节点，父节点全部设置为NULL
    proc->rq = NULL;  //只有当该proc是Runnable并插入对应的池子的proc才会提供给他rq，否则所有proc都掌握着可以修改rq的机会，这肯定是不可行的。
    rq->proc_num--;
}

static struct proc_struct *
stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
    {
        return NULL;
    }
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);  //取出根节点
    /* Unsigned addition intentionally wraps around; see comparator above. */
    proc->lab6_stride += stride_pass(proc);  //问题所在，stride是proc还没实际运行完对应的tick就进行了 +=pass
    return proc;
}

static void
stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0)
    {
        proc->time_slice--;
    }
    if (proc->time_slice == 0)
    {
        proc->need_resched = 1;
    }
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
