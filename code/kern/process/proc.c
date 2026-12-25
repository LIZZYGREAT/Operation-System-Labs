#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#ifdef SCHED_BENCH
#include <clock.h>
#endif

/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);

//lab5 function2 2412712 update alloc_proc
static struct proc_struct *
alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(struct proc_struct));
    if (proc != NULL)
    {
        memset(proc, 0, sizeof(struct proc_struct));
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->pgdir = boot_pgdir_pa;
        list_init(&proc->list_link);
        list_init(&proc->hash_link);
        //lab6 function1-1 2412712 update alloc_proc
        proc->rq = NULL;
        list_init(&(proc->run_link));
        proc->time_slice = 0;
        skew_heap_init(&(proc->lab6_run_pool));
        proc->lab6_stride = 0;
        proc->lab6_priority = 0;
        //lab6 challenge1 scheduler integration 2413318
        proc->sjf_hint = 0;
        proc->mlfq_level = 0;
    }
    return proc;
}

// set_proc_name - set the name of proc
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}



// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void
forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}


//lab5 function2 2412712 update kernel_thread
int
kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(struct trapframe));
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;
    tf.epc = (uintptr_t)kernel_thread_entry;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}

// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

//lab5 function3 2412700 update copy_mm
static int
copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *oldmm = current->mm;
    if (oldmm == NULL)
    {
        return 0;
    }

    struct mm_struct *mm = oldmm;
    if (!(clone_flags & CLONE_VM))
    {
        mm = mm_create();
        if (mm == NULL)
        {
            return -E_NO_MEM;
        }
        int ret = setup_pgdir(mm);
        if (ret != 0)
        {
            mm_destroy(mm);
            return ret;
        }

        lock_mm(oldmm);
        ret = dup_mmap(mm, oldmm);
        unlock_mm(oldmm);
        if (ret != 0)
        {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
            return ret;
        }
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    local_intr_restore(intr_flag);
    return 0;
}

static void
copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf)
{
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
    memcpy(proc->tf, tf, sizeof(struct trapframe));
    proc->tf->gpr.a0 = 0;
    proc->tf->gpr.sp = esp != 0 ? esp : (uintptr_t)proc->tf;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}

