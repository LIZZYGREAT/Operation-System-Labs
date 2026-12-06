#ifndef __KERN_MM_VMM_H__
#define __KERN_MM_VMM_H__

#include <defs.h>
#include <list.h>
#include <memlayout.h>
#include <sync.h>

struct mm_struct;

/*
 * 虚拟内存区域（VMA）：描述一段连续且具有相同用途和访问权限的虚拟地址。
 * 地址范围为左闭右开区间 [vm_start, vm_end)，相邻区域可以在边界处相接。
 */
struct vma_struct
{
    // 所属地址空间；该 VMA 与同一 mm 下的区域共享页表。
    struct mm_struct *vm_mm;
    uintptr_t vm_start;
    uintptr_t vm_end;
    // 区域属性，可由下方 VM_* 标志组合。
    uint32_t vm_flags;
    // 串入所属 mm 的有序链表，按 vm_start 递增排列。
    list_entry_t list_link; 
};

// 由链表节点地址反推出其所在的 vma_struct。
#define le2vma(le, member) \
    to_struct((le), struct vma_struct, member)

// 这些软件标志描述 VMA 属性，具体页表权限由映射流程设置。
#define VM_READ 0x00000001
#define VM_WRITE 0x00000002
#define VM_EXEC 0x00000004
#define VM_STACK 0x00000008

// the control struct for a set of vma using the same PDT
/*
 * 地址空间描述符：管理属于同一地址空间的一组 VMA，以及它们共用的页表根。
 * 进程可以拥有独立的用户虚拟地址空间，也可以通过 CLONE_VM 共享同一个 mm。
 */
struct mm_struct
{
    // VMA 链表哨兵；链表按区域起始地址递增排列。
    list_entry_t mmap_list;
    // 最近一次命中的 VMA，供 find_vma 快速复用。
    struct vma_struct *mmap_cache;
    // 该地址空间页表根的内核虚拟地址。
    pde_t *pgdir;
    // 当前链表中 VMA 的数量。
    int map_count;
    // 交换管理器使用的 mm 私有状态；未启用时为空。
    void *sm_priv;
    int mm_count;                  // the number of process which shared the mm
    lock_t mm_lock;                // mutex for using dup_mmap fun to duplicat the mm
};

struct vma_struct *find_vma(struct mm_struct *mm, uintptr_t addr);
struct vma_struct *vma_create(uintptr_t vm_start, uintptr_t vm_end, uint32_t vm_flags);
void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma);

struct mm_struct *mm_create(void);
void mm_destroy(struct mm_struct *mm);

// 初始化虚拟内存管理模块并运行相关自检。
void vmm_init(void);
int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len, uint32_t vm_flags,
           struct vma_struct **vma_store);
int mm_unmap(struct mm_struct *mm, uintptr_t addr, size_t len);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
void exit_mmap(struct mm_struct *mm);
uintptr_t get_unmapped_area(struct mm_struct *mm, size_t len);
int mm_brk(struct mm_struct *mm, uintptr_t addr, size_t len);

extern volatile unsigned int pgfault_num; // 为缺页异常计数预留的声明。
extern struct mm_struct *check_mm_struct; // 为缺页处理自检地址空间预留的声明。

bool user_mem_check(struct mm_struct *mm, uintptr_t start, size_t len, bool write);
bool copy_from_user(struct mm_struct *mm, void *dst, const void *src, size_t len, bool writable);
bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len);
int cow_resolve_write(struct mm_struct *mm, uintptr_t addr); //2412700

static inline int
mm_count(struct mm_struct *mm)
{
    return mm->mm_count;
}

static inline void
set_mm_count(struct mm_struct *mm, int val)
{
    mm->mm_count = val;
}

static inline int
mm_count_inc(struct mm_struct *mm)
{
    mm->mm_count += 1;
    return mm->mm_count;
}

static inline int
mm_count_dec(struct mm_struct *mm)
{
    mm->mm_count -= 1;
    return mm->mm_count;
}

static inline void
lock_mm(struct mm_struct *mm)
{
    if (mm != NULL)
    {
        lock(&(mm->mm_lock));
    }
}

static inline void
unlock_mm(struct mm_struct *mm)
{
    if (mm != NULL)
    {
        unlock(&(mm->mm_lock));
    }
}

#endif /* !__KERN_MM_VMM_H__ */
