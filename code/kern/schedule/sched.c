#include <list.h>
#include <sync.h>
#include <proc.h>
#include <sched.h>
#include <assert.h>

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
        }
        else
        {
            warn("wakeup runnable process.\n");
        }
    }
    local_intr_restore(intr_flag);
}

//lab4 请补充你在lab4中的代码

void
schedule(void)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    current->need_resched = 0;

    list_entry_t *start = (current == idleproc) ? &proc_list : &current->list_link;
    list_entry_t *entry = start;
    struct proc_struct *next = idleproc;
    do
    {
        entry = list_next(entry);
        if (entry == &proc_list)
        {
            continue;
        }
        struct proc_struct *proc = le2proc(entry, list_link);
        if (proc->state == PROC_RUNNABLE)
        {
            next = proc;
            break;
        }
    } while (entry != start);

    next->runs++;
    if (next != current)
    {
        proc_run(next);
    }
    local_intr_restore(intr_flag);
}
