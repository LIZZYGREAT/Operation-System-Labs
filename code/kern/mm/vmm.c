#include <vmm.h>
#include <sync.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <error.h>
#include <pmm.h>
#include <riscv.h>
#include <kmalloc.h>

/*
  vmm design include two parts: mm_struct (mm) & vma_struct (vma)
  mm is the memory manager for the set of continuous virtual memory
  area which have the same PDT. vma is a continuous virtual memory area.
  There a linear link list for vma & a redblack link list for vma in mm.
---------------
  mm related functions:
   golbal functions
     struct mm_struct * mm_create(void)
     void mm_destroy(struct mm_struct *mm)
     int do_pgfault(struct mm_struct *mm, uint32_t error_code, uintptr_t addr)
--------------
  vma related functions:
   global functions
     struct vma_struct * vma_create (uintptr_t vm_start, uintptr_t vm_end,...)
     void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma)
     struct vma_struct * find_vma(struct mm_struct *mm, uintptr_t addr)
   local functions
     inline void check_vma_overlap(struct vma_struct *prev, struct vma_struct *next)
---------------
   check correctness functions
     void check_vmm(void);
     void check_vma_struct(void);
     void check_pgfault(void);
*/

/*
 * 虚拟内存管理分成两层：
 *   mm_struct（mm）描述一个进程的地址空间，管理该空间里的 VMA 和页表；
 *   vma_struct（vma）描述一段连续、用途和访问权限相同的虚拟地址范围。
 *
 * Lab5 使用按 VMA 起始地址递增排列的 mm->mmap_list。查找地址时先检查 mmap_cache，
 * 未命中再顺序遍历链表。插入时检查相邻区域，因此不同 VMA 不会重叠，
 * 但前一区域的 vm_end 可以等于后一区域的 vm_start。
 *
 * 本文件实现 mm/VMA 的基本生命周期与查找，并通过 check_vma_struct 验证
 * 插入顺序、地址范围边界和重复查找。写时复制的缺页异常从 trap.c 分派到
 * 本文件的 cow_resolve_write。
 */

static void check_vmm(void);
static void check_vma_struct(void);

// mm_create -  alloc a mm_struct & initialize it.
struct mm_struct *
mm_create(void)
{
    struct mm_struct *mm = kmalloc(sizeof(struct mm_struct));

    if (mm != NULL)
    {
        list_init(&(mm->mmap_list));
        mm->mmap_cache = NULL;
        mm->pgdir = NULL;
        mm->map_count = 0;

        mm->sm_priv = NULL;

        set_mm_count(mm, 0);
        lock_init(&(mm->mm_lock));
    }
    return mm;
}

// vma_create - alloc a vma_struct & initialize it. (addr range: vm_start~vm_end)
struct vma_struct *
vma_create(uintptr_t vm_start, uintptr_t vm_end, uint32_t vm_flags)
{
    struct vma_struct *vma = kmalloc(sizeof(struct vma_struct));

    if (vma != NULL)
    {
        vma->vm_start = vm_start;
        vma->vm_end = vm_end;
        vma->vm_flags = vm_flags;
    }
    return vma;
}

// find_vma - find a vma  (vma->vm_start <= addr <= vma_vm_end)
struct vma_struct *
find_vma(struct mm_struct *mm, uintptr_t addr)
{
    struct vma_struct *vma = NULL;
    if (mm != NULL)
    {
        vma = mm->mmap_cache;
        if (!(vma != NULL && vma->vm_start <= addr && vma->vm_end > addr))
        {
            bool found = 0;
            list_entry_t *list = &(mm->mmap_list), *le = list;
            //*le = list是指，le和list共同指向mm->mmap_list的地址，如果解引用，修改mm->mmap_list的值，那么*list和*le都会变
            //但如果是改变le指向的地址，list并不会变，list和le是两个独立的变量。
            //同时批注一下：对于二级指针，是存放一级指针的地址，一般用途为通过函数void foo(int **ptr)实现修改ptr指向的一级指针的地址。
            while ((le = list_next(le)) != list) // list是哨兵，所以不需要检查这一个节点
            {
                vma = le2vma(le, list_link);
                if (vma->vm_start <= addr && addr < vma->vm_end)
                {
                    found = 1;
                    break;
                }
            }
            if (!found)
            {
                vma = NULL;
            }
        }
        if (vma != NULL)
        {
            mm->mmap_cache = vma;
        }
    }
    return vma;
}

