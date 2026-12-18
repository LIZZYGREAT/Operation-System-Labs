[PROMPT]

**任务**

在 `lab6` 分支（已完成前序代码回填与模块一、模块二）上，完成 Lab 6 功能模块三：在 `code/kern/schedule/default_sched_stride.c` 的 `//lab6 function3 YOUR CODE` 标记处实现基于斜堆的 Stride Scheduling 调度器，并通过 `stride_sched_class` 接入通用调度框架。

**操作要求**

只在 `code/kern/schedule/default_sched_stride.c` 中写实现，保留课程标记并将 `YOUR CODE` 替换为学号 `2413318`；不要修改 `sched.c`、`proc.c`、`skew_heap.h` 或队友负责的 `default_sched.c`。另外通过 Makefile 默认定义 `USE_STRIDE_SCHED`，使 `sched_init()` 中既有切换宏选中 `stride_sched_class`。实现应可读、低耦合，只依赖调度框架和斜堆接口。

**输出要求**

以工程实际代码为准，使用 [RELY]、[GUARANTEE]、[SPECIFICATION] 给出的接口。完成后编译、运行 `priority` 观察优先级比例，并通过 `make grade` 与主机侧单元测试验证。

[RELY]

- `code/kern/schedule/sched.h` 定义 `MAX_TIME_SLICE = 5`、`struct sched_class` 与 `struct run_queue { run_list, proc_num, max_time_slice, lab6_run_pool }`。
- `code/kern/process/proc.h` 的 `struct proc_struct` 已包含 `rq`、`run_link`、`time_slice`、`need_resched`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`，且 `le2proc(le, member)` 宏可用。
- `code/libs/skew_heap.h` 提供 `skew_heap_init()`、`skew_heap_insert()`、`skew_heap_remove()`，比较函数签名为 `int (*compare_f)(void *a, void *b)`，返回 `-1` 表示 `a` 优先。
- `code/kern/schedule/sched.c` 的 `schedule()` 调用顺序为：`enqueue(current)`（若可运行）→ `next = pick_next()` → `dequeue(next)`；`proc_tick` 只更新时间片与 `need_resched`。
- 评分注入测试 `tools/test_lab6.c` 要求 `stride_sched_class.name` 为 `"stride_scheduler"`，并检查 `init` 后 `proc_num == 0`、`lab6_run_pool == NULL`，以及入队、选最小 stride、`proc_tick`、出队后堆为空。

[GUARANTEE]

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

[SPECIFICATION]

- `#define BIG_STRIDE 0x7FFFFFFFu`；步长 `pass = BIG_STRIDE / priority`，优先级为 0 时按 1 处理，且 `pass` 至少为 1。
- `proc_stride_comp_f`：将两进程 `lab6_stride` 的无符号差转为 `int32_t` 后与 0 比较，正确处理 32 位溢出；在 stride 差不超过 `BIG_STRIDE = 2^31 - 1` 时符号正确，返回 `-1/0/1`。
- `stride_init`：初始化 `run_list`，`lab6_run_pool = NULL`，`proc_num = 0`，`max_time_slice = MAX_TIME_SLICE`。
- `stride_enqueue`：断言斜堆节点与 `rq` 处于未入队状态；优先级 0 归一化为 1；若运行队列为空则将 `lab6_stride` 清零；若 `time_slice` 无效（0 或超过 `max_time_slice`）则重置为 `max_time_slice`；设置 `proc->rq`，插入斜堆并递增 `proc_num`。
- `stride_dequeue`：断言 `proc->rq == rq` 且堆非空；从斜堆移除，`skew_heap_init` 清理残留指针，`proc->rq = NULL`，递减 `proc_num`。
- `stride_pick_next`：堆为空返回 `NULL`；否则返回堆根进程，并按 `pass` 累加其 `lab6_stride`（允许无符号回绕）。
- `stride_proc_tick`：`time_slice > 0` 时递减；为 0 时设置 `need_resched = 1`。
