# Lab5 任务 A：用户进程复制与写时复制实现方案

> 实施对象：[Operation-System-Labs / lab5](https://github.com/LIZZYGREAT/Operation-System-Labs/tree/lab5)。源码核对基准：`3e159b18c08d4ace03ec66d2e6c441e90424d2c5`（已合入 B1/B2）。本文是供开发执行的方案，并非已经完成的实验报告。以下伪代码用于明确实现契约，具体代码应沿用仓库已有类型、接口和代码风格。

## 一、任务范围与当前状态

### 1. 目标及交付顺序

任务 A 对应实验要求的功能模块三和 Challenge 1。按照仓库 `report/division.md` 的分工，先实现普通 `fork`，完成必做实验的进程复制链路；在普通 `fork` 通过集成验证后，再以其为基础实现 COW（Copy on Write，写时复制）。两个阶段独立提交，保留普通复制版本及测试结果，以便后续比较和定位问题。

| 阶段 | 实现范围 | 验收目标 |
| --- | --- | --- |
| A1 | `do_fork → copy_mm → dup_mmap → copy_range` | 父进程返回子 PID，子进程返回 0；两者拥有独立用户地址空间，修改互不影响；内核线程创建仍正常 |
| A2 | COW 页表标记、共享映射、写缺页处理、内核向用户空间写入的适配、引用计数和回收 | fork 后共享物理页，首次写入时分离；原本只读的页不可写；退出、等待、exec 和再次 fork 均正常 |
| A 交付 | 测试源码、实际运行结果、状态转换图、Dirty COW 原理和竞态分析、实际 spec/prompt 与问题记录 | 可复现、可与 B/C 合并、可用于实验报告 |

### 2. 当前仓库的实际完成情况

以下判断来自上述提交中的源码，而不是通用 ucore 模板。

| 文件（相对于仓库根目录） | 当前状态 | A 需要处理的内容 |
| --- | --- | --- |
| `code/kern/process/proc.c` | `do_fork`（约 407 行）已有 Lab4 创建框架；`copy_mm`（约 308 行）仍断言 `current->mm == NULL` | 补全普通用户进程复制；检查并保留已有 PCB、内核栈、PID、进程树和失败回滚逻辑 |
| `code/kern/process/proc.c` | `copy_thread` 已复制 trapframe、设置子进程 `a0=0` 和 `forkret`；B 已实现加载、等待、初始化及 `proc_run` | 与 B/C 核对用户栈参数、异常返回及地址空间回收，不重写 B 的实现 |
| `code/kern/mm/vmm.c` | `dup_mmap` 标记处尚未实现；`mm_create`、VMA 管理、`exit_mmap` 已存在 | 复制 VMA 与管理失败后的清理；A2 增加 COW 处理和安全用户写入 |
| `code/kern/mm/pmm.c` | `copy_range` 尚未实现；`get_pte`、`page_insert`、`page_remove`、`unmap_range`、`exit_range` 已回填 | 逐页复制；A2 扩展为 COW 映射，复用现有引用计数机制 |
| `code/kern/mm/pmm.h` | 已声明 `copy_range(..., bool share)`，已有 `page_ref*` 和 `pte_create` | 原有签名优先保留；明确 `share` 参数语义 |
| `code/kern/mm/mmu.h` | Sv39 PTE 权限位与 `PTE_SOFT=0x300` 已定义 | A2 从 RSW 软件保留位中选取一个空闲位用于 COW |
| `code/kern/mm/vmm.h` | 已有 `mm_count`、`mm_lock`、`VM_READ/WRITE/EXEC`；没有实际 `do_pgfault` 声明 | A2 声明独立的 COW fault 接口；无需引入交换分区或完整 demand paging |
| `code/kern/trap/trap.c` | 目前尚无用户 ecall 分发；未识别异常仅打印并返回 | C2 负责 syscall 和普通非法访问处理；A2 增加 Store Page Fault 的 COW 分支 |
| `code/kern/syscall/syscall.c` | 分发表已出现，但处理函数尚未接通 | 由 C 实现 `sys_fork` 等；A 不接管 |
| `code/user/` | 已有 `exit.c`、`forktest.c`、`forktree.c`、`waitkill.c` 等 | 增加独立的 A1/A2 测试程序，不修改官方用例以迁就实现 |

尤其需要注意：当前默认用户程序为 `hello`，B 的 `load_icode` 会建立 ELF 映射并预先分配用户栈（256 页定义、其中 1 页为 guard，实际 255 页），`init_main` 最后会验证进程数及内存回收。当前 C2 尚未完成，不能将整机暂时无法编译或无法完成用户测试直接归因于 A；先确认具体报错所在模块。不要为绕开 C2 而提交临时 syscall/do_exit stub。

## 二、协作边界与开发顺序

```mermaid
flowchart LR
    C1[已有 C1 基线] --> A1[A1 普通 fork]
    C1 --> B[B1/B2 已合入]
    C1 --> C2[C2 syscall 与 exit]
    A1 --> I[必做联合验证]
    B --> I
    C2 --> I
    I --> A2[A2 COW 实现]
    I --> C3[C3 双 GDB]
    A2 --> F[全量回归与交叉验证]
    C3 --> F
```

### 1. 接口约定

| 对接人 | 对接接口 | 必须对齐的约定 |
| --- | --- | --- |
| C | `sys_fork`、`exception_handler`、`syscall` | 用户 ecall 的 `tf->epc` 先加 4，再分发 `do_fork(0, tf->gpr.sp, tf)`；父返回值写入父 `tf->gpr.a0`，子返回值由 `copy_thread` 单独设置 |
| B | `alloc_proc`、`kernel_thread`、`copy_thread` | `kernel_thread(..., CLONE_VM)` 的无用户 `mm` 路径保留；传入的 stack 为 0 时沿用现有内核线程栈约定；用户 fork 必须使用原用户 SP |
| B/C | `do_execve`、`do_exit`、`do_wait` | 每个进程持有的 `mm` 引用只减少一次；仅最后一个持有者执行 `exit_mmap → put_pgdir → mm_destroy`；释放活动页表前切换至内核页表 |
| B | `do_wait` / `copy_to_user` | waitpid 的退出码可能写入 COW 用户栈；A2 负责扩展用户写入 helper，B 的失败返回和先写退出码再回收子 PCB 的语义保持不变 |
| C | `trap.c` 的 Store Page Fault | A2 只在合法的用户 COW 写故障上返回成功；其余交给 C 的非法访问处理，禁止返回原指令形成死循环 |

A1 可先独立实现并静态检查，实际端到端用户程序验收依赖 C2。A2 与 C3 并行时，尽量保持 C3 的调试基准为已经通过的 A1 版本；COW 的异常分支以小提交交给 C 合并，避免同时重写整个 `exception_handler`。

### 2. 分支管理

从仓库根目录执行，以下分支名为建议名称，若已有个人工作分支则使用原有分支。

```bash
git status --short
git fetch origin
git switch lab5
git pull --ff-only origin lab5
git rev-parse HEAD
git switch -c work/lab5/a1-fork
```

A1 独立提交、联调后合入 `lab5`。再从含 A1/B/C2 的实际集成提交创建 `work/lab5/a2-cow`。已经有未提交修改时不要强制切换或清空目录。提交时保留 `lab5 function3` 等原有注释，将 `YOUR CODE` 替换为本人学号（不要猜测学号）。不要覆盖 B/C 已填写的标记。

## 三、A1：普通 fork

### 1. 复制模型与执行链

在 Lab4 中，内核线程通过 `do_fork` 创建 PCB、内核栈和执行上下文，通常不需要独立的用户地址空间。Lab5 的用户 `fork()` 需要在此基础上复制父进程的用户空间。父子进程的用户虚拟地址相同，页表和所指向的物理页不同。两者的内核高地址映射仍可共享，不能复制或回收公共内核页表。

```mermaid
flowchart TD
    A[用户 fork / ecall] --> B[C: epc += 4 / sys_fork]
    B --> C[do_fork: PCB 与内核栈]
    C --> D{父进程 mm}
    D -->|NULL| E[保留内核页表]
    D -->|CLONE_VM| F[共享 mm / mm_count + 1]
    D -->|普通 fork| G[新 mm 与根页表]
    G --> H[dup_mmap: 复制 VMA]
    H --> I[copy_range: 逐页复制与映射]
    E --> J[copy_thread: 子 trapframe 与 context]
    F --> J
    I --> J
    J --> K[分配 PID / 接入哈希表和进程树]
    K --> L[wakeup_proc]
    L --> M[父返回 PID]
    L --> N[子被调度: forkret / sret / 返回 0]
```

`mm_count` 表示多少 PCB 共用同一个 `mm_struct`，`page_ref` 表示物理页被多少有效映射等引用持有。普通 fork 新建 mm；`CLONE_VM` 共享 mm，不需要额外为每个 PTE 增加 `page_ref`。后续 COW 仍然新建 mm，只共享数据页。这三个概念必须分开。

### 2. A1.1 实现 `copy_range`

位置：`code/kern/mm/pmm.c` 中 `//lab5 function3 YOUR CODE` 标记。该函数只处理 `[start,end)` 内已存在的用户 4 KiB 映射；签名保持 `int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)`。

A1 普通 fork 由 `dup_mmap` 固定传入 `false`。`share=true` 不等同于 `CLONE_VM`；A1 不需要产生共享可写页，可明确返回不支持的错误，A2 再将该参数接为 COW 模式（若有其他实际调用者，先核对其契约）。

实现要点：

1. 验证参数、页对齐、用户地址范围；不得复制高地址内核映射或大页。`get_pte(from, va, 0)` 只查询，禁止为父进程创建缺失页表。
2. 源 PTE 不存在时跳过，空叶子项同样跳过；可逐页遍历，后续有必要再按 `PTSIZE` 跳过空页表。禁止因为 VMA 存在就为所有空洞分配页面；guard 页不能被意外映射。
3. 仅复制合法有效的用户叶子 PTE。提取 `PTE_U | PTE_R | PTE_W | PTE_X`（如需保留 A/D，明确与现有硬件管理约定一致）；不得直接将整个 PTE 作为 `perm`，否则会污染目标物理页号。Sv39 可写页必须同时可读。
4. `alloc_page()` 获得新物理页，通过 `page2kva` 访问源页和新页，复制完整 `PGSIZE` 字节，再 `page_insert(to, newpage, va, perm)`。不得通过当前用户虚拟地址直接 memcpy 到尚未激活的子地址空间。
5. 新页映射成功后由 `page_insert` 增加引用计数，无需手动再加一次。映射失败则释放本次未映射的新页并返回错误。之前成功的映射由上层统一回收。

```text
copy_range(to, from, start, end, share):
    检查范围、对齐、参数与 A1 share 契约
    for va in [start, end) step PGSIZE:
        src_pte = get_pte(from, va, false)
        if src_pte 不存在或无效: continue
        验证有效用户叶子映射
        old = pte2page(*src_pte)
        perm = *src_pte & USER_LEAF_PERMISSION_MASK
        new = alloc_page()
        if new == NULL: return -E_NO_MEM
        memcpy(page2kva(new), page2kva(old), PGSIZE)
        ret = page_insert(to, new, va, perm)
        if ret != 0:
            free_page(new)
            return ret
    return 0
```

现有 `page_insert` 已处理同一物理页重复插入时的引用计数抵消，以及替换旧页时的删除和 TLB 刷新。A1 应复用它，而不是另写一套 PTE 更新逻辑。目标为全新的子页表，若发现目标已有有效用户映射，应视为复制契约错误，避免无意覆盖。

### 3. A1.2 实现 `dup_mmap`

位置：`code/kern/mm/vmm.c` 的模块三标记。调用者已创建 `to` 和根页表，父 `from` 的 mm 锁由上层持有。遍历 `from->mmap_list`，逐个新建 VMA，复制其区间与 `vm_flags`，通过 `insert_vma_struct(to, new_vma)` 维护有序链表和 `map_count`。新 VMA 的 `vm_mm` 必须指向子 mm，不能把父 VMA 的链表节点整体 memcpy 过去。

每个新 VMA **先插入子 mm，再调用 copy_range**。这样即便复制到一半失败，`exit_mmap(to)` 也能遍历到当前区间并解除已经建立的映射，然后释放空页表。

```text
dup_mmap(to, from):
    for old_vma in from.mmap_list:
        vma = vma_create(old_vma.vm_start, old_vma.vm_end, old_vma.vm_flags)
        if vma == NULL: return -E_NO_MEM
        insert_vma_struct(to, vma)
        ret = copy_range(to.pgdir, from.pgdir, vma.vm_start, vma.vm_end, false)
        if ret != 0: return ret
    return 0
```

不需要复制 `mmap_cache`、`mm_count`、锁或交换管理私有数据。它们由 `mm_create` 初始化并在子 mm 后续运行时独立维护。

### 4. A1.3 更新 `copy_mm`

位置：`code/kern/process/proc.c`，当前实现只有 `assert(current->mm == NULL)`。将其扩充为三条路径：

| 父 mm / flags | 子 mm | 子 pgdir（物理地址） | 资源引用 |
| --- | --- | --- | --- |
| `current->mm == NULL` | NULL | `boot_pgdir_pa`（沿用 alloc_proc 默认值） | 不分配用户 mm |
| 父 mm 非空且 `clone_flags & CLONE_VM` | 指向父 mm | `PADDR(oldmm->pgdir)` | `mm_count_inc(oldmm)` 一次 |
| 父 mm 非空且普通 fork | 新 mm | `PADDR(newmm->pgdir)` | 新 mm 引用从 0 变 1；用户页分别建立映射 |

普通复制的严格顺序：`mm_create → setup_pgdir → lock_mm(oldmm) → dup_mmap → unlock_mm(oldmm) → mm_count_inc → 设置 proc->mm / proc->pgdir`。`setup_pgdir` 已把 `boot_pgdir_va` 拷贝到新根页表，因此保留共享内核映射；无需额外创建一份内核地址空间。

```text
copy_mm(flags, proc):
    old = current.mm
    if old == NULL: return 0
    if flags & CLONE_VM:
        mm_count_inc(old)
        proc.mm = old
        proc.pgdir = PADDR(old.pgdir)
        return 0

    mm = mm_create()
    if mm == NULL: return -E_NO_MEM
    ret = setup_pgdir(mm)
    if ret != 0:
        mm_destroy(mm)
        return ret
    lock_mm(old)
    ret = dup_mmap(mm, old)
    unlock_mm(old)
    if ret != 0:
        exit_mmap(mm)  # mm_count == 0
        put_pgdir(mm)
        mm_destroy(mm)
        return ret
    mm_count_inc(mm)
    proc.mm = mm
    proc.pgdir = PADDR(mm.pgdir)
    return 0
```

共享 mm 引用计数的更新与最后一次释放应在单 hart 的一致临界区约定下进行，与 C 的 `do_exit` 对齐。不要在持锁状态下执行主动 `schedule()`；现有 `lock_mm` 若竞争会调度，因此不要随意扩大中断关闭范围并引入锁顺序反转。A2 需要另外处理 `do_wait` 已关闭中断时的用户写入路径。

### 5. A1.4 完善 `do_fork` 并复核 `copy_thread`

现有 `do_fork` 已具备正确的主干，重点是填充 Lab5 语义及验证，而不是整体重写：

- 保留 `MAX_PROCESS` 检查、`alloc_proc`、`proc->parent = current`、`setup_kstack`、`copy_mm`、`copy_thread` 顺序。
- PCB 初始状态为 `PROC_UNINIT`，直到准备完成才公开 PID、哈希表和父子链。现有 `set_links` 已添加 `proc_list` 并增加 `nr_process`，不得再重复 `list_add` 或 `nr_process++`。
- `get_pid → hash_proc → set_links` 在中断保护下执行，随后 `wakeup_proc` 使其可运行；若担心发布与唤醒之间的状态，和 C 统一原子边界，不能先唤醒后设置 PID。
- 对于正常 fork，子 `trapframe` 位于独立内核栈顶，`epc` 已由 C 的 ecall 处理前移；子 `a0=0`，子用户 `sp` 等于父用户 `sp`，`context.ra=forkret`，`context.sp=子 tf`。不要复制父的整个内核栈或父 `context`。
- 当前 `copy_thread` 使用 `esp != 0 ? esp : (uintptr_t)proc->tf`，这是 B 的内核线程约定；正常用户 fork 必须传真实非零用户 SP。异常的零用户 SP 不应被无条件替换成内核栈地址；若需要处理，按 `tf->status & SSTATUS_SPP` 区分来源并与 B 核对，不改变合法内核线程行为。
- `do_fork` 成功返回子 PID，由 C 写回父 trapframe。子第一次被调度时通过 `proc_run → switch_to → forkret → forkrets → __trapret → sret` 从下一条用户指令开始执行。
- 如需复制进程名，使用已有 `set_proc_name` 并与实验既有行为保持一致；不复制 `PF_EXITING`、退出码、等待状态或链表节点。

失败回滚顺序：PCB 分配失败直接返回；内核栈分配失败释放 PCB；mm 复制失败先由 `copy_mm` 释放部分 mm，再由 `do_fork` 释放内核栈和 PCB。当前最后的发布步骤没有可失败分配；若新增可能失败的步骤，必须补齐 mm 引用回滚及已发布进程关系的解除。失败时父进程、`nr_process`、空闲页和进程树保持一致。

### 6. A1 独立验收标准

| 检查点 | 预期 |
| --- | --- |
| 内核线程 `idle → init → user_main` | 无用户 mm 时不触发断言，使用 boot 页表，现有启动保持正常 |
| 普通 fork | 父子 PID 不同，父返回正 PID，子返回 0，子 `parent` 正确 |
| 地址空间 | 父子 `mm`、根页表、用户数据页物理地址不同；对应虚拟地址和内容相同 |
| 用户栈/全局变量 | 父子各自修改后互不影响；用户只读/执行权限不变 |
| 重复 fork 与失败 | 多次创建和回收不泄漏；中途 OOM 不发布半成品进程 |
| 等待回收 | `waitpid` 得到正确退出码；`init check memory pass.`；再次 wait 同一子进程失败 |

A1 完成并通过与 B/C 的联合验证之后提交，记录该提交 SHA，作为 A2 的对照基准。

## 四、A2：COW 写时复制

### 1. 设计目标与实现范围

普通 fork 会立即复制每个物理页，即使子进程很快退出或者 exec 替换程序也要付出复制代价。当前 `load_icode` 预先分配 255 个用户栈页，因此这个代价尤其容易观察。COW 只复制页表和 VMA，暂时共享数据页；只有发生合法写入时才分配新物理页。

本实验以当前单 hart、无交换管理、私有用户地址空间为范围。不引入 Linux 的 mmap 文件映射、反向映射、复杂页锁或 SMP shootdown。`CLONE_VM` 仍表示共享整个 mm，与普通 fork 的 COW 模式不同。

建议保留 A1 的普通复制路径，A2 通过一个明确的编译期开关（例如 `LAB5_COW`，默认开启，关闭时走 A1）选择 `dup_mmap` 中传给 `copy_range` 的 `share` 参数。若不需要长期保留开关，也可通过 A1 的独立提交做对照；不要维护两套 `do_fork` 或 `copy_mm`。以下以 `share=true` 表示普通 fork 的 COW 复制，而非允许两个独立 mm 持续共享可写数据。

### 2. PTE 状态与权限约定

在 `code/kern/mm/mmu.h` 中检查 `PTE_SOFT` 的使用情况，确认没有占用后使用 RSW 的 bit 8：

```c
#define PTE_COW 0x100
```

`PTE_SOFT` 是软件保留位掩码（`0x300`），不是物理地址的一部分；现有 `PTE_ADDR` 已掩去低 10 位。`pte_create` 可携带该权限位，`page_insert` 也不会主动过滤它。禁止使用 `Page.flags` 作为唯一的 COW 标记：同一个物理页可能被多个 PTE 映射，而写时复制的权限取决于每个映射。

| 页面类型 | fork 前 PTE | COW fork 后 PTE | 写入行为 |
| --- | --- | --- | --- |
| 普通可写数据页/栈页 | `U,R,W,V` | 父子均 `U,R,V,COW`，清除 W | 合法写入触发 COW 分离 |
| 已处于 COW 的页（再次 fork） | `U,R,V,COW` | 父、子均保留 COW | 继续按引用计数分离 |
| 原本只读页 | `U,R,V` | 父子仍只读，无 COW | 拒绝写入 |
| 执行页 | `U,X,V` 或 `U,R,X,V` | 保留原权限，无 COW（除非原本具有合法写权限） | 不擅自赋予写权限 |
| 无有效映射/guard | 无 | 无 | 普通非法访问 |

VMA 中的 `VM_WRITE` 不变。它表达的是该地址区间允许的语义；PTE 的 W 位表达 CPU 当前能否直接写入。两者的差异正是 COW 的触发条件。始终满足 `PTE_COW ⇒ !PTE_W`；恢复可写必须同时验证 VMA 和 PTE 两层权限。

### 3. A2.1 扩展 `copy_range`

在 A1 的源 PTE 查询、区间遍历、权限提取基础上增加 COW 分支。对有效用户叶子页：

- 原可写页：父与子都映射旧物理页，两个 PTE 都清除 `PTE_W`、设置 `PTE_COW`。
- 已经 COW 的页：保持原 COW 标记，不再复制物理页。
- 原本只读页：直接共享只读物理页，但不设置 COW。
- 建立子 PTE 时由 `page_insert` 负责增加 `page_ref`；父 PTE 只改权限，不增加引用计数。修改父 PTE 后必须刷新 TLB，不能仅依赖稍后进程切换。

```text
copy_range(..., share=true):
    for 每个有效用户叶子映射 va:
        old = pte2page(*parent_pte)
        perm = 提取合法权限与 COW 软件位
        if perm 包含 W 或 COW:
            perm = (perm & ~PTE_W) | PTE_COW
        ret = page_insert(child_pgdir, old, va, perm)
        if ret != 0: return ret
        if 父 PTE 原来可写:
            *parent_pte = (*parent_pte & ~PTE_W) | PTE_COW
            tlb_invalidate(parent_pgdir, va)
    return 0
```

对子页插入与父页降权这段短临界操作，禁止中途调度或让其他执行者访问半更新的共享映射；在本实验单 hart 上，结合 mm 锁与必要的短中断保护即可。子 PCB 尚未发布，不会运行。父 mm 的修改和读写访问者均须遵循相同的同步约定。

**失败回滚策略（建议采用）：** 若某页共享成功后，后续页复制失败，由 A1 的 `exit_mmap` 回收所有已建立的子映射。父页可能保留 `COW=1, W=0, ref=1`，这是合法状态，下一次写入时原地恢复 W，不会复制或丢失数据。无需额外实现父页权限回滚日志，但必须测试这一情况并在报告中解释。若希望失败后父 PTE 完全恢复原样，可进一步采用完整事务日志；这不作为本次必要要求。

### 4. A2.2 实现 COW 写缺页处理

建议在 `code/kern/mm/vmm.c` 新增 `int cow_resolve_write(struct mm_struct *mm, uintptr_t addr)`，在 `vmm.h` 声明。该接口的具体名字可以调整，职责必须稳定：验证指定虚拟地址的合法写权限，并处理一个存在的 COW 映射。它不分配不存在的普通页面，不处理读缺页或指令缺页。

输入地址来自 trapframe 的 `tf->tval`（故障虚拟地址），不要误用 `tf->epc`（发生故障的指令地址）。先按页对齐，但 VMA 合法性需要以原地址判定。对单 hart 采用一个不睡眠的临界操作版本，保证 VMA、PTE、引用计数检查到更新之间不发生调度；如需区分持锁版本与公开入口，明确谁负责加锁，禁止重复获取同一把锁。尤其不能在 `do_wait` 已关中断、正在持有状态转换临界区时调用可能 `schedule()` 的 `lock_mm`。

检查顺序：

1. `mm != NULL` 且原地址在用户范围，`find_vma` 返回包含地址的 VMA，VMA 允许 `VM_WRITE`，满足 guard 规则。
2. `get_pte(mm->pgdir, va, false)` 返回合法 `PTE_V | PTE_U` 的 4 KiB 叶子映射，且 `PTE_COW=1`、`PTE_W=0`、`PTE_R=1`。非 COW 或本来只读的页不能通过此函数升权。
3. `old = pte2page(*pte)`；检查 `page_ref(old) > 0`。
4. 若引用计数为 1：当前是唯一映射，无需复制物理页。直接清除 COW、设置 W，保留其余合法位并刷新 TLB。
5. 若引用计数大于 1：分配新物理页，复制完整 `PGSIZE` 字节，使用 `page_insert` 将当前映射改为新页并恢复 W、清除 COW。现有 `page_insert` 会对新页增引用并对旧页减引用，不要重复操作。
6. 分配或插入失败时保持原有映射有效、释放尚未映射的新页，返回错误。trap 层对失败的用户故障执行合法的退出处理；不能返回并无限重复同一条写指令。

```text
cow_resolve_write(mm, addr):
    进入不发生调度的临界区
    验证原地址、VMA 和 PTE_COW / W / U / V / R
    va = ROUNDDOWN(addr, PGSIZE)
    old = pte2page(*pte)
    perm = 提取原权限，设置 W，清除 COW
    if page_ref(old) == 1:
        *pte = (*pte | PTE_W) & ~PTE_COW
        tlb_invalidate(mm.pgdir, va)
        return 0
    new = alloc_page()
    if new == NULL: return -E_NO_MEM
    memcpy(page2kva(new), page2kva(old), PGSIZE)
    ret = page_insert(mm.pgdir, new, va, perm)
    if ret != 0: free_page(new)
    return ret
    # 所有返回路径恢复进入前的中断状态
```

本函数不得通过不受控的用户 VA 写入旧页。复制使用 `page2kva`，此时尚未对用户可见的新物理页可以由内核直接初始化；完成后才替换用户映射。

### 5. A2.3 接入异常处理

位置：`code/kern/trap/trap.c`。应在 C2 已实现的 `exception_handler` 上增加一条独立分支，而不是替换原有 syscall、illegal instruction、breakpoint 等逻辑。

RISC-V 的异常类型中，Store/AMO Page Fault 的编号为 15（优先使用仓库现有 `CAUSE_STORE_PAGE_FAULT` 或实际同义宏；核对 `libs` 中异常号定义后再编码）。只有来源为 U 态且满足 COW 合法条件的写缺页才尝试修复：

```text
case STORE_PAGE_FAULT:
    if !trap_in_kernel(tf) and current != NULL and current.mm != NULL:
        ret = cow_resolve_write(current.mm, tf.tval)
        if ret == 0:
            return                 # 不改变 tf.epc
        走 C 已实现的用户异常终止路径
    else:
        走内核异常诊断路径      # 非预期 S 态异常不能默默返回
```

`ecall` 是已经被内核执行的请求，因此 `epc += 4`；COW 写故障则是写指令尚未成功执行，修复映射后必须重试原指令，**绝不能对其执行 `epc += 4`**。不允许将所有 store fault 一概当作 COW，也不要把 load fault/instruction fault 接入写权限恢复函数。

### 6. A2.4 内核向用户空间写入：必须覆盖 `copy_to_user`

这是当前分支特有的重要对接点。B 的 `do_wait` 在持有中断保护的情况下调用 `copy_to_user(current->mm, code_store, &child->exit_code, sizeof(*code_store))`。现在 `copy_to_user` 只检查 VMA 后直接 `memcpy(dst, src, len)`，但 COW 后用户页可能只读；简单地允许 S 态 fault 自动变可写会混淆内核 bug 和合法用户写入，也可能绕过 COW。

建议改成显式处理：

1. 对整个目标区间做 `user_mem_check(mm, dst, len, true)`，排除溢出、非法区间、只读 VMA 和 guard。对于 `mm == NULL` 保留原有内核地址检查及复制行为。
2. 对区间覆盖的每个页面检查有效用户叶子 PTE。如果已有 `PTE_W` 且非 COW，可以写入；若为 COW，调用 `cow_resolve_write` 完成分离；其余情况返回 false。先准备全部页面再写数据，以免跨页写到一半才发现下一页无权限。前一页已经完成合法的 COW 分离是允许的，即使后续页准备失败也不应写入用户内容。
3. 推荐通过每页 `page2kva` 加页内偏移进行分段复制，避免依赖 `SUM` 和活动页表；分段写入之前仍必须检查用户映射权限并重新查询最终 PTE，不能通过内核直接映射绕过只读/COW 约束。若选择保留用户 VA 的 memcpy，则必须保证当前 mm 已激活、SUM 约定正确且所有目标页已可写。
4. 保证检查、分离和实际写入不会被其他 mm 修改者打断。当前是单 hart，`do_wait` 可能已关闭中断，采用保存并恢复原中断状态的无睡眠路径，不新增会调度的锁操作。

```text
copy_to_user(mm, dst, src, len):
    检查区间和 VMA 写权限
    if mm == NULL: 按原内核地址路径复制并返回
    在约定的临界区中:
        for 每个被覆盖的用户页:
            查找有效用户叶子 PTE
            if COW: 调用不睡眠的 COW resolver
            if 不可写或修复失败: return false
        for 每个页面上的实际写入片段:
            重新取得最终 PTE 和 Page
            memcpy(page2kva(page) + offset, src + done, chunk)
    return true
```

同时审计 `copy_from_user`、B 的 `do_execve` 直接读取用户 ELF 以及 C 的系统调用用户指针路径：读 COW 页不会要求分离，但必须确认 PTE 存在且具备读取权限；不能单凭 VMA 判断后访问缺失映射。若发现既有非法用户指针处理问题，单独记录并与 B/C 合并修复，不借 A2 大范围改写 exec 或 syscall。注意 `copy_from_user(..., writable=true)` 的 writable 是额外的语义权限检查，不代表它实际写用户内存。

### 7. A2.5 引用计数、退出与 exec

`page_ref` 统计映射引用，`mm_count` 统计 mm 持有者，二者不互相替代。举例：父进程的数据页 P 初始 ref=1；fork 后父子都引用 P，ref=2；子写入新页 Q 后，P.ref=1、Q.ref=1；父再次写 P 只需恢复 W；任一进程退出时通过 `page_remove_pte` 减引用，引用为 0 才释放物理页。

现有 `exit_mmap` 先 `unmap_range` 再 `exit_range`，`page_remove_pte` 已实现引用归零回收。原则上无需为 COW 新建退出函数；需要检查 C 的 `do_exit` 和 B 的 `do_execve` 都正确切换至 boot 页表并降低 mm 引用计数。不得在 `do_exit` 中遍历 COW 页时直接 `free_page`，也不得在 `do_wait` 中重复释放已经清理的用户页。`do_wait` 只完成僵尸 PCB 与内核栈的最终回收，并将退出码写入父进程的合法用户地址。

### 8. 页面状态转换图（实验报告素材）

以下状态从单个用户 PTE 的角度描述；物理页引用数可能因其他映射变化而改变。普通只读状态与 COW 状态始终区分。

```mermaid
stateDiagram-v2
    [*] --> PrivateRW: 初始可写映射
    [*] --> ReadOnly: 初始只读映射
    PrivateRW --> SharedCOW: fork / 清 W 置 COW
    SharedCOW --> SharedCOW: 再次 fork / 增引用
    SharedCOW --> PrivateRW: 写入且 ref 大于 1 / 新页
    SharedCOW --> LoneCOW: 其他映射解除 / ref 变 1
    LoneCOW --> PrivateRW: 写入 / 原地恢复 W
    LoneCOW --> SharedCOW: 再次 fork
    ReadOnly --> ReadOnly: fork / 共享但不置 COW
    ReadOnly --> InvalidWrite: 非法写入 / 拒绝
    PrivateRW --> Unmapped: exit 或 exec
    SharedCOW --> Unmapped: exit 或 exec / 减引用
    LoneCOW --> Unmapped: exit 或 exec
    ReadOnly --> Unmapped: exit 或 exec
    InvalidWrite --> Unmapped: 终止进程
    Unmapped --> [*]: 引用归零才释放物理页
```

对于 ref>1 的写分离，旧物理页的其他映射保持不变；最后一个旧映射可能成为 `LoneCOW`，等它写入时再恢复权限。COW 不是把所有映射同时改回可写。

## 五、Dirty COW 扩展分析与实验验证

原实验要求参考 [Dirty COW](https://dirtycow.ninja/)，分析能否在 ucore 中模拟这一错误并说明解决方案。Dirty COW（CVE-2016-5195）的核心涉及 Linux 对私有只读映射进行写时复制与内核获取/写入页面过程中发生竞态，导致本应受保护的底层页面被错误修改。当前教学内核没有 Linux 对应的文件映射、`get_user_pages`、`madvise` 等完整机制，因此不能宣称原漏洞已经在 ucore 中真实复现，也不能仅凭单 hart 就声称不存在所有竞态。

建议做与本内核直接相关的、受控的权限与状态一致性实验：

| 验证点 | 实验设计 | 预期 |
| --- | --- | --- |
| 只读保护 | 让测试子进程尝试写入本来只读的映射（先确认 ELF 与实际 PTE 权限） | 子进程被终止，父进程对应页面未改变 |
| 内核用户写入 | `waitpid` 的退出码存入父进程仍为 COW 的合法页 | 写入前显式解除 COW，其他进程映射的原内容不变 |
| 写权限检查与页生命周期 | 在受控内核测试中检查已解除映射、原只读映射、COW 映射三个状态，再尝试 resolver | 仅合法 COW 可以恢复写权限，失效映射不复活 |
| 失败与再入 | 模拟 COW 分配失败并检查旧映射及引用计数；重复 fork/exit 后再次写入 | 不泄漏、不越权、不出现无效引用 |

报告中分别说明 Linux 原漏洞的适用条件、本实验能够验证的同类权限一致性问题、现有的防护设计（VMA+PTE 双重校验、修改前分离、引用计数与页表更新一致、TLB 刷新、单 hart 不睡眠临界区）以及本次不覆盖的 SMP 和文件映射条件。若老师明确要求演示错误状态，可用测试专用的合成页和断言对比错误权限判定与正确判定，不能将故障注入逻辑混入默认内核。无需移植 Linux 漏洞利用程序。

## 六、测试与验收方案

### 1. 测试环境及构建方式

仓库的 `code/Makefile` 已实现 `build-%`、`make qemu` 和 `make grade`。其中 `build-%` 会用 `TEST/TESTSTART/TESTSIZE` 选择 `user_main` 执行的用户程序，新增 `code/user/*.c` 会被构建规则扫描。`run-%` 使用 Spike，`run-nox-%` 使用另一套磁盘参数，因此本方案使用 `make build-<name>` 后直接按当前 QEMU loader 参数启动，避免命令不匹配。

从仓库根目录执行（使用组内已配置的 RISC-V GCC、QEMU 与 GDB；C1 记录使用 QEMU 4.1.1）：

```bash
cd code
riscv64-unknown-elf-gcc --version
qemu-system-riscv64 --version
riscv64-unknown-elf-gdb --version
mkdir -p ../report/records/task-a
set -o pipefail
make clean
make -j4 2>&1 | tee ../report/records/task-a/build.log
```

预期：构建退出码 0，生成 `bin/kernel` 和 `bin/ucore.img`。在 C2 未合入前，若仍报 syscall handler 未声明、`do_exit` 未完成等，记录为依赖阻塞，先完成 A 的代码及独立验证，不修改其他成员模块。

### 2. 单个用户用例的运行命令

```bash
# 在 code/ 目录执行；每个用例串行运行，保留日志
case_name=exit
make build-"$case_name"
# init_main 在完成检查后持续调度，timeout 退出 124 可能是正常现象
rc=0
timeout 30s qemu-system-riscv64 -machine virt -m 128M -nographic \
    -bios default -device loader,file=bin/ucore.img,addr=0x80200000 \
    </dev/null > "../report/records/task-a/$case_name.log" 2>&1 || rc=$?
printf 'qemu exit=%s\n' "$rc"
rg -n 'kernel_execve|pass\.|panic|assert|all user-mode processes|init check memory' \
    "../report/records/task-a/$case_name.log"
```

预期 `exit pass.`、`all user-mode processes have quit.`、`init check memory pass.`；日志没有意外 panic/断言或持续重复同一异常。超时本身不是通过条件；必须出现对应程序成功标记及内存检查标记。若 30 秒不足，依据 QEMU 实际速度增加时限。每次切换编译期开关需 `make clean`，避免复用旧对象；普通 `build-%` 自带 `touch` 机制以切换 TEST。

### 3. A1 专项测试

新增 `code/user/fork_isolation.c`（建议命名）。利用 `volatile` 全局变量、局部变量及两个页边界上的数据，验证子进程读到 fork 时的数据，修改后退出，父进程原值不变；再通过父写入、子读取与调度顺序进行双向验证。使用 `waitpid` 检查退出码，不能仅依靠串口输出顺序判断父子是否真的隔离。

```c
/* 示例骨架：使用仓库已有 ulib/stdio/assert 接口 */
#include <ulib.h>
#include <stdio.h>
static volatile int global_value = 10;
int main(void) {
    volatile int stack_value = 20;
    int pid = fork(), code = 0;
    assert(pid >= 0);
    if (pid == 0) {
        assert(global_value == 10 && stack_value == 20);
        global_value = 100;
        stack_value = 200;
        assert(global_value == 100 && stack_value == 200);
        exit(37);
    }
    assert(waitpid(pid, &code) == 0 && code == 37);
    assert(global_value == 10 && stack_value == 20);
    assert(waitpid(pid, &code) != 0);
    cprintf("fork isolation pass.\n");
    return 0;
}
```

在此骨架外，补充父先写、子后读的顺序受控用例（可通过内核测试或确认调度规则的 GDB 断点实现，不把 `yield` 次数当作一般同步原语）、同页权限复制以及跨页数据复制检查。

| 测试 | 命令中的用例名 | 结果要求 |
| --- | --- | --- |
| 现有父子退出/等待 | `exit` | `exit pass.`，退出码正确 |
| 32 子进程 | `forktest` | `forktest pass.`，无过早/过多 wait |
| 进程树与孤儿回收 | `forktree` | 合法的树输出、init 全部回收；不要求固定调度输出顺序 |
| 自定义父子隔离 | `fork_isolation` | `fork isolation pass.` |
| C/B 交叉回归 | `hello`、`yield`、`waitkill`、`spin`、`badarg` | 依据原用例断言与输出，调度、退出、非法参数不回归 |

所有正常结束的自定义用例都要求 `init check memory pass.`。负向用例应由内核正确终止故障子进程而非 panic 整机，父进程能继续运行并回收。

### 4. A2 专项测试矩阵

建议新增 `code/user/cow_basic.c`、`cow_multi.c`、`cow_wait.c`、`cow_readonly.c`、`cow_reclaim.c`，可按实现需要合并成较少文件。用户用例证明行为正确，GDB/内核受控探针证明实际共享及复制机制；仅观察父子输出一致不能区分普通 fork 和 COW。

| 编号 | 验证对象 | 测试与预期 |
| --- | --- | --- |
| T1 | fork 后立即共享 | 在 `do_fork` 成功但子未运行时，选全局数据页检查父/子 PTE 的 PPN 相同、W=0、COW=1、ref=2；mm 与页表根不同 |
| T2 | 子先写 | 子首次修改指定全局页，故障前后 PPN 从共享变为不同；父原数据不变，子数据正确，ref 各为 1 |
| T3 | 父先写 / TLB | 在 fork 前预热父数据页 TLB；让父在子运行前写入，必须出现合法 COW 分离，子仍读旧值。用 GDB 控制顺序，避免只依赖 yield |
| T4 | 最后一个引用优化 | 子先退出，父仍处于 COW 且 ref=1；父写后 PPN 不变，W=1、COW=0，不分配数据页 |
| T5 | 多代 fork | 父、子、孙共享同页，引用逐步增加；不同写入者分离后相互不可见；全部退出后释放 |
| T6 | 原只读页与非法地址 | 写入实际 RX/R-only 页、guard、未映射页；拒绝写入、无死循环；父进程和内核继续运行 |
| T7 | 内核写 COW | `waitpid` 退出码位于仍共享的合法用户页；保持一个其他活跃子进程映射同页，验证其原值不变；GDB 确认写入前 ref>1 且确实走用户复制 helper |
| T8 | 跨页内核写入 | 受控内核测试让 `copy_to_user` 横跨两个合法 COW 页；两页均正确分离。第二页无效的负向情况返回 false，前页数据不应被部分写入 |
| T9 | 失败回滚 | 在测试专用副本中对 `copy_range` 中途分配或 `page_insert`、COW resolver 的分配注入失败；不发布半成品 PCB，无引用泄漏；父仍能合法写入 |
| T10 | 重复创建与回收 | 循环 fork/wait；未写即退出、写后退出、先退出父再回收子等情况；`init check memory pass.` |
| T11 | exec 后回收 | 在具备合法用户 exec 测试入口的情况下，COW 子执行新 ELF，旧页引用减少且父数据保持；若用户库尚未提供 exec 接口，用受控内核测试，记录验证范围 |
| T12 | 兼容性 | A1 全部用例、所有官方 grade 测试仍通过；`CLONE_VM` 共享整个 mm 的路径与内核线程路径仍正常 |

`cow_readonly` 不应假设某个 `const` 变量一定被放入只读段；用 `riscv64-unknown-elf-readelf -lW obj/__user_cow_readonly.out` 以及 GDB 的实际 PTE 观测确认。故障后由父等待并检查非正常退出，避免把 fault 循环误判为通过。测试 OOM 时建议在临时副本中使用确定性 failpoint，而非耗尽整机内存；提交前清理测试注入，或者显式隔离在仅测试编译启用的代码中。

### 5. GDB 观测与数据记录

仅需 guest GDB 即可验证 COW，无须与 C3 重复完成 QEMU 主机源码的双 GDB 调试。

终端一（`code/`）：

```bash
make build-cow_basic
make debug
```

终端二（`code/`）：

```bash
make gdb
```

建议断点：`copy_mm`、`copy_range`、`do_fork` 完成复制处、`cow_resolve_write`、`page_insert`、`page_remove_pte`。GDB 可以使用 `add-symbol-file obj/__user_cow_basic.out` 加载测试程序符号，确认全局数据页虚拟地址。注意 RV64 调试输出宽度，静态函数经优化可能被内联，必要时选源码行断点或对测试版本降低优化；不要在 GDB 中调用会改变 guest 状态的内核函数。PTE 地址可从源码局部变量或按 `PDX1/PDX0/PTX` 直接遍历内存得到。

记录表（实际执行后填写）：

| 时刻 | PID | VA | PPN | PTE_W | PTE_COW | Page.ref | 结果 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| fork 前 | | | | | | | |
| fork 后父映射 | | | | | | | |
| fork 后子映射 | | | | | | | |
| 首次写缺页进入 | | | | | | | |
| 写缺页完成 | | | | | | | |
| 另一映射解除后 | | | | | | | |

故障进入时记录 `tf->cause`、`tf->tval`、`tf->epc`，返回前确认 `epc` 没有被修改、PTE 可写且已刷新 TLB。用户态恢复后验证原写指令确实成功执行。

### 6. 全量评分与交叉验证

在 A1 集成版本、A2 集成版本分别执行：

```bash
cd code  # 若已在 code/ 则无需再次 cd
set -o pipefail
make grade 2>&1 | tee ../report/records/task-a/grade.log
```

当前 `make grade` 会复制代码到 `/tmp/lab5_grade`，调用 `tools/inject.py` 在临时副本注入内核测试，再执行 `tools/grade.sh`。不要修改官方测试的断言、判分规则或在正式 Makefile 中永久加入 `kern/test` / `test_lab5.h`，否则注入脚本可能拒绝执行。避免多个成员在同一机器同时运行该固定临时路径的评分。

通过标准：以脚本实际输出与退出码为准，所有必做用例均通过；另执行 A1/A2 自定义用例，因为官方 grade 不一定检测实际的 COW 共享行为。不要硬编码未核实的总分或提前填入通过结果。与 B 验证 `wait/exec`，与 C 验证异常处理、退出、进程状态和全量回归。

## 七、提交清单与实验报告

### 1. 建议提交粒度

| 提交 | 内容 | 检查点 |
| --- | --- | --- |
| A1-1 | `copy_range`、`dup_mmap` | 页权限、VMA、失败清理 |
| A1-2 | `copy_mm`、`do_fork` 适配及隔离测试 | 共享 mm 和独立 mm；子返回值；对接 C2 |
| A1-3 | 联合验收、实际日志 | 普通 fork、内存回收、grade |
| A2-1 | PTE_COW、COW fork 共享映射 | 共享 PPN、权限与 TLB |
| A2-2 | resolver、异常接入、`copy_to_user` | 首次写入、ref=1、waitpid、非法写入 |
| A2-3 | 扩展测试、回收、状态转换图和竞态分析 | 全量回归、报告与交叉验证 |

每个可独立验证的改动完成后及时提交；不要求为了提交数量刻意拆分不可编译的状态。最后执行：

```bash
git status --short
git diff --check
git diff --cached --check
# 在提交后，检查相对实际基线的所有变更
# git diff <A1或A2实际基线SHA>..HEAD --check
# git diff --stat <实际基线SHA>..HEAD
```

确认无未预期的编译产物、测试临时注入、错误日志泄漏或 B/C 文件整段覆盖。运行干净构建及测试，记录当前 commit SHA，再推送自己的工作分支并提交合并请求，交给 C 进行集成、B 汇总报告。

### 2. 报告交付建议

按照 `report/division.md`，A 负责模块三和 Challenge 1。建议把个人报告放在 `report/` 下（文件名与组内现有规范对齐），并准备：

- 模块三：介绍 `do_fork → copy_mm → dup_mmap → copy_range` 数据流；解释 PCB、trapframe、VMA、PTE 与引用计数的关系；说明失败回收路径。
- Challenge 1：普通复制与 COW 对比、权限和引用计数设计、页面状态转换图、写缺页流程、内核用户写入处理、Dirty COW 分析和适用范围。
- 实测证据：普通 fork 与 COW 各自的提交 SHA、测试命令、QEMU 输出、GDB 共享/分离记录、内存回收检查、失败场景结果。
- 性能对比（建议）：在同一用户程序、QEMU 内存和测量点下记录 fork 前后空闲页差值、数据页分配次数、首次写的额外分配。区分页表、PCB、内核栈等固定开销与用户数据页开销，不把总空闲页差直接解释为纯数据页数量。无需做复杂 benchmark。
- 保存真实使用的 spec 与 prompt，记录 AI 生成代码过程中实际遇到的 bug、诊断依据、修复及验证，交给 B 汇总；不要预先编造错误或实验结果。

### 3. 最终验收清单

- [ ] A1 四个核心函数完成，`lab5 function3` 标记及本人学号正确保留。
- [ ] A1 必做实验通过，与 C 联调完成；保留可复现的普通复制提交。
- [ ] COW fork 后存在实际共享物理页，父子 PTE 均降权，父 TLB 已刷新。
- [ ] COW 写缺页验证 VMA 与 PTE，正确重试原指令；ref>1 复制，ref=1 原地恢复。
- [ ] 原只读、非法地址、guard 仍拒绝写入；内核用户写入不会绕过 COW。
- [ ] 失败路径、再次 fork、退出/等待、exec 和页面回收均验证，或清楚记录实际阻塞。
- [ ] A2 集成后官方 grade 和自定义测试通过；B/C 完成交叉验证。
- [ ] 提交实际 spec/prompt、运行结果、状态转换图和 Dirty COW 分析。

## 八、依据与实施限制

- 仓库：[lab5 分支](https://github.com/LIZZYGREAT/Operation-System-Labs/tree/lab5)，本文核对提交：[3e159b1](https://github.com/LIZZYGREAT/Operation-System-Labs/tree/3e159b18c08d4ace03ec66d2e6c441e90424d2c5)。主要依据为 `report/division.md`、`report/c1-reproduction.md`、`code/kern/process/proc.c`、`code/kern/mm/{pmm,vmm}.{c,h}`、`code/kern/mm/mmu.h`、`code/kern/trap/trap.c`、`code/Makefile`、`code/tools/{inject.py,grade.sh}`。
- 原实验指导书与 requirements 的功能模块三、Challenge 1 为任务边界；COW 的具体软件位、helper 命名、失败后的单引用 COW 策略及测试文件名属于本方案的设计选择，而非原文强制规定。
- 本方案已静态阅读上述分支源码，没有执行仓库构建或 QEMU；文中的运行输出和测试结果均是验收预期。开发开始前需拉取最新分支，尤其核对 C2 是否已经合入、是否调整了异常处理和用户指针契约。