//lab5 function2 2412712
int
do_wait(int pid, int *code_store)
{
    if (pid < 0)
    {
        return -E_BAD_PROC;
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    for (;;)
    {
        if (current->flags & PF_EXITING)
        {
            local_intr_restore(intr_flag);
            return do_exit(-E_KILLED);
        }

        struct proc_struct *child = NULL;
        bool has_child;
        if (pid == 0)
        {
            child = current->cptr;
            has_child = child != NULL;
            while (child != NULL && child->state != PROC_ZOMBIE)
            {
                child = child->optr;
            }
        }
        else
        {
            child = find_proc(pid);
            has_child = child != NULL && child->parent == current;
            if (!has_child || child->state != PROC_ZOMBIE)
            {
                child = NULL;
            }
        }

        if (child != NULL)
        {
            if (code_store != NULL &&
                !copy_to_user(current->mm, code_store, &child->exit_code, sizeof(*code_store)))
            {
                local_intr_restore(intr_flag);
                return -E_INVAL;
            }
#ifdef SCHED_BENCH
            // Report the stored exit timestamp, independent of waitpid order.
            if (child->sjf_hint)
                cprintf("JOB %d %u %u %u %u %u %u %u %u %d %u\n",
                        child->pid, child->sjf_hint, child->bench.arrival,
                        child->bench.first, child->bench.finish, child->bench.wait,
                        child->bench.max_wait, child->bench.cpu, child->bench.window,
                        child->runs, child->bench.switches);
#endif
            unhash_proc(child);
            remove_links(child);
            local_intr_restore(intr_flag);
            put_kstack(child);
            kfree(child);
            return 0;
        }
        if (!has_child)
        {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        if (code_store != NULL &&
            !user_mem_check(current->mm, (uintptr_t)code_store, sizeof(*code_store), 1))
        {
            local_intr_restore(intr_flag);
            return -E_INVAL;
        }

        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        schedule();
    }
}

//lab5 function3 2412700
int
do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
{
    return do_fork_with_hint(clone_flags, stack, tf, 0);
}

//lab6 challenge1 SJF 2413318
int
do_fork_with_hint(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf, uint32_t hint)
{
    int ret = -E_NO_FREE_PROC;
    struct proc_struct *proc;
    bool intr_flag;

    if (nr_process >= MAX_PROCESS)
    {
        return ret;
    }
    ret = -E_NO_MEM;
    if ((proc = alloc_proc()) == NULL)
    {
        return ret;
    }
    proc->parent = current;
    proc->sjf_hint = hint;
    if ((ret = setup_kstack(proc)) != 0)
    {
        goto bad_fork_cleanup_proc;
    }
    if ((ret = copy_mm(clone_flags, proc)) != 0)
    {
        goto bad_fork_cleanup_kstack;
    }
    copy_thread(proc, stack, tf);
    if (stack == 0 && !trap_in_kernel(tf))
    {
        proc->tf->gpr.sp = stack;
    }

    local_intr_save(intr_flag);
    {
        proc->pid = get_pid();
        hash_proc(proc);
        set_links(proc);
        wakeup_proc(proc);
    }
    local_intr_restore(intr_flag);
    return proc->pid;

bad_fork_cleanup_kstack:
    put_kstack(proc);
bad_fork_cleanup_proc:
    kfree(proc);
    return ret;
}

//lab5 function4 2413318 (lab6 initproc exit panic compat: 2412712)
int
do_exit(int error_code)
{
    if (current == idleproc)
    {
        panic("idleproc exit.\n");
    }
    if (current == initproc)
    {
        panic("initproc exit.\n");
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    struct mm_struct *mm = current->mm;
    if (mm != NULL)
    {
        current->pgdir = boot_pgdir_pa;
        lsatp(current->pgdir);
        flush_tlb();
        current->mm = NULL;
        if (mm_count_dec(mm) == 0)
        {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
    }

#ifdef SCHED_BENCH
    current->bench.finish = ticks;
#endif
    current->exit_code = error_code;
    current->state = PROC_ZOMBIE;
    struct proc_struct *parent = current->parent;
    if (parent->wait_state == WT_CHILD)
    {
        wakeup_proc(parent);
    }

    while (current->cptr != NULL)
    {
        struct proc_struct *child = current->cptr;
        current->cptr = child->optr;
        child->parent = initproc;
        child->yptr = NULL;
        child->optr = initproc->cptr;
        if (child->optr != NULL)
        {
            child->optr->yptr = child;
        }
        initproc->cptr = child;
        if (child->state == PROC_ZOMBIE && initproc->wait_state == WT_CHILD)
        {
            wakeup_proc(initproc);
        }
    }

    local_intr_restore(intr_flag);
    schedule();
    panic("zombie process resumed");
}

int
do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

int
do_kill(int pid)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *proc = find_proc(pid);
    int ret = -E_INVAL;
    if (proc != NULL && proc != initproc)
    {
        ret = -E_KILLED;
        if (proc->state != PROC_ZOMBIE && !(proc->flags & PF_EXITING))
        {
            proc->flags |= PF_EXITING;
            if (proc->state == PROC_SLEEPING && (proc->wait_state & WT_INTERRUPTED))
            {
                wakeup_proc(proc);
            }
            ret = 0;
        }
    }
    local_intr_restore(intr_flag);
    return ret;
}



#define __KERNEL_EXECVE(name, binary, size) ({           \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, binary, (size_t)(size));         \
})

#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})

#define __KERNEL_EXECVE2(x, xstart, xsize) ({   \
    extern unsigned char xstart[], xsize[];     \
    __KERNEL_EXECVE(#x, xstart, (size_t)xsize); \
})

#define KERNEL_EXECVE2(x, xstart, xsize) __KERNEL_EXECVE2(x, xstart, xsize)


// For lab6, set the process's priority (bigger value will get more CPU time)
void lab6_set_priority(uint32_t priority)
{
    cprintf("set priority to %d\n", priority);
    if (priority == 0)
        current->lab6_priority = 1;
    else
        current->lab6_priority = priority;
}

