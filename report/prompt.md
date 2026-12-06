# Lab5 提示词与 AI 协作记录

这里汇总仓库已保存的 A、B、C 提示词与最终收尾对话。任务 A 保留原始请求，B1 与 C2/C3 保留实施时整理的结构化提示词。历史记录中的分支、旧依赖和未联调状态反映当时的环境。

C1 的历史回填来源、失败输出和适配过程见 [C1 复现记录](c1-reproduction.md)。Lab2、Lab3、Lab4 的提示词记录可通过 `git ls-tree -r --name-only lab2 -- report` 等命令查找对应分支中的 `report/`，再用 `git show <分支>:<文件>` 读取。Lab5 仓库未保存 C1 单独的逐轮对话。

## 任务 A · 甘文杰

甘文杰的原始请求包含任务分支、学号批注和分段提交要求，并补充了仓库位置。 [原始请求与位置补充](prompt/prompt_wenjie.md#task-a-original) · [任务 A 实施方案](records/task-a/spec.md)

### Lab5 A1：用户进程复制提示词

负责人：甘文杰；学号：2412700。

#### [PROMPT]

##### 任务

请先阅读 Lab5 的进程管理和虚拟内存管理代码，结合 Lab4 已有的线程创建流程，完成用户进程的复制。主要是让子进程继承父进程的执行现场和用户地址空间，同时拥有独立的进程控制块、内核栈和物理页面，保证父子进程能够分别继续执行，且对各自数据的修改互不影响。

##### 操作要求

以 `lab5` 分支现有框架为基础，主要修改 `code/kern/process/proc.c`、`code/kern/mm/vmm.c` 和 `code/kern/mm/pmm.c`，补全 `lab5 function3` 对应的 `do_fork()`、`copy_mm()`、`dup_mmap()` 和 `copy_range()`，保留实验标记，并按分工填写学号 `2412700`。

先理解 `mm_struct`、`vma_struct` 与页表、物理页之间的关系，再沿着 `do_fork()` 的执行过程分析每一层需要复制哪些内容。已有的内核线程创建逻辑、页表管理接口及父子进程关系维护应尽量复用。普通 fork 与共享地址空间的情况需要分别处理，本阶段先完成直接复制页面的实现，不提前引入 COW，也不直接覆盖 B、C 负责的程序加载、系统调用和进程退出功能。

##### 输出要求

完成代码后，检查父子进程的返回值、用户栈、页表映射及数据隔离情况，记录进程创建失败时的资源处理结果。优先使用原有测试用例，并补充能够验证父子进程独立读写的用户程序。若完整运行依赖其他成员尚未完成的模块，请区分本模块问题与外部依赖，保留实际编译和测试输出。

#### [RELY]

##### 进程与地址空间结构

- `struct proc_struct` 保存进程的 PID、状态、内核栈、父子关系、Context、Trapframe 和地址空间信息。`proc->pgdir` 保存根页表的物理地址。
- `struct mm_struct` 管理进程的用户地址空间，包含 VMA 链表、根页表和 `mm_count`；`mm->pgdir` 是根页表的内核虚拟地址。
- `struct vma_struct` 描述合法的虚拟地址区间 `[vm_start, vm_end)` 及其访问权限，VMA 记录的区间和权限与具体物理页映射需要分别维护。
- `mm_count` 记录共享同一地址空间的进程数量，`page_ref()` 则反映物理页的映射引用情况。普通 fork 创建独立的地址空间，`CLONE_VM` 路径可以共享同一个 `mm_struct`。
- Lab5 的用户进程同时具有内核栈和用户栈。`copy_thread()` 在子进程内核栈上构造 Trapframe，并通过 `forkret()`、`forkrets()` 和 `__trapret` 完成首次执行时的现场恢复。

##### 已有接口

- `alloc_proc()`、`setup_kstack()`、`put_kstack()`、`copy_thread()`：用于建立子进程的 PCB、内核栈和执行现场。
- `get_pid()`、`hash_proc()`、`set_links()`、`wakeup_proc()`：用于分配进程号、维护进程索引和父子关系，并使新进程进入可运行状态。
- `mm_create()`、`setup_pgdir()`、`vma_create()`、`insert_vma_struct()`：用于创建地址空间、根页表和虚拟内存区域。
- `lock_mm()`、`unlock_mm()`、`mm_count_inc()`、`mm_count_dec()`：用于地址空间的访问同步和引用维护。
- `get_pte()`、`pte2page()`、`alloc_page()`、`page2kva()`、`page_insert()`：用于查找源页面、复制页面内容及建立目标页表映射；`PTE_R`、`PTE_W`、`PTE_X` 和 `PTE_U` 描述页面权限。
- `exit_mmap()`、`put_pgdir()`、`mm_destroy()`：用于清理已经建立的用户映射、根页表及地址空间结构。`page_insert()` 与 `page_remove()` 已具备基本的物理页引用计数维护能力。

#### [GUARANTEE]

保持现有公开接口与函数签名，完成：

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start,
               uintptr_t end, bool share);
