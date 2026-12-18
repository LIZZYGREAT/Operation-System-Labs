[PROMPT]

**任务**

在 `lab6` 分支的简化版 CFS Challenge 2 中，基于调度框架与现有斜堆实现 `cfs_sched_class`，作为 `stride_sched_class` 之外的又一调度算法供横向对比。不修改 `struct proc_struct`，优先复用现有 Lab 6 字段与斜堆接口。

**操作要求**

新增 `code/kern/schedule/default_sched_cfs.c` 与 `default_sched_cfs.h`；仅在 `sched.c` 中增量增加 `USE_CFS_SCHED` 宏分支与头文件包含，不改变原有 RR/Stride 分支逻辑；Makefile 增加 `USE_CFS_SCHED=1` 选择项且默认仍为 Stride。不要修改课程评分测试或前序实验代码。

**输出要求**

实现完整的 CFS 调度类接口，说明与 Linux CFS 的简化差异，并提供主机侧单元测试与 QEMU `priority` 比例验证脚本，记录 Stride、CFS、RR 的对比结果。

[RELY]

- `struct proc_struct` 现有字段：`lab6_stride`、`lab6_priority`、`lab6_run_pool`、`time_slice`、`need_resched`、`rq`。
- `skew_heap_*` 提供最小堆语义的比较器接口；`struct sched_class` 提供 `init/enqueue/dequeue/pick_next/proc_tick`。
- `schedule()` 在重新调度时先把当前进程入队，再 `pick_next()` 后 `dequeue(next)`；时钟中断每个 tick 调用 `sched_class_proc_tick(current)`。

[GUARANTEE]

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

[SPECIFICATION]

- 字段复用约定：`lab6_stride` 表示虚拟运行时间 vruntime，`lab6_priority` 表示调度权重（越大获得 CPU 越多），`lab6_run_pool` 为斜堆节点。
- `#define CFS_SCALE (1u << 24)`；每消耗一个 tick，`vruntime += max(1, CFS_SCALE / weight)`，权重 0 归一化为 1。
- `cfs_vruntime_comp_f`：与 Stride 相同，使用 `int32_t` 有符号差值比较处理 32 位回绕。
- `cfs_init`：初始化空堆、`proc_num = 0`、`max_time_slice = MAX_TIME_SLICE`。
- `cfs_enqueue`：断言节点与 `rq` 未使用；归一化 0 优先级；队列为空时 vruntime 从 0 开始；维护 `time_slice`、`proc->rq`、斜堆与 `proc_num`。
- `cfs_dequeue`：从斜堆移除并清理节点指针，清空 `proc->rq`，递减 `proc_num`。
- `cfs_pick_next`：返回堆根（最小 vruntime）进程，堆空返回 `NULL`；**不在选择时扣减 vruntime**，由 tick 按实际运行时间计费。
- `cfs_proc_tick`：每 tick 增加 vruntime，递减 `time_slice`，耗尽时置 `need_resched = 1`。
- 简化范围（对比 Linux CFS）：单核、无红黑树（复用斜堆）、固定时间片 `MAX_TIME_SLICE` 而非动态调度周期、无 sleeper 的 min_vruntime 补偿、无组调度/负载均衡。
