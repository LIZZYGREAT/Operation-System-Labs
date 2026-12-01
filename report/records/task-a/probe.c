#include <elf.h>
#include <error.h>
#include <intr.h>
#include <pmm.h>
#include <proc.h>
#include <riscv.h>
#include <sbi.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <vmm.h>

//2412700
static const uintptr_t data = UTEXT;
static const uintptr_t text = UTEXT + PTSIZE;
static struct proc_struct *parent, *child, *warm_peer;
static unsigned int faults;

extern void forkrets(struct trapframe *tf) __attribute__((noreturn));
extern void __real_trap(struct trapframe *tf);

static pte_t entry(struct mm_struct *mm, uintptr_t va)
{
    pte_t *pte = get_pte(mm->pgdir, va, 0);
    assert(pte != NULL);
    return *pte;
}

static unsigned char *bytes(struct mm_struct *mm, uintptr_t va)
{
    return page2kva(pte2page(entry(mm, va)));
}

static void release_mm(struct mm_struct *mm)
{
    if (mm_count_dec(mm) == 0)
    {
        exit_mmap(mm);
        free_page(kva2page(mm->pgdir));
        mm_destroy(mm);
    }
}

static void reap(struct proc_struct *proc, int *status)
{
    // Supply the state that C2's exit would leave. B's do_wait does the reap.
    int pid = proc->pid;
    release_mm(proc->mm);
    proc->mm = NULL;
    proc->pgdir = boot_pgdir_pa;
    proc->exit_code = 37;
    proc->state = PROC_ZOMBIE;
    assert(do_wait(pid, status) == 0);
    assert(find_proc(pid) == NULL && do_wait(pid, NULL) == -E_BAD_PROC);
}

static struct proc_struct *fork_test(uint32_t flags, struct trapframe *tf)
{
    int pid = do_fork(flags, tf->gpr.sp, tf);
    assert(pid > 0);
    struct proc_struct *proc = find_proc(pid);
    assert(proc != NULL && proc->state == PROC_RUNNABLE && proc->parent == current);
    assert(proc->tf != tf && proc->tf->gpr.a0 == 0);
    assert(proc->tf->gpr.sp == tf->gpr.sp && proc->tf->epc == tf->epc);
    return proc;
}

static void activate(struct proc_struct *proc)
{
    current = proc;
    lsatp(proc->pgdir);
    flush_tlb();
}

static void check_exec(struct trapframe *tf)
{
    struct image {
        struct elfhdr elf;
        struct proghdr segment;
        uint32_t instruction;
    } image = {
        .elf = {.e_magic = ELF_MAGIC, .e_entry = text,
                .e_phoff = offsetof(struct image, segment),
                .e_phentsize = sizeof(struct proghdr), .e_phnum = 1},
        .segment = {.p_type = ELF_PT_LOAD, .p_flags = ELF_PF_R | ELF_PF_X,
                    .p_offset = offsetof(struct image, instruction), .p_va = text,
                    .p_filesz = sizeof(uint32_t), .p_memsz = sizeof(uint32_t)},
        .instruction = 0x00000073,
    };
    size_t free_before = nr_free_pages();
    uintptr_t user_image = data + 128;
    assert(copy_to_user(parent->mm, (void *)user_image, &image, sizeof(image)));
    struct proc_struct *peer = fork_test(0, tf);
    struct Page *old = pte2page(entry(parent->mm, data));
#ifndef TASK_A_EAGER
    assert(page_ref(old) == 2);
#endif
    activate(peer);
    assert(do_execve(NULL, 0, (void *)user_image, sizeof(image)) == 0);
    assert(peer->tf->epc == text && peer->tf->gpr.sp == USTACKTOP);
    assert(*(uint32_t *)bytes(peer->mm, text) == image.instruction);
    assert(page_ref(old) == 1 && bytes(parent->mm, data)[0] == 17);
    assert(get_page(peer->mm->pgdir, USTACKTOP - USTACKSIZE, NULL) == NULL);
    activate(parent);
    reap(peer, NULL);
    assert(nr_free_pages() == free_before);
    cprintf("task A exec releases old mappings and keeps the guard absent.\n");
}

#ifndef TASK_A_EAGER
static const struct pmm_manager *normal_pmm;
static struct pmm_manager failing_pmm;
static bool fail_after_downgrade;
static struct Page *test_alloc(size_t n)
{
    if (!fail_after_downgrade || (entry(parent->mm, data) & PTE_COW))
    {
        return NULL;
    }
    return normal_pmm->alloc_pages(n);
}

static void fail_allocations(bool after_downgrade)
{
    normal_pmm = pmm_manager;
    failing_pmm = *normal_pmm;
    failing_pmm.alloc_pages = test_alloc;
    fail_after_downgrade = after_downgrade;
    pmm_manager = &failing_pmm;
}

