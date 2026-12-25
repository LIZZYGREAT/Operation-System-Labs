# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 6: 进程调度 |
| **小组成员** | 2412712-王子楸、2412700-甘文杰、2413318-向宇航 |
| **完成日期** | 2026-12-23 |

### 小组分工

本次实验围绕 ucore 调度器框架展开，在保证各调度策略低耦合的前提下，先由王子楸完成前序实验代码回填与模块一任务一、任务二并冻结可编译的共同基线，随后在并行开发阶段继续完成模块二 Round Robin 与模块一任务三，同时甘文杰和向宇航分别推进模块三、Challenge 2 与 Challenge 1。具体模块分工如下表所示。

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2412712-王子楸 | 前置历史代码回填、功能模块一（任务一、任务二与任务三理解分析）、功能模块二（Round Robin 调度算法）、全局回归验收与总报告汇总 |
| 2412700-甘文杰 | 功能模块三（Stride Scheduling 调度算法与比例验证）、Challenge 2（简化版 CFS 调度算法实现与对比验证） |
| 2413318-向宇航 | Challenge 1（FIFO、SJF、MLFQ 基本调度算法实现与六种调度策略的统一基准定量评测） |

王子楸负责汇总实验报告，甘文杰整理 Stride 与简化 CFS 的实现和比例验证，向宇航整理六种策略的定量评测。三人的[完整提示词](prompt.md)按任务编排，测试证据见[附录 A](#evidence)。下图展示各模块的依赖和并行开发顺序。

```mermaid
flowchart TD
    P0["前置准备：王子楸 · 回填 Lab 2/3/4/5 历史代码"]
    M1_1["王子楸 · 模块一任务 1：更新 alloc_proc 调度字段初始化"]
    M1_2["王子楸 · 模块一任务 2：更新 interrupt_handler 接入时钟节拍"]
    BASE["冻结共同基线：可编译内核 + 约定 sched_init 切换宏"]

    P0 --> M1_1
    M1_1 --> M1_2
    M1_2 --> BASE

    subgraph DEV["并行开发阶段（任务三不阻塞队友）"]
        direction LR
        M1_3["王子楸 · 模块一任务 3：调度器框架分析与调度流程图"]
        A1["王子楸 · 模块二：Round Robin 调度算法"]
        A2["向宇航 · Challenge 1：FIFO / SJF / MLFQ 与定量评测"]
        B1["甘文杰 · 模块三：Stride 调度算法与比例验证"]
        B2["甘文杰 · Challenge 2：简化版 CFS（优先复用斜堆）"]

        A1 --> A2
        B1 --> B2
    end

    BASE --> M1_3
    BASE --> A1
    BASE --> B1

    B1 -.->|"提供 Stride 纳入横向对比"| A2
    B2 -.->|"提供 CFS 纳入横向对比"| A2

    M1_3 --> INT["集成合入：合并各调度类与评测用例"]
    A2 --> INT
    B2 --> INT

    INT --> GRADE["全量回归与 make grade 验收（默认启用 Stride）"]
    GRADE --> REPORT["汇总实验报告、spec/prompt 与对比数据"]
```

---

## 一、实验目的

本实验以进程调度为核心，旨在深入理解操作系统的处理器调度管理机制，掌握通用调度器框架与具体调度策略解耦的软件工程思想。在此基础上，我们首先熟悉 ucore 的 `struct sched_class` 调度类接口与 `struct run_queue` 运行队列组织方式，完成缺省的 Round Robin 时间片轮转调度算法，进而借助斜堆优先队列实现 Stride Scheduling 步长调度算法以按优先级比例分配处理器时间。此外，通过扩展实现 FIFO、SJF、MLFQ 以及简化版 Linux CFS 调度算法并设计统一的定量评测基准，本实验进一步检验不同调度策略在周转时间、响应时间与公平性等核心指标上的权衡，并持续实践基于结构化规范与提示词的 AI 辅助内核开发方法。

---

## 二、实验环境

本实验在 Ubuntu Linux 与 WSL 环境下完成交叉编译和模拟运行，工具链为 RISC-V 64 位交叉编译器 `riscv64-unknown-elf-gcc` 与 GNU Make，模拟器采用课程配套的 QEMU 4.1.1 及内置 OpenSBI 0.4，模拟平台为单核 `virt` 机器并配置 128 MiB 物理内存。在调度策略切换方面，仓库在 `code/Makefile` 中提供了统一的 `SCHED` 构建参数，支持在 `fifo`、`sjf`、`mlfq`、`rr`、`stride` 和 `cfs` 之间切换，默认构建启用 `stride_sched_class` 以满足课程评分要求。小组成员使用的 AI 编程工具如下表所示。

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2412712-王子楸 | Antigravity | Gemini 4 Neon | 负责前置回填、模块一、模块二与总报告整合 |
| 2412700-甘文杰 | Codex | Chat-GPT 6.3 | 负责模块三 Stride 与 Challenge 2 简化 CFS |
| 2413318-向宇航 | Codex | Chat-GPT 6.3 | 负责 Challenge 1 多算法实现与定量基准评测 |

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

在前序实验中，ucore 已经打通了物理内存管理、中断与系统调用、内核线程以及用户进程的完整生命周期，但进程调度仍然采用直接遍历全局进程链表 `proc_list` 的简易 FIFO 做法，通用调度流程与具体调度策略紧紧耦合在 `schedule()` 之中。Lab 6 围绕“机制与策略分离”这一核心主线展开，把进程状态迁移、临界区关中断保护、上下文切换等通用机制留在调度框架 `kern/schedule/sched.c` 内，而将就绪队列的组织、下一运行进程的选择与时间片记账抽象为 `struct sched_class` 接口，交由独立的调度算法模块实现。借助这一抽象，操作系统内核在不改动上层进程管理和底层切换路径的前提下，就能够灵活插拔 Round Robin、Stride、FIFO、SJF、MLFQ 和 CFS 等多种调度策略。

### 3.2 功能的逐步实现

整个实验按照自底向上、先框架后策略的顺序分阶段展开。首先进行前序实验代码回填与调度框架适配，把 Lab 2 至 Lab 5 验证过的内存、中断、进程与系统调用实现迁入 Lab 6 骨架，同时将 `schedule()` 改写为调用 `sched_class_*` 包装接口的框架版本，并修正用户态 64 位系统调用传参，确保内核具备完整运行基础。紧接着完成模块一的进程控制块字段初始化与时钟中断接入，只有新建进程在 `alloc_proc()` 中获得了确定的链表节点、斜堆节点和时间片初值，并且时钟中断能够通过 `sched_class_proc_tick()` 把时间流逝持续传递给当前调度类，后续任何抢占式调度算法才具备驱动源。

完成调度框架接通后，实验进入具体策略的实现阶段。模块二首先基于双向循环链表实现最直观的 Round Robin 时间片轮转调度器，它一方面验证了 `sched_class` 五个接口的完整闭环，使基线内核能够完整链接并在 QEMU 中稳定运行 `priority` 与 `yield` 等用户程序，另一方面为后续算法提供了等权分时的参照基准。在此基础上，模块三借助斜堆优先队列实现 Stride Scheduling 算法，并在 `sched_init()` 中将默认调度类切换为 `stride_sched_class`，使内核能够按照进程优先级成比例地分配 CPU 时间。最后，在稳定框架之上进一步拓展 Challenge 1 与 Challenge 2，依次接入 FIFO、SJF、MLFQ 和简化版 CFS，通过统一的多场景工作负载对比六种策略的响应、周转、等待与公平性表现，形成从框架设计到算法实现再到定量评估的完整闭环。

---

## 四、实验内容与实现

### 4.1 功能模块一：调度器框架准备与代码更新

**负责人：** 2412712-王子楸

#### 模块功能描述

**需要实现/修改的函数：**

```c
// 前置历史回填与框架适配（代表性核心接口）
void schedule(void);                                              // code/kern/schedule/sched.c
void sched_init(void);                                            // code/kern/schedule/sched.c

// 模块一任务一与任务二
static struct proc_struct *alloc_proc(void);                      // code/kern/process/proc.c
void interrupt_handler(struct trapframe *tf);                     // code/kern/trap/trap.c
```

**功能说明：**

模块一承担整个 Lab 6 的地基角色。在前置回填阶段，我们将 Lab 2 物理内存管理、Lab 3 中断入口与异常处理、Lab 4 页表映射与上下文切换以及 Lab 5 用户进程装载、复制、等待、退出和系统调用完整接入 Lab 6 骨架，同时保留 Lab 6 新增的 `lab6_set_priority()`、`sys_gettime` 与 `sys_lab6_set_priority`，并将 `schedule()` 改造为通用调度框架接口。随后，任务一在 `alloc_proc()` 中初始化 Lab 6 为进程控制块新增的六个调度字段，任务二在 `interrupt_handler()` 的定时器中断分支接入 `sched_class_proc_tick(current)`，从而把硬件时钟节拍与抽象调度类打通。任务三的调度器框架理解分析统一整理在 4.6.1 节。

#### 最终提示词

本模块的两组四段式提示词见[前置准备与历史代码补全提示词](prompt.md#prep) · [模块一任务一与任务二提示词](prompt.md#framework)。

#### 实现迭代过程

前置回填与模块一代码部分共经历两次迭代。第一轮对照 `origin/lab5` 完成全部历史标记处的逐函数迁入，并对 Lab 6 骨架差异做了必要适配：由于 Lab 6 的 `mmu.h` 与 `vmm.h` 未定义写时复制宏和接口，我们将 `copy_range()`、`dup_mmap()`、`print_pgdir()` 与 `exception_handler()` 适配为直接复制路径；由于 Lab 6 骨架的 `user/libs/syscall.c` 仍使用 32 位 `lw` 指令加载系统调用参数，在 RV64 下会截断 64 位指针，我们同步迁入了 64 位显式寄存器传参实现；同时保留 `tools/inject.py` 在评分注入时依赖的 `#include <default_sched.h>` 与 `sched_init()` 末尾结构，并在 `sched_init()` 中预留编译宏切换入口。

第一轮编译与链接检查中暴露出两个兼容问题。其一是原始骨架 `code/kern/mm/kmalloc.c` 第 92 行调用 `kva2page(kva)` 时传入了 `unsigned long` 类型参数，在较新版本的 GCC 下触发 `-Wint-conversion` 编译错误，将其改为显式指针转换 `kva2page((void *)kva)` 后顺利通过编译。其二是链接阶段提示 `sys_pgdir` 找不到 `print_pgdir` 符号，核对发现 `pmm.h` 声明了该函数而 Lab 6 骨架的 `pmm.c` 尚未实现，随后从前序分支迁入去 COW 适配后的 `print_pgdir()`，全量编译除尚未实现的 `default_sched_class` 外全部零错误通过。第二轮在此基线上直接按规范补全 `alloc_proc()` 与 `interrupt_handler()` 的 Lab 6 更新，并移除实验三中每 100 ticks 停机的测试代码以免 `-DDEBUG_GRADE` 中途截断长时调度测试，最终编译验证一次通过。

---

### 4.2 功能模块二：Round Robin 调度算法

**负责人：** 2412712-王子楸

#### 模块功能描述

**需要实现/修改的函数：**

```c
static void RR_init(struct run_queue *rq);                                    // code/kern/schedule/default_sched.c
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);       // code/kern/schedule/default_sched.c
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);       // code/kern/schedule/default_sched.c
static struct proc_struct *RR_pick_next(struct run_queue *rq);                // code/kern/schedule/default_sched.c
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);     // code/kern/schedule/default_sched.c
struct sched_class default_sched_class;                                       // code/kern/schedule/default_sched.c
```

**功能说明与核心实现：**

模块二在 `code/kern/schedule/default_sched.c` 中实现时间片轮转调度策略，并通过全局结构体 `default_sched_class` 注册给通用调度框架。五个调度接口围绕双向循环链表 `rq->run_list` 协同工作。`RR_init()` 调用 `list_init(&(rq->run_list))` 构造带哨兵头节点的空双向循环链表，并将 `proc_num` 置 0、`max_time_slice` 设为 `MAX_TIME_SLICE`。`RR_enqueue()` 首先用 `assert(list_empty(&(proc->run_link)))` 阻止同一进程被重复入队，再通过 `list_add_before(&(rq->run_list), &(proc->run_link))` 将节点插入表头之前即队列尾部；当进程时间片为 0 或超过 `rq->max_time_slice` 时将其重置为 `rq->max_time_slice`，而对主动让出且仍保留合法正时间片的进程维持其剩余配额，最后同步设置 `proc->rq = rq` 并递增 `rq->proc_num`。`RR_dequeue()` 通过 `assert(!list_empty(&(proc->run_link)) && proc->rq == rq)` 校验队列归属，再用 `list_del_init(&(proc->run_link))` 摘除节点并恢复为空自环，使进程后续可安全再次入队，同时将 `rq->proc_num` 减 1。

`RR_pick_next()` 通过 `le = list_next(&(rq->run_list))` 读取队首节点，若 `le != &(rq->run_list)` 则利用 `le2proc(le, run_link)` 反推出对应 PCB 返回，若队列为空即 `le == &(rq->run_list)` 则返回 `NULL`；该函数只选不删，出队操作统一由外层 `schedule()` 调用 `RR_dequeue()` 完成。`RR_proc_tick()` 在每次时钟中断时检查 `proc->time_slice`，大于 0 则减 1，若减至 0 或原本即为 0 则将 `proc->need_resched` 置为 1；至于 `idleproc` 边界，框架层的 `sched_class_enqueue()` 已跳过空闲进程，`sched_class_proc_tick()` 已对 `idleproc` 直接置位 `need_resched`，避免空闲线程污染就绪队列。

#### 最终提示词

本模块使用的完整提示词见 [模块二 Round Robin 调度算法提示词](prompt.md#rr)。

#### 实现迭代与运行现象

在编写本模块提示词前，我们先核对了 `code/tools/test_lab6.c` 的评分单元测试，提前发现两个容易遗漏的接口细节：一是 `default_sched_class.name` 必须严格为 `"RR_scheduler"`；二是评分测试会先对局部 `struct run_queue test_rq` 执行 `memset` 清零，再直接调用 `default_sched_class.init(&test_rq)` 并立即断言 `test_rq.max_time_slice == MAX_TIME_SLICE`。若沿用旧教材只在 `sched_init()` 中设置 `max_time_slice` 而不在 `RR_init()` 内赋值的写法，该项单元测试会直接失败。因此我们在规格中明确要求 `RR_init()` 同步初始化 `rq->max_time_slice = MAX_TIME_SLICE`，生成的代码一次通过编译与链接。

在首次 QEMU 启动验证时遇到一次环境问题：宿主机默认路径 `/opt/qemu/bin/qemu-system-riscv64` 为 QEMU 7.0.0 配合 OpenSBI v1.0，使用 `Makefile` 默认的 `-device loader,file=bin/ucore.img,addr=0x80200000` 参数时固件未将 `Domain0 Next Address` 指向 `0x80200000` 导致停滞在固件阶段。排查后切换回内置 OpenSBI v0.4 的课程配套版本 `~/build/qemu-4.1.1/riscv64-softmmu/qemu-system-riscv64`，内核立即正常启动。在 `SCHED=rr` 模式下运行 `priority` 时，控制台打印 `sched class: RR_scheduler`，五个不同优先级的子进程累计执行次数高度接近，分布在 1,400,000 至 1,436,000 之间，归一化比例为 `sched result: 1 1 1 1 1`，退出后顺利打印 `all user-mode processes have quit.` 与 `init check memory pass.`；运行 `yield` 时进程连续完成 5 轮主动让出与重新调度并输出 `yield pass.`。全组代码集成后执行 `make grade` 全部通过，总分为 `60/60`。模块二对应的理论对比与拓展思考题整理在 4.6.2 节。

---

### 4.3 功能模块三：Stride Scheduling 调度算法

**负责人：** 2412700-甘文杰

#### 模块功能描述

**需要实现/修改的函数：**

```c
static int proc_stride_comp_f(void *a, void *b);                                // code/kern/schedule/default_sched_stride.c
static uint32_t stride_pass(struct proc_struct *proc);                          // code/kern/schedule/default_sched_stride.c
static void stride_init(struct run_queue *rq);                                  // code/kern/schedule/default_sched_stride.c
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);     // code/kern/schedule/default_sched_stride.c
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);     // code/kern/schedule/default_sched_stride.c
static struct proc_struct *stride_pick_next(struct run_queue *rq);              // code/kern/schedule/default_sched_stride.c
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);   // code/kern/schedule/default_sched_stride.c
struct sched_class stride_sched_class;                                          // code/kern/schedule/default_sched_stride.c
```

**功能说明：**

模块三在 `code/kern/schedule/default_sched_stride.c` 中基于斜堆优先队列实现步长调度算法，并通过名为 `"stride_scheduler"` 的全局结构体 `stride_sched_class` 接入调度框架。调度器为每个进程维护步长累计值 `lab6_stride` 与优先级 `lab6_priority`，每次选择当前 `lab6_stride` 最小的进程执行并按与其优先级成反比的步进值递增 `lab6_stride`，使不同优先级的进程在较长时间内获得的 CPU 时间与优先级成正比。完成实现后，在 `code/Makefile` 中默认开启 `USE_STRIDE_SCHED=1` 宏，使 `sched_init()` 默认启用 `stride_sched_class`。比例分配的数学说明与 32 位无符号回绕证明整理在 4.6.3 节。

#### 最终提示词

本模块使用的完整提示词见 [模块三 Stride 调度算法提示词](prompt.md#stride)。提示词在规格部分重点限定了四项核心约束：其一是明确步长计算常数 `BIG_STRIDE = 0x7FFFFFFFu` 及优先级 0 归一化为 1、步进值下限为 1 的边界规则；其二是要求采用 `skew_heap.h` 组织 `rq->lab6_run_pool` 并在 `stride_dequeue()` 移出节点后彻底重置节点指针与 `proc->rq = NULL`，防止残留指针破坏后续入队；其三是明确规定比较器 `proc_stride_comp_f()` 使用 32 位有符号差值 `(int32_t)(p->lab6_stride - q->lab6_stride)` 解决无符号整数溢出回绕；其四是对齐 `sched_class` 接口、时间片重置及评分测试的命名与状态断言。

#### 实现迭代过程

本模块借助清晰的前置规格与主机侧单元测试一次性完成核心实现并通过全部验证。实现完成后，我们不仅在 `code/tools/tests/run_stride_unit.sh` 中对真实源码进行了主机侧断言测试，还编写了 `code/tools/tests/verify_stride_priority.py` 脚本在 QEMU 下对比验证 RR 与 Stride 的实际分配行为。在 15,000 轮主机模拟调度中，优先级 1 至 5 的五个进程被选中的次数精确为 1,000、2,000、3,000、4,000 和 5,000，严格满足 1:2:3:4:5，同时覆盖了斜堆节点生命周期、优先级 0 归一化、时间片消耗以及 32 位无符号回绕比较与累加的全部边界条件。在 QEMU 运行 `priority` 测试程序时，实测结果同样呈现明显的单调递增趋势，且接入课程评分后 `make grade` 获得 `60/60` 满分。

---

### 4.4 Challenge 1：其他基本调度算法实现与定量评测

**负责人：** 2413318-向宇航

#### 设计与实现概述

在 RR、Stride 与简化 CFS 的基础上，我们增加了 FIFO、SJF 和 MLFQ，用相同的四种负载比较六种策略。具体的任务参数、计量方法和逐场景结果见[附录 B](#benchmark-details)。

FIFO 与 SJF 位于 `code/kern/schedule/default_sched_batch.c`，共用 `batch_init()`、`batch_enqueue()`、`batch_dequeue()` 和 `batch_proc_tick()`，实现 $O(1)$ 的队尾入队与出队。二者均为非抢占式策略，时钟中断不强行剥夺运行权，仅在进程主动让出、阻塞或退出时重新调度。其中 `fifo_pick_next()` 直接取链表队首，而 `sjf_pick_next()` 在 $O(n)$ 时间内扫描链表找出具有最小非零预估长度提示的进程，同值维持先来先服务，未提供提示的任务排在已知作业之后。为了让子进程在首次进入运行队列之前就携带作业长度，内核新增了系统调用号 254 的 `fork_with_hint(uint32_t hint)`，由 `do_fork_with_hint()` 在调用 `wakeup_proc()` 前写入 PCB，避免与 `lab6_priority` 混用。

MLFQ 位于 `code/kern/schedule/default_sched_mlfq.c`，在 `struct run_queue` 中使用三级链表维护优先级队列，0 级最高，三级时间片依次为 2、4、8 个 tick。新进程进入 0 级队尾，`mlfq_pick_next()` 从最高非空层取队首实现同层轮转；当进程在某层耗尽时间片时，`mlfq_proc_tick()` 置位 `need_resched` 并将其降级一层，最低层保持轮转；若进程在预算未耗尽前主动让出或阻塞唤醒，`mlfq_enqueue()` 保留其有效剩余预算以防止借让出逃避降级；同时每当有更高层就绪任务到达，下一次非空闲时钟节拍即请求抢占调度，并且每经过 50 个非空闲 tick 调用 `mlfq_boost()` 将全部就绪任务提升回 0 级并重置预算，降低长任务饥饿风险。

#### 最终提示词

本模块使用的五组完整四段式提示词见 [Challenge 1 提示词](prompt.md#task-c)，依次覆盖 FIFO 与 SJF 队列、长度提示传递、MLFQ 反馈队列、调度框架集成以及六策略定量评测基准。

#### 实现迭代与实验设计

1. **统一截止时间使工作量失衡。** 首轮用原 `priority` 程序验证非抢占策略，FIFO 的首个子进程完成 4,704,000 次累计，其余各 4,000 次。检查源码发现所有任务共享启动以来 2,000 ms 的截止时间，后启动的任务首次检查时就可能超时。保留原程序用于课程测试，横向评测改用固定计算量。
2. **生产者得不到调度。** 初版分批场景由普通父进程补充任务。SJF 下第一批短作业结束后，带提示的长任务仍排在没有提示的父进程之前，后续批次要等长任务结束。改为提示为 1 的独立生产者，统计排除它。正式第一轮 SJF 的四批首个短任务分别在 tick 175、180、185、190 到达，长任务在 194 首次运行。修正后的负载确实能产生连续短作业竞争。
3. **等待顺序不能代表完成顺序。** `waitpid` 可先等待已知的长作业，其他子进程可能早已退出。记录点分别落在首次入队、选中、成为僵尸的时刻，回收时只输出保存的数值。以第一轮 SJF 混合组为例，先输出的 PID 8 在 tick 117 完成，后输出的 PID 10 却在 tick 67 已完成。

每种策略干净构建一次，独立启动三次。每次启动依次运行等长、长任务先到、主动让出和分批到达四组负载，合计 18 次 QEMU 启动、72 组场景、432 条工作进程记录。

#### 定量评测结果与适用范围分析

下表列出三轮均值，时间单位为 ms。分批组的最长等待取每轮所有任务中最长的一段连续就绪等待，再对三轮求均值。Stride 和简化 CFS 在本组采用等权。可查阅[分项统计](records/challenge1-summary.csv)和[逐进程数据](records/challenge1-results.csv)。

| 策略 | 等长组周转 / Jain | 长任务先到响应 / 周转 | 主动让出组周转 | 分批组最长等待 | 典型适用场景 |
|---|---:|---:|---:|---:|---|
| FIFO | 372.0 / 0.4305 | 320.0 / 422.7 | 462.7 | 63.3 | 作业长度相近、强调到达顺序的批处理 |
| SJF | 371.3 / 0.4322 | 90.0 / 191.3 | 271.3 | 196.7 | 长度可可靠预估、追求最低平均周转的离线任务 |
| MLFQ | 489.3 / 0.9124 | 22.0 / 279.3 | 334.0 | 110.0 | 长度未知、交互与计算混合的通用系统 |
| RR | 568.0 / 1.0000 | 97.3 / 283.3 | 482.7 | 60.0 | 规则简洁、强调等权分时推进的环境 |
| Stride | 576.7 / 1.0000 | 87.3 / 241.3 | 526.7 | 143.3 | 按权重比例分配、任务常用满时间片的负载 |
| 简化 CFS | 585.3 / 1.0000 | 79.3 / 264.7 | 384.0 | 156.7 | 按实际消耗时间与权重分摊的混合多任务负载 |

长任务先到时，SJF 将平均周转从 FIFO 的 422.7 ms 降至 191.3 ms，缩短约 54.7%。MLFQ 的平均首次响应最短，为 22.0 ms。两者分别体现了短作业尽早完成和新任务尽早获得运行机会的优势。

分批测试中，SJF 的长任务首次运行前平均等待 196.7 ms，MLFQ 下为 10.0 ms。有限批次显示了长任务延迟的风险，无法证明无限期饥饿。

---

### 4.5 Challenge 2：Linux CFS 调度算法（简化实现）

**负责人：** 2412700-甘文杰

#### 模块功能描述与实现

**需要实现/修改的函数：**

```c
static int cfs_vruntime_comp_f(void *a, void *b);                             // code/kern/schedule/default_sched_cfs.c
static uint32_t cfs_tick_charge(struct proc_struct *proc);                    // code/kern/schedule/default_sched_cfs.c
static void cfs_init(struct run_queue *rq);                                   // code/kern/schedule/default_sched_cfs.c
static void cfs_enqueue(struct run_queue *rq, struct proc_struct *proc);      // code/kern/schedule/default_sched_cfs.c
static void cfs_dequeue(struct run_queue *rq, struct proc_struct *proc);      // code/kern/schedule/default_sched_cfs.c
static struct proc_struct *cfs_pick_next(struct run_queue *rq);               // code/kern/schedule/default_sched_cfs.c
static void cfs_proc_tick(struct run_queue *rq, struct proc_struct *proc);    // code/kern/schedule/default_sched_cfs.c
struct sched_class cfs_sched_class;                                           // code/kern/schedule/default_sched_cfs.c
```

为了在不侵入 `struct proc_struct` 内存布局的前提下验证 Linux 完全公平调度器的核心思想，本实现在 `code/kern/schedule/default_sched_cfs.c` 中导出了名为 `"cfs_scheduler"` 的 `cfs_sched_class`，并在 `sched_init()` 中通过 `USE_CFS_SCHED` 宏接入框架。实现上复用 `lab6_run_pool` 挂载于斜堆优先队列，复用 `lab6_stride` 存储虚拟运行时间 `vruntime`，复用 `lab6_priority` 作为调度权重。

与 Stride 在 `pick_next` 选中瞬间一次性累加步长不同，简化 CFS 的 `cfs_pick_next()` 仅从斜堆堆根取出当前 `vruntime` 最小的进程而不修改其值，真正的计费发生在每个时钟中断触发的 `cfs_proc_tick()` 中：每消耗一个时钟节拍，当前进程的 `vruntime` 按 `CFS_SCALE / weight` 递增，其中 `CFS_SCALE = 1u << 24`，权重 0 同样归一化为 1，并结合 32 位有符号差值比较处理无符号回绕。这一改动使 CFS 真正按进程实际消耗的 CPU 时间而非被选中次数记账。相较生产级 Linux CFS，本教学简化版保留了单核斜堆组织与固定 `MAX_TIME_SLICE` 抢占粒度，未引入红黑树、动态目标调度周期以及休眠唤醒时的 `min_vruntime` 补偿。

#### 最终提示词

本模块使用的完整提示词见 [Challenge 2 简化版 CFS 调度算法提示词](prompt.md#cfs)，重点限定了复用斜堆节点与已有 PCB 字段、按实际时钟节拍计费以及 32 位有符号回绕比较规则。

#### 验证与对比结果

在主机侧单元测试 `code/tools/tests/run_cfs_unit.sh` 的 15,000 轮调度中，优先级 1 至 5 的进程被选中的次数同样精确为 1,000、2,000、3,000、4,000 和 5,000，各项边界与回绕断言全部通过。在 QEMU 下对同一 `priority` 负载进行实测，RR、Stride 与简化 CFS 在[同批优先级对比](records/stride-cfs-rr-priority.log)中的典型实测数据见下表，独立终端实跑截图见第五章：

| 优先级 | 理想份额 | RR `acc` | Stride `acc` | 简化 CFS `acc` |
|---:|---:|---:|---:|---:|
| 1 | 6.7% | 308,000 | 132,000 | 116,000 |
| 2 | 13.3% | 308,000 | 232,000 | 208,000 |
| 3 | 20.0% | 308,000 | 308,000 | 308,000 |
| 4 | 26.7% | 308,000 | 384,000 | 384,000 |
| 5 | 33.3% | 284,000 | 460,000 | 500,000 |

RR 近似均分 CPU。Stride 与简化 CFS 的计算次数都随优先级单调增加，皮尔逊相关系数均为 0.998。约 2 秒的测试窗口只有有限次调度，最高与最低优先级的计算次数之比分别为 3.48 和 4.31，均低于理论值 5。长期比例另用 15,000 轮主机测试验证。

本实验的 CFS 使用单核斜堆和固定时间片，未实现动态调度周期、基于最小虚拟运行时间的唤醒补偿、组调度或跨核负载均衡。比较两种计费方式时，还需考虑进程在用满时间片前主动让出的情况，详见[附录 B](#benchmark-details)。

---

### 4.6 问题分析与原理探讨

本节集中回答指导书中模块一任务三、模块二及模块三要求完成的调度框架理解、算法对比思考与数学证明问题。

#### 4.6.1 调度器框架实现理解分析（模块一任务三）

**负责人：** 2412712-王子楸

**一、调度类结构体 `struct sched_class` 分析**

在 `code/kern/schedule/sched.h` 中，`struct sched_class` 通过一个名称字段和五个函数指针封装了调度策略的全部行为。其中 `init(struct run_queue *rq)` 在内核启动执行 `sched_init()` 时被调用，负责把运行队列的链表、斜堆指针、进程计数以及最大时间片重置到合法初始状态；`enqueue(struct run_queue *rq, struct proc_struct *proc)` 在进程通过 `wakeup_proc()` 从阻塞或初始态转为就绪态，或者在 `schedule()` 中当前仍可运行的非空闲进程让出处理器时被调用，用于将进程放入运行队列并维护时间片与队列计数；`dequeue(struct run_queue *rq, struct proc_struct *proc)` 在 `schedule()` 选中下一个待运行进程后立即调用，负责将其从运行队列中摘除；`pick_next(struct run_queue *rq)` 由 `schedule()` 在关中断保护下调用，依据当前策略从就绪队列中挑出最合适的下一个进程，队列为空时返回 `NULL`；`proc_tick(struct run_queue *rq, struct proc_struct *proc)` 则在每次时钟中断触发并经 `sched_class_proc_tick()` 转发后调用，用于消耗运行进程的时间片并在必要时置位 `need_resched`。

ucore 使用函数指针结构体组织这些接口，本质上是在 C 语言环境中模拟面向对象编程里的抽象接口与多态机制。如果把某种调度策略直接写死在 `schedule()` 和 `interrupt_handler()` 里，每次更换或实验新算法都需要大范围改动内核核心代码，极易破坏中断保护与进程状态机。将策略抽象为函数指针表之后，通用调度框架只面向 `sched_class` 编程，既实现了机制与策略的彻底解耦，也让不同调度算法可以在独立源文件中并行开发、互不干扰。

**二、运行队列结构体 `struct run_queue` 分析**

对比 Lab 5 与 Lab 6 的 `code/kern/schedule/sched.h` 可以看到明显的架构演进。Lab 5 中根本不存在 `struct run_queue`，`sched.h` 仅仅声明了 `schedule()` 和 `wakeup_proc()` 两个函数，内核直接复用管理全部进程的全局链表 `proc_list` 来查找就绪进程，这意味着哪怕系统中有大量处于睡眠或僵尸状态的进程，每次调度也必须线性扫描它们。

到了 Lab 6，`sched.h` 专门引入了仅存放可运行进程的 `struct run_queue`，其中同时保留了双向循环链表 `list_entry_t run_list`、斜堆优先队列根指针 `skew_heap_entry_t *lab6_run_pool`，以及 `proc_num` 和 `max_time_slice` 字段，并在后续扩展中容纳了多级反馈队列数组 `mlfq`。之所以同时支持链表与斜堆两种数据结构，是因为不同调度策略对就绪集合的操作复杂度需求不同：Round Robin、FIFO 这类按到达顺序轮转的策略只需要 $O(1)$ 的队尾入队与队首出队，双向链表已经是最轻量且最优的结构；而 Stride 与简化 CFS 每次都需要快速取出步长或虚拟运行时间最小的进程，若继续使用链表则每次 `pick_next` 都需 $O(n)$ 遍历，引入斜堆后可以将入队、出队与取最小值控制在均摊 $O(\log n)$ 以内，并直接通过堆根取得最优候选进程。同一运行队列结构体兼容多种容器字段，使得各类算法共用同一份全局 `__rq` 实例成为可能。

**三、调度器框架函数分析**

Lab 6 的 `code/kern/schedule/sched.c` 对 `sched_init()`、`wakeup_proc()` 和 `schedule()` 进行了全面解耦。`sched_init()` 是 Lab 6 新增的初始化入口，它先初始化定时器链表，再将全局指针 `sched_class` 绑定到选定的调度类实现，并设置 `rq->max_time_slice = MAX_TIME_SLICE`，随后回调 `sched_class->init(rq)` 完成策略专属初始化。`wakeup_proc()` 在 Lab 5 中只负责把进程状态改为 `PROC_RUNNABLE` 并清零 `wait_state`，而在 Lab 6 中它还会在关中断保护下判断 `proc != current` 并调用 `sched_class_enqueue(proc)`，由包装函数自动过滤 `idleproc` 后转交给当前调度类的 `enqueue` 回调。变化最显著的是 `schedule()`：它不再接触 `proc_list`，而是在 `local_intr_save` 关中断后先清零 `current->need_resched`，若当前进程仍处于 `PROC_RUNNABLE` 则调用 `sched_class_enqueue(current)` 重新入队，再通过 `sched_class_pick_next()` 选出下一进程并通过 `sched_class_dequeue(next)` 出队；若返回 `NULL` 则回退至 `idleproc`，最后递增 `next->runs` 并在进程发生变化时调用 `proc_run(next)`。三个函数全过程均不依赖任何具体算法的字段或排序规则，实现了框架与策略的彻底分离。

**四、调度类初始化流程**

内核加电启动后，从 `kern/init/entry.S` 建立初始页表并跳转到 `kern/init/init.c` 中的 `kern_init()`。在完成清零 BSS、控制台初始化、设备树解析、`pmm_init()` 物理内存初始化、中断控制器与中断向量表设置以及 `vmm_init()` 虚拟内存初始化之后，`kern_init()` 在 `proc_init()` 之前显式调用 `sched_init()`。此时 `sched_init()` 根据编译期选定的宏将全局静态指针 `sched_class` 指向具体的策略实例，例如默认 RR 模式下绑定到在 `default_sched.h` 中声明、在 `default_sched.c` 中定义的全局结构体 `default_sched_class`，进而通过 `sched_class->init(rq)` 回调 `RR_init()` 初始化全局运行队列 `__rq` 并打印调度类名称。紧接着 `proc_init()` 创建 `idleproc` 与 `initproc` 并调用 `wakeup_proc(initproc)` 时，`initproc` 便已能直接进入由 `default_sched_class` 管理的运行队列；最后 `clock_init()` 与 `intr_enable()` 开启时钟中断，`cpu_idle()` 进入调度循环，整个调度子系统正式投入运行。

**五、进程调度完整流程与 `need_resched` 的作用**

完整的进程调度涵盖时钟中断抢占与主动让出两条路径，核心调用链如下图所示。

```mermaid
flowchart TD
    A["时钟中断 IRQ_S_TIMER"] --> B["interrupt_handler() 重设时钟并递增 ticks"]
    B --> C["sched_class_proc_tick() 更新时间片并置位 need_resched"]
    Y["主动 yield / wait / exit"] --> D
    C --> D["trap() 返回用户态前或 cpu_idle() 检查 need_resched"]
    D -->|"为 0"| Z["恢复原进程继续执行"]
    D -->|"为 1"| E["schedule() 关中断并清零 need_resched"]
    E --> F["若当前非 idle 且可运行，调用 sched_class_enqueue() 入队"]
    F --> G["sched_class_pick_next() 选下一进程并 dequeue()，空则选 idleproc"]
    G --> H["递增 runs，若进程变化则调用 proc_run() 切换上下文"]
    H --> Z
```

在这一流程中，`need_resched` 标志解耦了“调度触发点”与“上下文切换点”。时钟中断与 `do_yield` 只负责置位 `need_resched` 而不直接切换，避免破坏内核非抢占假设；内核在 `trap()` 返回用户态前或 `cpu_idle()` 等安全边界统一检查该标志并进入 `schedule()`，随后在切换前将其清零，从而兼顾抢占响应性与内核状态一致性。

**六、调度算法切换机制**

在现有框架下添加一种新的调度算法只需要极小的改动集合：首先在 `code/kern/schedule/` 下新建或修改策略源文件，实现符合 `struct sched_class` 签名的 `init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick` 五个函数并导出新的调度类结构体实例；其次在 `default_sched.h` 或独立头文件中声明该全局结构体，必要时在 `proc.h` 与 `sched.h` 中追加该算法专属的辅助字段并在 `alloc_proc()` 中赋初值；最后只需在 `sched.c` 的 `sched_init()` 中通过编译宏将 `sched_class` 指针指向新策略实例即可。整个过程完全无需触碰 `trap.c`、`proc_run()`、`switch_to()`、`wakeup_proc()` 或 `schedule()` 的主体流程。本次实验后续无缝接入 Stride、FIFO、SJF、MLFQ 和简化版 CFS 五种算法且互不冲突，正是这一框架可扩展性的直接体现。

#### 4.6.2 Round Robin 对比分析与拓展思考（模块二）

**负责人：** 2412712-王子楸

**一、Lab 5 与 Lab 6 同名函数的实现对比**

以 `code/kern/schedule/sched.c` 中的 `schedule()` 和 `wakeup_proc()` 为例，两者在 Lab 5 与 Lab 6 中函数签名完全一致，但内部实现发生了根本转变。在 Lab 5 中，`wakeup_proc()` 仅仅修改 `proc->state = PROC_RUNNABLE` 与 `proc->wait_state = 0`，没有独立的就绪队列概念；而 `schedule()` 直接从 `current->list_link` 出发沿全局进程表 `proc_list` 顺次扫描，选中遇到的第一个 `PROC_RUNNABLE` 进程。进入 Lab 6 后，为了支持可插拔的调度类，`wakeup_proc()` 必须在修改状态后把非当前进程通过 `sched_class_enqueue()` 插入当前运行队列，`schedule()` 也相应改为通过 `sched_class_enqueue()`、`sched_class_pick_next()` 和 `sched_class_dequeue()` 驱动调度类完成进程选择。

如果不对这两个函数进行改造而继续沿用 Lab 5 实现，会直接引发两类后果：第一，新创建或被唤醒的进程永远不会被插入 `run_queue`，导致 `sched_class` 管理的就绪队列始终为空，所有算法完全失效；第二，即使单独改了 `wakeup_proc()` 而保留旧版 `schedule()`，调度器依然只会按 `proc_list` 顺序做简单 FIFO 遍历，根本不会调用 RR 或 Stride 的 `pick_next` 与出队逻辑，不仅无法体现优先级比例，还会造成 `run_queue` 与实际进程状态彻底脱节。

**二、RR 调度算法的优缺点与时间片大小影响**

Round Robin 调度算法的突出优点在于规则简洁、实现开销极低且对所有就绪进程提供良好的公平性与可预期响应时间。因为入队、出队和队首选取均为 $O(1)$ 操作，且每个就绪进程最多等待 $(n-1)$ 个时间片就能重新获得 CPU，它从根本上避免了长任务阻塞短任务的护航效应，也不会产生饥饿现象。其主要缺点是缺乏优先级区分能力，无法满足关键任务或高权重进程获取更多处理器份额的需求；同时在所有作业长度接近的纯计算负载下，频繁轮转会使所有进程几乎在相近时刻同时完成，反而拉长了平均周转时间，这一点在 4.4 节等长任务的定量数据中也得到了印证。

时间片大小的选择直接决定 RR 调度器的性能平衡点。如果时间片设置过大，多数短作业会在单个时间片内执行完毕，RR 逐渐退化为 FIFO，交互型任务的首次响应时间随之变差；反之如果时间片设置过小，虽然并发感与短时响应得到改善，但时钟中断触发的上下文切换频率急剧上升，保存恢复寄存器、切换页表以及 TLB 刷新所占用的纯调度开销比例增大，导致系统有效吞吐量下降。工程上通常需要让时间片明显大于一次上下文切换开销，同时保持在人类交互可接受的延迟区间内。

**三、拓展思考：优先级 RR 与多核调度**

如果要让 AI 在现有基础上生成支持优先级的 RR 调度器，提示词需要在三个层面进行补充。在 `[RELY]` 与结构体约束中，应明确优先级范围或等级数量，并在 `run_queue` 中将单条 `run_list` 扩展为按优先级索引的队列数组以及非空位图，同时规定优先级数值与队列下标的映射关系及默认优先级。在 `[SPECIFICATION]` 中，需要把 `enqueue` 修改为按进程优先级投入对应队列，`pick_next` 修改为扫描最高非空优先级队列的队首以实现同优先级轮转、高优先级优先，并明确是否引入抢占检查以及防低优先级饥饿的老化提升规则，同时约定不同优先级是否配发不同长度的时间片。

当前生成的 RR 实现并不支持多核调度。目前全系统仅存在唯一的全局运行队列 `__rq` 和单一全局变量 `current`，临界区仅依靠单核关中断 `local_intr_save` 保护，既无法防止多个物理核心同时并发修改 `run_list` 与 `proc_num`，也缺少每核私有状态与跨核迁移机制。如果要让提示词指导 AI 扩展为多核 SMP 调度器，必须增加四方面要求：一是将 `current`、`idleproc` 和运行队列改造为 per-CPU 数据结构，每核拥有独立的就绪队列和当前运行指针；二是在访问每个运行队列时引入关中断自旋锁以保证多核并发安全，并约定跨核加锁顺序防止死锁；三是在 `struct sched_class` 中启用并规范 `load_balance` 与进程迁移接口，明确工作窃取或周期性负载均衡的触发时机与亲和性约束；四是处理跨核唤醒时的核间中断 IPI 通知，确保被唤醒到空闲核心或高优先级抢占目标核的进程能及时触发调度。

#### 4.6.3 Stride 比例分配原理与溢出处理证明（模块三）

**负责人：** 2412700-甘文杰

设系统中有 $m$ 个持续处于可运行状态的进程，第 $i$ 个进程的优先级为 $p_i > 0$，其单次步进值定义为：

$$\mathrm{pass}_i = \frac{\mathrm{BIG\_STRIDE}}{p_i}$$

每当调度器选中进程 $i$ 运行一个时间片时，就将其调度进度更新为 $\mathrm{stride}_i \leftarrow \mathrm{stride}_i + \mathrm{pass}_i$。由于 `stride_pick_next()` 总是选取当前就绪集合中 $\mathrm{stride}$ 最小的进程，系统中任意两个可运行进程的 $\mathrm{stride}$ 差值始终有界，满足：

$$\mathrm{STRIDE}_{\max} - \mathrm{STRIDE}_{\min} \le \mathrm{PASS}_{\max}$$

其中 $\mathrm{PASS}_{\max} = \max_i \mathrm{pass}_i$ 为所有进程中的最大单次步进值。不妨设各进程从相同的初始进度出发，经过足够多的调度轮次后，进程 $i$ 累计被分配到的时间片数目为 $n_i$，则其当前进度为 $\mathrm{stride}_i = n_i \cdot \mathrm{pass}_i$。对任意两个进程 $i$ 和 $j$，都有：

$$|n_i \cdot \mathrm{pass}_i - n_j \cdot \mathrm{pass}_j| \le \mathrm{PASS}_{\max}$$

将两边同时除以总调度进度 $S = \min_k (n_k \cdot \mathrm{pass}_k)$，当调度次数足够多使得 $S \gg \mathrm{PASS}_{\max}$ 时，相对误差 $\mathrm{PASS}_{\max} / S \to 0$，从而有 $n_i \cdot \mathrm{pass}_i \approx n_j \cdot \mathrm{pass}_j$。代入 $\mathrm{pass}_i = \mathrm{BIG\_STRIDE} / p_i$ 即可得到：

$$\frac{n_i}{n_j} \approx \frac{\mathrm{pass}_j}{\mathrm{pass}_i} = \frac{p_i}{p_j}$$

这说明只要运行足够多个时间片，每个进程分配到的时间片数量与其优先级成正比。

进一步考虑 32 位无符号整数溢出问题。ucore 使用 `uint32_t` 存储 `lab6_stride`，当累加超过 $2^{32}-1$ 时会发生模 $2^{32}$ 回绕，此时直接比较无符号数的大小会出错。因为任意时刻就绪队列中最大与最小进度之差不超过 $\mathrm{PASS}_{\max} \le \mathrm{BIG\_STRIDE}$，只要取 $\mathrm{BIG\_STRIDE} = \texttt{0x7FFFFFFF} = 2^{31}-1$，任意两个进程的真实进度差就一定落在 $[-2^{31}+1, 2^{31}-1]$ 之内，恰好处于 32 位有符号整数 `int32_t` 的表示范围内。在模 $2^{32}$ 补码运算下，将无符号差值强制转换为 `(int32_t)(p->lab6_stride - q->lab6_stride)` 所得的符号与真实数学差值的符号完全一致，因此即使跨越 `0xFFFFFFFF` 边界发生回绕，比较器依然能给出严格正确的偏序关系。

---

## 五、测试与验证

### 5.1 复现命令

从仓库根目录运行。构建参数改变后先清理旧目标，避免沿用先前宏定义。评测和评分都会清理构建目录，按顺序执行。

```sh
cd code
./tools/tests/run_challenge1.sh
./tools/tests/run_stride_unit.sh
./tools/tests/run_cfs_unit.sh

# 非等权负载，验证 Stride 与简化 CFS，以 RR 为对照
python3 tools/tests/verify_stride_priority.py --cfs --rr

# 六策略完整评测，目录由脚本打印
python3 tools/tests/bench_challenge1.py

# 只回放已提交的原始日志，并逐字节比对两份数据
out=$(mktemp -d)
python3 tools/tests/bench_challenge1.py --replay ../report/records/challenge1-qemu.log --out "$out"
cmp "$out/challenge1-results.csv" ../report/records/challenge1-results.csv
cmp "$out/challenge1-summary.csv" ../report/records/challenge1-summary.csv

make grade
make clean && make qemu
```

单独查看某种策略的评测程序可执行 `make clean && make qemu SCHED=mlfq BENCH=1`。替换为 `fifo`、`sjf`、`rr`、`stride` 或 `cfs` 即可切换。省略 `BENCH=1` 时使用普通程序。手动 QEMU 在确认输出后按 Ctrl+A，再按 X 退出。旧的 `USE_CFS_SCHED=1` 和 `USE_STRIDE_SCHED=0` 仍可用，显式 `SCHED` 优先。

若 QEMU 未加入 PATH，可在运行上述命令前将安装目录加入 PATH。例如小组 WSL 环境使用 `export PATH="$HOME/build/qemu-4.1.1/riscv64-softmmu:$PATH"`。单独查看第五章的三种优先级演示时，分别执行以下命令，每次退出 QEMU 后再运行下一条。

```sh
make clean && make qemu SCHED=rr
make clean && make qemu SCHED=stride
make clean && make qemu SCHED=cfs
```

### 5.2 检查项目与结果

- [主机端测试](../code/tools/tests/test_challenge1.c) 使用真实策略源文件。覆盖边界、100 轮反复入队、主动让出、预算、降级与提升。三种新策略均拒绝重复入队和未入队出队。已有 Stride、CFS 主机测试通过，非法 `SCHED` 构建选项被拒绝。
- [评测脚本](../code/tools/tests/bench_challenge1.py) 核对类名、工作量、同长稳定顺序、时间恒等式和子进程回收。用保存的日志回放，两份 CSV 均与原结果逐字节一致。另在内存中分别替换记录类型、内存通过标志、调度类名、PID、用户异常标志和结束原因，六个异常样本均被拒绝。
- [原版评分](records/challenge1-grade.log) 输出 `Total Score: 60/60`。普通构建复测确认 `stride_scheduler` 和 `priority`。现有 `user/testbss.c` 中的越界访问测试仍会触发 GCC 数组越界警告，未修改该用例。
- [QEMU 原始输出](records/challenge1-qemu.log) 最后有 `kernel panic ... initproc exit.`。既有 `init_main` 在全部用户进程回收、页数和内核分配量校验成功后返回，`do_exit` 禁止 initproc 退出。脚本仅接受正常回收、`init check memory pass.` 和这一条既有终止信息同时满足的运行。其他 panic、缺失记录或超时残缺输出会失败。

### 5.3 终端截图

课程评分覆盖 RR 和 Stride 的注入测试、`priority` 输出及内核启动检查。Challenge 1 另由主机单测和六策略定量评测验证。

![课程评分 make grade 满分结果](./images/01-make-grade.png)

切换 `SCHED=rr` 运行 `priority`，控制台输出 `sched class: RR_scheduler`，五个不同优先级的子进程累计执行次数均集中在 1,400,000 至 1,436,000 之间，归一化比例为 `1 1 1 1 1`，退出后顺利通过 `init check memory pass.`，表明模块一的时钟节拍接入、调度框架以及模块二 Round Robin 时间片轮转均工作正确。

![Round Robin 调度器 QEMU 运行结果](./images/02-rr-qemu.png)

切换 `SCHED=stride` 运行同一程序，内核绑定 `stride_scheduler`，五个子进程累计执行次数依次递增为 688,000、1,084,000、1,432,000、1,780,000 与 2,100,000，归一化结果为 `1 2 2 3 3`，完整验证了模块三 Stride 调度器基于斜堆与优先级按比例分配 CPU 时间的正确性。

![Stride 调度器 QEMU 运行结果](./images/03-stride-qemu.png)

切换 `SCHED=cfs` 运行简化版 CFS 调度器，五个子进程累计执行次数依次递增为 540,000、1,016,000、1,404,000、1,768,000 与 2,276,000，归一化结果为 `1 2 3 3 4`，且通过全部内存回收校验，说明 Challenge 2 按实际消耗节拍累加 `vruntime` 的简化 CFS 实现正确有效。

![简化版 CFS 调度器 QEMU 运行结果](./images/04-cfs-qemu.png)

2026 年 12 月 25 日复测时，FIFO、SJF 和 MLFQ 的主机单元测试全部通过，课程评分为 60/60。SJF 在 QEMU 中完成了四组负载，输出了 `init check memory pass.`。以下三张为本次复测的终端截图，定量统计仍采用 12 月 18 日的原始数据。

![Challenge 1 主机单元测试](./images/challenge1-unit.png)

![课程评分 make grade](./images/challenge1-grade.png)

![SJF 在 QEMU 中运行四组负载](./images/challenge1-qemu.png)

---

## 六、实验总结与收获

### 对操作系统的理解

本实验将处理器调度的核心原理落地为可插拔的内核子系统，主要知识点与操作系统原理的对应及差异如下表所示。

| 实验实现 | 对应 OS 原理 | 核心关系与差异 |
|---|---|---|
| `sched_class` 函数指针表 | 机制与策略分离 | ucore 单核下静态绑定单一调度类，现代内核则支持多调度类分层级联。 |
| `IRQ_S_TIMER` 与 `need_resched` | 抢占式分时调度 | ucore 内核态不可抢占，仅在返回用户态或 `cpu_idle` 时切换。 |
| `RR_scheduler` 双向链表 | 时间片轮转 | 规则与原理一致，但固定使用 5 tick 时间片，无负载自适应调整。 |
| `stride_scheduler` 与斜堆 | 比例份额调度 | 确定性实现权重分配，但按选中次数计费在提前 `yield` 时会产生偏差。 |
| `cfs_scheduler` 与 `mlfq` | 完全公平与多级反馈 | 复现了按实际时间计费与防饥饿提升，省略了红黑树、动态周期与逐进程老化。 |

在操作系统原理中十分重要但本实验尚未覆盖的内容主要包括三类：一是多核 SMP 调度，涉及每核私有运行队列、自旋锁同步、缓存亲和性与跨核负载均衡；二是实时调度与优先级反转治理，如 RMS、EDF 以及互斥锁竞争下的优先级继承协议；三是真实 I/O 阻塞唤醒建模、cgroup 组调度配额与能效感知调度。

### AI 协作开发的经验

经过连续多个实验的磨合，我们在 AI 辅助内核开发上形成了两条有效经验。其一是写提示词前先核对真实源码与评分断言，例如本次提前检查 `tools/test_lab6.c` 并在规格中写清 `RR_init()` 必须重置 `max_time_slice` 与精确类名，直接避免了返工。其二是用主机侧单元测试与自动化定量脚本闭环验证，通过 15,000 轮比例断言与恒等式校验及时暴露共享截止时间、生产者饿死等隐蔽缺陷，保障三人并行开发的六种调度策略零冲突合入并一次通过全部评分。

---

<a id="evidence"></a>

## 附录 A · 提示词与测试证据

| 材料类别 | 文件链接 | 说明 |
|---|---|---|
| 个人提示词（王子楸） | [前置回填提示词](prompt.md#prep) · [模块一提示词](prompt.md#framework) · [模块二提示词](prompt.md#rr) | 历史代码回填、PCB 与时钟中断更新、Round Robin 算法 |
| 个人提示词（甘文杰） | [模块三 Stride 提示词](prompt.md#stride) · [Challenge 2 CFS 提示词](prompt.md#cfs) | Stride 调度与简化版 CFS 调度实现 |
| 个人提示词（向宇航） | [Challenge 1 提示词](prompt.md#task-c) | FIFO、SJF、MLFQ 及六算法基准评测五组提示词 |
| 测试与评分 | [主机测试与构建参数](records/challenge1-unit.log) · [课程评分](records/challenge1-grade.log) | 环境版本、调度器断言与评分结果 |
| 优先级对比 | [Stride、简化 CFS 与 RR](records/stride-cfs-rr-priority.log) | 同批次的计算次数、份额与相关性 |
| 定量评测 | [QEMU 串口原始输出](records/challenge1-qemu.log) · [逐进程数据](records/challenge1-results.csv) · [三轮汇总](records/challenge1-summary.csv) | 18 次启动、432 条工作进程记录和 24 组统计 |

<a id="benchmark-details"></a>

## 附录 B · Challenge 1 定量评测明细

### 负载与环境

环境为 Ubuntu 24.04.5、宿主 GCC 13.3.0、RISC-V GCC 10.2.0、GNU Make 4.3、Python 3.12.3、QEMU 4.1.1、OpenSBI 0.4。使用 virt 单 hart 和 128 MiB 内存。2026-12-18 20:38:16 至 20:39:08 依次启动各轮评测，20:39:18 至 20:39:23 运行课程评分，均为 UTC+8。最终脚本另于 20:43:43 至 20:44:36 再次启动 18 轮，72 个场景及回放比对均通过。下表和提交的日志只采用第一套评测数据。

[用户负载](../code/user/schedbench.c) 的一个工作量单位包含 200 万次有数据依赖的无符号整数递推，使用 volatile 保留计算。各策略的工作量相同，SJF 提示与工作量相等，Stride 和 CFS 在本组使用默认等权。每个策略干净编译一次，启动三次。每次启动按以下顺序执行，场景之间会回收全部子进程，内核的全局时钟和 MLFQ 提升相位连续。

| 场景 | 工作量与到达方式 | 观察目标 |
|---|---|---|
| equal | 5 个任务各 24 单位 | 固定窗口公平性、切入次数 |
| mixed | 按 60、16、4、12、8 创建 | 护航效应、短作业周转 |
| interactive | 两个 40 单位任务，另三个各 10 单位，每单位之间主动让出 | 首次响应、让出后的重调度 |
| stream | 一个 120 单位任务每 8 单位让出，生产者每批创建两个 4 单位任务，回收后再发下一批，共四批 | 长任务的首次响应及最长等待 |

分批组的生产者提示为 1。日志保留其记录，统计仅纳入一个长任务和八个短任务。批次由前一批完成触发，因此不同策略下绝对到达时刻有差异。交互组模拟频繁让出，未模拟设备阻塞或真实 I/O 延时。

### 计量口径

`BENCH=1` 才启用统计。`sched_class_enqueue` 记录到达和本次入队，`sched_class_dequeue` 记录首次运行、排队间隔与实际切入，时钟回调记录 CPU tick，`do_exit` 在成为僵尸时保存完成时刻。`do_wait` 回收时统一打印，避免多个子进程的用户态字符交错。

```text
JOB pid hint arrival first finish wait max_wait cpu window runs switches
```

- 原始时间字段按 tick 记录，1 tick 按课程的 `gettime_msec` 换算为 10 ms。`pid` 为进程号，`hint` 是预计工作量，`arrival`、`first`、`finish` 依次记录首次入队、首次运行和退出的时刻。`window` 记录公平性窗口内获得的 CPU tick。响应为 `first − arrival`，周转为 `finish − arrival`。`wait` 为各次就绪等待之和，`max_wait` 为其中最长的一段。工作进程没有阻塞等待，逐行校验 `cpu + wait = finish − arrival`。
- 吞吐量为任务数除以最早到达到最晚完成的秒数。`runs` 是工作进程被选中的次数，`switches` 只统计从其他进程实际切入工作进程的次数。二者均不包含切入父进程、生产者或 idle 的次数，也不能直接换算成切换耗时。
- 等长组取最初 25 个工作进程 CPU tick，令各任务在该窗口获得的 tick 为 $x_i$，Jain 指数为 $J=(\sum_i x_i)^2/(5\sum_i x_i^2)$。固定工作量全部完成后的 CPU 总量趋于接近，短窗口能显示早期分配差异。25 tick 正好对应 RR 的一轮，结论受窗口选择影响。
- 每轮先求进程均值、场景最大单次等待、整组吞吐和次数，再对三轮取均值。下表响应和周转的方括号给出三轮最小值与最大值。完整精度及其余指标范围见 [汇总 CSV](records/challenge1-summary.csv)。

### 分场景结果

时间单位为 ms，吞吐单位为任务/秒。调度与切入两列为每轮工作进程合计次数的均值。

#### 等长 CPU 任务

| 策略 | 响应 [范围] | 周转 [范围] | 等待 | 最长单次等待 | 吞吐 | 调度 | 切入 | Jain |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| FIFO | 252.7 [246.0–258.0] | 372.0 [362.0–380.0] | 252.7 | 490.0 | 8.11 | 5.0 | 5.0 | 0.4305 |
| SJF | 252.0 [242.0–260.0] | 371.3 [360.0–382.0] | 252.0 | 486.7 | 8.11 | 5.0 | 5.0 | 0.4322 |
| MLFQ | 50.7 [44.0–54.0] | 489.3 [488.0–492.0] | 373.3 | 216.7 | 8.15 | 18.7 | 18.3 | 0.9124 |
| RR | 114.0 [114.0–114.0] | 568.0 [564.0–576.0] | 448.7 | 210.0 | 8.11 | 15.0 | 15.0 | 1.0000 |
| Stride | 114.0 [114.0–114.0] | 576.7 [568.0–582.0] | 454.7 | 400.0 | 7.94 | 15.0 | 13.0 | 1.0000 |
| CFS | 114.0 [114.0–114.0] | 585.3 [578.0–594.0] | 461.3 | 400.0 | 7.73 | 15.0 | 13.0 | 1.0000 |

RR、Stride 与简化 CFS 在窗口内均分 CPU。FIFO 和 SJF 对相同长度按提交顺序执行，通常前两个任务就能消耗近 25 tick。因此它们的早期公平性偏低，却能让前几个作业较早完成。MLFQ 以两 tick 的首层时间片缩短首次等待，降级后又允许更长的连续运行。

#### 长任务先到

| 策略 | 响应 [范围] | 周转 [范围] | 等待 | 最长单次等待 | 吞吐 | 调度 | 切入 |
|---|---:|---:|---:|---:|---:|---:|---:|
| FIFO | 320.0 [306.0–328.0] | 422.7 [404.0–432.0] | 320.0 | 470.0 | 9.50 | 5.0 | 5.0 |
| SJF | 90.0 [86.0–94.0] | 191.3 [188.0–198.0] | 90.0 | 220.0 | 9.56 | 5.0 | 5.0 |
| MLFQ | 22.0 [18.0–26.0] | 279.3 [264.0–298.0] | 181.3 | 136.7 | 9.80 | 16.3 | 13.3 |
| RR | 97.3 [96.0–98.0] | 283.3 [280.0–286.0] | 185.3 | 170.0 | 9.80 | 13.0 | 10.0 |
| Stride | 87.3 [82.0–90.0] | 241.3 [234.0–246.0] | 140.7 | 173.3 | 9.62 | 13.0 | 9.0 |
| CFS | 79.3 [58.0–94.0] | 264.7 [244.0–300.0] | 159.3 | 176.7 | 9.20 | 13.3 | 9.3 |

SJF 第一轮按 4、8、12、16、60 的顺序开始。第五章的复测截图中这五个任务的 `first` 字段依次为 61、63、67、73、81 tick，顺序一致。FIFO 第一项耗时较长，其后的任务整体延迟。MLFQ 允许五个任务较早获得 CPU，不过较长任务需要多次排队。六种策略吞吐在 9.2 至 9.8 个任务/秒之间，不能仅凭吞吐判断用户感受到的延迟。

#### 主动让出与 CPU 任务混合

| 策略 | 响应 [范围] | 周转 [范围] | 等待 | 最长单次等待 | 吞吐 | 调度 | 切入 |
|---|---:|---:|---:|---:|---:|---:|---:|
| FIFO | 295.3 [286.0–312.0] | 462.7 [448.0–486.0] | 351.3 | 420.0 | 8.68 | 32.0 | 32.0 |
| SJF | 110.0 [108.0–112.0] | 271.3 [268.0–274.0] | 162.7 | 353.3 | 8.93 | 32.0 | 32.0 |
| MLFQ | 18.7 [16.0–20.0] | 334.0 [310.0–358.0] | 225.3 | 176.7 | 8.93 | 46.0 | 31.7 |
| RR | 77.3 [76.0–78.0] | 482.7 [452.0–498.0] | 374.7 | 110.0 | 9.04 | 40.3 | 40.3 |
| Stride | 28.0 [28.0–28.0] | 526.7 [512.0–550.0] | 414.0 | 210.0 | 8.68 | 41.7 | 33.7 |
| CFS | 29.3 [20.0–34.0] | 384.0 [370.0–394.0] | 272.0 | 193.3 | 8.63 | 41.3 | 21.7 |

只看三个频繁让出的任务，FIFO、SJF、MLFQ、RR、Stride、简化 CFS 的平均首次响应依次是 414.4、10.0、20.0、105.6、10.0、14.4 ms。Stride 首次响应很快，但这三个任务的平均周转达到 562.2 ms。它每次选中就增加步长，提前让出也会计费。简化 CFS 按实际 tick 更新虚拟运行时间，本组对应周转为 270.0 ms。

#### 分批短作业与一个长作业

| 策略 | 响应 [范围] | 周转 [范围] | 等待 | 最长单次等待 | 吞吐 | 调度 | 切入 |
|---|---:|---:|---:|---:|---:|---:|---:|
| FIFO | 49.3 [46.7–52.2] | 156.3 [151.1–158.9] | 71.1 | 63.3 | 11.21 | 23.0 | 17.0 |
| SJF | 34.1 [33.3–34.4] | 114.4 [112.2–116.7] | 34.1 | 196.7 | 11.49 | 23.0 | 9.0 |
| MLFQ | 14.8 [13.3–15.6] | 124.4 [116.7–131.1] | 41.1 | 110.0 | 11.44 | 37.3 | 16.0 |
| RR | 40.7 [38.9–44.4] | 145.2 [142.2–147.8] | 58.9 | 60.0 | 11.45 | 35.0 | 17.0 |
| Stride | 27.0 [25.6–28.9] | 129.3 [126.7–133.3] | 43.0 | 143.3 | 11.16 | 35.0 | 11.0 |
| CFS | 18.9 [17.8–20.0] | 125.2 [123.3–126.7] | 36.3 | 156.7 | 10.72 | 35.0 | 11.0 |

SJF 全组平均响应 34.1 ms，长作业单独看却要等 196.7 ms。第一轮长作业在 tick 175 到达，到 tick 194 才开始，期间八个短作业全部完成。随后它被选中 15 次，实际只切入一次。MLFQ 长作业平均首次响应 10.0 ms，三轮均能完成。有限批次只能显示延迟风险，无法证明持续到达时一定饥饿或永不饥饿。

### 结果的适用范围

等权实验无法单独说明优先级比例，非等权数据见第 4.5 节。工作量提示由父进程提供，SJF 的优势依赖其准确性，未知长度的任务也可能被延迟。MLFQ 的反馈效果受时间片和提升周期影响，睡眠任务不参与全局提升。

三次独立启动只能反映有限的波动范围。宿主机负载、虚拟时钟精度、创建进程与串口输出都会影响测量。0 ms 表示未跨过计时边界，几毫秒的均值差异不足以证明稳定的性能优势。
