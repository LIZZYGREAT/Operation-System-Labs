[PROMPT]

**任务**

在 `A:/OS/exp/Operation-System-Labs` 的 `lab6` 分支（已完成前序实验代码回填）上，完成 Lab 6 功能模块一的任务一与任务二，使新建进程在进入调度框架前具备确定的调度字段初值，并使时钟中断能够通过调度器框架统一驱动当前调度类的时间片消耗与重新调度标记。

- `code/kern/process/proc.c`：更新 `alloc_proc()`，在 `//lab6 function1-1 YOUR CODE update alloc_proc` 处初始化 Lab 6 新增的 6 个调度字段。
- `code/kern/trap/trap.c`：更新 `interrupt_handler()`，在 `//lab6 function1-2 YOUR CODE update interrupt_handler` 处将 `IRQ_S_TIMER` 分支的调度触发逻辑切换为调用 `sched_class_proc_tick(current)`。

**操作要求**

必须在项目中修改实际文件。只在上述两处 `//lab6 function1-*` 标记位置进行修改，保留课程标记并将 `YOUR CODE` 替换为学号 `2412712`。按前置条件直接实现，将改动限定在规格要求的行为内，不要删除或改写前序实验对其他 PCB 字段及中断分支的处理，也不要触碰队友负责的 `code/kern/schedule/default_sched.c`（`//lab6 function2 YOUR CODE`）与 `code/kern/schedule/default_sched_stride.c`（`//lab6 function3 YOUR CODE`）。不自动执行 `git commit` 或 `git push`。

**输出要求**

以工程实际代码为准，使用 [RELY]、[GUARANTEE] 和 [SPECIFICATION] 给出的接口、签名和行为。完成后在 `code/` 下执行编译检查，确认 `obj/kern/process/proc.o`、`obj/kern/trap/trap.o` 及除未实现的 `default_sched_class` 链接符号外的全部目标文件均零错误编译通过。简要列出两处改动摘要、各字段初值说明与实际编译输出。

[RELY]

- `code/kern/process/proc.h` 已在 `struct proc_struct` 中定义 6 个 Lab 6 调度字段：`struct run_queue *rq`、`list_entry_t run_link`、`int time_slice`、`skew_heap_entry_t lab6_run_pool`、`uint32_t lab6_stride`、`uint32_t lab6_priority`，且已包含 `<list.h>` 与 `<skew_heap.h>`。
- `code/libs/list.h` 提供 `list_init(list_entry_t *elm)`，用于将双向链表节点初始化为自环；`code/libs/skew_heap.h` 提供 `skew_heap_init(skew_heap_entry_t *a)`，用于将斜堆节点的 `parent`、`left`、`right` 均置为 `NULL`。
- `code/kern/process/proc.c` 的 `alloc_proc()` 已完成前序实验的 `memset` 及 `state`、`pid`、`pgdir`、`list_link`、`hash_link` 初始化，并在函数体内预留了 `//lab6 function1-1 YOUR CODE update alloc_proc`。
- `code/kern/schedule/sched.h` 与 `code/kern/schedule/sched.c` 已提供 `void sched_class_proc_tick(struct proc_struct *proc)`：当 `proc != idleproc` 时转发调用 `sched_class->proc_tick(rq, proc)`，当 `proc == idleproc` 时置 `proc->need_resched = 1`。
- `code/kern/trap/trap.c` 已包含 `<clock.h>`、`<sched.h>`、`<proc.h>`；`trap()` 已在返回用户态前检查 `current->need_resched` 并调用 `schedule()`。当前 `interrupt_handler()` 的 `IRQ_S_TIMER` 分支保留了 Lab 5 直接设置 `current->need_resched = 1` 的前序逻辑及 `//lab6 function1-2 YOUR CODE update interrupt_handler` 标记。

[GUARANTEE]

```c
static struct proc_struct *alloc_proc(void);      // code/kern/process/proc.c
void interrupt_handler(struct trapframe *tf);     // code/kern/trap/trap.c
```

保持现有函数签名、前序字段初始化与非定时器中断分支不变；调度策略与中断处理完全解耦，不向 `trap.c` 引入任何特定调度算法（RR/Stride）的直接实现。

[SPECIFICATION]

## `alloc_proc`（任务一，`code/kern/process/proc.c`）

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

## `interrupt_handler`（任务二，`code/kern/trap/trap.c`）

**Pre-Condition**  CPU 触发中断并经 `trap_dispatch()` 进入 `interrupt_handler(struct trapframe *tf)`，`cause` 为去除最高位中断标志后的中断号。

**Post-Condition**  每次进入 `IRQ_S_TIMER` 分支时，下一次时钟中断已重新预约，全局 `ticks` 递增 1，且当前运行进程通过调度器框架统一接口收到一次时钟节拍。

- **Case 1**  `cause == IRQ_S_TIMER` 时，执行 `clock_set_next_event();` 和 `ticks++;`，并在 `//lab6 function1-2 2412712 update interrupt_handler` 处替换掉 Lab 5 直接设置 `current->need_resched = 1` 的代码，改为当 `current != NULL` 时调用 `sched_class_proc_tick(current);`。
- **Case 2**  `IRQ_S_SOFT`、`IRQ_S_EXT` 及 `default` 分支保持原有打印与处理逻辑不变。

**Requirements**  不得在 `interrupt_handler()` 中直接递减 `current->time_slice` 或写死 RR/Stride 调度逻辑；不得恢复每 100 ticks 停机的测试代码；`current != NULL` 判断不限制 `!trap_in_kernel(tf)`，由 `sched_class_proc_tick()` 统一区分 `idleproc` 与普通进程并更新调度标志，最终由 `trap()` 或 `cpu_idle()` 触发 `schedule()`。