//lab5 function2 2412712 (lab6 compat: 2412712)
static int
load_icode(unsigned char *binary, size_t size)
{
    struct elfhdr elf;
    if (size < sizeof(elf))
    {
        return -E_INVAL_ELF;
    }
    memcpy(&elf, binary, sizeof(elf));
    if (elf.e_magic != ELF_MAGIC || elf.e_phentsize != sizeof(struct proghdr) ||
        elf.e_phoff > size || elf.e_phnum > (size - elf.e_phoff) / sizeof(struct proghdr))
    {
        return -E_INVAL_ELF;
    }

    struct mm_struct *mm = mm_create();
    if (mm == NULL)
    {
        return -E_NO_MEM;
    }
    int ret = setup_pgdir(mm);
    if (ret != 0)
    {
        goto destroy_mm;
    }

    const uintptr_t stack_guard = USTACKTOP - USTACKSIZE;
    uintptr_t segment_end = USERBASE;
    bool executable_entry = 0;
    for (size_t i = 0; i < elf.e_phnum; i++)
    {
        struct proghdr ph;
        memcpy(&ph, binary + elf.e_phoff + i * sizeof(ph), sizeof(ph));
        if (ph.p_type != ELF_PT_LOAD)
        {
            continue;
        }
        if (ph.p_filesz > ph.p_memsz || ph.p_offset > size ||
            ph.p_filesz > size - ph.p_offset)
        {
            ret = -E_INVAL_ELF;
            goto destroy_pgdir;
        }
        if (ph.p_memsz == 0)
        {
            continue;
        }

        uintptr_t start = ROUNDDOWN(ph.p_va, PGSIZE);
        if (start < segment_end || ph.p_va >= stack_guard ||
            ph.p_memsz > stack_guard - ph.p_va ||
            !(ph.p_flags & (ELF_PF_R | ELF_PF_W | ELF_PF_X)))
        {
            ret = -E_INVAL_ELF;
            goto destroy_pgdir;
        }
        uintptr_t end = ph.p_va + ph.p_memsz;
        segment_end = ROUNDUP(end, PGSIZE);

        uint32_t vm_flags = 0;
        uint32_t perm = PTE_U;
        if (ph.p_flags & ELF_PF_R)
        {
            vm_flags |= VM_READ;
            perm |= PTE_R;
        }
        if (ph.p_flags & ELF_PF_W)
        {
            vm_flags |= VM_WRITE;
            perm |= PTE_R | PTE_W;
        }
        if (ph.p_flags & ELF_PF_X)
        {
            vm_flags |= VM_EXEC;
            perm |= PTE_X;
            if (ph.p_va <= elf.e_entry && elf.e_entry < end)
            {
                executable_entry = 1;
            }
        }
        ret = mm_map(mm, ph.p_va, ph.p_memsz, vm_flags, NULL);
        if (ret != 0)
        {
            goto destroy_pgdir;
        }

        uintptr_t file_end = ph.p_va + ph.p_filesz;
        for (uintptr_t va = start; va < segment_end; va += PGSIZE)
        {
            struct Page *page = pgdir_alloc_page(mm->pgdir, va, perm);
            if (page == NULL)
            {
                ret = -E_NO_MEM;
                goto destroy_pgdir;
            }
            unsigned char *dst = page2kva(page);
            memset(dst, 0, PGSIZE);
            uintptr_t copy_start = va < ph.p_va ? ph.p_va : va;
            uintptr_t copy_end = va + PGSIZE < file_end ? va + PGSIZE : file_end;
            if (copy_start < copy_end)
            {
                memcpy(dst + (copy_start - va), binary + ph.p_offset + (copy_start - ph.p_va),
                       copy_end - copy_start);
            }
        }
    }
    if (!executable_entry)
    {
        ret = -E_INVAL_ELF;
        goto destroy_pgdir;
    }

    uintptr_t stack_bottom = stack_guard + PGSIZE;
    ret = mm_map(mm, stack_bottom, USTACKTOP - stack_bottom, VM_READ | VM_WRITE, NULL);
    if (ret != 0)
    {
        goto destroy_pgdir;
    }
    for (uintptr_t va = stack_bottom; va < USTACKTOP; va += PGSIZE)
    {
        struct Page *page = pgdir_alloc_page(mm->pgdir, va, PTE_U | PTE_R | PTE_W);
        if (page == NULL)
        {
            ret = -E_NO_MEM;
            goto destroy_pgdir;
        }
        memset(page2kva(page), 0, PGSIZE);
    }

    struct trapframe *tf = current->tf;
    uintptr_t status = tf->status;
    memset(tf, 0, sizeof(*tf));
    tf->epc = elf.e_entry;
    tf->gpr.sp = USTACKTOP;
    tf->status = (status | SSTATUS_SPIE) & ~(SSTATUS_SPP | SSTATUS_SIE);
    mm_count_inc(mm);
    current->mm = mm;
    current->pgdir = PADDR(mm->pgdir);
    lsatp(current->pgdir);
    flush_tlb();
    asm volatile(".4byte %0" :: "i"(MATCH_FENCE_I) : "memory");
    return 0;

destroy_pgdir:
    exit_mmap(mm);
    put_pgdir(mm);
destroy_mm:
    mm_destroy(mm);
    return ret;
}

