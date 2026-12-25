# Lab6 提示词与 AI 协作记录

本文件按小组分工汇总六份材料中的十组提示词。任务 A、B 保留各模块开发时的上下文、分支、课程标记与操作约束。任务 C 的五组提示词根据任务、实施方案和验证结果整理，路径相对于 `code/`。实际运行结果与复现方法见[实验报告](report.md)。

| 分工 | 提示词 |
|---|---|
| A · 王子楸 | [前置实验代码回填](#prep) · [调度器框架与时钟中断更新](#framework) · [Round Robin 调度算法](#rr) |
| B · 甘文杰 | [Stride Scheduling 调度算法](#stride) · [Challenge 2 简化版 CFS](#cfs) |
| C · 向宇航 | [FIFO 与非抢占式队列](#fifo) · [SJF 与首次入队前的长度提示](#sjf) · [多级反馈队列](#mlfq) · [调度类接入与主机验收](#integration) · [六策略定量评测](#benchmark) |

<a id="task-a"></a>

## 任务 A · 王子楸（2412712）

<a id="prep"></a>

### 1. 前置实验代码回填

#### [PROMPT]

**任务**

在 `A:/OS/exp/Operation-System-Labs` 的 `lab6` 分支完成 Lab 6 前置准备：以同仓库已完成的前序实验分支（优先以 `origin/lab5` 为主，辅以 `lab2`、`lab3`、`lab4` 核对）为来源，将 `code/` 中标有 `lab2`、`lab3`、`lab4`、`lab5` 标记的历史代码补全到 Lab 6 骨架中，并完成与 Lab 6 调度器框架和系统调用接口的必要兼容适配，形成干净、接口完整的共同前置基线。

- `code/kern/mm/default_pmm.c`、`code/kern/mm/pmm.c`、`code/kern/mm/vmm.c`：回填 Lab 2 物理内存管理、Lab 4 页表映射（`page_insert`、`page_remove`）与 Lab 5 虚拟内存复制（`copy_range`、`dup_mmap`）。
- `code/kern/trap/trapentry.S`、`code/kern/trap/trap.c`：回填 Lab 3 中断入口与前序版 `interrupt_handler()`，以及 Lab 5 `RESTORE_ALL` 与 `exception_handler()`。
- `code/kern/process/switch.S`、`code/kern/process/proc.c`：回填 Lab 4 上下文切换 `switch_to`，以及 Lab 4/5 的进程管理与用户程序加载/等待/退出等函数，完整保留 Lab 6 新增的 `lab6_set_priority()`。
- `code/kern/syscall/syscall.c` 与 `code/user/libs/syscall.c`：回填 Lab 5 的 `sys_*` 与 `syscall()` 分发入口，同步 RV64 64 位寄存器传参修复，完整保留 Lab 6 新增的 `sys_gettime` 与 `sys_lab6_set_priority`。
- `code/kern/schedule/sched.c`：在 `//lab4` 标记处按 Lab 6 调度框架实现 `schedule()`，并在 `sched_init()` 中保留默认调度类及后续切换约定。

**操作要求**

必须在项目中修改实际文件。工作前先检查 Git 状态并切换到 `lab6` 分支；读取历史实现使用 `git show <branch>:<path>`，不要为取代码切换工作区或用整文件直接覆盖 Lab 6 骨架。本次只做前置历史代码补全，**不要**提前完成 Lab 6 模块一的更新内容（在补回前序版 `alloc_proc()` 和 `interrupt_handler()` 时保留 `//lab6 function1-1 YOUR CODE update alloc_proc` 与 `//lab6 function1-2 YOUR CODE update interrupt_handler` 标记待下一步更新），也**不要**修改队友负责的 `code/kern/schedule/default_sched.c`（`//lab6 function2 YOUR CODE`）和 `code/kern/schedule/default_sched_stride.c`（`//lab6 function3 YOUR CODE`）。迁入的历史代码保留原有 `lab2`–`lab5` 标记和原贡献者学号，本人新增的兼容适配使用学号 `2412712`。不自动执行 `git commit`、`git push` 或修改评分脚本。

**输出要求**

以工程实际代码为准，使用 [RELY]、[GUARANTEE] 和 [SPECIFICATION] 给出的接口、签名和行为。完成后在 `code/` 下执行编译检查，确认除尚未实现的 `default_sched_class` 链接符号外，所有内核与用户态目标文件均能无错误编译通过。简要列出修改文件、历史代码来源提交、每处 Lab 6 兼容适配点及实际编译输出。

#### [RELY]

- 历史参考提交（只读查看，使用 `git show <ref>:<path>`）：`origin/lab5`（`838ad60525acd9b309b850056dea90e75d57d361`）、`lab4`（`ea846f5940225b0c17cff7af9d90a58aebbb25af`）、`lab3`（`007a2b9b191cd63128642dcd3eb6145da0037263`）、`lab2`（`ba88beae418e63456d55f92f29cbd6e5db9a421c`）；当前 `lab6` 初始提交为 `055b990bf28cd44dd7c5c8dd38286868f3c42a74`。
- `code/kern/process/proc.h` 在 `struct proc_struct` 中已新增 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`，并声明 `void lab6_set_priority(uint32_t priority)`；`code/kern/process/proc.c` 已包含 `lab6_set_priority()` 和基础辅助函数，但缺失 `alloc_proc`、`proc_run`、`copy_mm`、`copy_thread`、`do_fork`、`do_exit`、`load_icode`、`do_execve`、`kernel_execve`、`user_main`、`init_main`、`proc_init`、`cpu_idle`、`do_wait`、`do_yield`、`do_kill` 等主流程函数。
- `code/kern/schedule/sched.h` 和 `code/kern/schedule/sched.c` 已定义 `struct sched_class`、`struct run_queue` 及 `sched_class_enqueue()`、`sched_class_dequeue()`、`sched_class_pick_next()`、`sched_class_proc_tick()`、`sched_init()`、`wakeup_proc()`。`tools/inject.py` 在评分时会定位 `sched.c` 中的 `#include <default_sched.h>` 与 `sched_init()` 函数体末尾，必须完整保留这两处锚点。
- `code/kern/syscall/syscall.c` 已包含 `sys_gettime()`、`sys_lab6_set_priority()` 和包含 `SYS_gettime`、`SYS_lab6_set_priority` 在内的完整 `syscalls[]` 分发表。`code/user/libs/syscall.c` 原始骨架仍使用 32 位 `lw` 加载参数，RV64 下传 64 位指针会被截断，需参照 `origin/lab5:code/user/libs/syscall.c` 的 64 位寄存器传参方式适配并保留 Lab 6 新增的用户态封装。
- `code/kern/trap/trap.c` 的 `trap()` 已实现在返回用户态前检查 `PF_EXITING` 和 `current->need_resched` 并调用 `schedule()`；文件内仅缺 `interrupt_handler()` 和 `exception_handler()`。

#### [GUARANTEE]

```c
// code/kern/mm/default_pmm.c, code/kern/mm/pmm.c, code/kern/mm/vmm.c
static void page_init(void);
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);
void page_remove(pde_t *pgdir, uintptr_t la);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);

// code/kern/trap/trapentry.S, code/kern/trap/trap.c
void interrupt_handler(struct trapframe *tf);
void exception_handler(struct trapframe *tf);

// code/kern/process/switch.S, code/kern/process/proc.c
void switch_to(struct context *from, struct context *to);
static struct proc_struct *alloc_proc(void);
void proc_run(struct proc_struct *proc);
void proc_init(void);
void cpu_idle(void);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int do_exit(int error_code);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);
int do_yield(void);
int do_kill(int pid);

// code/kern/syscall/syscall.c, code/kern/schedule/sched.c
void syscall(void);
void schedule(void);
```

所有公开接口与 `proc.h`、`pmm.h`、`vmm.h`、`trap.h`、`syscall.h`、`sched.h` 中的现有声明完全一致。`default_sched.c` 与 `default_sched_stride.c` 保持原样不改动。

#### [SPECIFICATION]

##### 内存与虚拟内存回填（`default_pmm.c`、`pmm.c`、`vmm.c`）

**Pre-Condition**  `lab6` 骨架保留了 `basic_check()`、`default_check()`、`pmm_init()`、页表释放及 `mm_struct`/`vma_struct` 基础管理逻辑，仅空缺 `//lab2`、`//lab4`、`//lab5` 标记处。

**Post-Condition**  物理页初始化、First-Fit（或按 `lab5` 现有管理器配置）、`page_insert()`、`page_remove()`、`copy_range()` 和 `dup_mmap()` 均正确补全，物理页引用计数与 TLB 刷新行为与 `origin/lab5` 一致。

- **Case 1**  若 `origin/lab5` 中 `copy_range()` / `dup_mmap()` 包含 COW 分支，需同时确认 `exception_handler()` 中具备对应写缺页处理，或统一确保 `forktest`、`forktree`、`matrix`、`priority` 等进程创建路径行为完全一致且无缺页崩溃。
- **Case 2**  不迁入与 Lab 6 无关的 Lab 2 扩展分配器（Buddy/SLUB）或 Lab 5 专用调试开关。

**Requirements**  逐函数补入标记位置，不覆盖 Lab 6 的 `memlayout.h`、`pmm.h`、`vmm.h` 和 `Makefile`。

##### 中断与异常回填（`trapentry.S`、`trap.c`）

**Pre-Condition**  `trapentry.S` 已提供 `SAVE_ALL`、`__trapret` 和 `forkrets`，缺少 `RESTORE_ALL`（`#lab5`）和 `__alltraps` 中调用 `trap` 的汇编代码（`#lab3`）；`trap.c` 缺少 `interrupt_handler()` 与 `exception_handler()`。

**Post-Condition**  用户态与内核态陷入和返回均可正确切换 `sscratch`、保存并恢复通用寄存器与 `sstatus`/`sepc`；`exception_handler()` 能正确分发 `CAUSE_USER_ECALL` 及处理页错误/非法指令等异常。

- **Case 1**  在 `//lab6 function1-2 YOUR CODE update interrupt_handler` 处先补回前序实验版 `interrupt_handler()`，保留 `//lab6 function1-2 YOUR CODE update interrupt_handler` 注释标记以便模块一任务二在此更新 `sched_class_proc_tick(current)`，同时去除实验三中每 100 ticks 停机的测试代码。
- **Case 2**  在 `//lab5 请补充你在lab5中的代码` 处补回 `exception_handler()`，确保用户态 `ecall` 调用 `syscall()` 且返回前推进 `epc`。

**Requirements**  不修改 `trap.c` 已有的 `trap()`、`trap_dispatch()` 和 `kernel_execve_ret` 声明；保留中断分支扩展结构。

##### 进程管理与上下文切换回填（`switch.S`、`proc.c`）

**Pre-Condition**  `proc.c` 仅包含链表哈希辅助函数、栈/页目录基础辅助函数、宏 `KERNEL_EXECVE`/`KERNEL_EXECVE2` 与 `lab6_set_priority()`；`switch.S` 为空骨架。

**Post-Condition**  `switch_to` 按 RV64 `struct context` 布局完成 `ra`、`sp`、`s0`–`s11` 的保存与恢复；`proc.c` 具备完整的进程生命周期管理，能够创建 `idleproc`、`initproc`、`user_main` 并装载运行内嵌用户程序。

- **Case 1**  在 `//lab6 function1-1 YOUR CODE update alloc_proc` 处先补回前序实验版 `alloc_proc()`，并在函数体内保留 `//lab6 function1-1 YOUR CODE update alloc_proc` 标记，留给模块一任务一补充 Lab 6 调度字段初始化。
- **Case 2**  补回 `proc.c` 其余函数时，保留 `lab6_set_priority()` 及其原有语义与输出格式，不改变 `KERNEL_EXECVE` 宏定义。

**Requirements**  `proc_run()` 须在关中断下按顺序更新 `current`、写入 Sv39 `satp`、执行 `flush_tlb()` 并调用 `switch_to()`；`do_fork()` / `do_exit()` / `do_wait()` / `do_yield()` / `do_kill()` 须与 `wakeup_proc()` 及 Lab 6 的 `schedule()` 正确配合。

##### 系统调用回填与适配（`kern/syscall/syscall.c`、`user/libs/syscall.c`）

**Pre-Condition**  内核 `syscall.c` 已定义 `sys_gettime()`、`sys_lab6_set_priority()` 和 `syscalls[]` 数组；用户态 `user/libs/syscall.c` 已包含 `sys_gettime()`、`sys_lab6_set_priority()`，但底层 `syscall()` 仍使用 32 位 `lw`。

**Post-Condition**  内核 `syscall()` 能正确分发全部 11 个系统调用（含 `SYS_gettime` 与 `SYS_lab6_set_priority`）并把返回值写入 `current->tf->gpr.a0`；用户态 `syscall()` 使用 RV64 64 位寄存器传参，不截断 64 位指针参数。

**Requirements**  不得删除或改动 `sys_gettime`、`sys_lab6_set_priority` 及其在 `syscalls[]` 中的索引；校验 `num < NUM_SYSCALLS` 且表项非空。

##### 调度框架 `schedule()` 适配（`code/kern/schedule/sched.c`）

**Pre-Condition**  `sched.c` 已实现 `sched_class_enqueue()`、`sched_class_dequeue()`、`sched_class_pick_next()`、`sched_class_proc_tick()`、`sched_init()` 与 `wakeup_proc()`，仅在文件末尾 `//lab4` 标记处缺失 `schedule()`。

**Post-Condition**  `schedule()` 完全通过 `sched_class_*` 接口完成调度，不再直接遍历 `proc_list`。

- **Case 1**  在 `local_intr_save` / `local_intr_restore` 保护下，将 `current->need_resched` 清零；若 `current->state == PROC_RUNNABLE`，调用 `sched_class_enqueue(current)`（内部自动跳过 `idleproc`）。
- **Case 2**  调用 `next = sched_class_pick_next()`；若 `next != NULL` 则调用 `sched_class_dequeue(next)`，否则回退为 `next = idleproc`；随后递增 `next->runs`，若 `next != current` 则调用 `proc_run(next)`。

**Requirements**  必须保留 `#include <default_sched.h>` 和 `sched_init()` 原有结构以兼容 `tools/inject.py` 自动注入；不在 `sched.c` 中写死 RR 或 Stride 的具体实现。

<a id="framework"></a>

### 2. 调度器框架与时钟中断更新

#### [PROMPT]

**任务**

在 `A:/OS/exp/Operation-System-Labs` 的 `lab6` 分支（已完成前序实验代码回填）上，完成 Lab 6 功能模块一的任务一与任务二，使新建进程在进入调度框架前具备确定的调度字段初值，并使时钟中断能够通过调度器框架统一驱动当前调度类的时间片消耗与重新调度标记。

- `code/kern/process/proc.c`：更新 `alloc_proc()`，在 `//lab6 function1-1 YOUR CODE update alloc_proc` 处初始化 Lab 6 新增的 6 个调度字段。
- `code/kern/trap/trap.c`：更新 `interrupt_handler()`，在 `//lab6 function1-2 YOUR CODE update interrupt_handler` 处将 `IRQ_S_TIMER` 分支的调度触发逻辑切换为调用 `sched_class_proc_tick(current)`。

**操作要求**

必须在项目中修改实际文件。只在上述两处 `//lab6 function1-*` 标记位置进行修改，保留课程标记并将 `YOUR CODE` 替换为学号 `2412712`。按前置条件直接实现，将改动限定在规格要求的行为内，不要删除或改写前序实验对其他 PCB 字段及中断分支的处理，也不要触碰队友负责的 `code/kern/schedule/default_sched.c`（`//lab6 function2 YOUR CODE`）与 `code/kern/schedule/default_sched_stride.c`（`//lab6 function3 YOUR CODE`）。不自动执行 `git commit` 或 `git push`。

**输出要求**

以工程实际代码为准，使用 [RELY]、[GUARANTEE] 和 [SPECIFICATION] 给出的接口、签名和行为。完成后在 `code/` 下执行编译检查，确认 `obj/kern/process/proc.o`、`obj/kern/trap/trap.o` 及除未实现的 `default_sched_class` 链接符号外的全部目标文件均零错误编译通过。简要列出两处改动摘要、各字段初值说明与实际编译输出。

#### [RELY]

- `code/kern/process/proc.h` 已在 `struct proc_struct` 中定义 6 个 Lab 6 调度字段：`struct run_queue *rq`、`list_entry_t run_link`、`int time_slice`、`skew_heap_entry_t lab6_run_pool`、`uint32_t lab6_stride`、`uint32_t lab6_priority`，且已包含 `<list.h>` 与 `<skew_heap.h>`。
- `code/libs/list.h` 提供 `list_init(list_entry_t *elm)`，用于将双向链表节点初始化为自环；`code/libs/skew_heap.h` 提供 `skew_heap_init(skew_heap_entry_t *a)`，用于将斜堆节点的 `parent`、`left`、`right` 均置为 `NULL`。
- `code/kern/process/proc.c` 的 `alloc_proc()` 已完成前序实验的 `memset` 及 `state`、`pid`、`pgdir`、`list_link`、`hash_link` 初始化，并在函数体内预留了 `//lab6 function1-1 YOUR CODE update alloc_proc`。
- `code/kern/schedule/sched.h` 与 `code/kern/schedule/sched.c` 已提供 `void sched_class_proc_tick(struct proc_struct *proc)`：当 `proc != idleproc` 时转发调用 `sched_class->proc_tick(rq, proc)`，当 `proc == idleproc` 时置 `proc->need_resched = 1`。
- `code/kern/trap/trap.c` 已包含 `<clock.h>`、`<sched.h>`、`<proc.h>`；`trap()` 已在返回用户态前检查 `current->need_resched` 并调用 `schedule()`。当前 `interrupt_handler()` 的 `IRQ_S_TIMER` 分支保留了 Lab 5 直接设置 `current->need_resched = 1` 的前序逻辑及 `//lab6 function1-2 YOUR CODE update interrupt_handler` 标记。

#### [GUARANTEE]

```c
static struct proc_struct *alloc_proc(void);      // code/kern/process/proc.c
void interrupt_handler(struct trapframe *tf);     // code/kern/trap/trap.c
```

保持现有函数签名、前序字段初始化与非定时器中断分支不变；调度策略与中断处理完全解耦，不向 `trap.c` 引入任何特定调度算法（RR/Stride）的直接实现。

#### [SPECIFICATION]

##### `alloc_proc`（任务一，`code/kern/process/proc.c`）

**Pre-Condition**  `kmalloc(sizeof(struct proc_struct))` 分配成功，前序实验对 `state`、`pid`、`pgdir`、`list_link`、`hash_link` 等字段的初始化已完成。

**Post-Condition**  新建进程控制块的所有 Lab 6 调度字段均具有确定的初始状态，可直接交给后续 `wakeup_proc()` 或任意调度类使用，且此时进程尚未加入任何运行队列。

- **Case 1**  当 `proc != NULL` 时，在 `//lab6 function1-1 2412712 update alloc_proc` 处依次完成：
  - `proc->rq = NULL;`
  - `list_init(&(proc->run_link));`
  - `proc->time_slice = 0;`
  - `skew_heap_init(&(proc->lab6_run_pool));`
  - `proc->lab6_stride = 0;`
  - `proc->lab6_priority = 0;`
- **Case 2**  当 `proc == NULL` 时保持直接返回 `NULL`，不解引用空指针。

**Requirements**  显式调用 `list_init(&(proc->run_link))` 与 `skew_heap_init(&(proc->lab6_run_pool))`（不得仅依赖前面的 `memset` 零填充，因为 `list_init` 需要形成自环而非全零）；不得在 `alloc_proc()` 中提前把进程入队，也不得修改前序字段的初始值。

##### `interrupt_handler`（任务二，`code/kern/trap/trap.c`）

**Pre-Condition**  CPU 触发中断并经 `trap_dispatch()` 进入 `interrupt_handler(struct trapframe *tf)`，`cause` 为去除最高位中断标志后的中断号。

**Post-Condition**  每次进入 `IRQ_S_TIMER` 分支时，下一次时钟中断已重新预约，全局 `ticks` 递增 1，且当前运行进程通过调度器框架统一接口收到一次时钟节拍。

- **Case 1**  `cause == IRQ_S_TIMER` 时，执行 `clock_set_next_event();` 和 `ticks++;`，并在 `//lab6 function1-2 2412712 update interrupt_handler` 处替换掉 Lab 5 直接设置 `current->need_resched = 1` 的代码，改为当 `current != NULL` 时调用 `sched_class_proc_tick(current);`。
- **Case 2**  `IRQ_S_SOFT`、`IRQ_S_EXT` 及 `default` 分支保持原有打印与处理逻辑不变。

**Requirements**  不得在 `interrupt_handler()` 中直接递减 `current->time_slice` 或写死 RR/Stride 调度逻辑；不得恢复每 100 ticks 停机的测试代码；`current != NULL` 判断不限制 `!trap_in_kernel(tf)`，由 `sched_class_proc_tick()` 统一区分 `idleproc` 与普通进程并更新调度标志，最终由 `trap()` 或 `cpu_idle()` 触发 `schedule()`。

<a id="rr"></a>

### 3. Round Robin 调度算法

#### [PROMPT]

**任务**

在 `A:/OS/exp/Operation-System-Labs` 的 `lab6` 分支（已完成前置回填与模块一任务一、任务二）上，完成 Lab 6 功能模块二：在 `code/kern/schedule/default_sched.c` 实现完整的时间片轮转（Round Robin）调度模块，并通过 `default_sched_class` 接入通用调度框架，使内核可完整链接并运行用户程序。

- `code/kern/schedule/default_sched.c`：在 `//lab6 function2 YOUR CODE` 处实现 `RR_init`、`RR_enqueue`、`RR_dequeue`、`RR_pick_next`、`RR_proc_tick` 以及 `struct sched_class default_sched_class`。

**操作要求**

必须在项目中修改实际文件。只在 `code/kern/schedule/default_sched.c` 的 `//lab6 function2 YOUR CODE` 标记处编写实现，保留课程标记并将 `YOUR CODE` 替换为学号 `2412712`。按前置条件直接实现，避免不必要的防御性代码，不要修改 `sched.c`、其他内核文件或队友负责的 `default_sched_stride.c`（`//lab6 function3 YOUR CODE`）。不自动执行 `git commit` 或 `git push`。

**输出要求**

以工程实际代码为准，使用 [RELY]、[GUARANTEE] 和 [SPECIFICATION] 给出的接口、签名和行为。完成后在 `code/` 下执行 `make` 验证完整链接出 `bin/kernel` 与 `bin/ucore.img`，并在 QEMU 中运行基础用户程序（如 `yield`、`priority` 或 `hello`）验证进程能够按时间片轮转调度并正常退出回收内存。简要列出改动、验证命令及实际运行输出。

#### [RELY]

- `code/kern/schedule/sched.h` 定义了 `MAX_TIME_SLICE`（值为 `5`）、`struct sched_class`（含 `name`、`init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`）和 `struct run_queue`（含 `run_list`、`proc_num`、`max_time_slice`、`lab6_run_pool`）。
- `code/kern/schedule/default_sched.h` 已声明 `extern struct sched_class default_sched_class;`；`code/kern/schedule/sched.c` 的 `sched_init()` 默认将 `sched_class` 绑定到 `&default_sched_class`。
- `code/kern/process/proc.h` 提供 `struct proc_struct` 的 `rq`、`run_link`、`time_slice`、`need_resched` 字段以及 `le2proc(le, member)` 宏；`alloc_proc()` 已将 `run_link` 初始化为空自环、`rq` 置空、`time_slice` 置 0。
- `code/libs/list.h` 提供 `list_init()`、`list_empty()`、`list_add_before()`、`list_del_init()`、`list_next()`。
- `code/kern/schedule/sched.c` 的 `schedule()` 调用顺序为：`sched_class_enqueue(current)` → `next = sched_class_pick_next()` → `sched_class_dequeue(next)`；`sched_class_enqueue()` 已过滤 `idleproc`，`sched_class_proc_tick()` 已对 `idleproc` 直接置 `need_resched = 1`，其余进程转发给 `sched_class->proc_tick(rq, proc)`。
- 评分注入测试 `code/tools/test_lab6.c` 会在对局部 `struct run_queue` 清零后直接调用 `default_sched_class.init(&test_rq)`，并断言 `name` 等于 `"RR_scheduler"`、`proc_num == 0` 且 `max_time_slice == MAX_TIME_SLICE`。

#### [GUARANTEE]

```c
// code/kern/schedule/default_sched.c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class default_sched_class = {
    .name = "RR_scheduler",
    .init = RR_init,
    .enqueue = RR_enqueue,
    .dequeue = RR_dequeue,
    .pick_next = RR_pick_next,
    .proc_tick = RR_proc_tick,
};
```

`default_sched_class` 为非 `static` 全局符号，成员名与 `default_sched.h` 声明及 `sched_class` 定义完全匹配。

#### [SPECIFICATION]

##### `RR_init`

**Pre-Condition**  `rq` 为有效的运行队列指针，其内容可能尚未初始化（例如刚经过 `memset(..., 0, ...)`）。

**Post-Condition**  `rq->run_list` 初始化为空双向循环链表，`rq->proc_num` 置为 `0`，`rq->max_time_slice` 置为 `MAX_TIME_SLICE`。

**Requirements**  同时设置 `rq->max_time_slice = MAX_TIME_SLICE`，确保直接单元测试和 `sched_init()` 路径下运行队列的最大时间片均有效。

##### `RR_enqueue`

**Pre-Condition**  `proc` 为可运行的非空闲进程且当前不在运行队列中（`list_empty(&(proc->run_link))` 成立）。

**Post-Condition**  `proc->run_link` 插入到 `rq->run_list` 队尾；`proc->time_slice` 处于 `(0, rq->max_time_slice]` 范围内；`proc->rq == rq`；`rq->proc_num` 加 1。

- **Case 1**  `proc->time_slice == 0 || proc->time_slice > rq->max_time_slice` 时，重置 `proc->time_slice = rq->max_time_slice`。
- **Case 2**  `0 < proc->time_slice <= rq->max_time_slice` 时，保留其剩余时间片。

**Requirements**  使用 `assert(list_empty(&(proc->run_link)))` 防止重复入队，使用 `list_add_before(&(rq->run_list), &(proc->run_link))` 将进程追加到队尾。

##### `RR_dequeue`

**Pre-Condition**  `proc` 当前位于 `rq` 中（`!list_empty(&(proc->run_link)) && proc->rq == rq` 成立）。

**Post-Condition**  `proc->run_link` 从 `rq->run_list` 中移除并重新初始化为空自环，`rq->proc_num` 减 1。

**Requirements**  使用 `assert(!list_empty(&(proc->run_link)) && proc->rq == rq)` 与 `list_del_init(&(proc->run_link))`。

##### `RR_pick_next`

**Pre-Condition**  `rq` 已初始化，所有可运行进程按入队顺序链接在 `rq->run_list` 中。

**Post-Condition**  返回队首进程指针或 `NULL`，不修改运行队列链表和 `proc_num`。

- **Case 1**  `le = list_next(&(rq->run_list))` 不等于 `&(rq->run_list)` 时，返回 `le2proc(le, run_link)`。
- **Case 2**  队列为空（`le == &(rq->run_list)`）时，返回 `NULL`。

**Requirements**  只选择不移除，出队由调用方通过 `RR_dequeue` 完成。

##### `RR_proc_tick`

**Pre-Condition**  时钟中断经 `sched_class_proc_tick()` 转发到本函数，`proc` 为当前正在运行的非空闲进程。

**Post-Condition**  若剩余时间片大于 0 则减 1；减完后（或原本）剩余时间片为 0 时，将 `proc->need_resched` 置为 `1`。

- **Case 1**  `proc->time_slice > 0`：执行 `proc->time_slice--`，若此时 `proc->time_slice == 0`，设置 `proc->need_resched = 1`。
- **Case 2**  `proc->time_slice == 0`：直接设置 `proc->need_resched = 1`。

**Requirements**  不直接调用 `schedule()`，也不操作运行队列链表；仅更新时间片与 `need_resched` 标志。

<a id="task-b"></a>

## 任务 B · 甘文杰（2412700）

<a id="stride"></a>

### 1. Stride Scheduling 调度算法

#### [PROMPT]

**任务**

在 `lab6` 分支（已完成前序代码回填与模块一、模块二）上，完成 Lab 6 功能模块三：在 `code/kern/schedule/default_sched_stride.c` 的 `//lab6 function3 YOUR CODE` 标记处实现基于斜堆的 Stride Scheduling 调度器，并通过 `stride_sched_class` 接入通用调度框架。

**操作要求**

只在 `code/kern/schedule/default_sched_stride.c` 中写实现，保留课程标记并将 `YOUR CODE` 替换为学号 `2412700`；不要修改 `sched.c`、`proc.c`、`skew_heap.h` 或队友负责的 `default_sched.c`。另外通过 Makefile 默认定义 `USE_STRIDE_SCHED`，使 `sched_init()` 中既有切换宏选中 `stride_sched_class`。实现应可读、低耦合，只依赖调度框架和斜堆接口。

**输出要求**

以工程实际代码为准，使用 [RELY]、[GUARANTEE]、[SPECIFICATION] 给出的接口。完成后编译、运行 `priority` 观察优先级比例，并通过 `make grade` 与主机侧单元测试验证。

#### [RELY]

- `code/kern/schedule/sched.h` 定义 `MAX_TIME_SLICE = 5`、`struct sched_class` 与 `struct run_queue { run_list, proc_num, max_time_slice, lab6_run_pool }`。
- `code/kern/process/proc.h` 的 `struct proc_struct` 已包含 `rq`、`run_link`、`time_slice`、`need_resched`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`，且 `le2proc(le, member)` 宏可用。
- `code/libs/skew_heap.h` 提供 `skew_heap_init()`、`skew_heap_insert()`、`skew_heap_remove()`，比较函数签名为 `int (*compare_f)(void *a, void *b)`，返回 `-1` 表示 `a` 优先。
- `code/kern/schedule/sched.c` 的 `schedule()` 调用顺序为：`enqueue(current)`（若可运行）→ `next = pick_next()` → `dequeue(next)`；`proc_tick` 只更新时间片与 `need_resched`。
- 评分注入测试 `tools/test_lab6.c` 要求 `stride_sched_class.name` 为 `"stride_scheduler"`，并检查 `init` 后 `proc_num == 0`、`lab6_run_pool == NULL`，以及入队、选最小 stride、`proc_tick`、出队后堆为空。

#### [GUARANTEE]

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
```

#### [SPECIFICATION]

- `#define BIG_STRIDE 0x7FFFFFFFu`；步长 `pass = BIG_STRIDE / priority`，优先级为 0 时按 1 处理，且 `pass` 至少为 1。
- `proc_stride_comp_f`：将两进程 `lab6_stride` 的无符号差转为 `int32_t` 后与 0 比较，正确处理 32 位溢出；在 stride 差不超过 `BIG_STRIDE = 2^31 - 1` 时符号正确，返回 `-1/0/1`。
- `stride_init`：初始化 `run_list`，`lab6_run_pool = NULL`，`proc_num = 0`，`max_time_slice = MAX_TIME_SLICE`。
- `stride_enqueue`：断言斜堆节点与 `rq` 处于未入队状态；优先级 0 归一化为 1；若运行队列为空则将 `lab6_stride` 清零；若 `time_slice` 无效（0 或超过 `max_time_slice`）则重置为 `max_time_slice`；设置 `proc->rq`，插入斜堆并递增 `proc_num`。
- `stride_dequeue`：断言 `proc->rq == rq` 且堆非空；从斜堆移除，`skew_heap_init` 清理残留指针，`proc->rq = NULL`，递减 `proc_num`。
- `stride_pick_next`：堆为空返回 `NULL`；否则返回堆根进程，并按 `pass` 累加其 `lab6_stride`（允许无符号回绕）。
- `stride_proc_tick`：`time_slice > 0` 时递减；为 0 时设置 `need_resched = 1`。

<a id="cfs"></a>

### 2. Challenge 2 简化版 CFS

#### [PROMPT]

**任务**

在 `lab6` 分支的简化版 CFS Challenge 2 中，基于调度框架与现有斜堆实现 `cfs_sched_class`，作为 `stride_sched_class` 之外的又一调度算法供横向对比。不修改 `struct proc_struct`，优先复用现有 Lab 6 字段与斜堆接口。

**操作要求**

新增 `code/kern/schedule/default_sched_cfs.c` 与 `default_sched_cfs.h`；仅在 `sched.c` 中增量增加 `USE_CFS_SCHED` 宏分支与头文件包含，不改变原有 RR/Stride 分支逻辑；Makefile 增加 `USE_CFS_SCHED=1` 选择项且默认仍为 Stride。不要修改课程评分测试或前序实验代码。

**输出要求**

实现完整的 CFS 调度类接口，说明与 Linux CFS 的简化差异，并提供主机侧单元测试与 QEMU `priority` 比例验证脚本，记录 Stride、CFS、RR 的对比结果。

#### [RELY]

- `struct proc_struct` 现有字段：`lab6_stride`、`lab6_priority`、`lab6_run_pool`、`time_slice`、`need_resched`、`rq`。
- `skew_heap_*` 提供最小堆语义的比较器接口；`struct sched_class` 提供 `init/enqueue/dequeue/pick_next/proc_tick`。
- `schedule()` 在重新调度时先把当前进程入队，再 `pick_next()` 后 `dequeue(next)`；时钟中断每个 tick 调用 `sched_class_proc_tick(current)`。

#### [GUARANTEE]

```c
// code/kern/schedule/default_sched_cfs.h
extern struct sched_class cfs_sched_class;

// code/kern/schedule/default_sched_cfs.c
static int cfs_vruntime_comp_f(void *a, void *b);
static void cfs_init(struct run_queue *rq);
static void cfs_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void cfs_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *cfs_pick_next(struct run_queue *rq);
static void cfs_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class cfs_sched_class = {
    .name = "cfs_scheduler",
    .init = cfs_init,
    .enqueue = cfs_enqueue,
    .dequeue = cfs_dequeue,
    .pick_next = cfs_pick_next,
    .proc_tick = cfs_proc_tick,
};
```

#### [SPECIFICATION]

- 字段复用约定：`lab6_stride` 表示虚拟运行时间 vruntime，`lab6_priority` 表示调度权重（越大获得 CPU 越多），`lab6_run_pool` 为斜堆节点。
- `#define CFS_SCALE (1u << 24)`；每消耗一个 tick，`vruntime += max(1, CFS_SCALE / weight)`，权重 0 归一化为 1。
- `cfs_vruntime_comp_f`：与 Stride 相同，使用 `int32_t` 有符号差值比较处理 32 位回绕。
- `cfs_init`：初始化空堆、`proc_num = 0`、`max_time_slice = MAX_TIME_SLICE`。
- `cfs_enqueue`：断言节点与 `rq` 未使用；归一化 0 优先级；队列为空时 vruntime 从 0 开始；维护 `time_slice`、`proc->rq`、斜堆与 `proc_num`。
- `cfs_dequeue`：从斜堆移除并清理节点指针，清空 `proc->rq`，递减 `proc_num`。
- `cfs_pick_next`：返回堆根（最小 vruntime）进程，堆空返回 `NULL`；**不在选择时扣减 vruntime**，由 tick 按实际运行时间计费。
- `cfs_proc_tick`：每 tick 增加 vruntime，递减 `time_slice`，耗尽时置 `need_resched = 1`。
- 简化范围（对比 Linux CFS）：单核、无红黑树（复用斜堆）、固定时间片 `MAX_TIME_SLICE` 而非动态调度周期、无 sleeper 的 min_vruntime 补偿、无组调度/负载均衡。

<a id="task-c"></a>

## 任务 C · 向宇航（2413318）

<a id="fifo"></a>

### 1. FIFO 与非抢占式队列

#### [PROMPT]

在 `kern/schedule/default_sched_batch.c` 实现单核先来先服务调度，导出 `fifo_sched_class`。提供可供 SJF 复用的链表操作。在 `tools/tests/` 增加主机端验证，直接编译内核策略源文件，禁止通过改动 RR 来模拟非抢占。给出顺序、让出及非法操作的断言结果。

#### [RELY]

- `kern/schedule/sched.h` 给出 `struct sched_class` 的 `name/init/enqueue/dequeue/pick_next/proc_tick`。`struct run_queue` 的 `list_entry_t run_list` 是哨兵，`unsigned int proc_num` 记录等待中的进程数。
- `proc_struct` 中的 `struct run_queue *rq`、`list_entry_t run_link`、`volatile bool need_resched` 反映归属、链接与调度请求。`alloc_proc` 已初始化空链接。`libs/list.h` 提供 `list_init`、`list_empty`、`list_add_before`、`list_next`、`list_del_init`，`le2proc(le, run_link)` 从节点恢复 PCB。
- `schedule()` 关中断后将仍可运行的当前进程入队，选中后另行调用出队接口。框架过滤 idle。`do_yield()` 写入 `need_resched`。

#### [GUARANTEE]

```c
static void batch_init(struct run_queue *rq);
static void batch_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void batch_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *fifo_pick_next(struct run_queue *rq);
static void batch_proc_tick(struct run_queue *rq, struct proc_struct *proc);
extern struct sched_class fifo_sched_class;
```

#### [SPECIFICATION]

| 函数 | Pre-Condition | Post-Condition | Case / Requirements |
|---|---|---|---|
| `batch_init` | 队列已分配，尚无任务 | 链表为空，计数为零 | 不依赖原来的计数 |
| `batch_enqueue` | 非 idle、可运行、链接空且 `rq == NULL` | 进入队尾，记录归属，计数加一 | 重复入队触发断言 |
| `batch_dequeue` | 进程属于指定队列且计数为正 | 从链表移除，节点恢复自环，归属置空，计数减一 | 未入队或归属错误触发断言 |
| `fifo_pick_next` | 队列已初始化 | 返回最早入队的进程，队列不变 | 空时返回 `NULL`，单进程可重复选择 |
| `batch_proc_tick` | 当前为正在运行的非空闲进程 | 保持已有调度请求及时间片 | 连续 tick 不发起抢占，显式让出仍生效 |

四项队列操作均应为 O(1)。主动让出后重新排到同批任务末尾，阻塞或退出者由框架排除。

<a id="sjf"></a>

### 2. SJF 与首次入队前的长度提示

#### [PROMPT]

扩展 `default_sched_batch.c`，新增非抢占式 `sjf_sched_class`。在 `kern/process/proc.[ch]`、`kern/syscall/syscall.c`、`libs/unistd.h` 和 `user/libs/{syscall,ulib}.[ch]` 中提供父进程可用的创建接口。让子进程第一次被选择时就有预计工作量。保持现有进程复制、错误回收和优先级语义，补齐主机测试桩字段和排序用例。

#### [RELY]

- `SYS_fork=2`，`SYS_lab6_set_priority=255`，编号 254 空闲。用户端 `syscall` 使用 a0 传号，a1–a5 传参数。内核以 `uint64_t arg[]` 接收，并由 `current->tf` 取得陷阱帧和 `tf->gpr.sp`。
- 原有 `do_fork` 负责资源分配、复制上下文、PID 和父子关系登记，最后 `wakeup_proc(proc)` 使子进程可运行。`alloc_proc` 先清零 PCB。`lab6_priority` 是 Stride/CFS 的权重。
- 使用第一组的四个 `batch_*` 回调和链表顺序。加入 `uint32_t sjf_hint`，0 表示未知，正数是预计工作量单位。

#### [GUARANTEE]

```c
// user/libs
int fork_with_hint(uint32_t hint);
int sys_fork_with_hint(uint32_t hint);
// kern/syscall
static int sys_fork_with_hint(uint64_t arg[]);
// kern/process
static struct proc_struct *alloc_proc(void);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int do_fork_with_hint(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf, uint32_t hint);
// kern/schedule
static struct proc_struct *sjf_pick_next(struct run_queue *rq);
extern struct sched_class sjf_sched_class;
```

#### [SPECIFICATION]

| 函数 | Pre-Condition | Post-Condition | Case / Requirements |
|---|---|---|---|
| `fork_with_hint` | 用户态调用，hint 为无符号数 | 向调用者返回创建结果 | 父进程得到 PID，子进程得到 0，失败返回负值 |
| 用户 `sys_fork_with_hint` | 用户系统调用封装可用 | 通过 `SYS_fork_with_hint=254` 传入 hint | 其余寄存器参数清零 |
| 内核 `sys_fork_with_hint` | 有效当前陷阱帧 | 以普通 fork 的栈和复制语义创建进程 | 提示取参数低 32 位，不改父 PCB |
| `alloc_proc` | 内核分配器可用 | 新 PCB 提示为 0 | 分配失败仍返回 `NULL` |
| `do_fork` | 既有调用者传入合法上下文 | 与带提示创建共享实现，提示为 0 | 原签名、内核线程路径和错误码不变 |
| `do_fork_with_hint` | 与原创建路径相同 | 首次唤醒前已绑定 hint，子进程可被正确排序 | 进程数超限、栈或地址空间申请失败时维持原回收路径 |
| `sjf_pick_next` | 就绪链表已初始化 | 返回最短已知作业，平局按队列先后 | 空队列返回 `NULL`，全部未知时按 FIFO，最大非零值仍先于未知值 |

选择允许 O(n) 扫描。提示固定，重新入队后不扣减，不能演变为最短剩余时间抢占调度。

<a id="mlfq"></a>

### 3. 多级反馈队列

#### [PROMPT]

在 `kern/schedule/default_sched_mlfq.c` 实现三级反馈队列，扩展 `sched.h`、PCB 初始化和主机测试桩。兼顾新任务响应、同级轮转及长任务推进。测试主动让出、低层抢占、降级、最低层轮转和全局提升后队列一致性。

#### [RELY]

`proc_struct` 已有 `int time_slice`、`volatile bool need_resched`、`run_link`、`rq`。新增 `unsigned int mlfq_level`。`run_queue` 增加 `list_entry_t mlfq[MLFQ_LEVELS]` 和 `unsigned int mlfq_ticks`。`MLFQ_LEVELS=3`，`MLFQ_BOOST_TICKS=50`。框架对非 idle 进程调用时钟回调，运行者已出队，返回用户态前检查调度请求。使用第一组中的链表接口及 `list_del`。

#### [GUARANTEE]

```c
static struct proc_struct *alloc_proc(void);
static void mlfq_init(struct run_queue *rq);
static void mlfq_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void mlfq_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *mlfq_pick_next(struct run_queue *rq);
static void mlfq_boost(struct run_queue *rq);
static void mlfq_proc_tick(struct run_queue *rq, struct proc_struct *proc);
extern struct sched_class mlfq_sched_class;
```

#### [SPECIFICATION]

| 函数 | Pre-Condition | Post-Condition | Case / Requirements |
|---|---|---|---|
| `alloc_proc` | 分配成功 | 新进程初始为第 0 级，时间片为 0 | 不继承父进程等级 |
| `mlfq_init` | 空运行队列 | 三级链表、总数、提升计数初始化完成 | 0 级最高 |
| `mlfq_enqueue` | 合法层级，未在队中 | 加入对应队尾，归属和总数同步 | 保留有效剩余预算，零、负值或过大时按层补为 2、4、8 tick，重复入队断言 |
| `mlfq_dequeue` | 节点确属该队列 | 自环、归属为空、总数减一 | 不清掉层级和预算，错误归属断言 |
| `mlfq_pick_next` | 所有链表已初始化 | 返回最高非空层队首 | 全空返回 `NULL`，不改变队列 |
| `mlfq_boost` | 在时钟回调的保护范围内 | 所有等待者归到第 0 级，预算恢复为 2 | 原高层在先，同层相对顺序和总数保持 |
| `mlfq_proc_tick` | 当前进程不在队中 | 预算用完降一级并申请调度，最低级不再降低 | 高层有人等待时保留剩余预算并申请抢占。第 50 个非空闲 tick 优先执行提升，运行者也重置并申请调度 |

普通 tick 至多检查三级。全局提升只处理运行和就绪任务，睡眠进程保留原等级与剩余预算。

<a id="integration"></a>

### 4. 调度类接入与主机验收

#### [PROMPT]

修改 `Makefile`、`kern/schedule/default_sched.h` 和 `kern/schedule/sched.c`，让六种策略能用同一构建选项选择，保留旧参数。把前三组测试写到 `tools/tests/test_challenge1.c` 与 `run_challenge1.sh`，继续支持现有 Stride、CFS 单测和原版评分器。

#### [RELY]

原 `sched_init` 初始化 `timer_list`、静态 `__rq` 和 `MAX_TIME_SLICE=5`，绑定 `sched_class` 后调用 `init` 并打印名称。已有 `default_sched_class`、`stride_sched_class`、`cfs_sched_class`，其中 `default_sched_class` 是 RR。原构建默认 `USE_STRIDE_SCHED=1`，`USE_CFS_SCHED=1` 优先。`tools/inject.py` 依赖单个 `sched_init` 定义和 `default_sched.h` 包含点。主机端 `tools/tests/stubs/assert.h` 的断言会打印 `ASSERT FAILED:` 并以非零状态退出。

#### [GUARANTEE]

```c
void sched_init(void);
extern struct sched_class fifo_sched_class;
extern struct sched_class sjf_sched_class;
extern struct sched_class mlfq_sched_class;
// tools/tests/test_challenge1.c
static void prepare(struct proc_struct *p, uint32_t hint);
static void take(struct sched_class *sc, struct run_queue *rq, struct proc_struct *p);
static void test_batch(struct sched_class *sc, const int order[]);
static void test_mlfq(void);
int main(int argc, char **argv);
```

#### [SPECIFICATION]

| 接口 | Pre-Condition | Post-Condition | Case / Requirements |
|---|---|---|---|
| `SCHED` 和 `sched_init` | 干净构建，启动时尚无就绪任务 | 绑定唯一策略、初始化队列并打印类名 | 可选 `fifo/sjf/mlfq/rr/stride/cfs`，显式选项优先，非法名称构建失败，未指定时沿用旧开关 |
| `prepare` | 测试 PCB 可写 | 可首次入队，hint 与输入一致 | 重新初始化空链接 |
| `take` | 指定进程应当胜出 | 校验选择，出队后计数减一且归属清空 | 不一致则测试失败 |
| `test_batch` | 提供策略与期望顺序 | 验证不同提示、空队列、同长度轮换和非抢占 | 重复 100 轮，不能丢失已有让出请求 |
| `test_mlfq` | 实际策略已链接 | 逐次检查预算、等级、抢占和提升 | 检查最低层和提升时运行者、等待者的状态 |
| `main` 与测试脚本 | 主机 GCC 可用 | 正向用例通过，负向用例按预期触发断言 | 三种策略分别测试重复入队和未入队出队。脚本检查退出码和断言文本，隔离临时产物 |

<a id="benchmark"></a>

### 5. 六策略定量评测

#### [PROMPT]

在 `kern/schedule/sched.c`、`kern/process/proc.[ch]` 及 `Makefile` 增加仅 `BENCH=1` 启用的统计和测试入口。实现 `user/schedbench.c` 与 `tools/tests/bench_challenge1.py`。在同一台机器上量化比较六种策略，交付每次启动的带时区日期、真实串口记录、逐任务 CSV、每场景三轮统计及可复现命令。避免把父进程回收顺序当作子进程完成顺序。

#### [RELY]

- `clock.h` 的 `extern volatile size_t ticks` 每次时钟中断递增，现有 `gettime_msec()` 按每 tick 10 ms 换算。`schedule` 在出队之后增加 `next->runs`，仅在 `next != current` 时执行 `proc_run`。
- `proc_struct` 已有 `int pid, runs` 和 `uint32_t sjf_hint`。仅在 `SCHED_BENCH` 下附加清零的无符号计数 `arrival, first, finish, queued, wait, max_wait, cpu, window, switches`。`do_exit` 标记僵尸，`do_wait` 回收 PCB。
- 用户态可用 `fork_with_hint`、`void yield(void)`、`int waitpid(int pid, int *store)`、`exit`。正常默认程序为 `priority`，课程指定 `TEST/TESTSTART/TESTSIZE` 的构建优先。QEMU 使用 virt、默认 OpenSBI、`bin/ucore.img` 和加载地址 `0x80200000`。

#### [GUARANTEE]

```c
static inline void sched_class_enqueue(struct proc_struct *proc);
static inline void sched_class_dequeue(struct proc_struct *proc);
void sched_class_proc_tick(struct proc_struct *proc);
int do_exit(int error_code);
int do_wait(int pid, int *code_store);
static int user_main(void *arg);
// user/schedbench.c
static int spawn(unsigned int units, unsigned int yield_every);
static void reap(int pid);
static void batch(const char *name, const unsigned int units[], int interactive);
int main(void);
```

```python
def require(ok, message): ...
def boot(): ...
def run(log): ...
def parse(policy, repeat, stamp, raw): ...
def metrics(jobs): ...
def save_csv(path, rows): ...
def summarize(log, directory): ...
```

#### [SPECIFICATION]

| 函数 | Pre-Condition | Post-Condition | Case / Requirements |
|---|---|---|---|
| `sched_class_enqueue` | 非 idle，hint 非零 | 记录本次排队起点，首次入队写入到达时间 | 重入队不得改写首次到达时间 |
| `sched_class_dequeue` | 即将选中测量任务 | 更新累计等待、最长单次等待、首次执行和切入次数 | 同进程再次选中只算调度，不能计作实际切入 |
| `sched_class_proc_tick` | 当前进程合法 | 统计测量任务 CPU tick，照常转发给策略 | 等长场景必须最先执行，仅前 25 个工作进程 tick 进入公平性窗口 |
| `do_exit` | 进程正在退出 | 在进入僵尸状态时保存完成时间 | 保留原资源释放、唤醒和调度路径 |
| `do_wait` | 已确认退出状态可交付 | 释放 PCB 前输出测量进程的完整 `JOB` 记录 | 只输出一次，错误路径不提前消费结果 |
| `user_main` | 内核将装入用户程序 | 评测模式选择 `schedbench` | 显式课程测试最高优先，普通构建保留 `priority` |
| `spawn` | 工作量大于零 | 父进程得到 PID，子进程完成固定计算后正常退出 | 每单位 200 万次无符号递推，按正间隔在单位之间让出，0 表示不主动让出 |
| `reap` | 指定子进程由调用者创建 | 已回收并确认退出码为 0 | 失败必须触发断言 |
| `batch` | 给定 5 个工作量 | 完成创建、等待并输出场景边界 | 交互组后三个任务每单位让出 |
| `main` | 一次全新启动 | 按等长、混合、交互、分批四组完成任务 | 工作量分别为 5×24、60/16/4/12/8、40/40/10/10/10、120 加四批各两个 4。长任务每 8 单位让出，生产者提示为 1，回收上一批后再创建下一批 |
| `require` | 给定检查条件 | 条件成立时继续 | 失败抛出带原因的 `ValueError` |
| `boot` | 当前镜像已构建 | 获取串口输出并回收 QEMU | 最多轮询约 15 秒，到达既有终止标志后结束，超时残缺输出必须被拒绝 |
| `run` | 具备交叉工具链和 QEMU | 每种策略干净构建一次，独立启动三次 | 记录北京时间、构建命令和输出，验证失败时保留日志 |
| `parse` | 一轮串口记录 | 得到 24 条工作进程数据，排除生产者 | 检查类名、场景、PID、工作量、顺序、计数与退出。只接受内存检查成功后原有的 `initproc exit.` |
| `metrics` | 单轮同场景任务齐全 | 得出平均响应、周转、等待、最长等待、吞吐、调度与切入次数 | 仅等长组用窗口 CPU 分配计算 Jain 指数 |
| `save_csv` | 给定非空同列记录 | 写入有列名的 CSV | 保留逐任务明细与汇总 |
| `summarize` | 日志含 18 次完整启动 | 重算 432 条工作记录和 24 组均值、最小值、最大值 | `--replay` 不编译、不运行 QEMU，缺组不得输出通过结论 |

最终用默认配置执行原版 `make grade`，另行报告课程分数与 Challenge 测试结果。
