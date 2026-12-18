# Lab6 Challenge 1 个人提示词

## 1. FIFO 与非抢占式队列

### [PROMPT]

在 `kern/schedule/default_sched_batch.c` 实现单核先来先服务调度，导出 `fifo_sched_class`。提供可供 SJF 复用的链表操作。在 `tools/tests/` 增加主机端验证，直接编译内核策略源文件，禁止通过改动 RR 来模拟非抢占。给出顺序、让出及非法操作的断言结果。

### [RELY]

- `kern/schedule/sched.h` 给出 `struct sched_class` 的 `name/init/enqueue/dequeue/pick_next/proc_tick`。`struct run_queue` 的 `list_entry_t run_list` 是哨兵，`unsigned int proc_num` 记录等待中的进程数。
- `proc_struct` 中的 `struct run_queue *rq`、`list_entry_t run_link`、`volatile bool need_resched` 反映归属、链接与调度请求。`alloc_proc` 已初始化空链接。`libs/list.h` 提供 `list_init`、`list_empty`、`list_add_before`、`list_next`、`list_del_init`，`le2proc(le, run_link)` 从节点恢复 PCB。
- `schedule()` 关中断后将仍可运行的当前进程入队，选中后另行调用出队接口。框架过滤 idle。`do_yield()` 写入 `need_resched`。

### [GUARANTEE]

```c
static void batch_init(struct run_queue *rq);
static void batch_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void batch_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *fifo_pick_next(struct run_queue *rq);
static void batch_proc_tick(struct run_queue *rq, struct proc_struct *proc);
extern struct sched_class fifo_sched_class;
```

### [SPECIFICATION]

| 函数 | Pre-Condition | Post-Condition | Case / Requirements |
|---|---|---|---|
| `batch_init` | 队列已分配，尚无任务 | 链表为空，计数为零 | 不依赖原来的计数 |
| `batch_enqueue` | 非 idle、可运行、链接空且 `rq == NULL` | 进入队尾，记录归属，计数加一 | 重复入队触发断言 |
| `batch_dequeue` | 进程属于指定队列且计数为正 | 从链表移除，节点恢复自环，归属置空，计数减一 | 未入队或归属错误触发断言 |
| `fifo_pick_next` | 队列已初始化 | 返回最早入队的进程，队列不变 | 空时返回 `NULL`，单进程可重复选择 |
| `batch_proc_tick` | 当前为正在运行的非空闲进程 | 保持已有调度请求及时间片 | 连续 tick 不发起抢占，显式让出仍生效 |

四项队列操作均应为 O(1)。主动让出后重新排到同批任务末尾，阻塞或退出者由框架排除。

## 2. SJF 与首次入队前的长度提示

### [PROMPT]

扩展 `default_sched_batch.c`，新增非抢占式 `sjf_sched_class`。在 `kern/process/proc.[ch]`、`kern/syscall/syscall.c`、`libs/unistd.h` 和 `user/libs/{syscall,ulib}.[ch]` 中提供父进程可用的创建接口。让子进程第一次被选择时就有预计工作量。保持现有进程复制、错误回收和优先级语义，补齐主机测试桩字段和排序用例。

### [RELY]

- `SYS_fork=2`，`SYS_lab6_set_priority=255`，编号 254 空闲。用户端 `syscall` 使用 a0 传号，a1–a5 传参数。内核以 `uint64_t arg[]` 接收，并由 `current->tf` 取得陷阱帧和 `tf->gpr.sp`。
- 原有 `do_fork` 负责资源分配、复制上下文、PID 和父子关系登记，最后 `wakeup_proc(proc)` 使子进程可运行。`alloc_proc` 先清零 PCB。`lab6_priority` 是 Stride/CFS 的权重。
- 使用第一组的四个 `batch_*` 回调和链表顺序。加入 `uint32_t sjf_hint`，0 表示未知，正数是预计工作量单位。

### [GUARANTEE]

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

### [SPECIFICATION]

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

## 3. 多级反馈队列

### [PROMPT]

在 `kern/schedule/default_sched_mlfq.c` 实现三级反馈队列，扩展 `sched.h`、PCB 初始化和主机测试桩。兼顾新任务响应、同级轮转及长任务推进。测试主动让出、低层抢占、降级、最低层轮转和全局提升后队列一致性。

### [RELY]

