#include <default_pmm.h>
#include <defs.h>
#include <error.h>
#include <kmalloc.h>
#include <memlayout.h>
#include <mmu.h>
#include <pmm.h>
#include <proc.h>
#include <sbi.h>
#include <dtb.h>
#include <stdio.h>
#include <string.h>
#include <sync.h>
#include <vmm.h>
#include <riscv.h>

// virtual address of physical page array
struct Page *pages;
// amount of physical memory (in pages)
size_t npage = 0;
// The kernel image is mapped at VA=KERNBASE and PA=info.base
uint_t va_pa_offset;
// memory starts at 0x80000000 in RISC-V
const size_t nbase = DRAM_BASE / PGSIZE;

// virtual address of boot-time page directory
pde_t *boot_pgdir_va = NULL;
// physical address of boot-time page directory
uintptr_t boot_pgdir_pa;

// physical memory management
const struct pmm_manager *pmm_manager;

static void check_alloc_page(void);
static void check_pgdir(void);
static void check_boot_pgdir(void);

//lab5 function1 2413318
void
print_pgdir(void)
{
    struct mm_struct *mm = current->mm;
    if (mm == NULL)
    {
        return;
    }

    cprintf("User page table for pid %d:\n", current->pid);
    list_entry_t *head = &mm->mmap_list;
    for (list_entry_t *entry = list_next(head); entry != head; entry = list_next(entry))
    {
        struct vma_struct *vma = le2vma(entry, list_link);
        uintptr_t start = vma->vm_start;
        pte_t flags = 0;
        for (uintptr_t va = start; ; va += PGSIZE)
        {
            // Treat the end of the VMA as an unmapped page to flush the last range.
            pte_t *pte = va < vma->vm_end ? get_pte(mm->pgdir, va, 0) : NULL;
            pte_t next = 0;
            if (pte != NULL && (*pte & (PTE_V | PTE_U)) == (PTE_V | PTE_U))
            {
                next = *pte & (PTE_V | PTE_R | PTE_W | PTE_X | PTE_COW);
            }
            if (next != flags)
            {
                if (flags != 0)
                {
                    cprintf("  [%08lx, %08lx) %c%c%c%s\n", start, va,
                            flags & PTE_R ? 'r' : '-', flags & PTE_W ? 'w' : '-',
                            flags & PTE_X ? 'x' : '-', flags & PTE_COW ? " COW" : "");
                }
                start = va;
                flags = next;
            }
            if (va == vma->vm_end)
            {
                break;
            }
        }
    }
}

// init_pmm_manager - initialize a pmm_manager instance
static void init_pmm_manager(void)
{
    pmm_manager = &default_pmm_manager;
    cprintf("memory management: %s\n", pmm_manager->name);
    pmm_manager->init();
}

// init_memmap - call pmm->init_memmap to build Page struct for free memory
static void init_memmap(struct Page *base, size_t n)
{
    pmm_manager->init_memmap(base, n);
}

// alloc_pages - call pmm->alloc_pages to allocate a continuous n*PAGESIZE
// memory
struct Page *alloc_pages(size_t n)
{
    struct Page *page = NULL;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        page = pmm_manager->alloc_pages(n);
    }
    local_intr_restore(intr_flag);
    return page;
}

// free_pages - call pmm->free_pages to free a continuous n*PAGESIZE memory
void free_pages(struct Page *base, size_t n)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        pmm_manager->free_pages(base, n);
    }
    local_intr_restore(intr_flag);
}

// nr_free_pages - call pmm->nr_free_pages to get the size (nr*PAGESIZE)
// of current free memory
size_t nr_free_pages(void)
{
    size_t ret;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        ret = pmm_manager->nr_free_pages();
    }
    local_intr_restore(intr_flag);
    return ret;
}

//lab2 请补充你在lab2中的代码

