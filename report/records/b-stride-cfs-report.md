# Lab6 任务 B 记录：Stride 调度、比例验证与简化版 CFS

负责人：2413318 向宇航（队友 B）

## 1. 任务范围

按 `docs/lab6/分工.png`，B 负责：

1. 模块三：基于斜堆的 Stride Scheduling 调度算法与优先级比例验证；
2. Challenge 2：复用斜堆实现简化版 CFS（`cfs_sched_class`）；
3. 为 Challenge 1 横向对比提供 Stride / CFS 的运行数据。

## 2. 实现内容

### 2.1 Stride 调度（`code/kern/schedule/default_sched_stride.c`）

- `BIG_STRIDE = 0x7FFFFFFFu`；`pass = BIG_STRIDE / priority`，优先级 0 按 1 处理，`pass` 下限为 1。
- `proc_stride_comp_f` 使用 `(int32_t)(p->lab6_stride - q->lab6_stride)` 判断大小，处理 32 位无符号回绕。
- `stride_enqueue` 归一化优先级、在队列为空时清零 stride、维护 `time_slice`/`rq` 与斜堆节点；断言防止重复入队。
- `stride_dequeue` 从斜堆移除后清理节点指针并置 `proc->rq = NULL`，避免残留指针破坏后续入队。
- `stride_pick_next` 取堆根（最小 stride）并按 pass 累加 stride；`stride_proc_tick` 递减时间片并在耗尽时置 `need_resched`。
- 通过 `stride_sched_class` 接入框架，名称为 `stride_scheduler`。

### 2.2 默认调度类切换（`code/Makefile`）

利用队友在 `sched_init()` 中预留的 `USE_STRIDE_SCHED` 切换宏，在 Makefile 中默认定义该宏，使默认构建运行 Stride；`USE_STRIDE_SCHED=0` 可回到 RR。

### 2.3 简化版 CFS（`code/kern/schedule/default_sched_cfs.c/.h`）

- 不修改 `proc_struct`，复用 `lab6_stride` 作为 vruntime、`lab6_priority` 作为权重、`lab6_run_pool` 作为斜堆节点。
- 每个时钟 tick 在 `cfs_proc_tick` 中按 `CFS_SCALE / weight`（`CFS_SCALE = 1u << 24`）增加 vruntime；`cfs_pick_next` 只取堆根、不扣 vruntime，体现“按实际运行时间计费”。
- 固定 `MAX_TIME_SLICE` 时间片；比较器同样使用有符号差值处理 32 位回绕。
- `sched.c` 仅增加 `USE_CFS_SCHED` 分支与头文件包含，既有 RR/Stride 分支不变；Makefile 增加 `USE_CFS_SCHED=1` 选择项，默认仍为 Stride。
- 与 Linux CFS 的差异：单核、复用斜堆而非红黑树、固定时间片而非动态调度周期、未实现 sleeper 的 `min_vruntime` 唤醒补偿、无组调度/负载均衡。

## 3. 验证结果

### 3.1 主机侧单元测试

- `code/tools/tests/run_stride_unit.sh`：15,000 轮调度中优先级 1..5 的选中次数为 1000/2000/3000/4000/5000（精确符合 1:2:3:4:5）；覆盖节点生命周期、优先级 0、时间片、回绕比较与回绕累加。
- `code/tools/tests/run_cfs_unit.sh`：相同 15,000 轮中 CFS 选中次数同样为 1000/2000/3000/4000/5000；覆盖 tick 计费、时间片、回绕比较与回绕累加。

### 3.2 `make grade`

默认启用 Stride 时 `make grade` 输出 `Total Score: 60/60`，日志见 `report/records/make-grade.log`。

### 3.3 QEMU `priority` 比例验证

运行 `python3 code/tools/tests/verify_stride_priority.py --cfs --rr`，原始日志见：

- `report/records/stride-cfs-rr-priority.log`
- `report/records/stride-priority-run.log`（Stride）
- `report/records/cfs-priority-run.log`（CFS）

一次实测的 `acc` 汇总（优先级 1..5，运行约 2 s）：

| 优先级 | 理想份额 | RR | Stride | 简化 CFS |
| --- | --- | --- | --- | --- |
| 1 | 0.067 | 308000 | 132000 | 116000 |
| 2 | 0.133 | 308000 | 232000 | 208000 |
| 3 | 0.200 | 308000 | 308000 | 308000 |
| 4 | 0.267 | 308000 | 384000 | 384000 |
| 5 | 0.333 | 284000 | 460000 | 500000 |

- RR 基本平均（acc 约 28.4–30.8 万，优先级相关性为负）；
- Stride 与 CFS 均随优先级单调增加，Pearson 相关系数均为 0.998；
- 本实验每 5 个 tick 调度一次，2 s 内调度次数有限，因此比例存在抽样波动，但趋势符合优先级比例；
- CFS 的每 tick 计费使其在本轮测试中比例更接近理想份额（acc 比值 500000/116000 ≈ 4.31）。

## 4. 报告中可用的分析

### 4.1 Stride 按优先级分配 CPU 的说明

设进程 $i$ 的优先级为 $p_i$，步长 $\mathrm{pass}_i = \mathrm{BIG\_STRIDE}/p_i$。每被调度一次，其 stride 增加 $\mathrm{pass}_i$，调度器总选择 stride 最小的进程。经过足够多的调度后，各进程的 stride 会彼此接近；若进程 $i$ 被调度了 $n_i$ 次，则 $n_i \cdot \mathrm{pass}_i$ 大致相等。因此 $n_i \propto 1/\mathrm{pass}_i \propto p_i$，即分配的 CPU 时间与优先级成正比。

对任意两个可运行进程，有 $\mathrm{STRIDE}_{\max} - \mathrm{STRIDE}_{\min} \le \mathrm{PASS}_{\max}$。ucore 用 32 位无符号数保存 stride，取 `BIG_STRIDE = 0x7FFFFFFF`（$2^{31}-1$）时，任意两 stride 之差在带符号 32 位整数范围内，比较 `(int32_t)(a - b)` 的符号即可在回绕后仍保持正确顺序。

### 4.2 实现方式小结

- 斜堆作为优先队列使 `pick_next` 直接从堆根取得最小 stride/vruntime，避免线性扫描整个运行队列。
- 调度算法通过 `struct sched_class` 的函数指针与框架解耦，框架只负责进程状态、入队/出队调用顺序与 `proc_run` 切换。
- Stride 与 CFS 的差异：Stride 在 `pick_next` 时按优先级一次性增加固定步长；CFS 在 `proc_tick` 中按实际消耗的 tick 与权重逐步累积 vruntime。

## 5. 复现命令

```sh
cd code
./tools/tests/run_stride_unit.sh
./tools/tests/run_cfs_unit.sh
python3 tools/tests/verify_stride_priority.py --cfs --rr \
    --log ../report/records/stride-priority-run.log \
    --cfs-log ../report/records/cfs-priority-run.log
make grade
```

调度器切换：

```sh
make qemu                       # 默认 Stride（USE_STRIDE_SCHED=1）
make qemu USE_CFS_SCHED=1       # 简化 CFS
make qemu USE_STRIDE_SCHED=0    # Round Robin
```
