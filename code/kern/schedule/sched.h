#ifndef __KERN_SCHEDULE_SCHED_H__
#define __KERN_SCHEDULE_SCHED_H__

#include <defs.h>
#include <list.h>
#include <skew_heap.h>

#define MAX_TIME_SLICE 5
#define MLFQ_LEVELS 3
#define MLFQ_BOOST_TICKS 50

struct proc_struct;

struct run_queue;

// The introduction of scheduling classes is borrrowed from Linux, and makes the
// core scheduler quite extensible. These classes (the scheduler modules) encapsulate
// the scheduling policies.
struct sched_class
{
    // the name of sched_class
    const char *name;
    // Init the run queue
    void (*init)(struct run_queue *rq);
    // put the proc into runqueue, and this function must be called with rq_lock
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);
    // get the proc out runqueue, and this function must be called with rq_lock
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);
    // choose the next runnable task
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    // dealer of the time-tick
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
    /* for SMP support in the future
     *  load_balance
     *     void (*load_balance)(struct rq* rq);
     *  get some proc from this rq, used in load_balance,
     *  return value is the num of gotten proc
     *  int (*get_proc)(struct rq* rq, struct proc* procs_moved[]);
     */
};

//本质上是一个全局静态的一个记录当前运行proc的情况的一个集合体，包含rr的头部run_list，stride的根节点的skew_heap,mlfq的多层的当前头部，以及mlfq的ticks等信息。
struct run_queue
{
    list_entry_t run_list; //用于RR，双向链表即可实现插入和取出头部，注意此处的run_list是entry_t
    unsigned int proc_num;
    int max_time_slice;
    // For lab6 only
    skew_heap_entry_t *lab6_run_pool; //用于Stride，需要维护优先队列实现每次取出根节点(stride最小)
    list_entry_t mlfq[MLFQ_LEVELS];
    unsigned int mlfq_ticks;
};

void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
#endif /* !__KERN_SCHEDULE_SCHED_H__ */