// 根据 DTB 的内存范围和内核结束地址计算 managed_end、npage、page_count，
// 再确定 descriptors_pa、descriptors_end 和 free_begin。初始化 pages 数组后，
// 将描述符之后的完整空闲页交给物理页分配器。
static void page_init(void) {
    extern char end[];
    uint64_t memory_base = get_memory_base();
    uint64_t memory_size = get_memory_size();

    va_pa_offset = PHYSICAL_MEMORY_OFFSET;
    if (memory_base == 0 || memory_size == 0 ||
        memory_size > (uint64_t)-1 - memory_base) {
        panic("page_init: invalid DTB memory range");
    }
    uint64_t memory_end = memory_base + memory_size;
    cprintf("Physical memory from DTB: [0x%016lx, 0x%016lx)\n",
            memory_base, memory_end);

    uintptr_t kernel_end = PADDR(end);
    if (memory_base > (KERNBASE - PHYSICAL_MEMORY_OFFSET) ||
        kernel_end < (KERNBASE - PHYSICAL_MEMORY_OFFSET) || kernel_end > memory_end ||
        kernel_end > (KERNTOP - PHYSICAL_MEMORY_OFFSET)) {
        panic("page_init: memory range does not contain the kernel");
    }
    uintptr_t managed_end = ROUNDDOWN(
        memory_end < (KERNTOP - PHYSICAL_MEMORY_OFFSET) ? memory_end : (KERNTOP - PHYSICAL_MEMORY_OFFSET),
        PGSIZE);
    if (managed_end <= (KERNBASE - PHYSICAL_MEMORY_OFFSET)) {
        panic("page_init: no manageable memory");
    }
    npage = PPN(managed_end);
    size_t page_count = npage - nbase;
    uintptr_t descriptors_pa = ROUNDUP(kernel_end, PGSIZE);

    if (descriptors_pa > managed_end ||
        page_count > (managed_end - descriptors_pa) / sizeof(struct Page)) {
        panic("page_init: insufficient memory for Page descriptors");
    }
    uintptr_t descriptors_end = descriptors_pa + page_count * sizeof(struct Page);
    uintptr_t free_begin = ROUNDUP(descriptors_end, PGSIZE);
    pages = (struct Page *)(descriptors_pa + va_pa_offset);
    for (size_t i = 0; i < page_count; i++) {
        pages[i].flags = 0;
        SetPageReserved(&pages[i]);
        set_page_ref(&pages[i], 0);
        pages[i].property = 0;
        list_init(&pages[i].page_link);
    }

    cprintf("Managed physical memory end: 0x%016lx\n", managed_end);
    cprintf("Page descriptors: PA [0x%016lx, 0x%016lx)\n",
            descriptors_pa, descriptors_end);
    if (free_begin < managed_end) {
        size_t free_count = (managed_end - free_begin) / PGSIZE;
        init_memmap(pa2page(free_begin), free_count);
        cprintf("Free physical pages: [0x%016lx, 0x%016lx), %lu pages\n",
                free_begin, managed_end, free_count);
    } else {
        cprintf("page_init: no complete free physical pages to register\n");
    }
}

// boot_map_segment - setup&enable the paging mechanism
// parameters
//  la:   linear address of this memory need to map (after x86 segment map)
//  size: memory size
//  pa:   physical address of this memory
//  perm: permission of this memory
static void boot_map_segment(pde_t *pgdir, uintptr_t la, size_t size,
                             uintptr_t pa, uint32_t perm)
{
    assert(PGOFF(la) == PGOFF(pa));
    size_t n = ROUNDUP(size + PGOFF(la), PGSIZE) / PGSIZE;
    la = ROUNDDOWN(la, PGSIZE);
    pa = ROUNDDOWN(pa, PGSIZE);
    for (; n > 0; n--, la += PGSIZE, pa += PGSIZE)
    {
        pte_t *ptep = get_pte(pgdir, la, 1);
        assert(ptep != NULL);
        *ptep = pte_create(pa >> PGSHIFT, PTE_V | perm);
    }
}

// boot_alloc_page - allocate one page using pmm->alloc_pages(1)
// return value: the kernel virtual address of this allocated page
// note: this function is used to get the memory for PDT(Page Directory
// Table)&PT(Page Table)
static void *boot_alloc_page(void)
{
    struct Page *p = alloc_page();
    if (p == NULL)
    {
        panic("boot_alloc_page failed.\n");
    }
    return page2kva(p);
}

