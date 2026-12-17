[PROMPT]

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

[RELY]

- 历史参考提交（只读查看，使用 `git show <ref>:<path>`）：`origin/lab5`（`838ad60525acd9b309b850056dea90e75d57d361`）、`lab4`（`ea846f5940225b0c17cff7af9d90a58aebbb25af`）、`lab3`（`007a2b9b191cd63128642dcd3eb6145da0037263`）、`lab2`（`ba88beae418e63456d55f92f29cbd6e5db9a421c`）；当前 `lab6` 初始提交为 `055b990bf28cd44dd7c5c8dd38286868f3c42a74`。
- `code/kern/process/proc.h` 在 `struct proc_struct` 中已新增 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`，并声明 `void lab6_set_priority(uint32_t priority)`；`code/kern/process/proc.c` 已包含 `lab6_set_priority()` 和基础辅助函数，但缺失 `alloc_proc`、`proc_run`、`copy_mm`、`copy_thread`、`do_fork`、`do_exit`、`load_icode`、`do_execve`、`kernel_execve`、`user_main`、`init_main`、`proc_init`、`cpu_idle`、`do_wait`、`do_yield`、`do_kill` 等主流程函数。
- `code/kern/schedule/sched.h` 和 `code/kern/schedule/sched.c` 已定义 `struct sched_class`、`struct run_queue` 及 `sched_class_enqueue()`、`sched_class_dequeue()`、`sched_class_pick_next()`、`sched_class_proc_tick()`、`sched_init()`、`wakeup_proc()`。`tools/inject.py` 在评分时会定位 `sched.c` 中的 `#include <default_sched.h>` 与 `sched_init()` 函数体末尾，必须完整保留这两处锚点。
- `code/kern/syscall/syscall.c` 已包含 `sys_gettime()`、`sys_lab6_set_priority()` 和包含 `SYS_gettime`、`SYS_lab6_set_priority` 在内的完整 `syscalls[]` 分发表。`code/user/libs/syscall.c` 原始骨架仍使用 32 位 `lw` 加载参数，RV64 下传 64 位指针会被截断，需参照 `origin/lab5:code/user/libs/syscall.c` 的 64 位寄存器传参方式适配并保留 Lab 6 新增的用户态封装。
- `code/kern/trap/trap.c` 的 `trap()` 已实现在返回用户态前检查 `PF_EXITING` 和 `current->need_resched` 并调用 `schedule()`；文件内仅缺 `interrupt_handler()` 和 `exception_handler()`。

[GUARANTEE]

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

[SPECIFICATION]

## 内存与虚拟内存回填（`default_pmm.c`、`pmm.c`、`vmm.c`）

**Pre-Condition**  `lab6` 骨架保留了 `basic_check()`、`default_check()`、`pmm_init()`、页表释放及 `mm_struct`/`vma_struct` 基础管理逻辑，仅空缺 `//lab2`、`//lab4`、`//lab5` 标记处。

**Post-Condition**  物理页初始化、First-Fit（或按 `lab5` 现有管理器配置）、`page_insert()`、`page_remove()`、`copy_range()` 和 `dup_mmap()` 均正确补全，物理页引用计数与 TLB 刷新行为与 `origin/lab5` 一致。

- **Case 1**  若 `origin/lab5` 中 `copy_range()` / `dup_mmap()` 包含 COW 分支，需同时确认 `exception_handler()` 中具备对应写缺页处理，或统一确保 `forktest`、`forktree`、`matrix`、`priority` 等进程创建路径行为完全一致且无缺页崩溃。
- **Case 2**  不迁入与 Lab 6 无关的 Lab 2 扩展分配器（Buddy/SLUB）或 Lab 5 专用调试开关。

**Requirements**  逐函数补入标记位置，不覆盖 Lab 6 的 `memlayout.h`、`pmm.h`、`vmm.h` 和 `Makefile`。

## 中断与异常回填（`trapentry.S`、`trap.c`）

**Pre-Condition**  `trapentry.S` 已提供 `SAVE_ALL`、`__trapret` 和 `forkrets`，缺少 `RESTORE_ALL`（`#lab5`）和 `__alltraps` 中调用 `trap` 的汇编代码（`#lab3`）；`trap.c` 缺少 `interrupt_handler()` 与 `exception_handler()`。

**Post-Condition**  用户态与内核态陷入和返回均可正确切换 `sscratch`、保存并恢复通用寄存器与 `sstatus`/`sepc`；`exception_handler()` 能正确分发 `CAUSE_USER_ECALL` 及处理页错误/非法指令等异常。

