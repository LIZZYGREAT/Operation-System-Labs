#ifndef __KERN_PROCESS_PROC_H__
#define __KERN_PROCESS_PROC_H__

/* Minimal struct proc_struct fields used by default_sched_stride.c. */

#include <defs.h>
#include <list.h>
#include <skew_heap.h>

struct run_queue;

struct proc_struct {
    struct run_queue *rq;
    list_entry_t run_link;
    int time_slice;
    int pid;
    volatile bool need_resched;
    skew_heap_entry_t lab6_run_pool;
    uint32_t lab6_stride;
    uint32_t lab6_priority;
    uint32_t sjf_hint;  // Relative job length, zero if unknown
    unsigned int mlfq_level;
};

#define le2proc(le, member) to_struct((le), struct proc_struct, member)

#endif /* !__KERN_PROCESS_PROC_H__ */
