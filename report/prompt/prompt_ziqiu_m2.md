[PROMPT]

**任务**

在 `A:/OS/exp/Operation-System-Labs` 的 `lab6` 分支（已完成前置回填与模块一任务一、任务二）上，完成 Lab 6 功能模块二：在 `code/kern/schedule/default_sched.c` 实现完整的时间片轮转（Round Robin）调度模块，并通过 `default_sched_class` 接入通用调度框架，使内核可完整链接并运行用户程序。

- `code/kern/schedule/default_sched.c`：在 `//lab6 function2 YOUR CODE` 处实现 `RR_init`、`RR_enqueue`、`RR_dequeue`、`RR_pick_next`、`RR_proc_tick` 以及 `struct sched_class default_sched_class`。

**操作要求**

必须在项目中修改实际文件。只在 `code/kern/schedule/default_sched.c` 的 `//lab6 function2 YOUR CODE` 标记处编写实现，保留课程标记并将 `YOUR CODE` 替换为学号 `2412712`。按前置条件直接实现，避免不必要的防御性代码，不要修改 `sched.c`、其他内核文件或队友负责的 `default_sched_stride.c`（`//lab6 function3 YOUR CODE`）。不自动执行 `git commit` 或 `git push`。

**输出要求**

以工程实际代码为准，使用 [RELY]、[GUARANTEE] 和 [SPECIFICATION] 给出的接口、签名和行为。完成后在 `code/` 下执行 `make` 验证完整链接出 `bin/kernel` 与 `bin/ucore.img`，并在 QEMU 中运行基础用户程序（如 `yield`、`priority` 或 `hello`）验证进程能够按时间片轮转调度并正常退出回收内存。简要列出改动、验证命令及实际运行输出。

[RELY]

- `code/kern/schedule/sched.h` 定义了 `MAX_TIME_SLICE`（值为 `5`）、`struct sched_class`（含 `name`、`init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`）和 `struct run_queue`（含 `run_list`、`proc_num`、`max_time_slice`、`lab6_run_pool`）。
- `code/kern/schedule/default_sched.h` 已声明 `extern struct sched_class default_sched_class;`；`code/kern/schedule/sched.c` 的 `sched_init()` 默认将 `sched_class` 绑定到 `&default_sched_class`。
- `code/kern/process/proc.h` 提供 `struct proc_struct` 的 `rq`、`run_link`、`time_slice`、`need_resched` 字段以及 `le2proc(le, member)` 宏；`alloc_proc()` 已将 `run_link` 初始化为空自环、`rq` 置空、`time_slice` 置 0。
- `code/libs/list.h` 提供 `list_init()`、`list_empty()`、`list_add_before()`、`list_del_init()`、`list_next()`。
- `code/kern/schedule/sched.c` 的 `schedule()` 调用顺序为：`sched_class_enqueue(current)` → `next = sched_class_pick_next()` → `sched_class_dequeue(next)`；`sched_class_enqueue()` 已过滤 `idleproc`，`sched_class_proc_tick()` 已对 `idleproc` 直接置 `need_resched = 1`，其余进程转发给 `sched_class->proc_tick(rq, proc)`。
- 评分注入测试 `code/tools/test_lab6.c` 会在对局部 `struct run_queue` 清零后直接调用 `default_sched_class.init(&test_rq)`，并断言 `name` 等于 `"RR_scheduler"`、`proc_num == 0` 且 `max_time_slice == MAX_TIME_SLICE`。

[GUARANTEE]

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

[SPECIFICATION]

## `RR_init`

**Pre-Condition**  `rq` 为有效的运行队列指针，其内容可能尚未初始化（例如刚经过 `memset(..., 0, ...)`）。

**Post-Condition**  `rq->run_list` 初始化为空双向循环链表，`rq->proc_num` 置为 `0`，`rq->max_time_slice` 置为 `MAX_TIME_SLICE`。

**Requirements**  同时设置 `rq->max_time_slice = MAX_TIME_SLICE`，确保直接单元测试和 `sched_init()` 路径下运行队列的最大时间片均有效。

## `RR_enqueue`

**Pre-Condition**  `proc` 为可运行的非空闲进程且当前不在运行队列中（`list_empty(&(proc->run_link))` 成立）。

**Post-Condition**  `proc->run_link` 插入到 `rq->run_list` 队尾；`proc->time_slice` 处于 `(0, rq->max_time_slice]` 范围内；`proc->rq == rq`；`rq->proc_num` 加 1。

- **Case 1**  `proc->time_slice == 0 || proc->time_slice > rq->max_time_slice` 时，重置 `proc->time_slice = rq->max_time_slice`。
- **Case 2**  `0 < proc->time_slice <= rq->max_time_slice` 时，保留其剩余时间片。

**Requirements**  使用 `assert(list_empty(&(proc->run_link)))` 防止重复入队，使用 `list_add_before(&(rq->run_list), &(proc->run_link))` 将进程追加到队尾。

## `RR_dequeue`

**Pre-Condition**  `proc` 当前位于 `rq` 中（`!list_empty(&(proc->run_link)) && proc->rq == rq` 成立）。

**Post-Condition**  `proc->run_link` 从 `rq->run_list` 中移除并重新初始化为空自环，`rq->proc_num` 减 1。

**Requirements**  使用 `assert(!list_empty(&(proc->run_link)) && proc->rq == rq)` 与 `list_del_init(&(proc->run_link))`。

## `RR_pick_next`

**Pre-Condition**  `rq` 已初始化，所有可运行进程按入队顺序链接在 `rq->run_list` 中。

**Post-Condition**  返回队首进程指针或 `NULL`，不修改运行队列链表和 `proc_num`。

- **Case 1**  `le = list_next(&(rq->run_list))` 不等于 `&(rq->run_list)` 时，返回 `le2proc(le, run_link)`。
- **Case 2**  队列为空（`le == &(rq->run_list)`）时，返回 `NULL`。

**Requirements**  只选择不移除，出队由调用方通过 `RR_dequeue` 完成。

## `RR_proc_tick`

**Pre-Condition**  时钟中断经 `sched_class_proc_tick()` 转发到本函数，`proc` 为当前正在运行的非空闲进程。

**Post-Condition**  若剩余时间片大于 0 则减 1；减完后（或原本）剩余时间片为 0 时，将 `proc->need_resched` 置为 `1`。

- **Case 1**  `proc->time_slice > 0`：执行 `proc->time_slice--`，若此时 `proc->time_slice == 0`，设置 `proc->need_resched = 1`。
- **Case 2**  `proc->time_slice == 0`：直接设置 `proc->need_resched = 1`。

**Requirements**  不直接调用 `schedule()`，也不操作运行队列链表；仅更新时间片与 `need_resched` 标志。