```

保留原有内核线程创建路径和 `copy_thread()` 的基本语义。普通 fork 成功后，父进程得到子进程 PID，子进程从同一次系统调用中以返回值 0 继续执行。子进程的地址空间复制完成后才能接入进程索引并进入可运行状态。出现分配失败时，应返回相应错误并清理本次已申请的资源，不影响父进程原有的地址空间。

#### [SPECIFICATION]

##### copy_range

- **Pre-Condition**：源页表和目标页表已经建立，待复制区间为页对齐的合法用户地址区间，普通 fork 使用 `share=false`。
- **Post-Condition**：源区间中已映射的页面在目标页表中建立对应映射；普通复制路径使用不同物理页，页面内容和原有访问权限保持一致。
- **Case 1**：源地址存在有效用户页映射时，申请新物理页，复制完整页面内容，并在目标虚拟地址上建立映射。
- **Case 2**：源地址没有有效映射时跳过，不为原本未映射的地址额外分配数据页。
- **Case 3**：物理页或下级页表分配失败时返回错误，释放尚未成功映射的新页；已经建立的目标映射由上层统一清理。
- **Requirements**：复用已有页表和引用计数接口，保留源页面的访问权限，不修改父进程的映射，也不将 `CLONE_VM` 的地址空间共享语义与普通页面复制混淆。

##### dup_mmap

- **Pre-Condition**：源地址空间有效，目标地址空间已初始化且尚未包含用户 VMA。
- **Post-Condition**：目标地址空间拥有与源地址空间对应的 VMA 和用户页映射，各 VMA 的地址区间、权限及所属 `mm_struct` 正确。
- **Case 1**：逐个遍历源 VMA，建立独立的目标 VMA，再调用 `copy_range()` 完成相应页面的复制。
- **Case 2**：VMA 创建或页面复制失败时返回错误，保证已经创建的区间和映射能够由 `exit_mmap()` 及后续清理流程完整回收。
- **Requirements**：保持 VMA 区间的有序性和非重叠性，不直接复制原链表指针或 `mmap_cache`。

##### copy_mm

- **Pre-Condition**：子进程 PCB 已创建，当前进程为父进程。
- **Post-Condition**：子进程的 `mm` 和 `pgdir` 与实际地址空间一致，地址空间引用计数正确。
- **Case 1**：父进程没有用户地址空间时，沿用内核线程的启动页表，不申请新的用户地址空间。
- **Case 2**：设置 `CLONE_VM` 时，共享父进程的 `mm_struct`，增加 `mm_count`，并使用同一个根页表。
- **Case 3**：普通 fork 时创建独立的 `mm_struct` 和根页表，调用 `dup_mmap()` 复制用户地址空间，成功后再将其交给子进程。
- **Case 4**：复制过程中出现错误时，按已完成的初始化阶段清理目标 VMA、页面、页表及 `mm_struct`，同时恢复必要的锁状态。
- **Requirements**：区分 `mm->pgdir` 的内核虚拟地址与 `proc->pgdir` 的物理地址，避免释放仍被其他进程共享的地址空间。

##### do_fork

- **Pre-Condition**：当前进程有效，传入的 Trapframe 及栈参数符合对应的用户进程或内核线程创建方式。
- **Post-Condition**：成功时建立完整子进程并返回其 PID，子进程首次恢复执行时 `a0` 为 0；失败时不留下无效进程或未释放资源。
- **Case 1**：正常创建时依次准备 PCB、内核栈、地址空间和执行现场，再分配 PID、维护进程关系并唤醒子进程。
- **Case 2**：普通用户 fork 继承父进程的用户栈指针和系统调用返回位置，父子进程能够从正确位置分别继续执行。
- **Case 3**：达到进程数量限制或资源分配失败时返回错误，按申请顺序的逆序清理已获得的资源。
- **Requirements**：保留 Lab4 的进程创建框架，核对 `copy_thread()` 对用户栈及内核栈的处理，与 C 负责的 `sys_fork()` 和 `epc` 更新逻辑保持一致。

##### 验收要求

先验证原有内核线程和首个用户进程的启动，再运行 `exit`、`forktest`、`forktree` 等用户程序，检查父子返回值、等待回收和多次进程创建情况。补充父子数据隔离测试，确认普通 fork 后相同虚拟地址对应不同物理页，且子进程修改数据不会影响父进程。合并 B、C 的相关功能后运行 `make grade`，保留实际日志和普通 fork 的实现版本，作为 A2 的回归基线。

---

### Lab5 A2：写时复制提示词

负责人：甘文杰；学号：2412700。

#### [PROMPT]

##### 任务

A1 完成普通 fork 后，进一步实现实验要求中的 Copy on Write（COW）机制。我希望先弄清楚父子进程为什么可以在 fork 后共享物理页，以及如何通过页表权限和缺页异常，在其中一个进程真正写入时再分配新的页面。在减少复制开销的同时，仍需保证普通 fork 原有的数据隔离语义。

##### 操作要求

以通过 A1 验证的代码为基础，主要完善 `code/kern/mm/pmm.c`、`code/kern/mm/vmm.c`、`code/kern/mm/mmu.h` 及相关头文件，并在 `code/kern/trap/trap.c` 中接入必要的写缺页处理。先分析现有的页表权限、物理页引用计数和异常返回机制，再确定 COW 页面的标记方式及复制时机。

保留原有普通 fork 的测试用例，并关注父子进程共享页面后的权限变化、内核向用户空间写入及进程退出时的回收。涉及异常入口和退出路径的调整应与 C 协调，涉及 `do_wait()` 的用户地址写入应与 B 核对。没有明确需要时，不重新设计其他成员已经完成的功能，也不修改原有评分标准。

##### 输出要求

完成 COW 实现及对应测试，说明页面从独占、共享到重新独占的状态变化，记录父子物理页映射、权限及引用计数的实际结果。结合实验要求分析 Dirty COW 所涉及的写权限与页面复制一致性问题，在本实验的受控环境中检查相应的安全约束，说明本实现的保护依据和局限。

#### [RELY]

##### 已完成的进程复制功能

- `do_fork()`、`copy_mm()`、`dup_mmap()` 和 `copy_range()` 组成 A1 的进程复制链路，普通 fork 已具备独立地址空间和页面内容复制能力。
- `CLONE_VM` 共享的是整个 `mm_struct` 和页表，COW 则在独立地址空间之间共享部分物理页，两者的引用维护方式不同。
- `VM_WRITE` 表示 VMA 在逻辑上允许写入；`PTE_W` 决定当前页表映射是否允许硬件直接写入。COW 期间可暂时撤销 `PTE_W`，但不能因此改变 VMA 原有的写权限。
- Sv39 页表项的 `PTE_SOFT` 对应软件保留位，可在其中选择未占用的位作为 COW 标记，区分原本可写的共享页和真正只读的页面。
- `page_insert()` 已能建立共享映射、替换已有映射及更新同一物理页的权限；`page_remove()` 和 `unmap_range()` 在解除映射时维护物理页引用计数。

##### 缺页与用户内存访问接口

- `exception_handler()` 根据 Trapframe 中的 `cause` 区分异常类型，`tf->tval` 提供缺页访问地址，`tf->epc` 保存发生异常的指令位置。
- `find_vma()`、`user_mem_check()` 用于判断用户地址是否属于合法区间以及是否具备相应访问权限；实际页面状态还需结合 `get_pte()` 检查。
- `page_ref()`、`alloc_page()`、`free_page()`、`page2kva()`、`page_insert()` 可用于共享页的引用检查、内容复制及映射更新。
- `tlb_invalidate()`、`flush_tlb()` 用于页表权限或物理页映射发生变化后的地址翻译刷新。
- `copy_to_user()` 是内核向用户地址空间写入数据的接口，B 的 `do_wait()` 会通过该接口向用户程序返回子进程退出码，需要与 COW 的页面分离逻辑配合。
- `exit_mmap()`、`put_pgdir()`、`mm_destroy()` 与退出、等待流程共同负责地址空间和剩余进程资源的释放。

#### [GUARANTEE]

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

#### [SPECIFICATION]

##### COW 共享映射

- **Pre-Condition**：A1 的普通 fork 路径已经通过验证，父子进程使用不同的 `mm_struct` 和根页表，源页面及引用计数有效。
- **Post-Condition**：父子进程可在相同虚拟地址上引用同一物理页；原本可写的共享映射被设置为只读并带有 COW 标记，引用计数与实际映射数量一致。
- **Case 1**：源页面原本可写时，建立子进程的共享映射，同时撤销父进程对应映射的写权限，并为两侧设置 COW 标记。
- **Case 2**：源页面已经处于 COW 状态时，再次 fork 应继续共享该页并正确增加引用计数，不丢失 COW 标记。
- **Case 3**：源页面原本只读且不带 COW 标记时，可共享物理页，但保持原有只读或执行权限。
- **Case 4**：共享映射建立失败时，清理子进程已建立的映射，确保父进程的页面仍可按原有语义读写，不能错误恢复其他共享者仍在使用的写权限。
- **Requirements**：父进程的页表权限变化后必须刷新对应 TLB；共享映射的建立、权限更新和引用维护应保持一致。

##### COW 写缺页处理

- **Pre-Condition**：当前进程访问用户地址时发生写缺页，能够取得对应的 VMA、页表项及物理页信息。
- **Post-Condition**：合法的 COW 写入获得可写的独立映射，清除该映射的 COW 标记；异常返回后重新执行原写指令，其他进程中的页面内容不受影响。
- **Case 1**：物理页仍被多个映射引用时，分配新页并复制原页内容，将当前进程的映射替换为新页，由已有映射接口维护新旧引用计数。
- **Case 2**：物理页仅剩当前映射引用时，直接恢复该映射的写权限，无需再次复制页面。
- **Case 3**：地址不合法、VMA 不允许写入、页表项无效或不具有 COW 标记时，不按 COW 缺页恢复写权限，交由原有异常处理路径处置。
- **Case 4**：新页分配失败时保持原映射和引用计数的有效性，并按异常处理约定返回失败。
- **Requirements**：更新页表后刷新 TLB；COW 写缺页处理成功时不能像 `ecall` 一样推进 `epc`，需要让原写指令重新执行。

##### 内核写入与资源回收

- **Pre-Condition**：用户地址空间可能包含 COW 映射，内核可能通过 `copy_to_user()` 写入用户数据，父子进程也可能以不同顺序退出。
- **Post-Condition**：合法的内核写入与用户态写入遵循相同的 COW 隔离规则；退出进程的映射被解除，最后一个映射消失后物理页才能释放。
- **Case 1**：`copy_to_user()` 写入 COW 页面时，先检查目标范围的 VMA 权限和实际映射，再按页处理需要分离的页面，最后执行数据复制。
- **Case 2**：写入范围跨越多个页面时，检查每个涉及的页面；非法地址和真正只读的页面不能被内核写入路径绕过权限限制。
- **Case 3**：父进程先退出或子进程先退出时，剩余进程的共享页仍能正确访问，并能在后续合法写入时恢复可写映射。
- **Requirements**：不因进程退出而提前释放共享页，也不对仍有多个引用的 COW 页面直接恢复写权限。结合现有的单核执行、中断保护及地址空间锁分析相关状态更新的同步要求。

##### 验收要求

保留 A1 的父子数据隔离测试，在 COW 实现后重新运行，并通过页表及引用计数检查确认 fork 后确实共享物理页、首次写入后发生分离。进一步检查重复 fork、只读页写入保护、内核写入用户地址、父子不同退出顺序和内存回收。结合 Dirty COW 分析本实现中权限检查与映射更新的一致性，使用受控测试验证只读映射不会被错误转换为可写映射，并说明实验环境不能证明真实 Linux 多线程竞态已被复现。提交页面状态转换图和实际测试记录，合并后重新运行 `make grade`，不通过修改评分用例使测试通过。

---

### Lab5 A：交叉验证提示词

负责人：甘文杰；学号：2412700。

#### [PROMPT]

##### 任务

A 部分完成后，按小组分工参与交叉验证。主要检查 B 负责的用户程序加载和等待回收，以及 C 负责的系统调用和进程控制与 fork、COW 的衔接情况。希望结合一个用户程序的实际运行过程，确认从首次进入用户态，到进程复制、退出和最终回收的整个流程能够正常完成。

##### 操作要求

以三人代码已经合并的 `lab5` 分支为对象，先阅读 `proc.c`、`vmm.c`、`syscall.c` 和相关 Trap 代码，梳理首个用户程序的装载过程，再以 `exit` 等用户程序为例检查系统调用传参、父子进程的执行及等待退出过程。重点核对跨模块使用的地址空间、Trapframe 和资源回收接口。

使用原有构建和评分方法独立复测，同时复用 A1、A2 的专项用例。不直接修改 B、C 的核心实现来掩盖问题，也不改动评分脚本。若发现问题，记录具体函数、触发条件和运行结果，交由对应负责人确认后再修订。

##### 输出要求

给出一份简短的交叉验证记录，包含检查的主要接口、执行命令、实际结果和发现的问题。说明普通 fork 基线与 COW 合入后的测试结果是否一致，以及不同模块的接口能否正确配合。没有实际执行的检查不要写成已通过。

#### [RELY]

##### 用户程序加载与等待

- `proc_init()`、`init_main()`、`user_main()`、`kernel_execve()`、`do_execve()` 和 `load_icode()` 共同构成首个用户程序的启动链路。
- `load_icode()` 根据 ELF 程序头建立 VMA、页表映射及用户栈，并设置用户入口地址和 Trapframe；`sret` 根据恢复后的执行现场进入用户态。
- `do_wait()` 查找并等待子进程，在子进程进入 `PROC_ZOMBIE` 后获取退出码，解除进程关系并回收内核栈和 PCB。
- `copy_to_user()` 将退出码等数据写入用户地址空间，COW 合入后需要保证该路径的写入隔离。

##### 系统调用与进程控制

- `user/libs/syscall.c` 将系统调用号置于 `a0`、参数置于 `a1` 至 `a5`，通过 `ecall` 进入内核。
- `exception_handler()` 和 `syscall()` 负责识别、分发用户系统调用，并将返回值写入 Trapframe。正常系统调用应推进 `epc`，成功处理的 COW 写缺页应保留原指令位置。
- `sys_fork()` 调用 `do_fork()` 时应传递正确的用户栈和 Trapframe；`copy_thread()` 为子进程设置首次执行所需的现场。
- `do_exit()`、`do_wait()`、`do_yield()`、`do_kill()` 与 `schedule()`、`wakeup_proc()` 共同维护进程退出、等待、唤醒和调度过程。
- `mm_count`、`page_ref()`、`exit_mmap()` 用于地址空间及物理页的回收检查；原有用户测试和 `make grade` 用于综合验证。

#### [GUARANTEE]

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

#### [SPECIFICATION]

##### 用户程序启动复测

- **Pre-Condition**：A、B、C 的必做代码已经合并，内核能够完成内存管理和进程初始化。
- **Post-Condition**：首个用户程序能够建立有效的地址空间，从 ELF 入口在用户态执行，并正常发起系统调用。
- **Requirements**：核对用户入口地址、用户栈、页表权限和返回特权级，结合 `hello`、`testbss` 等用例确认实际运行情况，不只依据静态代码判断完成情况。

##### 进程管理与系统调用审查

- **Pre-Condition**：用户程序可以正常进入系统调用处理流程，普通 fork 已经接通。
- **Post-Condition**：父子进程获得正确的 fork 返回值，进程退出后父进程可以正常取得退出码，进程及内存资源能够完整回收。
- **Case 1**：运行 `exit`，核对父子返回值、等待、退出码传递及重复等待的结果。
- **Case 2**：运行 `forktest`、`forktree`、`yield` 等用例，检查多次创建、调度及父子关系维护情况。
- **Case 3**：运行 `badarg`、`waitkill` 等相关用例，检查无效用户参数、终止进程和等待唤醒的处理是否符合原有语义。
- **Requirements**：重点核对 `sys_fork()` 传入的执行现场、`do_exit()` 与 `do_wait()` 的资源释放边界，以及 COW 合入后向用户地址写入退出码的行为。

##### 综合运行验证

- **Pre-Condition**：编译环境与 QEMU 配置满足项目的既有运行要求，普通 fork 基线和 COW 版本均可取得。
- **Post-Condition**：必做实验用例和 COW 专项用例均有对应的真实测试结果，能够说明扩展机制没有破坏原有进程管理功能。
- **Case 1**：执行 `make` 与 `make qemu`，检查内存初始化、首个用户程序运行和最终资源检查的输出。
- **Case 2**：在普通 fork 基线及 COW 合入后的版本分别执行 `make grade`，核对原有评分用例的运行结果，并保存实际日志。
- **Case 3**：重新运行 COW 的共享映射、写入分离、只读保护和资源回收测试，核对异常处理与退出路径是否出现回归。
- **Requirements**：记录使用的提交、编译环境和实际运行命令，区分评分脚本覆盖的内容与自行补充的专项检查；不要以最终分数替代对关键执行过程的验证。

##### 验收要求

检查完成后记录所检查的提交或分支、相关文件、测试命令及结果。重点说明 B 的程序加载及等待回收、C 的系统调用及进程控制能否与 A 的普通 fork 和 COW 正确衔接。若发现问题，分别列出所属模块和复现依据，再由小组讨论处理，最终将交叉验证记录交给负责总报告和集成验证的成员。

### A 组协作与验证记录

首次编译发现 `copy_to_user()` 使用了未定义的 `MIN`，改为显式计算页内复制长度。普通 fork 探针验证了父子数据隔离。COW 探针进一步覆盖首次写入分离、父页降权后的 TLB 行为、跨页写回和分配失败回滚。 [任务 A 验证结果](task-a.md#验证结果) · [原始测试输出](records/task-a/results.txt)

## 任务 B1 · 王子楸

[PROMPT]

**任务**

在当前 Lab5 工作分支实现 B1「创建和加载第一个用户进程，以及等待回收子进程」。以 `report/requirement.md` 的「功能模块二」和「第一次进入用户态」为规格依据，以 `report/division.md` 为协作范围。目标是让 `init_main` 创建的 `user_main` 从内核线程转换为用户进程，从 ELF 入口开始执行，并由父进程等待和回收。

**操作要求**

直接修改 `code/kern/process/proc.c` 中 B1 对应的位置，复用 C1 已有的进程初始化、内核线程和异常返回代码。保留课程注释和模块标记，将 B1 位置的 `YOUR CODE` 替换为 `<学号>`。A 负责 fork 和 COW，C 负责系统调用分发、`sys_wait` 和 `do_exit`，按现有接口与它们对接。若当前分支尚缺联调依赖，说明具体缺项和受影响的验证。

**输出要求**

完成实际文件修改后，汇报关键改动、执行过的验证命令和实际结果。记录遇到的错误、定位依据和修正过程，供实验报告使用。

[RELY]

- `proc.c`、`proc.h` 和 `entry.S` 定义进程结构、父子链、PID 哈希、内核线程入口及 `forkrets`。当前 `alloc_proc` 和 `kernel_thread` 已有 C1 基线，先核对其行为，再补充必要的 Lab5 适配。
- `trapentry.S` 已提供 `forkrets → __trapret → sret` 路径。核对陷阱帧在内核栈顶的布局、`sstatus` 和 `sscratch` 的约定。
- `elf.h` 定义 `elfhdr`、`proghdr`、`ELF_PT_LOAD` 和段权限。`vmm.*`、`pmm.*`、`memlayout.h` 提供 VMA、页表、物理页、用户地址范围和用户内存访问检查。以仓库中的函数签名及地址类型为准。
- `proc.c` 中的 `KERNEL_EXECVE`、`KERNEL_EXECVE2` 和 `code/Makefile` 的 `build-%` 规则约定了内嵌程序的选择方式。核对 `TEST`、`TESTSTART`、`TESTSIZE` 以及评分脚本依赖的输出。
- `do_wait` 与 C 的 `do_exit` 按 `PROC_ZOMBIE`、`exit_code`、`WT_CHILD`、`PF_EXITING` 和父子链协作。参考 `code/tools/test_lab5.c`、`code/tools/grade.sh` 和 `code/user/exit.c` 确认外部行为。

[GUARANTEE]

完成或核对以下接口，保持已有函数签名和调用约定：

```c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);
```

[SPECIFICATION]

### alloc_proc / kernel_thread

- 核对新 PCB 的初态、无效 PID、默认内核页表、链表节点、`mm`、等待状态和父子关系字段。
- 按 `kernel_thread_entry` 的寄存器约定传入函数和参数。保留内核线程从 S 态入口启动、通过 `do_fork` 创建的行为。用户程序的 U 态执行上下文由加载路径建立。

### init_main / user_main

- `init_main` 创建 `user_main` 内核线程并处理创建失败。随后循环等待并回收子进程，直至没有可等待的子进程。
- `user_main` 通过现有宏选择镜像内嵌的 ELF。支持默认程序和 `make build-<program>` 指定的程序，保留评分脚本依赖的启动、退出和内存检查输出。内存检查应建立在真实的回收结果上。

### kernel_execve

- 在当前进程内核栈顶准备可供 `do_execve` 和异常返回路径使用的 `trapframe`。加载成功后，通过已有 `forkrets` 进入 `__trapret`，由 `sret` 从 ELF 入口进入 U 态。
- 检查切换陷阱帧时的中断状态和栈布局，保证用户态下次陷入时能切回正确的内核栈。加载失败时按约定处理错误，避免返回到无效的用户上下文。

### do_execve

- 按现有约定处理进程名的长度、访问权限和终止符。若需要在销毁旧地址空间后使用调用参数或 ELF 数据，先确认它们在切换后仍然有效。
- 处理 `current->mm == NULL` 的首次加载，以及已有用户地址空间的映像替换。先切换到安全页表，再按引用计数释放旧地址空间。加载成功后更新进程名，保持 `current->mm`、`current->pgdir` 和实际启用的页表一致。
- 区分参数校验失败和旧映像已释放后加载失败。后者按实验约定走退出路径。

### load_icode

- 检查 ELF 头、程序头表、文件内段范围及用户虚拟地址范围。按 `ELF_PT_LOAD` 建立 VMA 和页映射，处理跨页及非页对齐的段，按段权限映射用户页。复制文件数据并将 `p_memsz` 超出 `p_filesz` 的区域清零。
- 建立用户栈，设置陷阱帧的 `epc` 为 ELF 入口、`sp` 为用户栈顶，并正确设置 `sstatus`，使 `sret` 进入 U 态。用仓库的页表和 TLB 接口完成切换。
- 格式错误或内存分配失败时，按本次已取得的资源回滚页面、页表和 `mm`，避免留下半初始化的进程映像。

### do_wait

- `pid == 0` 等待任意直接子进程，`pid > 0` 等待指定的直接子进程。负 PID、非子进程或没有可等待子进程时，按实验约定返回 `-E_BAD_PROC`。
- `code_store` 可以为 `NULL`。非空时，按调用者地址空间检查写入权限。写回失败时保留僵尸子进程，允许调用者重试。
- 有匹配子进程但尚未退出时，以 `WT_CHILD` 进入等待。保证检查子进程状态和进入睡眠之间不会丢失唤醒。调度返回后重新检查子进程状态，并按 `PF_EXITING` 约定处理被终止的等待者。
- 找到僵尸子进程后写回退出码，在所需的中断保护下解除 PID 哈希和进程链关系，再释放其内核栈和 PCB。成功返回 `0`，再次等待同一子进程应失败。

### 验收

1. 使用 `hello` 检查启动链。通过 GDB 对照 ELF 入口和 `sret` 前的 `sepc`、SPP、用户栈指针，或提供等效的用户态执行证据。
2. 使用 `testbss` 检查 ELF 的 BSS 清零，记录与该用例预期相符的输出。
3. A 的普通 fork 和 C 的 `sys_wait`、`do_exit` 可用后，运行现有 `exit` 用例，验证父进程等待后被唤醒、`waitpid` 取得正确退出码、重复等待失败。检查用户进程退出后的资源回收。
4. 使用仓库现有构建和评分入口验证。记录实际通过项和被依赖阻塞的项目。

[来源](prompt/prompt_ziqiu.md)

## 任务 B2 · 王子楸

以同一次构建生成的 `hello` ELF 为样本，用 `nm` 定位内嵌文件在镜像中的偏移，并在 QEMU 暂停于复位入口时检查对应物理地址的 ELF 魔数。完整 ELF 随内核镜像预加载到物理内存。之后 `load_icode()` 才把 `PT_LOAD` 段装入用户地址空间。用 `readelf` 核对入口，再用 GDB 比较 `sret` 前的 `sepc` 和进入 U 态后的 PC。 [B2 预加载复现与实测](challenge2.md)

## 任务 C1 · 向宇航

从 Lab2、Lab3 和 Lab4 回填物理页管理、陷阱入口、Sv39 页表、内核线程及调度。页表回收探针发现 `exit_range()` 会影响相邻映射，补上上级目录检查后，独立验证版本 `e34c7a6` 的 S/U 态异常返回探针连续三次通过。 [C1 回填与复现记录](c1-reproduction.md)

## 任务 C2/C3 · 向宇航

由向宇航（2413318）负责。以下提示词根据本次任务和确认后的实施方案整理，用于指导实现和验证。

### [PROMPT]

**任务**

按 `report/requirement.md` 的模块一、模块四及双 GDB 调试要求完成 `report/division.md` 的 C2 和 C3。目标是让用户程序通过 `ecall` 使用内核服务，从 `sret` 恢复执行，并通过退出、等待和回收完成进程生命周期。

**操作要求**

在 `work/lab5/yuhang/c2-c3` 上补齐代码，保留课程标记，将 C2 对应的 `YOUR CODE` 替换为 `2413318`。复用已合入的程序加载、等待、fork 和 COW 实现。完成普通 fork 与 COW 的集成验证，分开提交 C2 实现与 C3 记录，交付本地 commit。

**输出要求**

提交实现、可复现的测试命令、双 GDB 实测记录和 C2/C3 报告。记录实际遇到的错误、定位依据、修改和复测结果，供总报告引用。

### [RELY]

- `code/libs/unistd.h`、`code/user/libs/syscall.c` 和 `trapframe` 定义系统调用号及寄存器约定。`trap` 暂时将当前陷阱帧挂到 `current->tf`，`RESTORE_ALL` 使用该帧恢复现场。
- A 的 `do_fork` 使用传入的用户栈和陷阱帧建立子进程，使子进程返回 `0`。`LAB5_COW=0` 可验证普通复制路径，默认开启 COW。
- B 的 `do_execve`、`do_wait` 负责校验用户指针、替换映像和回收僵尸进程。`copy_to_user` 负责 COW 页的写回。退出通过 `PROC_ZOMBIE`、`WT_CHILD`、`PF_EXITING` 和父子链与等待协作。
- `code/tools/grade.sh` 与 `code/tools/test_lab5.c` 定义必做验收。`code/user/` 中的 fork 和 COW 用例用于验证完整的启动、陷入、返回与回收。
- 客体 GDB 需要同时加载 `bin/kernel` 和所选程序的用户 ELF 符号。宿主 GDB 使用本机带调试信息的 QEMU 4.1.1。

### [GUARANTEE]

- 完成 `exception_handler`、`syscall`、九个内核 `sys_*` 处理函数及 `do_exit`、`do_yield`、`do_kill`，沿用现有内核接口。
- 用户库按 `a0` 传调用号、`a1` 至 `a5` 传参数，并从 `a0` 取返回值。提供 `exec(name, binary, size)` 入口，使用内存中的 ELF 映像。
- 在一次 `hello` 的 `putc` 调用中，串联客体的 `ecall`、陷阱帧和 `sret`，以及宿主的 TCG 翻译、异常委托和特权级恢复。

### [SPECIFICATION]

#### C2 · 系统调用与进程控制

1. 用户 `ecall` 先推进 `epc` 四字节，再分发。以寄存器原始宽度校验调用号和空表项，非法调用返回 `-E_INVAL`。fork 使用已推进的 `epc`，exec 的新入口由加载路径设置。
2. 直接转接已有的 fork、wait 和 exec 语义。用户库使用显式寄存器传参和 RV64 返回值，页表查看输出当前进程的用户映射与权限。
3. 退出时先切换到内核页表并按引用计数释放用户地址空间，再发布退出码和僵尸状态、唤醒等待者并将子进程交给 `initproc`。父进程通过 `wait` 回收退出者的内核栈和 PCB。
4. `yield` 请求调度。`kill` 标记目标退出并唤醒可中断的等待者。检查用户态返回、首次调度和时钟抢占路径，验证正在忙等和正在等待的进程都能结束。
5. 用户异常在无法恢复时退出。能够解析的 COW 写缺页保留原 `epc` 并重试原指令。

#### C3 · 双 GDB 与验收

1. 分别用普通 fork 和默认 COW 构建运行 `make grade`，再运行 fork 和 COW 扩展用例。验证非法调用号、用户指针、退出码、重复等待、只读页和内存回收。
2. 定位 `hello` 中第一次 `putc` 的 `ecall`，记录参数、陷入原因、`epc` 推进及 `sret` 后的地址和返回值。用 QEMU 断点按本次调用的 PC 筛选宿主端记录。
3. 查阅 QEMU 4.1.1 对应源码，说明 `ecall`、`sret` 的 TCG 翻译与执行过程，并联系 Lab2 的软件 TLB 调试。记录实测断点、寄存器、启动和评分输出，以及 AI 协作排查过程。

### 实际协作记录

- 用户要求根据实验要求和分工完成 C2/C3，沿用个人任务分支和已有 Prompt 模板。核对分支后，用户确认交付范围为本地提交。
- 干净构建在分发表处报 `sys_exit` 等九个处理函数未声明。对照内核入口和用户封装时，发现原封装每次读取五个变参，还用 `sd` 写入 `int` 类型的返回槽。实现时改为显式寄存器操作数，并补做调用号边界和 exec 实测。
- 首轮 `badsegment` 的断言已通过，评分却耗时 `90.9s`。Codex 对照串口的连续 `100 ticks`、`interrupt_handler` 反汇编及评分脚本的初次构建，定位到计时退出宏未进入陷阱目标文件。在评分入口传入 `-DDEBUG_GRADE` 后，两轮均得到 `130/130`。
- GDB 在 U 态设置内核断点时报告 `Cannot access memory`。一次提前布置也在 GDB 尝试从 U 态重插内核断点时失败。参照 C1 的调试记录，改用 `si` 穿过 `ecall`，等客体进入 S 态再设置内核断点。宿主端对内联 `riscv_cpu_set_mode` 的条件读取遇到 `value has been optimized out`，改用 `riscv_cpu_do_interrupt` 的入口状态和客体读出的陷阱 CSR 相互印证。完整数据见 [C2/C3 验收记录](c2-c3.md)。

[来源](prompt/prompt_yuhang.md)

## 最终收尾 · 2026-12-06

用户先要求对照 `requirement.md` 检查整个实验，并交付完整的运行测试和 GDB 调试说明。基线在普通 fork 和 COW 模式各出现一次 `123/130` 后，用户明确保留原课程评分。

> 不允许你通过修改 make grade的逻辑来解决问题，因为这是一个课程实验，，请你看看怎么通过优化现有代码逻辑来解决你所说到的123/130的问题。

协作时先比对两轮失败的 `.exit.log`。两次都能看到 `waitpid`、`exit pass.` 和内存回收，缺失行被子进程的输出插断。随后检查用户 `cprintf` 的逐字符系统调用，确认抢占可以发生在一行内部。讨论接入方式时，用户选择新增独立的批量控制台系统调用，保留 `SYS_putc` 的语义。

按确认后的方案，Codex 增加有界的批量写入、用户输出缓冲和逐页的用户读取检查。用原评分验证普通 fork 和 COW 各连续两轮，再跟踪 `hello` 首次批量输出的 U → S → U 往返。复现时从当前 ELF 推导地址。GDB 在宿主侧用 `generate_exception` 捕捉被内联的 `trans_ecall` 路径，在客体侧进入 S 态后才布置内核断点。

[最终运行与调试命令](lab5-reproduction.md) · [实测结果](records/closeout-results.txt)

### 合并记录

本次处理当前工作分支与 `lab5` 的提示词冲突，以 `lab5` 的结构化提示词为底稿，补回任务 A 原始请求和验证索引，以及 B2、C1 的复现摘要。

合入的源码注释补充了物理页初始化、Sv39 页表查找与映射、VMA 管理、进程亲属关系和调度。首次运行路径从 `idleproc` 调度到 `initproc`，经 `switch_to` 恢复初始上下文，再经 `forkret`、`forkrets` 和 `sret` 进入 `kernel_thread_entry`，最终调用 `init_main`。源码变更限于注释和空白。