static void check_failed_fork(struct trapframe *tf)
{
    size_t free_before = nr_free_pages();
    struct proc_struct *previous_child = parent->cptr;
    fail_allocations(1);
    int ret = do_fork(0, tf->gpr.sp, tf);
    pmm_manager = normal_pmm;
    assert(ret == -E_NO_MEM && parent->cptr == previous_child);
    assert(nr_free_pages() == free_before);
    pte_t pte = entry(parent->mm, data);
    assert((pte & (PTE_COW | PTE_W)) == PTE_COW && page_ref(pte2page(pte)) == 1);
    assert(cow_resolve_write(parent->mm, data) == 0);
    assert(pte2page(entry(parent->mm, data)) == pte2page(pte));
    cprintf("task A failed fork rollback and exclusive COW pass.\n");
}
#endif

static void check_wait_and_reclaim(struct trapframe *tf)
{
    struct mm_struct *mm = parent->mm;
    size_t free_before = nr_free_pages();
    int initial = -123;
    assert(copy_to_user(mm, (void *)data, &initial, sizeof(initial)));
    struct proc_struct *target = fork_test(0, tf);
    struct proc_struct *peer = fork_test(0, tf);
    current = peer;
    struct proc_struct *grandchild = fork_test(0, tf);
    current = parent;
#ifndef TASK_A_EAGER
    assert(pte2page(entry(mm, data)) == pte2page(entry(grandchild->mm, data)));
    assert(page_ref(pte2page(entry(mm, data))) == 4);
    assert(entry(mm, data) & PTE_COW);
#endif
    reap(target, (int *)data);
    assert(*(int *)bytes(mm, data) == 37 && *(int *)bytes(peer->mm, data) == initial);
    assert(*(int *)bytes(grandchild->mm, data) == initial);
    current = peer;
    reap(grandchild, NULL);
    current = parent;
    reap(peer, NULL);
    assert(nr_free_pages() == free_before);
    cprintf("task A wait copyout and reclaim pass.\n");
}

void __wrap_trap(struct trapframe *tf)
{
    if (!trap_in_kernel(tf) && tf->cause == CAUSE_STORE_PAGE_FAULT)
    {
        uintptr_t epc = current == child ? text : text + 5 * sizeof(uint32_t);
        assert(tf->epc == epc && tf->tval == data);
        faults++;
        __real_trap(tf);
        assert(tf->epc == epc);
        return;
    }
    if (!trap_in_kernel(tf) && tf->cause == CAUSE_USER_ECALL)
    {
        if (current == child)
        {
            assert(tf->epc == text + sizeof(uint32_t));
            assert(bytes(child->mm, data)[0] == 55 && bytes(parent->mm, data)[0] == 17);
#ifdef TASK_A_EAGER
            assert(faults == 0);
#else
            assert(faults == 1);
#endif
            pte_t pte = entry(child->mm, data);
            cprintf("after store: child ppn=%lx flags=%lx ref=%d faults=%u epc=%lx\n",
                    (unsigned long)PPN(PTE_ADDR(pte)), (unsigned long)(pte & 0x3ff),
                    page_ref(pte2page(pte)), faults, (unsigned long)tf->epc);
            activate(parent);
            set_csr(sstatus, SSTATUS_SUM);
            unsigned char value = 17;
            assert(copy_to_user(parent->mm, (void *)data, &value, 1));
            parent->tf->epc = text + 2 * sizeof(uint32_t);
            parent->tf->status = 0;
            parent->tf->gpr.a0 = data;
            parent->tf->gpr.a1 = 61;
            parent->tf->gpr.sp = USTACKTOP;
            forkrets(parent->tf);
        }
        assert(current == parent);
        if (warm_peer == NULL)
        {
            assert(tf->epc == text + 4 * sizeof(uint32_t));
            warm_peer = fork_test(0, tf);
            tf->epc += sizeof(uint32_t); // Advance only the probe's ecall.
            return;
        }
        assert(tf->epc == text + 6 * sizeof(uint32_t));
        assert(bytes(parent->mm, data)[0] == 61 && bytes(warm_peer->mm, data)[0] == 17);
#ifdef TASK_A_EAGER
        assert(faults == 0);
#else
        assert(faults == 2);
#endif
        cprintf("task A parent store after TLB warmup pass. Total stores faulted=%u\n", faults);
        cprintf("task A kernel probe pass.\n");
        sbi_shutdown();
        panic("probe shutdown returned");
    }
    __real_trap(tf);
}