// pmm_init - setup a pmm to manage physical memory, build PDT&PT to setup
// paging mechanism
//         - check the correctness of pmm & paging mechanism, print PDT&PT
void pmm_init(void)
{
    // We need to alloc/free the physical memory (granularity is 4KB or other
    // size).
    // So a framework of physical memory manager (struct pmm_manager)is defined
    // in pmm.h
    // First we should init a physical memory manager(pmm) based on the
    // framework.
    // Then pmm can alloc/free the physical memory.
    // Now the first_fit/best_fit/worst_fit/buddy_system pmm are available.
    // 先初始化 pmm_manager，选定物理页分配和回收所使用的接口。
    init_pmm_manager();

    // detect physical memory space, reserve already used memory,
    // then use pmm->init_memmap to create free page list
    // 初始化物理页描述符数组，确定可交给分配器的空闲页范围。
    page_init();

    // use pmm->check to verify the correctness of the alloc/free function in a
    // pmm
    check_alloc_page();

    // create boot_pgdir, an initial page directory(Page Directory Table, PDT)
    extern char boot_page_table_sv39[];
    boot_pgdir_va = (pte_t *)boot_page_table_sv39;
    boot_pgdir_pa = PADDR(boot_pgdir_va);

    check_pgdir();

    static_assert(KERNBASE % PTSIZE == 0 && KERNTOP % PTSIZE == 0);

    // now the basic virtual memory map(see memalyout.h) is established.
    // check the correctness of the basic virtual memory map.
    check_boot_pgdir();

    kmalloc_init();
}

static bool pde_is_leaf(pde_t entry)
{
    return (entry & PTE_V) && (entry & (PTE_R | PTE_W | PTE_X));
}

// get_pte - get pte and return the kernel virtual address of this pte for la
//        - if the PT contians this pte didn't exist, alloc a page for PT
// parameter:
//  pgdir:  the kernel virtual base address of PDT
//  la:     the linear address need to map
//  create: a logical value to decide if alloc a page for PT
// return vaule: the kernel virtual address of this pte
// 用 la 的 VPN[2]、VPN[1]、VPN[0] 从根页表定位到 Level 0 的 PTE 槽位。
// create 允许补齐缺失的下级页表；数据页的 VA 到 PA 映射由 page_insert 建立。
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)
{
    if (pgdir == NULL)
    {
        return NULL;
    }

    pde_t *pdep1 = &pgdir[PDX1(la)];
    // 有效项带有 R/W/X 任意一位时是叶子；这里遇到大页就停止向下查找。
    if (pde_is_leaf(*pdep1))
    {
        return NULL;
    }

    struct Page *new_directory = NULL;
    pde_t *directory;
    // 根页表项无效，尚未建立到 Level 1 的链接。
    if (!(*pdep1 & PTE_V))
    {
        // || 会短路，只有 create 为真才会分配下一级页表页。
        if (!create || (new_directory = alloc_page()) == NULL)
        {
            return NULL;
        }
        directory = page2kva(new_directory); // 取得 Level 1 页表的内核虚拟地址。
        memset(directory, 0, PGSIZE); // 清空新页表，所有表项初始无效。
    }
    else
    {
        directory = KADDR(PDE_ADDR(*pdep1));
    }

    pde_t *pdep0 = &directory[PDX0(la)]; // 用 la 的 VPN[1] 定位 Level 1 页表项。
    // 新分配的页表已清零；这里的大页叶子来自原先就存在的 Level 1 页表。
    if (pde_is_leaf(*pdep0))
    {
        return NULL;
    }
    if (!(*pdep0 & PTE_V)) // 尚未建立到 Level 0 的链接。
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            // 若 Level 0 分配失败，回收本次分配但尚未挂到根页表的 Level 1 页表页。
            if (new_directory != NULL)
            {
                free_page(new_directory);
            }
            return NULL;
        }
        set_page_ref(page, 1); // Level 0 页表将由上一级表项引用。
        memset(page2kva(page), 0, PGSIZE);
        *pdep0 = ptd_create(page2ppn(page));
    }
    if (new_directory != NULL)
    {
        set_page_ref(new_directory, 1);
        // Level 0 准备好后，才写入有效的根页表项，指向新建的 Level 1。
        *pdep1 = ptd_create(page2ppn(new_directory));
    }
    // 返回已有的槽位，或新建页表中已清零的槽位。两种情况下指针都有效。
    return &((pte_t *)KADDR(PDE_ADDR(*pdep0)))[PTX(la)];
}

// get_page - get related Page struct for linear address la using PDT pgdir
// 页表映射建立后，可用 get_page 查询 la 对应的物理页。
// ptep_store 是可选的二级指针，供调用者同时取得 PTE 的地址。
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep_store != NULL)
    {
        *ptep_store = ptep;
    }
    if (ptep != NULL && *ptep & PTE_V)
    {
        return pte2page(*ptep);
    }
    return NULL;
}