// check_vma_overlap - check if vma1 overlaps vma2 ?
static inline void
check_vma_overlap(struct vma_struct *prev, struct vma_struct *next)
{
    assert(prev->vm_start < prev->vm_end);
    assert(prev->vm_end <= next->vm_start);
    assert(next->vm_start < next->vm_end);
}

// insert_vma_struct -insert vma in mm's list link
void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma)
{
    assert(vma->vm_start < vma->vm_end);
    list_entry_t *list = &(mm->mmap_list);
    // le_prev 最终指向新区域应插入位置的前一个节点；链表头代表哨兵节点。
    list_entry_t *le_prev = list, *le_next;

    list_entry_t *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *mmap_prev = le2vma(le, list_link); //找到第一个start不超过(希望插入的vma)的对应的vma
        //从而开始比较 前一个的end<=vma.start,后一个的.start >=vma.end
        if (mmap_prev->vm_start > vma->vm_start)
        {
            break;
        }
        le_prev = le;
    }

    le_next = list_next(le_prev);

    /* check overlap */
    if (le_prev != list) //如果le_prev 是哨兵，说明要插在头节点，那么就只需要检查和第一个le是否重叠
    {
        check_vma_overlap(le2vma(le_prev, list_link), vma);
    }
    if (le_next != list) //如果le_next 是哨兵，那么说明要插在尾节点，那么就只需要检查和当前的尾le是否重叠
    {
        check_vma_overlap(vma, le2vma(le_next, list_link));
    }

    vma->vm_mm = mm;
    list_add_after(le_prev, &(vma->list_link));

    mm->map_count++; // 已登记 VMA 的数量。
}

// 释放地址空间描述符及其拥有的全部 VMA 描述符。
// 映射和下级页表由 exit_mmap 清理，页表根由 put_pgdir 释放。
void mm_destroy(struct mm_struct *mm)
{
    assert(mm_count(mm) == 0); //只有当mm_count为0时，才可以destroy

    list_entry_t *list = &(mm->mmap_list), *le;
    while ((le = list_next(list)) != list)
    {
        list_del(le);
        kfree(le2vma(le, list_link)); // kfree vma
    }
    kfree(mm); // kfree mm
    mm = NULL;
}

int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len, uint32_t vm_flags,
           struct vma_struct **vma_store)
{
    uintptr_t start = ROUNDDOWN(addr, PGSIZE), end = ROUNDUP(addr + len, PGSIZE);
    if (!USER_ACCESS(start, end))
    {
        return -E_INVAL;
    }

    assert(mm != NULL);

    int ret = -E_INVAL;

    struct vma_struct *vma;
    /*
    1. (vma = find_vma(mm, start)) != NULL 先查找包含 start 的 VMA，命中时把结果赋给 vma，(vma->vm_start <= start < vma->vm_end)
    2. 命中时，vma->vm_start <= start < end，右边的 end > vma->vm_start 必然成立。此时 goto out 返回 ret 的初始值 -E_INVAL。
    3. 没命中时，执行 ret = -E_NO_MEM，为下一步 vma_create() 预设失败返回值。
    */
    if ((vma = find_vma(mm, start)) != NULL && end > vma->vm_start)
    {
        goto out;
    }
    ret = -E_NO_MEM;

    if ((vma = vma_create(start, end, vm_flags)) == NULL)
    {
        goto out;
    }
    insert_vma_struct(mm, vma);
    if (vma_store != NULL)
    {
        *vma_store = vma;
    }
    ret = 0;

out:
    return ret;
}

//lab5 function3 2412700
//2412700
#ifndef LAB5_COW
#define LAB5_COW 1
#endif

int dup_mmap(struct mm_struct *to, struct mm_struct *from)
{
    list_entry_t *list = &from->mmap_list;
    for (list_entry_t *le = list_next(list); le != list; le = list_next(le))
    {
        struct vma_struct *old = le2vma(le, list_link);
        struct vma_struct *vma = vma_create(old->vm_start, old->vm_end, old->vm_flags);
        if (vma == NULL)
        {
            return -E_NO_MEM;
        }
        // Register the whole range so exit_mmap can undo a partial copy.
        insert_vma_struct(to, vma);
        int ret = copy_range(to->pgdir, from->pgdir, vma->vm_start, vma->vm_end, LAB5_COW);
        if (ret != 0)
        {
            return ret;
        }
    }
    return 0;
}

