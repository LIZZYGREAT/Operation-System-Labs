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

    // 当前是 idle 时从链表头开始；否则从当前进程的下一个节点开始找。
    list_entry_t *start = (current == idleproc) ? &proc_list : &current->list_link;
    list_entry_t *entry = start;
    struct proc_struct *next = idleproc; // 找不到就绪进程时回到 idle。
    do
    {
        entry = list_next(entry);
        if (entry == &proc_list)
        {
            continue;
        }
        struct proc_struct *proc = le2proc(entry, list_link); // 由链表节点找到所属的进程控制块。
        if (proc->state == PROC_RUNNABLE)
        {
            next = proc;
            break;
        }
    } while (entry != start); // 找到就绪进程就退出；否则最多扫描一圈。

    next->runs++;
    if (next != current)
    {
        proc_run(next); // 切换到选中的进程。
    }
    local_intr_restore(intr_flag);
}