// page_remove_pte - free an Page sturct which is related linear address la
//                - and clean(invalidate) pte which is related linear address la
// note: PT is changed, so the TLB need to be invalidate
// 清除有效映射并刷新 TLB。物理数据页的最后一个引用消失后才释放该页。
static inline void page_remove_pte(pde_t *pgdir, uintptr_t la, pte_t *ptep)
{
    if (*ptep & PTE_V)
    {
        struct Page *page = pte2page(*ptep);
        assert(page_ref(page) > 0);
        *ptep = 0;
        tlb_invalidate(pgdir, la);
        if (page_ref_dec(page) == 0)
        {
            free_page(page);
        }
    }
}

void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    do
    {
        pte_t *ptep = get_pte(pgdir, start, 0);
        if (ptep == NULL)
        {
            start = ROUNDDOWN(start + PTSIZE, PTSIZE);
            continue;
        }
        if (*ptep != 0)
        {
            page_remove_pte(pgdir, start, ptep);
        }
        start += PGSIZE;
    } while (start != 0 && start < end);
}

void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    uintptr_t d1start, d0start;
    int free_pt, free_pd0;
    pde_t *pd0, *pt, pde1, pde0;
    d1start = ROUNDDOWN(start, PDSIZE);
    d0start = ROUNDDOWN(start, PTSIZE);
    do
    {
        // level 1 page directory entry
        pde1 = pgdir[PDX1(d1start)];
        // if there is a valid entry, get into level 0
        // and try to free all page tables pointed to by
        // all valid entries in level 0 page directory,
        // then try to free this level 0 page directory
        // and update level 1 entry
        if ((pde1 & PTE_V) && !pde_is_leaf(pde1))
        {
            pd0 = page2kva(pde2page(pde1));
            // try to free all page tables
            do
            {
                pde0 = pd0[PDX0(d0start)];
                if ((pde0 & PTE_V) && !pde_is_leaf(pde0))
                {
                    pt = page2kva(pde2page(pde0));
                    // try to free page table
                    free_pt = 1;
                    for (int i = 0; i < NPTEENTRY; i++)
                        if (pt[i] & PTE_V)
                        {
                            free_pt = 0;
                            break;
                        }
                    // free it only when all entry are already invalid
                    if (free_pt)
                    {
                        pd0[PDX0(d0start)] = 0;
                        flush_tlb();
                        free_page(pde2page(pde0));
                    }
                }
                d0start += PTSIZE;
            } while (d0start != 0 && d0start < d1start + PDSIZE && d0start < end);
            // free level 0 page directory only when all pde0s in it are already invalid
            free_pd0 = 1;
            for (size_t i = 0; i < NPDEENTRY; i++)
            {
                if (pd0[i] & PTE_V)
                {
                    free_pd0 = 0;
                    break;
                }
            }
            if (free_pd0)
            {
                pgdir[PDX1(d1start)] = 0;
                flush_tlb();
                free_page(pde2page(pde1));
            }
        }
        d1start += PDSIZE;
        d0start = d1start;
    } while (d1start != 0 && d1start < end);
}


//lab5 function3 2412700
//2412700
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)
{
    if (to == NULL || from == NULL || to == from ||
        start % PGSIZE != 0 || end % PGSIZE != 0 || !USER_ACCESS(start, end))
    {
        return -E_INVAL;
    }

    for (uintptr_t va = start; va < end; va += PGSIZE)
    {
        pte_t *src = get_pte(from, va, 0);
        if (src == NULL || !(*src & PTE_V))
        {
            continue;
        }

        uint32_t perm = *src & (PTE_U | PTE_R | PTE_W | PTE_X | PTE_COW);
        pte_t *dst = get_pte(to, va, 0);
        if (!(perm & PTE_U) || !(perm & (PTE_R | PTE_X)) ||
            ((perm & PTE_W) && !(perm & PTE_R)) ||
            ((perm & PTE_COW) && (!(perm & PTE_R) || (perm & PTE_W))) ||
            (dst != NULL && (*dst & PTE_V)))
        {
            return -E_INVAL;
        }

        struct Page *old = pte2page(*src);
        //2412700: Share reads; any writable mapping must fault before writing.
        if (share)
        {
            bool downgrade = (perm & PTE_W) != 0;
            if (downgrade)
            {
                perm = (perm & ~PTE_W) | PTE_COW;
            }
            bool intr_flag;
            local_intr_save(intr_flag);
            int ret = page_insert(to, old, va, perm);
            if (ret == 0 && downgrade)
            {
                *src = (*src & ~PTE_W) | PTE_COW;
                tlb_invalidate(from, va);
            }
            local_intr_restore(intr_flag);
            if (ret != 0)
            {
                return ret;
            }
            continue;
        }

        // A private copy can restore a permission previously held by this PTE.
        if (perm & PTE_COW)
        {
            perm = (perm & ~PTE_COW) | PTE_W;
        }
        struct Page *page = alloc_page();
        if (page == NULL)
        {
            return -E_NO_MEM;
        }
        memcpy(page2kva(page), page2kva(old), PGSIZE);
        int ret = page_insert(to, page, va, perm);
        if (ret != 0)
        {
            free_page(page);
            return ret;
        }
    }
    return 0;
}