void __wrap_cpu_idle(void)
{
    intr_disable();
    assert(initproc->mm == NULL && initproc->pgdir == boot_pgdir_pa);
    parent = initproc;
    current = parent;
    parent->mm = mm_create();
    pde_t *root = page2kva(alloc_page());
    memcpy(root, boot_pgdir_va, PGSIZE);
    parent->mm->pgdir = root;
    parent->pgdir = PADDR(root);
    mm_count_inc(parent->mm);
    lsatp(parent->pgdir);
    flush_tlb();
    struct mm_struct *mm = parent->mm;
    assert(mm_map(mm, data, 3 * PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    assert(mm_map(mm, text, PGSIZE, VM_READ | VM_EXEC, NULL) == 0);
    for (unsigned int i = 0; i < 2; i++)
    {
        assert(pgdir_alloc_page(root, data + i * PGSIZE, PTE_U | PTE_R | PTE_W) != NULL);
        memset(bytes(mm, data + i * PGSIZE), 17, PGSIZE);
    }
    assert(pgdir_alloc_page(root, text, PTE_U | PTE_R | PTE_X) != NULL);
    uint32_t program[] = {
        0x00b50023, 0x00000073, // Child: sb a1, 0(a0); ecall.
        0x00054603, 0x00c50023, 0x00000073, // Parent: lbu a2, 0(a0); sb a2, 0(a0); ecall.
        0x00b50023, 0x00000073, // Parent after fork: sb a1, 0(a0); ecall.
    };
    memcpy(bytes(mm, text), program, sizeof(program));
    asm volatile(".4byte %0" :: "i"(MATCH_FENCE_I) : "memory");
    struct trapframe tf = {.epc = text, .gpr = {.sp = USTACKTOP, .a0 = data, .a1 = 55}};
    struct proc_struct *shared = fork_test(CLONE_VM, &tf);
    assert(shared->mm == mm && shared->pgdir == parent->pgdir && mm_count(mm) == 2);
    reap(shared, NULL);
    assert(mm_count(mm) == 1);
    check_wait_and_reclaim(&tf);
    unsigned char initial = 17;
    assert(copy_to_user(mm, (void *)data, &initial, 1));
    check_exec(&tf);
#ifndef TASK_A_EAGER
    check_failed_fork(&tf);
#endif
    size_t free_before = nr_free_pages();
    child = fork_test(0, &tf);
    size_t used = free_before - nr_free_pages();
    // fork child sees zero as a syscall result. This probe uses a0 as the store address.
    child->tf->gpr.a0 = data;
    assert(child->mm != mm && child->pgdir != parent->pgdir);
    pte_t before = entry(mm, data), copied = entry(child->mm, data);
    assert(!(entry(child->mm, data + 2 * PGSIZE) & PTE_V));
    pte_t readonly = entry(child->mm, text);
    assert((readonly & (PTE_R | PTE_W | PTE_X)) == (PTE_R | PTE_X));
#ifdef TASK_A_EAGER
    assert(pte2page(before) != pte2page(copied) && (copied & PTE_W));
#else
    assert(pte2page(before) == pte2page(copied) && page_ref(pte2page(before)) == 2);
    assert((before & (PTE_W | PTE_COW)) == PTE_COW);
    assert((copied & (PTE_W | PTE_COW)) == PTE_COW && !(readonly & PTE_COW));
    assert(pte2page(readonly) == pte2page(entry(mm, text)));
    assert(cow_resolve_write(child->mm, text) == -E_INVAL);
    assert(cow_resolve_write(child->mm, data + 2 * PGSIZE) == -E_INVAL);
    assert(cow_resolve_write(child->mm, USTACKTOP - USTACKSIZE) == -E_INVAL);
    fail_allocations(0);
    assert(cow_resolve_write(child->mm, data) == -E_NO_MEM);
    pmm_manager = normal_pmm;
    assert(entry(child->mm, data) == copied && page_ref(pte2page(copied)) == 2);
    unsigned char payload[] = {9, 10};
    assert(!copy_to_user(child->mm, (void *)(data + 2 * PGSIZE - 1), payload, 2));
    assert(bytes(child->mm, data + PGSIZE)[PGSIZE - 1] == 17);
    // Use a separate clone for a successful cross-page copy, leaving the trap page shared.
    struct proc_struct *cross = fork_test(0, &tf);
    assert(copy_to_user(cross->mm, (void *)(data + PGSIZE - 1), payload, 2));
    assert(bytes(cross->mm, data)[PGSIZE - 1] == 9);
    assert(bytes(cross->mm, data + PGSIZE)[0] == 10);
    assert(bytes(mm, data)[PGSIZE - 1] == 17 && bytes(mm, data + PGSIZE)[0] == 17);
    reap(cross, NULL);
#endif
    cprintf("after fork: parent ppn=%lx flags=%lx child ppn=%lx flags=%lx ref=%d pages=%lu\n",
            (unsigned long)PPN(PTE_ADDR(before)), (unsigned long)(before & 0x3ff),
            (unsigned long)PPN(PTE_ADDR(copied)), (unsigned long)(copied & 0x3ff),
            page_ref(pte2page(copied)), (unsigned long)used);
    activate(child);
    forkrets(child->tf);
}