void exit_mmap(struct mm_struct *mm)
{
    assert(mm != NULL && mm_count(mm) == 0);
    pde_t *pgdir = mm->pgdir;
    list_entry_t *list = &(mm->mmap_list), *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        unmap_range(pgdir, vma->vm_start, vma->vm_end);
    }
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        exit_range(pgdir, vma->vm_start, vma->vm_end);
    }
}

bool copy_from_user(struct mm_struct *mm, void *dst, const void *src, size_t len, bool writable)
{
    uintptr_t start = (uintptr_t)src, end = start + len;
    if (mm == NULL)
    {
        if (!user_mem_check(NULL, start, len, writable))
        {
            return 0;
        }
        memcpy(dst, src, len);
        return 1;
    }

    bool intr_flag, copied = 0;
    local_intr_save(intr_flag);
    if (!user_mem_check(mm, start, len, writable))
    {
        goto out;
    }

    // Check every source page before writing to the destination.
    const pte_t required = PTE_V | PTE_U | PTE_R;
    for (uintptr_t addr = start; addr < end; addr = ROUNDUP(addr + 1, PGSIZE))
    {
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        if (pte == NULL || (*pte & required) != required)
        {
            goto out;
        }
    }

    for (uintptr_t addr = start; addr < end;)
    {
        size_t offset = addr % PGSIZE;
        size_t chunk = PGSIZE - offset;
        if (chunk > end - addr)
        {
            chunk = end - addr;
        }
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        const char *page = page2kva(pte2page(*pte));
        memcpy((char *)dst + (addr - start), page + offset, chunk);
        addr += chunk;
    }
    copied = 1;
out:
    local_intr_restore(intr_flag);
    return copied;
}

//2412700: Call with interrupts disabled; do_wait can already be in this context.
static int cow_resolve_write_locked(struct mm_struct *mm, uintptr_t addr)
{
    if (mm == NULL || !user_mem_check(mm, addr, 1, 1))
    {
        return -E_INVAL;
    }
    uintptr_t va = ROUNDDOWN(addr, PGSIZE);
    pte_t *pte = get_pte(mm->pgdir, va, 0);
    const pte_t required = PTE_V | PTE_U | PTE_R | PTE_COW;
    if (pte == NULL || (*pte & (required | PTE_W)) != required)
    {
        return -E_INVAL;
    }

    struct Page *old = pte2page(*pte);
    int refs = page_ref(old);
    if (refs <= 0)
    {
        return -E_INVAL;
    }
    if (refs == 1)
    {
        *pte = (*pte & ~PTE_COW) | PTE_W;
        tlb_invalidate(mm->pgdir, va);
        return 0;
    }

    struct Page *page = alloc_page();
    if (page == NULL)
    {
        return -E_NO_MEM;
    }
    memcpy(page2kva(page), page2kva(old), PGSIZE);
    uint32_t perm = (*pte & (PTE_U | PTE_R | PTE_X)) | PTE_W;
    int ret = page_insert(mm->pgdir, page, va, perm);
    if (ret != 0)
    {
        free_page(page);
    }
    return ret;
}

//2412700
int cow_resolve_write(struct mm_struct *mm, uintptr_t addr)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    int ret = cow_resolve_write_locked(mm, addr);
    local_intr_restore(intr_flag);
    return ret;
}

//2412700
bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len)
{
    uintptr_t start = (uintptr_t)dst, end = start + len;
    if (mm == NULL)
    {
        if (!user_mem_check(NULL, start, len, 1))
        {
            return 0;
        }
        memcpy(dst, src, len);
        return 1;
    }

    bool intr_flag, ok = 0;
    local_intr_save(intr_flag);
    if (!user_mem_check(mm, start, len, 1))
    {
        goto out;
    }

    // Prepare every page before changing any user data.
    const pte_t required = PTE_V | PTE_U | PTE_R;
    for (uintptr_t addr = start; addr < end; addr = ROUNDUP(addr + 1, PGSIZE))
    {
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        if (pte == NULL || (*pte & required) != required)
        {
            goto out;
        }
        if (*pte & PTE_COW)
        {
            if (cow_resolve_write_locked(mm, addr) != 0)
            {
                goto out;
            }
        }
        else if (!(*pte & PTE_W))
        {
            goto out;
        }
    }

    for (uintptr_t addr = start; addr < end;)
    {
        size_t offset = addr % PGSIZE;
        size_t chunk = PGSIZE - offset;
        if (chunk > end - addr)
        {
            chunk = end - addr;
        }
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        char *kva = page2kva(pte2page(*pte));
        memcpy(kva + offset, (const char *)src + (addr - start), chunk);
        addr += chunk;
    }
    ok = 1;
out:
    local_intr_restore(intr_flag);
    return ok;
}

