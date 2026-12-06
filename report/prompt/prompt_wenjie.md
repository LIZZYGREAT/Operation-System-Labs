# Lab5 A1：用户进程复制提示词

负责人：甘文杰；学号：2412700。

## [PROMPT]

### 任务

请先阅读 Lab5 的进程管理和虚拟内存管理代码，结合 Lab4 已有的线程创建流程，完成用户进程的复制。主要是让子进程继承父进程的执行现场和用户地址空间，同时拥有独立的进程控制块、内核栈和物理页面，保证父子进程能够分别继续执行，且对各自数据的修改互不影响。

### 操作要求

以 `lab5` 分支现有框架为基础，主要修改 `code/kern/process/proc.c`、`code/kern/mm/vmm.c` 和 `code/kern/mm/pmm.c`，补全 `lab5 function3` 对应的 `do_fork()`、`copy_mm()`、`dup_mmap()` 和 `copy_range()`，保留实验标记，并按分工填写学号 `2412700`。

先理解 `mm_struct`、`vma_struct` 与页表、物理页之间的关系，再沿着 `do_fork()` 的执行过程分析每一层需要复制哪些内容。已有的内核线程创建逻辑、页表管理接口及父子进程关系维护应尽量复用。普通 fork 与共享地址空间的情况需要分别处理，本阶段先完成直接复制页面的实现，不提前引入 COW，也不直接覆盖 B、C 负责的程序加载、系统调用和进程退出功能。

### 输出要求

完成代码后，检查父子进程的返回值、用户栈、页表映射及数据隔离情况，记录进程创建失败时的资源处理结果。优先使用原有测试用例，并补充能够验证父子进程独立读写的用户程序。若完整运行依赖其他成员尚未完成的模块，请区分本模块问题与外部依赖，保留实际编译和测试输出。

## [RELY]

### 进程与地址空间结构

- `struct proc_struct` 保存进程的 PID、状态、内核栈、父子关系、Context、Trapframe 和地址空间信息。`proc->pgdir` 保存根页表的物理地址。
- `struct mm_struct` 管理进程的用户地址空间，包含 VMA 链表、根页表和 `mm_count`；`mm->pgdir` 是根页表的内核虚拟地址。
- `struct vma_struct` 描述合法的虚拟地址区间 `[vm_start, vm_end)` 及其访问权限，VMA 记录的区间和权限与具体物理页映射需要分别维护。
- `mm_count` 记录共享同一地址空间的进程数量，`page_ref()` 则反映物理页的映射引用情况。普通 fork 创建独立的地址空间，`CLONE_VM` 路径可以共享同一个 `mm_struct`。
- Lab5 的用户进程同时具有内核栈和用户栈。`copy_thread()` 在子进程内核栈上构造 Trapframe，并通过 `forkret()`、`forkrets()` 和 `__trapret` 完成首次执行时的现场恢复。

### 已有接口

- `alloc_proc()`、`setup_kstack()`、`put_kstack()`、`copy_thread()`：用于建立子进程的 PCB、内核栈和执行现场。
- `get_pid()`、`hash_proc()`、`set_links()`、`wakeup_proc()`：用于分配进程号、维护进程索引和父子关系，并使新进程进入可运行状态。
- `mm_create()`、`setup_pgdir()`、`vma_create()`、`insert_vma_struct()`：用于创建地址空间、根页表和虚拟内存区域。
- `lock_mm()`、`unlock_mm()`、`mm_count_inc()`、`mm_count_dec()`：用于地址空间的访问同步和引用维护。
- `get_pte()`、`pte2page()`、`alloc_page()`、`page2kva()`、`page_insert()`：用于查找源页面、复制页面内容及建立目标页表映射；`PTE_R`、`PTE_W`、`PTE_X` 和 `PTE_U` 描述页面权限。
- `exit_mmap()`、`put_pgdir()`、`mm_destroy()`：用于清理已经建立的用户映射、根页表及地址空间结构。`page_insert()` 与 `page_remove()` 已具备基本的物理页引用计数维护能力。