//lab4 请补充你在lab4中的代码

// 将已分配的物理页 page 映射到包含 la 的 4 KiB 虚拟页。
// 例如 page_insert(boot_pgdir_va, p1, 0x403123, PTE_R | PTE_W)：
// 从 page 提取物理页号，从 la 拆出 Sv39 各级索引；缺失的页表页按需分配。
// 成功返回 0，失败返回相应的错误码。
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)
{
    if (pgdir == NULL || page == NULL)
    {
        return -E_INVAL;
    }
    ppn_t ppn = page2ppn(page);
    // 先排除上两级的大页冲突。pde_is_leaf 检查 V 位以及任一 R/W/X 位。
    pde_t pde1 = pgdir[PDX1(la)]; // VPN[2] 索引根页表。
    if (pde_is_leaf(pde1))
    {
        return -E_INVAL;
    }
    if (pde1 & PTE_V)
    {
        pde_t *directory = KADDR(PDE_ADDR(pde1));
        // VPN[1] 索引根页表项指向的下一级页表。
        if (pde_is_leaf(directory[PDX0(la)]))
        {
            return -E_INVAL;
        }
    }
    pte_t *ptep = get_pte(pgdir, la, 1);
    if (ptep == NULL) // 这里检查是否拿到 PTE 地址；拿到的槽位内容可以是 0。
    {
        return -E_NO_MEM;
    }
    // 先给新映射计一个引用。新槽位的 V 位为 0，可以直接写入；
    // 已有映射指向同一物理页时撤销这次加计，指向其他页时移除旧映射。
    page_ref_inc(page);
    if (*ptep & PTE_V)
    {
        struct Page *mapped_page = pte2page(*ptep);
        if (mapped_page == page)
        {
            page_ref_dec(page);
        }
        else
        {
            page_remove_pte(pgdir, la, ptep);
        }
    }
    *ptep = pte_create(ppn, perm); // 写入传入物理页的 PPN 和映射权限。
    tlb_invalidate(pgdir, la); // 刷新该虚拟地址的 TLB 项。
    return 0;
}

/*
 * page_insert 流程：
 * 校验参数 → 提取 PPN → 排除大页冲突 → get_pte 定位叶子槽位 → 新页引用 +1
 *   无旧映射：直接写入。
 *   同一物理页：引用 -1，保留原引用计数。
 *   不同物理页：用 page_remove_pte 移除旧映射并更新旧页的引用计数。
 * 最后写入新 PPN 和权限，刷新 TLB，返回 0。
 */

// 解除单个虚拟页的映射；没有槽位或槽位无效时直接结束。
// 此入口只处理数据页映射，各级空页表由 exit_range 回收。
void page_remove(pde_t *pgdir, uintptr_t la)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep != NULL)
    {
        page_remove_pte(pgdir, la, ptep);
    }
}


// invalidate a TLB entry, but only if the page tables being
// edited are the ones currently in use by the processor.
void tlb_invalidate(pde_t *pgdir, uintptr_t la)
{
    asm volatile("sfence.vma %0" : : "r"(la) : "memory");
}

// pgdir_alloc_page - call alloc_page & page_insert functions to
//                  - allocate a page size memory & setup an addr map
//                  - pa<->la with linear address la and the PDT pgdir
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm)
{
    struct Page *page = alloc_page();
    if (page != NULL)
    {
        if (page_insert(pgdir, page, la, perm) != 0)
        {
            free_page(page);
            return NULL;
        }
        // swap_map_swappable(check_mm_struct, la, page, 0);
        page->pra_vaddr = la;
        assert(page_ref(page) == 1);
        // cprintf("get No. %d  page: pra_vaddr %x, pra_link.prev %x,
        // pra_link_next %x in pgdir_alloc_page\n", (page-pages),
        // page->pra_vaddr,page->pra_page_link.prev,
        // page->pra_page_link.next);
    }

    return page;
}