int
do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    struct mm_struct *mm = current->mm;
    char proc_name[PROC_NAME_LEN + 1];
    if (len > PROC_NAME_LEN)
    {
        len = PROC_NAME_LEN;
    }
    if (len != 0 && !copy_from_user(mm, proc_name, name, len, 0))
    {
        return -E_INVAL;
    }
    proc_name[len] = '\0';
    if (size == 0 || !user_mem_check(mm, (uintptr_t)binary, size, 0))
    {
        return -E_INVAL;
    }

    struct Page *image = NULL;
    size_t image_pages = 0;
    if (mm != NULL)
    {
        image_pages = ROUNDUP(size, PGSIZE) / PGSIZE;
        image = alloc_pages(image_pages);
        if (image == NULL)
        {
            return -E_NO_MEM;
        }
        unsigned char *copy = page2kva(image);
        if (!copy_from_user(mm, copy, binary, size, 0))
        {
            free_pages(image, image_pages);
            return -E_INVAL;
        }
        binary = copy;

        current->pgdir = boot_pgdir_pa;
        lsatp(current->pgdir);
        flush_tlb();
        current->mm = NULL;
        if (mm_count_dec(mm) == 0)
        {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
    }

    int ret = load_icode(binary, size);
    if (image != NULL)
    {
        free_pages(image, image_pages);
    }
    if (ret != 0)
    {
        return do_exit(ret);
    }
    set_proc_name(current, proc_name);
    return 0;
}

static int
kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    struct trapframe *tf = (struct trapframe *)(current->kstack + KSTACKSIZE) - 1;
    memset(tf, 0, sizeof(*tf));
    tf->status = read_csr(sstatus);
    current->tf = tf;
    int ret = do_execve(name, strlen(name), binary, size);
    if (ret != 0)
    {
        return ret;
    }
    forkrets(tf);
    __builtin_unreachable();
}

static int
user_main(void *arg)
{
#if defined(TEST) && defined(TESTSTART) && defined(TESTSIZE)
    return KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#elif defined(SCHED_BENCH)
    return KERNEL_EXECVE(schedbench);
#else
    return KERNEL_EXECVE(priority);
#endif
}

static int
init_main(void *arg)
{
    size_t nr_free_pages_store = nr_free_pages();
    size_t kernel_allocated_store = kallocated();

    int pid = kernel_thread(user_main, NULL, 0);
    if (pid <= 0)
    {
        panic("create user_main failed.\n");
    }

    while (do_wait(0, NULL) == 0)
    {
        schedule();
    }

    cprintf("all user-mode processes have quit.\n");
    assert(initproc->cptr == NULL && initproc->yptr == NULL && initproc->optr == NULL);
    assert(nr_process == 2);
    assert(list_next(&proc_list) == &(initproc->list_link));
    assert(list_prev(&proc_list) == &(initproc->list_link));
    assert(nr_free_pages_store == nr_free_pages());
    assert(kernel_allocated_store == kallocated());
    cprintf("init check memory pass.\n");
    return 0;
}

//lab4 function2 & function3 2412712
void
proc_init(void)
{
    int i;
    list_init(&proc_list);
    for (i = 0; i < HASH_LIST_SIZE; i++)
    {
        list_init(&hash_list[i]);
    }

    if ((idleproc = alloc_proc()) == NULL)
    {
        panic("cannot allocate idleproc.\n");
    }
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    set_proc_name(idleproc, "idle");
    nr_process++;
    current = idleproc;

    int pid = kernel_thread(init_main, "Hello world!!", 0);
    if (pid <= 0)
    {
        panic("cannot create initproc: %d.\n", pid);
    }
    initproc = find_proc(pid);
    set_proc_name(initproc, "init");

    assert(idleproc != NULL && idleproc->pid == 0);
    assert(initproc != NULL && initproc->pid == 1);
}

void
cpu_idle(void)
{
    while (1)
    {
        if (current->need_resched)
        {
            schedule();
        }
    }
}

void
proc_run(struct proc_struct *proc)
{
    if (proc == current)
    {
        return;
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *prev = current;
    current = proc;  //进行正式的切换current指向的proc

    uintptr_t satp_value = ((uintptr_t)SATP_MODE_SV39 << 60) |
                           (proc->pgdir >> RISCV_PGSHIFT);  //修改satp寄存器值
    write_csr(satp, satp_value); //通过write_csr进行写入状态管理寄存器
    flush_tlb();
    switch_to(&prev->context, &proc->context); //上下文切换
    local_intr_restore(intr_flag);
}