## [GUARANTEE]

保持现有公开接口与函数签名，完成：

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start,
               uintptr_t end, bool share);
```

保留原有内核线程创建路径和 `copy_thread()` 的基本语义。普通 fork 成功后，父进程得到子进程 PID，子进程从同一次系统调用中以返回值 0 继续执行。子进程的地址空间复制完成后才能接入进程索引并进入可运行状态。出现分配失败时，应返回相应错误并清理本次已申请的资源，不影响父进程原有的地址空间。

## [SPECIFICATION]

### copy_range

- **Pre-Condition**：源页表和目标页表已经建立，待复制区间为页对齐的合法用户地址区间，普通 fork 使用 `share=false`。
- **Post-Condition**：源区间中已映射的页面在目标页表中建立对应映射；普通复制路径使用不同物理页，页面内容和原有访问权限保持一致。
- **Case 1**：源地址存在有效用户页映射时，申请新物理页，复制完整页面内容，并在目标虚拟地址上建立映射。
- **Case 2**：源地址没有有效映射时跳过，不为原本未映射的地址额外分配数据页。
- **Case 3**：物理页或下级页表分配失败时返回错误，释放尚未成功映射的新页；已经建立的目标映射由上层统一清理。
- **Requirements**：复用已有页表和引用计数接口，保留源页面的访问权限，不修改父进程的映射，也不将 `CLONE_VM` 的地址空间共享语义与普通页面复制混淆。

### dup_mmap

- **Pre-Condition**：源地址空间有效，目标地址空间已初始化且尚未包含用户 VMA。
- **Post-Condition**：目标地址空间拥有与源地址空间对应的 VMA 和用户页映射，各 VMA 的地址区间、权限及所属 `mm_struct` 正确。
- **Case 1**：逐个遍历源 VMA，建立独立的目标 VMA，再调用 `copy_range()` 完成相应页面的复制。
- **Case 2**：VMA 创建或页面复制失败时返回错误，保证已经创建的区间和映射能够由 `exit_mmap()` 及后续清理流程完整回收。
- **Requirements**：保持 VMA 区间的有序性和非重叠性，不直接复制原链表指针或 `mmap_cache`。

### copy_mm

- **Pre-Condition**：子进程 PCB 已创建，当前进程为父进程。
- **Post-Condition**：子进程的 `mm` 和 `pgdir` 与实际地址空间一致，地址空间引用计数正确。
- **Case 1**：父进程没有用户地址空间时，沿用内核线程的启动页表，不申请新的用户地址空间。
- **Case 2**：设置 `CLONE_VM` 时，共享父进程的 `mm_struct`，增加 `mm_count`，并使用同一个根页表。
- **Case 3**：普通 fork 时创建独立的 `mm_struct` 和根页表，调用 `dup_mmap()` 复制用户地址空间，成功后再将其交给子进程。
- **Case 4**：复制过程中出现错误时，按已完成的初始化阶段清理目标 VMA、页面、页表及 `mm_struct`，同时恢复必要的锁状态。
- **Requirements**：区分 `mm->pgdir` 的内核虚拟地址与 `proc->pgdir` 的物理地址，避免释放仍被其他进程共享的地址空间。

### do_fork

- **Pre-Condition**：当前进程有效，传入的 Trapframe 及栈参数符合对应的用户进程或内核线程创建方式。
- **Post-Condition**：成功时建立完整子进程并返回其 PID，子进程首次恢复执行时 `a0` 为 0；失败时不留下无效进程或未释放资源。
- **Case 1**：正常创建时依次准备 PCB、内核栈、地址空间和执行现场，再分配 PID、维护进程关系并唤醒子进程。
- **Case 2**：普通用户 fork 继承父进程的用户栈指针和系统调用返回位置，父子进程能够从正确位置分别继续执行。
- **Case 3**：达到进程数量限制或资源分配失败时返回错误，按申请顺序的逆序清理已获得的资源。
- **Requirements**：保留 Lab4 的进程创建框架，核对 `copy_thread()` 对用户栈及内核栈的处理，与 C 负责的 `sys_fork()` 和 `epc` 更新逻辑保持一致。

### 验收要求

先验证原有内核线程和首个用户进程的启动，再运行 `exit`、`forktest`、`forktree` 等用户程序，检查父子返回值、等待回收和多次进程创建情况。补充父子数据隔离测试，确认普通 fork 后相同虚拟地址对应不同物理页，且子进程修改数据不会影响父进程。合并 B、C 的相关功能后运行 `make grade`，保留实际日志和普通 fork 的实现版本，作为 A2 的回归基线。

---

# Lab5 A2：写时复制提示词

负责人：甘文杰；学号：2412700。

## [PROMPT]

### 任务

A1 完成普通 fork 后，进一步实现实验要求中的 Copy on Write（COW）机制。我希望先弄清楚父子进程为什么可以在 fork 后共享物理页，以及如何通过页表权限和缺页异常，在其中一个进程真正写入时再分配新的页面。在减少复制开销的同时，仍需保证普通 fork 原有的数据隔离语义。

### 操作要求

以通过 A1 验证的代码为基础，主要完善 `code/kern/mm/pmm.c`、`code/kern/mm/vmm.c`、`code/kern/mm/mmu.h` 及相关头文件，并在 `code/kern/trap/trap.c` 中接入必要的写缺页处理。先分析现有的页表权限、物理页引用计数和异常返回机制，再确定 COW 页面的标记方式及复制时机。

保留原有普通 fork 的测试用例，并关注父子进程共享页面后的权限变化、内核向用户空间写入及进程退出时的回收。涉及异常入口和退出路径的调整应与 C 协调，涉及 `do_wait()` 的用户地址写入应与 B 核对。没有明确需要时，不重新设计其他成员已经完成的功能，也不修改原有评分标准。

### 输出要求

完成 COW 实现及对应测试，说明页面从独占、共享到重新独占的状态变化，记录父子物理页映射、权限及引用计数的实际结果。结合实验要求分析 Dirty COW 所涉及的写权限与页面复制一致性问题，在本实验的受控环境中检查相应的安全约束，说明本实现的保护依据和局限。

## [RELY]

### 已完成的进程复制功能

- `do_fork()`、`copy_mm()`、`dup_mmap()` 和 `copy_range()` 组成 A1 的进程复制链路，普通 fork 已具备独立地址空间和页面内容复制能力。
- `CLONE_VM` 共享的是整个 `mm_struct` 和页表，COW 则在独立地址空间之间共享部分物理页，两者的引用维护方式不同。
- `VM_WRITE` 表示 VMA 在逻辑上允许写入；`PTE_W` 决定当前页表映射是否允许硬件直接写入。COW 期间可暂时撤销 `PTE_W`，但不能因此改变 VMA 原有的写权限。
- Sv39 页表项的 `PTE_SOFT` 对应软件保留位，可在其中选择未占用的位作为 COW 标记，区分原本可写的共享页和真正只读的页面。
- `page_insert()` 已能建立共享映射、替换已有映射及更新同一物理页的权限；`page_remove()` 和 `unmap_range()` 在解除映射时维护物理页引用计数。

### 缺页与用户内存访问接口

- `exception_handler()` 根据 Trapframe 中的 `cause` 区分异常类型，`tf->tval` 提供缺页访问地址，`tf->epc` 保存发生异常的指令位置。
- `find_vma()`、`user_mem_check()` 用于判断用户地址是否属于合法区间以及是否具备相应访问权限；实际页面状态还需结合 `get_pte()` 检查。
- `page_ref()`、`alloc_page()`、`free_page()`、`page2kva()`、`page_insert()` 可用于共享页的引用检查、内容复制及映射更新。
- `tlb_invalidate()`、`flush_tlb()` 用于页表权限或物理页映射发生变化后的地址翻译刷新。
- `copy_to_user()` 是内核向用户地址空间写入数据的接口，B 的 `do_wait()` 会通过该接口向用户程序返回子进程退出码，需要与 COW 的页面分离逻辑配合。
- `exit_mmap()`、`put_pgdir()`、`mm_destroy()` 与退出、等待流程共同负责地址空间和剩余进程资源的释放。

## [GUARANTEE]

保持 A1 的公开接口和用户侧系统调用语义不变，主要完善以下已有函数：

```c
int copy_range(pde_t *to, pde_t *from, uintptr_t start,
               uintptr_t end, bool share);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