static void check_alloc_page(void)
{
    pmm_manager->check();
    cprintf("check_alloc_page() succeeded!\n");
}

static void check_pgdir(void)
{
    // assert(npage <= KMEMSIZE / PGSIZE);
    // The memory starts at 2GB in RISC-V
    // so npage is always larger than KMEMSIZE / PGSIZE
    size_t nr_free_store;

    nr_free_store = nr_free_pages();

    assert(npage <= KERNTOP / PGSIZE);
    assert(boot_pgdir_va != NULL && (uint32_t)PGOFF(boot_pgdir_va) == 0);
    assert(get_page(boot_pgdir_va, 0x0, NULL) == NULL);

    struct Page *p1, *p2;
    p1 = alloc_page();
    assert(p1 != NULL);
    pde_t kernel_pde = boot_pgdir_va[PDX1(KERNBASE)];
    assert(get_pte(boot_pgdir_va, KERNBASE, 0) == NULL);
    assert(page_insert(boot_pgdir_va, p1, KERNBASE, PTE_R) == -E_INVAL);
    page_remove(boot_pgdir_va, KERNBASE);
    assert(boot_pgdir_va[PDX1(KERNBASE)] == kernel_pde && page_ref(p1) == 0);
    assert(page_insert(boot_pgdir_va, p1, 0x0, 0) == 0);

    pte_t *ptep;
    assert((ptep = get_pte(boot_pgdir_va, 0x0, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert(page_ref(p1) == 1);

    assert(page_insert(boot_pgdir_va, p1, 0x0, PTE_R | PTE_U) == 0);
    assert((*ptep & (PTE_R | PTE_U)) == (PTE_R | PTE_U));
    assert(page_ref(p1) == 1);

    assert((boot_pgdir_va[0] & (PTE_U | PTE_A | PTE_D)) == 0);
    ptep = (pte_t *)KADDR(PDE_ADDR(boot_pgdir_va[0]));
    assert((ptep[0] & (PTE_U | PTE_A | PTE_D)) == 0);
    ptep = (pte_t *)KADDR(PDE_ADDR(ptep[0])) + 1;
    assert(get_pte(boot_pgdir_va, PGSIZE, 0) == ptep);

    p2 = alloc_page();
    assert(page_insert(boot_pgdir_va, p2, PGSIZE, PTE_U | PTE_W) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(*ptep & PTE_U);
    assert(*ptep & PTE_W);
    assert(page_ref(p2) == 1);

    assert(page_insert(boot_pgdir_va, p1, PGSIZE, 0) == 0);
    assert(page_ref(p1) == 2);
    assert(page_ref(p2) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert((*ptep & PTE_U) == 0);

    page_remove(boot_pgdir_va, 0x0);
    assert(page_ref(p1) == 1);
    assert(page_ref(p2) == 0);

    page_remove(boot_pgdir_va, PGSIZE);
    assert(page_ref(p1) == 0);
    assert(page_ref(p2) == 0);

    assert(page_ref(pde2page(boot_pgdir_va[0])) == 1);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    struct Page *reserved = alloc_pages(nr_free_store - 1);
    assert(reserved != NULL && nr_free_pages() == 1);
    assert(page_insert(boot_pgdir_va, reserved, 0, PTE_R) == -E_NO_MEM);
    assert(boot_pgdir_va[0] == 0 && nr_free_pages() == 1);
    assert(page_ref(reserved) == 0);
    free_pages(reserved, nr_free_store - 1);
    assert(nr_free_store == nr_free_pages());

    const uintptr_t first_va = USERBASE;
    const uintptr_t sibling_va = first_va + PTSIZE;
    const uint32_t perm = PTE_U | PTE_R | PTE_W;
    struct Page *first = pgdir_alloc_page(boot_pgdir_va, first_va, perm);
    struct Page *sibling = pgdir_alloc_page(boot_pgdir_va, sibling_va, perm);
    assert(first != NULL && sibling != NULL);
    assert(PDX1(first_va) == PDX1(sibling_va));

    exit_range(boot_pgdir_va, first_va, first_va + PGSIZE);
    assert(get_page(boot_pgdir_va, first_va, NULL) == first);
    assert(get_page(boot_pgdir_va, sibling_va, NULL) == sibling);

    unmap_range(boot_pgdir_va, first_va, first_va + PGSIZE);
    exit_range(boot_pgdir_va, first_va, first_va + PGSIZE);
    assert(get_pte(boot_pgdir_va, first_va, 0) == NULL);
    assert(get_page(boot_pgdir_va, sibling_va, NULL) == sibling);

    unmap_range(boot_pgdir_va, sibling_va, sibling_va + PGSIZE);
    exit_range(boot_pgdir_va, first_va, sibling_va + PGSIZE);
    assert(boot_pgdir_va[PDX1(first_va)] == 0);
    assert(nr_free_store == nr_free_pages());

    cprintf("check_pgdir() succeeded!\n");
}

static void check_boot_pgdir(void)
{
    size_t nr_free_store;
    pte_t *ptep;
    nr_free_store = nr_free_pages();

    uintptr_t pa_begin = KERNBASE - va_pa_offset;
    for (uintptr_t pa = pa_begin; pa < npage * PGSIZE; pa += PGSIZE)
    {
        uintptr_t va = (uintptr_t)KADDR(pa);
        pde_t pde1 = boot_pgdir_va[PDX1(va)];
        assert(pde1 & PTE_V);
        if (pde_is_leaf(pde1))
        {
            assert(PDE_ADDR(pde1) + (va & (PDSIZE - 1)) == pa);
            continue;
        }
        pde_t *directory = KADDR(PDE_ADDR(pde1));
        pde_t pde0 = directory[PDX0(va)];
        assert(pde0 & PTE_V);
        if (pde_is_leaf(pde0))
        {
            assert(PDE_ADDR(pde0) + (va & (PTSIZE - 1)) == pa);
            continue;
        }
        ptep = get_pte(boot_pgdir_va, va, 0);
        assert(ptep != NULL && (*ptep & PTE_V) && PTE_ADDR(*ptep) == pa);
    }

    assert(boot_pgdir_va[0] == 0);

    struct Page *p;
    p = alloc_page();
    assert(page_insert(boot_pgdir_va, p, 0x100, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 1);
    assert(page_insert(boot_pgdir_va, p, 0x100 + PGSIZE, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 2);

    const char *str = "ucore: Hello world!!";
    strcpy((void *)0x100, str);
    assert(strcmp((void *)0x100, (void *)(0x100 + PGSIZE)) == 0);

    *(char *)(page2kva(p) + 0x100) = '\0';
    assert(strlen((const char *)0x100) == 0);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(p);
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_boot_pgdir() succeeded!\n");
}

// perm2str - use string 'u,r,w,-' to present the permission
static const char *perm2str(int perm)
{
    static char str[4];
    str[0] = (perm & PTE_U) ? 'u' : '-';
    str[1] = 'r';
    str[2] = (perm & PTE_W) ? 'w' : '-';
    str[3] = '\0';
    return str;
}

// get_pgtable_items - In [left, right] range of PDT or PT, find a continuous
// linear addr space
//                  - (left_store*X_SIZE~right_store*X_SIZE) for PDT or PT
//                  - X_SIZE=PTSIZE=4M, if PDT; X_SIZE=PGSIZE=4K, if PT
// paramemters:
//  left:        no use ???
//  right:       the high side of table's range
//  start:       the low side of table's range
//  table:       the beginning addr of table
//  left_store:  the pointer of the high side of table's next range
//  right_store: the pointer of the low side of table's next range
//  return value: 0 - not a invalid item range, perm - a valid item range with
//  perm permission
static int get_pgtable_items(size_t left, size_t right, size_t start,
                             uintptr_t *table, size_t *left_store,
                             size_t *right_store)
{
    if (start >= right)
    {
        return 0;
    }
    while (start < right && !(table[start] & PTE_V))
    {
        start++;
    }
    if (start < right)
    {
        if (left_store != NULL)
        {
            *left_store = start;
        }
        int perm = (table[start++] & PTE_USER);
        while (start < right && (table[start] & PTE_USER) == perm)
        {
            start++;
        }
        if (right_store != NULL)
        {
            *right_store = start;
        }
        return perm;
    }
    return 0;
}
