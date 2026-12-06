# Lab5 A1/A2 用户进程复制与写时复制提示词

负责人：甘文杰（2412700）。以下为根据 Lab5 实现整理的模拟提示词。

## A1 普通 fork

### [PROMPT]

#### 任务

请按 Lab5 模块三完成普通 fork。让父进程获得子 PID，子进程从同一用户执行点继续并获得返回值 0。父子的用户虚拟地址和初始内容相同，之后各自的写入互不影响。

#### 操作要求

以已合入 B1/B2 的 Lab5 为基线，在 `work/lab5/wenjie` 的 `proc.c`、`vmm.c` 和 `pmm.c` 中完成 `do_fork → copy_mm → dup_mmap → copy_range`。保留课程标记，在 A 的改动处标注 `//2412700`。复用 B 的加载与等待实现、C 的陷阱返回与系统调用接口。先完成并单独提交普通复制，再开始 A2。详细分工和实现约定以任务 A 方案与仓库代码为准。 [任务 A 方案](../records/task-a/spec.md)

#### 输出要求

交付普通 fork 的实现和 `fork_isolation` 用例。记录构建和验证命令、父子页表与物理页的观测结果、退出回收结果，以及接口尚未接通时受影响的整机用例。

### [RELY]

- `alloc_proc()`、`setup_kstack()`、`copy_thread()` 提供 PCB、内核栈和子进程现场。`get_pid()`、`hash_proc()`、`set_links()` 和 `wakeup_proc()` 用于登记及启动子进程。
- `mm_create()`、`setup_pgdir()` 和 VMA 链表用于构造子地址空间。`get_pte()`、`alloc_page()`、`page2kva()` 和 `page_insert()` 用于复制用户页。
- 回滚可复用 `exit_mmap()`、`put_pgdir()`、`mm_destroy()` 和 `put_kstack()`。回收已退出进程时沿用 B 的 `do_wait()` 与 C 的 `do_exit()`。

### [GUARANTEE]

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
```

### [SPECIFICATION]

#### 地址空间复制

- **Pre-Condition**　父进程和源陷阱帧有效。普通用户 fork 的目标页表由 `copy_mm()` 新建。
- **Post-Condition**　`dup_mmap()` 复制用户 VMA，再用 `copy_range()` 逐页复制有效映射。父子用户页内容和访问权限相同，各自持有独立物理页。
- **Case 1**　无用户 `mm` 的内核线程继续使用启动页表。指定 `CLONE_VM` 时共享整个 `mm`，增加其持有计数。
- **Case 2**　VMA 登记后才复制该区间的页。复制途中失败时，用已登记的 VMA 撤销子映射，再释放页表和 `mm`。

#### `do_fork()`

- **Pre-Condition**　当前进程和进程索引已初始化。
- **Post-Condition**　子进程保有自己的内核栈和陷阱帧，继承用户栈地址，子帧的 `a0` 为 0；父进程获得子 PID。
- **Requirements**　在中断保护下分配 PID、登记父子关系并唤醒子进程。先完成资源和现场准备。失败时释放已申请的内核栈和 PCB，保持进程索引中无该子进程。

#### 验收

运行 `fork_isolation`，检查跨页写入、父子返回值和回收。用探针对照两个根页表、数据页 PPN 和首次写入时的缺页次数。C2 尚未接通时，使用独立构建中的 A 组探针验证复制路径，待联调后再跑课程用例。

## A2 写时复制

### [PROMPT]

#### 任务

请在 A1 的基础上实现 Lab5 Challenge 1。让普通用户 fork 先共享物理页，需要写入时再分离，原本只读的页继续保持只读。同时处理内核向用户空间写回退出码时的 COW。

#### 操作要求

扩展 `copy_range()`、`dup_mmap()`，实现 `cow_resolve_write()` 和 COW 感知的 `copy_to_user()`，并在 `trap.c` 接入用户态 Store Page Fault。沿用 A1 的提交和学号标记约定。默认启用 COW，保留 `-DLAB5_COW=0` 的普通复制对照，切换模式前清理对象文件。

#### 输出要求

分别提交共享映射与写缺页实现及回归用例。保存父子 PTE、PPN、物理页引用数和 `epc` 的观测结果，比较同一版本两种模式下 fork 前后的空闲页变化。

### [RELY]

- A1 的进程创建和 VMA 复制路径已经可用。S 态异常返回能恢复用户陷阱帧，Store Page Fault 把出错地址保存在 `tf->tval`。
- Sv39 PTE 的 RSW 位用于 `PTE_COW`。`page_insert()` 和解除映射接口维护物理页的映射引用数，`mm_count` 记录持有同一个 `mm` 的进程数。
- B 的 `do_wait()` 使用 `copy_to_user()` 写回退出码，也可能在关中断时调用。退出和 exec 复用已有的页表释放路径。

### [GUARANTEE]

沿用 A1 的接口，补全 COW 模式及以下接口，并在现有异常处理函数中接入写缺页分支。

```c
int cow_resolve_write(struct mm_struct *mm, uintptr_t addr);
bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len);
```

### [SPECIFICATION]

#### 共享映射与写缺页

- **Pre-Condition**　非 `CLONE_VM` 的用户 fork 已为子进程建立独立的 `mm` 和页表。
- **Post-Condition**　父子共享源物理页。原可写页在双方 PTE 中清除 W 并设置 `PTE_COW`，原只读页保留原权限。父映射降权后使其 TLB 项失效。
- **Case 1**　用户触发写缺页时，要求目标位于可写 VMA，且 PTE 有效、用户可读、带 COW 标记并且 W 已清除。物理页仍有多个映射时复制到新页，引用只剩一个时原地恢复写权限。成功后保留原 `epc`，重试原写指令。
- **Case 2**　只读页、空洞和栈保护页上的非法写入交给既有异常退出路径。写缺页分配失败时保留原映射及引用数。fork 中途失败时撤销子映射，已降权的父页可在下次合法写入时恢复写权限。

#### `copy_to_user()`

- **Pre-Condition**　调用方提供目的地址空间、范围和可读的内核源缓冲区。调用时本地中断可能已经关闭。
- **Post-Condition**　先检查整个范围，逐页准备写权限或完成 COW 分离，再通过物理页的内核映射分段写入。即使后续页无法写入，先前页的用户数据仍保持原值。
- **Requirements**　保存并恢复调用方的中断状态。检查、分离和实际写入在单 hart 的同一临界区内完成。

#### 验收

运行 `fork_isolation`、`cow_multi`、`cow_wait` 和 `cow_readonly`。用探针验证父子共享及首次写入分离、父页降权后的 TLB 行为、独占页恢复、跨页写回和分配失败回滚。检查退出与 exec 后的引用和资源回收。 [A 组探针](../records/task-a/probe.sh)