`proc_struct` 已有 `int time_slice`、`volatile bool need_resched`、`run_link`、`rq`。新增 `unsigned int mlfq_level`。`run_queue` 增加 `list_entry_t mlfq[MLFQ_LEVELS]` 和 `unsigned int mlfq_ticks`。`MLFQ_LEVELS=3`，`MLFQ_BOOST_TICKS=50`。框架对非 idle 进程调用时钟回调，运行者已出队，返回用户态前检查调度请求。使用第一组中的链表接口及 `list_del`。

### [GUARANTEE]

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

### [SPECIFICATION]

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

## 4. 调度类接入与主机验收

### [PROMPT]

修改 `Makefile`、`kern/schedule/default_sched.h` 和 `kern/schedule/sched.c`，让六种策略能用同一构建选项选择，保留旧参数。把前三组测试写到 `tools/tests/test_challenge1.c` 与 `run_challenge1.sh`，继续支持现有 Stride、CFS 单测和原版评分器。

### [RELY]

原 `sched_init` 初始化 `timer_list`、静态 `__rq` 和 `MAX_TIME_SLICE=5`，绑定 `sched_class` 后调用 `init` 并打印名称。已有 `default_sched_class`、`stride_sched_class`、`cfs_sched_class`，其中 `default_sched_class` 是 RR。原构建默认 `USE_STRIDE_SCHED=1`，`USE_CFS_SCHED=1` 优先。`tools/inject.py` 依赖单个 `sched_init` 定义和 `default_sched.h` 包含点。主机端 `tools/tests/stubs/assert.h` 的断言会打印 `ASSERT FAILED:` 并以非零状态退出。

### [GUARANTEE]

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

### [SPECIFICATION]

| 接口 | Pre-Condition | Post-Condition | Case / Requirements |
|---|---|---|---|
| `SCHED` 和 `sched_init` | 干净构建，启动时尚无就绪任务 | 绑定唯一策略、初始化队列并打印类名 | 可选 `fifo/sjf/mlfq/rr/stride/cfs`，显式选项优先，非法名称构建失败，未指定时沿用旧开关 |
| `prepare` | 测试 PCB 可写 | 可首次入队，hint 与输入一致 | 重新初始化空链接 |
| `take` | 指定进程应当胜出 | 校验选择，出队后计数减一且归属清空 | 不一致则测试失败 |
| `test_batch` | 提供策略与期望顺序 | 验证不同提示、空队列、同长度轮换和非抢占 | 重复 100 轮，不能丢失已有让出请求 |
| `test_mlfq` | 实际策略已链接 | 逐次检查预算、等级、抢占和提升 | 检查最低层和提升时运行者、等待者的状态 |
| `main` 与测试脚本 | 主机 GCC 可用 | 正向用例通过，负向用例按预期触发断言 | 三种策略分别测试重复入队和未入队出队。脚本检查退出码和断言文本，隔离临时产物 |

## 5. 六策略定量评测

### [PROMPT]

在 `kern/schedule/sched.c`、`kern/process/proc.[ch]` 及 `Makefile` 增加仅 `BENCH=1` 启用的统计和测试入口。实现 `user/schedbench.c` 与 `tools/tests/bench_challenge1.py`。在同一台机器上量化比较六种策略，交付每次启动的带时区日期、真实串口记录、逐任务 CSV、每场景三轮统计及可复现命令。避免把父进程回收顺序当作子进程完成顺序。

### [RELY]

- `clock.h` 的 `extern volatile size_t ticks` 每次时钟中断递增，现有 `gettime_msec()` 按每 tick 10 ms 换算。`schedule` 在出队之后增加 `next->runs`，仅在 `next != current` 时执行 `proc_run`。
- `proc_struct` 已有 `int pid, runs` 和 `uint32_t sjf_hint`。仅在 `SCHED_BENCH` 下附加清零的无符号计数 `arrival, first, finish, queued, wait, max_wait, cpu, window, switches`。`do_exit` 标记僵尸，`do_wait` 回收 PCB。
- 用户态可用 `fork_with_hint`、`void yield(void)`、`int waitpid(int pid, int *store)`、`exit`。正常默认程序为 `priority`，课程指定 `TEST/TESTSTART/TESTSIZE` 的构建优先。QEMU 使用 virt、默认 OpenSBI、`bin/ucore.img` 和加载地址 `0x80200000`。

### [GUARANTEE]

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

### [SPECIFICATION]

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