bool copy_to_user(struct mm_struct *mm, void *dst,
                  const void *src, size_t len);
void exception_handler(struct trapframe *tf);
```

允许在虚拟内存管理模块中新增必要的 COW 页面处理函数，并在页表软件保留位中定义 COW 标记。普通 fork 后父子进程拥有独立页表，共享的数据页在首次合法写入前不得被直接修改；原本只读的页面不能借助 COW 获得写权限。保留原有内核线程、异常处理和进程回收功能，不引入完整的换页机制或无关的内存管理重构。

## [SPECIFICATION]

### COW 共享映射

- **Pre-Condition**：A1 的普通 fork 路径已经通过验证，父子进程使用不同的 `mm_struct` 和根页表，源页面及引用计数有效。
- **Post-Condition**：父子进程可在相同虚拟地址上引用同一物理页；原本可写的共享映射被设置为只读并带有 COW 标记，引用计数与实际映射数量一致。
- **Case 1**：源页面原本可写时，建立子进程的共享映射，同时撤销父进程对应映射的写权限，并为两侧设置 COW 标记。
- **Case 2**：源页面已经处于 COW 状态时，再次 fork 应继续共享该页并正确增加引用计数，不丢失 COW 标记。
- **Case 3**：源页面原本只读且不带 COW 标记时，可共享物理页，但保持原有只读或执行权限。
- **Case 4**：共享映射建立失败时，清理子进程已建立的映射，确保父进程的页面仍可按原有语义读写，不能错误恢复其他共享者仍在使用的写权限。
- **Requirements**：父进程的页表权限变化后必须刷新对应 TLB；共享映射的建立、权限更新和引用维护应保持一致。

### COW 写缺页处理

- **Pre-Condition**：当前进程访问用户地址时发生写缺页，能够取得对应的 VMA、页表项及物理页信息。
- **Post-Condition**：合法的 COW 写入获得可写的独立映射，清除该映射的 COW 标记；异常返回后重新执行原写指令，其他进程中的页面内容不受影响。
- **Case 1**：物理页仍被多个映射引用时，分配新页并复制原页内容，将当前进程的映射替换为新页，由已有映射接口维护新旧引用计数。
- **Case 2**：物理页仅剩当前映射引用时，直接恢复该映射的写权限，无需再次复制页面。
- **Case 3**：地址不合法、VMA 不允许写入、页表项无效或不具有 COW 标记时，不按 COW 缺页恢复写权限，交由原有异常处理路径处置。
- **Case 4**：新页分配失败时保持原映射和引用计数的有效性，并按异常处理约定返回失败。
- **Requirements**：更新页表后刷新 TLB；COW 写缺页处理成功时不能像 `ecall` 一样推进 `epc`，需要让原写指令重新执行。

### 内核写入与资源回收

- **Pre-Condition**：用户地址空间可能包含 COW 映射，内核可能通过 `copy_to_user()` 写入用户数据，父子进程也可能以不同顺序退出。
- **Post-Condition**：合法的内核写入与用户态写入遵循相同的 COW 隔离规则；退出进程的映射被解除，最后一个映射消失后物理页才能释放。
- **Case 1**：`copy_to_user()` 写入 COW 页面时，先检查目标范围的 VMA 权限和实际映射，再按页处理需要分离的页面，最后执行数据复制。
- **Case 2**：写入范围跨越多个页面时，检查每个涉及的页面；非法地址和真正只读的页面不能被内核写入路径绕过权限限制。
- **Case 3**：父进程先退出或子进程先退出时，剩余进程的共享页仍能正确访问，并能在后续合法写入时恢复可写映射。
- **Requirements**：不因进程退出而提前释放共享页，也不对仍有多个引用的 COW 页面直接恢复写权限。结合现有的单核执行、中断保护及地址空间锁分析相关状态更新的同步要求。

### 验收要求

保留 A1 的父子数据隔离测试，在 COW 实现后重新运行，并通过页表及引用计数检查确认 fork 后确实共享物理页、首次写入后发生分离。进一步检查重复 fork、只读页写入保护、内核写入用户地址、父子不同退出顺序和内存回收。结合 Dirty COW 分析本实现中权限检查与映射更新的一致性，使用受控测试验证只读映射不会被错误转换为可写映射，并说明实验环境不能证明真实 Linux 多线程竞态已被复现。提交页面状态转换图和实际测试记录，合并后重新运行 `make grade`，不通过修改评分用例使测试通过。

---

# Lab5 A：交叉验证提示词

负责人：甘文杰；学号：2412700。

## [PROMPT]

### 任务

A 部分完成后，按小组分工参与交叉验证。主要检查 B 负责的用户程序加载和等待回收，以及 C 负责的系统调用和进程控制与 fork、COW 的衔接情况。希望结合一个用户程序的实际运行过程，确认从首次进入用户态，到进程复制、退出和最终回收的整个流程能够正常完成。

### 操作要求

以三人代码已经合并的 `lab5` 分支为对象，先阅读 `proc.c`、`vmm.c`、`syscall.c` 和相关 Trap 代码，梳理首个用户程序的装载过程，再以 `exit` 等用户程序为例检查系统调用传参、父子进程的执行及等待退出过程。重点核对跨模块使用的地址空间、Trapframe 和资源回收接口。

使用原有构建和评分方法独立复测，同时复用 A1、A2 的专项用例。不直接修改 B、C 的核心实现来掩盖问题，也不改动评分脚本。若发现问题，记录具体函数、触发条件和运行结果，交由对应负责人确认后再修订。

### 输出要求

给出一份简短的交叉验证记录，包含检查的主要接口、执行命令、实际结果和发现的问题。说明普通 fork 基线与 COW 合入后的测试结果是否一致，以及不同模块的接口能否正确配合。没有实际执行的检查不要写成已通过。

## [RELY]

### 用户程序加载与等待

- `proc_init()`、`init_main()`、`user_main()`、`kernel_execve()`、`do_execve()` 和 `load_icode()` 共同构成首个用户程序的启动链路。
- `load_icode()` 根据 ELF 程序头建立 VMA、页表映射及用户栈，并设置用户入口地址和 Trapframe；`sret` 根据恢复后的执行现场进入用户态。
- `do_wait()` 查找并等待子进程，在子进程进入 `PROC_ZOMBIE` 后获取退出码，解除进程关系并回收内核栈和 PCB。
- `copy_to_user()` 将退出码等数据写入用户地址空间，COW 合入后需要保证该路径的写入隔离。

### 系统调用与进程控制

- `user/libs/syscall.c` 将系统调用号置于 `a0`、参数置于 `a1` 至 `a5`，通过 `ecall` 进入内核。
- `exception_handler()` 和 `syscall()` 负责识别、分发用户系统调用，并将返回值写入 Trapframe。正常系统调用应推进 `epc`，成功处理的 COW 写缺页应保留原指令位置。
- `sys_fork()` 调用 `do_fork()` 时应传递正确的用户栈和 Trapframe；`copy_thread()` 为子进程设置首次执行所需的现场。
- `do_exit()`、`do_wait()`、`do_yield()`、`do_kill()` 与 `schedule()`、`wakeup_proc()` 共同维护进程退出、等待、唤醒和调度过程。
- `mm_count`、`page_ref()`、`exit_mmap()` 用于地址空间及物理页的回收检查；原有用户测试和 `make grade` 用于综合验证。

## [GUARANTEE]

本阶段不新增功能接口，检查范围集中在以下已有实现：

```c
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int do_wait(int pid, int *code_store);
int do_exit(int error_code);
void syscall(void);
void exception_handler(struct trapframe *tf);
```

重点检查 B、C 的实现与 A 的进程复制功能之间的衔接，保留普通 fork 和 COW 的既有验证结果作为对照。交付的是审查记录和测试证据，不直接修改其他成员的核心实现，也不替代 C 负责的双 GDB 调试及最终集成工作。

## [SPECIFICATION]

### 用户程序启动复测

- **Pre-Condition**：A、B、C 的必做代码已经合并，内核能够完成内存管理和进程初始化。
- **Post-Condition**：首个用户程序能够建立有效的地址空间，从 ELF 入口在用户态执行，并正常发起系统调用。
- **Requirements**：核对用户入口地址、用户栈、页表权限和返回特权级，结合 `hello`、`testbss` 等用例确认实际运行情况，不只依据静态代码判断完成情况。

### 进程管理与系统调用审查

- **Pre-Condition**：用户程序可以正常进入系统调用处理流程，普通 fork 已经接通。
- **Post-Condition**：父子进程获得正确的 fork 返回值，进程退出后父进程可以正常取得退出码，进程及内存资源能够完整回收。
- **Case 1**：运行 `exit`，核对父子返回值、等待、退出码传递及重复等待的结果。
- **Case 2**：运行 `forktest`、`forktree`、`yield` 等用例，检查多次创建、调度及父子关系维护情况。
- **Case 3**：运行 `badarg`、`waitkill` 等相关用例，检查无效用户参数、终止进程和等待唤醒的处理是否符合原有语义。
- **Requirements**：重点核对 `sys_fork()` 传入的执行现场、`do_exit()` 与 `do_wait()` 的资源释放边界，以及 COW 合入后向用户地址写入退出码的行为。

### 综合运行验证

- **Pre-Condition**：编译环境与 QEMU 配置满足项目的既有运行要求，普通 fork 基线和 COW 版本均可取得。
- **Post-Condition**：必做实验用例和 COW 专项用例均有对应的真实测试结果，能够说明扩展机制没有破坏原有进程管理功能。
- **Case 1**：执行 `make` 与 `make qemu`，检查内存初始化、首个用户程序运行和最终资源检查的输出。
- **Case 2**：在普通 fork 基线及 COW 合入后的版本分别执行 `make grade`，核对原有评分用例的运行结果，并保存实际日志。
- **Case 3**：重新运行 COW 的共享映射、写入分离、只读保护和资源回收测试，核对异常处理与退出路径是否出现回归。
- **Requirements**：记录使用的提交、编译环境和实际运行命令，区分评分脚本覆盖的内容与自行补充的专项检查；不要以最终分数替代对关键执行过程的验证。

### 验收要求

检查完成后记录所检查的提交或分支、相关文件、测试命令及结果。重点说明 B 的程序加载及等待回收、C 的系统调用及进程控制能否与 A 的普通 fork 和 COW 正确衔接。若发现问题，分别列出所属模块和复现依据，再由小组讨论处理，最终将交叉验证记录交给负责总报告和集成验证的成员。

<a id="task-a-original"></a>

# 任务 A 原始请求与位置补充

[任务 A 实施方案原文](../records/task-a/spec.md)

## 原始请求

> 我拉取了远端最新的lab5分支，你帮我进行在本地基于该分支创建work/lab5/wenjie,然后'/home/lenovo/projects/os-lab/workspace/docs/lab5/lab5-task-A-plan.md' 按照该文档进行实现所有与A相关的内容，如果有的部分与其他当前未完成的内容有依赖，那么你就假设已经完成对应的部分，以尽量更好和其他任务衔接的方式完成代码。然后完成的代码的地方进行批注//2412700。此外，禁止改动我队友的代码。每完成一部分及时进行commit。  如果你有不了解的或者不清晰的地方，查看和阅读docs/lab5下的文档，不要猜测和乱写。

## 仓库位置补充

> 仓库在workspace/Operations-System-Labs/下，主要是code目录下的代码。

实际目录名是 `Operation-System-Labs`。继续实施时已有 A1 的两个本地提交，保留用于对照。