- **Case 1**  在 `//lab6 function1-2 YOUR CODE update interrupt_handler` 处先补回前序实验版 `interrupt_handler()`，保留 `//lab6 function1-2 YOUR CODE update interrupt_handler` 注释标记以便模块一任务二在此更新 `sched_class_proc_tick(current)`，同时去除实验三中每 100 ticks 停机的测试代码。
- **Case 2**  在 `//lab5 请补充你在lab5中的代码` 处补回 `exception_handler()`，确保用户态 `ecall` 调用 `syscall()` 且返回前推进 `epc`。

**Requirements**  不修改 `trap.c` 已有的 `trap()`、`trap_dispatch()` 和 `kernel_execve_ret` 声明；保留中断分支扩展结构。

## 进程管理与上下文切换回填（`switch.S`、`proc.c`）

**Pre-Condition**  `proc.c` 仅包含链表哈希辅助函数、栈/页目录基础辅助函数、宏 `KERNEL_EXECVE`/`KERNEL_EXECVE2` 与 `lab6_set_priority()`；`switch.S` 为空骨架。

**Post-Condition**  `switch_to` 按 RV64 `struct context` 布局完成 `ra`、`sp`、`s0`–`s11` 的保存与恢复；`proc.c` 具备完整的进程生命周期管理，能够创建 `idleproc`、`initproc`、`user_main` 并装载运行内嵌用户程序。

- **Case 1**  在 `//lab6 function1-1 YOUR CODE update alloc_proc` 处先补回前序实验版 `alloc_proc()`，并在函数体内保留 `//lab6 function1-1 YOUR CODE update alloc_proc` 标记，留给模块一任务一补充 Lab 6 调度字段初始化。
- **Case 2**  补回 `proc.c` 其余函数时，保留 `lab6_set_priority()` 及其原有语义与输出格式，不改变 `KERNEL_EXECVE` 宏定义。

**Requirements**  `proc_run()` 须在关中断下按顺序更新 `current`、写入 Sv39 `satp`、执行 `flush_tlb()` 并调用 `switch_to()`；`do_fork()` / `do_exit()` / `do_wait()` / `do_yield()` / `do_kill()` 须与 `wakeup_proc()` 及 Lab 6 的 `schedule()` 正确配合。

## 系统调用回填与适配（`kern/syscall/syscall.c`、`user/libs/syscall.c`）

**Pre-Condition**  内核 `syscall.c` 已定义 `sys_gettime()`、`sys_lab6_set_priority()` 和 `syscalls[]` 数组；用户态 `user/libs/syscall.c` 已包含 `sys_gettime()`、`sys_lab6_set_priority()`，但底层 `syscall()` 仍使用 32 位 `lw`。

**Post-Condition**  内核 `syscall()` 能正确分发全部 11 个系统调用（含 `SYS_gettime` 与 `SYS_lab6_set_priority`）并把返回值写入 `current->tf->gpr.a0`；用户态 `syscall()` 使用 RV64 64 位寄存器传参，不截断 64 位指针参数。

**Requirements**  不得删除或改动 `sys_gettime`、`sys_lab6_set_priority` 及其在 `syscalls[]` 中的索引；校验 `num < NUM_SYSCALLS` 且表项非空。

## 调度框架 `schedule()` 适配（`code/kern/schedule/sched.c`）

**Pre-Condition**  `sched.c` 已实现 `sched_class_enqueue()`、`sched_class_dequeue()`、`sched_class_pick_next()`、`sched_class_proc_tick()`、`sched_init()` 与 `wakeup_proc()`，仅在文件末尾 `//lab4` 标记处缺失 `schedule()`。

**Post-Condition**  `schedule()` 完全通过 `sched_class_*` 接口完成调度，不再直接遍历 `proc_list`。

- **Case 1**  在 `local_intr_save` / `local_intr_restore` 保护下，将 `current->need_resched` 清零；若 `current->state == PROC_RUNNABLE`，调用 `sched_class_enqueue(current)`（内部自动跳过 `idleproc`）。
- **Case 2**  调用 `next = sched_class_pick_next()`；若 `next != NULL` 则调用 `sched_class_dequeue(next)`，否则回退为 `next = idleproc`；随后递增 `next->runs`，若 `next != current` 则调用 `proc_run(next)`。

**Requirements**  必须保留 `#include <default_sched.h>` 和 `sched_init()` 原有结构以兼容 `tools/inject.py` 自动注入；不在 `sched.c` 中写死 RR 或 Stride 的具体实现。