// vmm_init - initialize virtual memory management
//          - now just call check_vmm to check correctness of vmm
// 虚拟内存管理模块初始化入口；当前主要运行 VMA 链表的正确性自检。
void vmm_init(void)
{
    check_vmm();
}

// check_vmm - check correctness of vmm
// 汇总 VMM 自检项目；缺页处理自检目前未启用。
static void
check_vmm(void)
{
    // size_t nr_free_pages_store = nr_free_pages();

    check_vma_struct();
    // check_pgfault();

    cprintf("check_vmm() succeeded.\n");
}

static void
check_vma_struct(void)
{
    // size_t nr_free_pages_store = nr_free_pages();

    struct mm_struct *mm = mm_create();
    assert(mm != NULL);

    // 先逆序插入一批区域，再继续插入更高地址的区域，以验证插入会排序。
    int step1 = 10, step2 = step1 * 10;

    int i;
    for (i = step1; i >= 1; i--)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    for (i = step1 + 1; i <= step2; i++)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    // 检查链表中的区域按起始地址递增排列，且每个区域的边界正确。
    list_entry_t *le = list_next(&(mm->mmap_list));

    for (i = 1; i <= step2; i++)
    {
        assert(le != &(mm->mmap_list));
        struct vma_struct *mmap = le2vma(le, list_link);
        assert(mmap->vm_start == i * 5 && mmap->vm_end == i * 5 + 2);
        le = list_next(le);
    }

    // 每段区域前两个地址应命中；vm_end 及其后的空隙地址都不属于该 VMA。
    for (i = 5; i <= 5 * step2; i += 5)
    {
        struct vma_struct *vma1 = find_vma(mm, i);
        assert(vma1 != NULL);
        struct vma_struct *vma2 = find_vma(mm, i + 1);
        assert(vma2 != NULL);
        struct vma_struct *vma3 = find_vma(mm, i + 2);
        assert(vma3 == NULL);
        struct vma_struct *vma4 = find_vma(mm, i + 3);
        assert(vma4 == NULL);
        struct vma_struct *vma5 = find_vma(mm, i + 4);
        assert(vma5 == NULL);

        assert(vma1->vm_start == i && vma1->vm_end == i + 2);
        assert(vma2->vm_start == i && vma2->vm_end == i + 2);
    }

    // 第一个 VMA 起点之前的地址没有对应区域。
    for (i = 4; i >= 0; i--)
    {
        struct vma_struct *vma_below_5 = find_vma(mm, i);
        if (vma_below_5 != NULL)
        {
            cprintf("vma_below_5: i %x, start %x, end %x\n", i, vma_below_5->vm_start, vma_below_5->vm_end);
        }
        assert(vma_below_5 == NULL);
    }

    mm_destroy(mm);

    cprintf("check_vma_struct() succeeded!\n");
}
bool user_mem_check(struct mm_struct *mm, uintptr_t addr, size_t len, bool write)
{
    if (mm != NULL)
    {
        if (!USER_ACCESS(addr, addr + len))
        {
            return 0;
        }
        struct vma_struct *vma;
        uintptr_t start = addr, end = addr + len;
        while (start < end)
        {
            if ((vma = find_vma(mm, start)) == NULL || start < vma->vm_start)
            {
                return 0;
            }
            if (!(vma->vm_flags & ((write) ? VM_WRITE : VM_READ)))
            {
                return 0;
            }
            if (write && (vma->vm_flags & VM_STACK))
            {
                if (start < vma->vm_start + PGSIZE)
                { // check stack start & size
                    return 0;
                }
            }
            start = vma->vm_end;
        }
        return 1;
    }
    return KERN_ACCESS(addr, addr + len);
}
