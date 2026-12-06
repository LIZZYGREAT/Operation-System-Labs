# Lab5 提示词汇总与 AI 协作记录

[通用模板](#prompt-template) · [A1/A2 进程复制](#prompts-a) · [B1/B2 装载和等待](#prompts-b) · [C1/C2/C3 回填、系统调用和调试](#prompts-c) · [收尾复测](#prompt-closeout) · [实施时整理稿](#historical-prompts) · [实验报告](report.md)

本页沿用 Lab2、Lab3 和 Lab4 的四段式提示词结构。材料来源标在各节开头。**原始请求**保留仓库记下的原文。**实施时整理稿**保留相应提交中写下的规格与协作记录。**可复用提示词**是按 Lab5 实现整理的任务文本。历史路径、分支名、接口依赖和提交要求属于相应开发阶段。

| 成员 | 任务 | 材料来源 |
| --- | --- | --- |
| 甘文杰（2412700） | A1 普通 fork、A2 写时复制 | [原始请求与位置补充](#prompt-a-original) · [实施 spec 全文](records/task-a/spec.md) · [个人整理稿](prompt/prompt_wenjie.md) |
| 王子楸（2412712） | B1 首个用户程序与子进程回收、B2 预加载 | [B1 实施时整理稿](#historical-b1) · [个人整理稿](prompt/prompt_ziqiu.md) |
| 向宇航（2413318） | C1 历史回填、C2 系统调用与进程控制、C3 双 GDB、收尾 | [C1 历史来源](#prompt-c1) · [C2/C3 实施时整理稿](#historical-c2c3) · [个人整理稿](prompt/prompt_yuhang.md) · [收尾原始指令](#prompt-closeout) |

<a id="prompt-template"></a>

## 通用模板

| 段落 | 需要写清的内容 |
| --- | --- |
| `[PROMPT]` | 任务目标、改动位置、操作和输出要求。 |
| `[RELY]` | 模板版本、已有接口、数据结构、寄存器或构建约定，以及与队友任务的依赖。 |
| `[GUARANTEE]` | 必须交付的函数、调用约定、外部行为和验证材料。 |
| `[SPECIFICATION]` | 主要函数的前置与后置条件、正常和异常分支、状态更新与验证条件。 |

<a id="prompts-a"></a>

## A · 甘文杰（2412700）

<a id="prompt-a-original"></a>

### 原始请求与位置补充

> 我拉取了远端最新的lab5分支，你帮我进行在本地基于该分支创建work/lab5/wenjie,然后'/home/lenovo/projects/os-lab/workspace/docs/lab5/lab5-task-A-plan.md' 按照该文档进行实现所有与A相关的内容，如果有的部分与其他当前未完成的内容有依赖，那么你就假设已经完成对应的部分，以尽量更好和其他任务衔接的方式完成代码。然后完成的代码的地方进行批注//2412700。此外，禁止改动我队友的代码。每完成一部分及时进行commit。  如果你有不了解的或者不清晰的地方，查看和阅读docs/lab5下的文档，不要猜测和乱写。

#### 仓库位置补充

> 仓库在workspace/Operations-System-Labs/下，主要是code目录下的代码。

实际目录名是 `Operation-System-Labs`。继续实施时已有 A1 的两个本地提交，保留用于对照。

实际执行时以 [任务 A 的实施 spec](records/task-a/spec.md) 为输入，原始请求和目录补充见 `cbdb714:report/prompt/prompt_wenjie.md`。以下是现有个人文档中的可复用提示词。

<a id="prompt-a1"></a>

### A1 普通 fork

#### [PROMPT]

##### 任务

请按 Lab5 模块三完成普通 fork。让父进程获得子 PID，子进程从同一用户执行点继续并获得返回值 0。父子的用户虚拟地址和初始内容相同，之后各自的写入互不影响。

##### 操作要求

以已合入 B1/B2 的 Lab5 为基线，在 `work/lab5/wenjie` 的 `proc.c`、`vmm.c` 和 `pmm.c` 中完成 `do_fork → copy_mm → dup_mmap → copy_range`。保留课程标记，在 A 的改动处标注 `//2412700`。复用 B 的加载与等待实现、C 的陷阱返回与系统调用接口。先完成并单独提交普通复制，再开始 A2。详细分工和实现约定以任务 A 方案与仓库代码为准。 [任务 A 方案](records/task-a/spec.md)

##### 输出要求

交付普通 fork 的实现和 `fork_isolation` 用例。记录构建和验证命令、父子页表与物理页的观测结果、退出回收结果，以及接口尚未接通时受影响的整机用例。

#### [RELY]

- `alloc_proc()`、`setup_kstack()`、`copy_thread()` 提供 PCB、内核栈和子进程现场。`get_pid()`、`hash_proc()`、`set_links()` 和 `wakeup_proc()` 用于登记及启动子进程。
- `mm_create()`、`setup_pgdir()` 和 VMA 链表用于构造子地址空间。`get_pte()`、`alloc_page()`、`page2kva()` 和 `page_insert()` 用于复制用户页。
- 回滚可复用 `exit_mmap()`、`put_pgdir()`、`mm_destroy()` 和 `put_kstack()`。回收已退出进程时沿用 B 的 `do_wait()` 与 C 的 `do_exit()`。

#### [GUARANTEE]

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
```

#### [SPECIFICATION]

##### 地址空间复制

- **Pre-Condition**　父进程和源陷阱帧有效。普通用户 fork 的目标页表由 `copy_mm()` 新建。
- **Post-Condition**　`dup_mmap()` 复制用户 VMA，再用 `copy_range()` 逐页复制有效映射。父子用户页内容和访问权限相同，各自持有独立物理页。
- **Case 1**　无用户 `mm` 的内核线程继续使用启动页表。指定 `CLONE_VM` 时共享整个 `mm`，增加其持有计数。
- **Case 2**　VMA 登记后才复制该区间的页。复制途中失败时，用已登记的 VMA 撤销子映射，再释放页表和 `mm`。

##### `do_fork()`

- **Pre-Condition**　当前进程和进程索引已初始化。
- **Post-Condition**　子进程保有自己的内核栈和陷阱帧，继承用户栈地址，子帧的 `a0` 为 0；父进程获得子 PID。
- **Requirements**　在中断保护下分配 PID、登记父子关系并唤醒子进程。先完成资源和现场准备。失败时释放已申请的内核栈和 PCB，保持进程索引中无该子进程。

##### 验收

运行 `fork_isolation`，检查跨页写入、父子返回值和回收。用探针对照两个根页表、数据页 PPN 和首次写入时的缺页次数。C2 尚未接通时，使用独立构建中的 A 组探针验证复制路径，待联调后再跑课程用例。

<a id="prompt-a2"></a>

### A2 写时复制

#### [PROMPT]

##### 任务

请在 A1 的基础上实现 Lab5 Challenge 1。让普通用户 fork 先共享物理页，需要写入时再分离，原本只读的页继续保持只读。同时处理内核向用户空间写回退出码时的 COW。

##### 操作要求

扩展 `copy_range()`、`dup_mmap()`，实现 `cow_resolve_write()` 和 COW 感知的 `copy_to_user()`，并在 `trap.c` 接入用户态 Store Page Fault。沿用 A1 的提交和学号标记约定。默认启用 COW，保留 `-DLAB5_COW=0` 的普通复制对照，切换模式前清理对象文件。

##### 输出要求

分别提交共享映射与写缺页实现及回归用例。保存父子 PTE、PPN、物理页引用数和 `epc` 的观测结果，比较同一版本两种模式下 fork 前后的空闲页变化。

#### [RELY]

- A1 的进程创建和 VMA 复制路径已经可用。S 态异常返回能恢复用户陷阱帧，Store Page Fault 把出错地址保存在 `tf->tval`。
- Sv39 PTE 的 RSW 位用于 `PTE_COW`。`page_insert()` 和解除映射接口维护物理页的映射引用数，`mm_count` 记录持有同一个 `mm` 的进程数。
- B 的 `do_wait()` 使用 `copy_to_user()` 写回退出码，也可能在关中断时调用。退出和 exec 复用已有的页表释放路径。

#### [GUARANTEE]

沿用 A1 的接口，补全 COW 模式及以下接口，并在现有异常处理函数中接入写缺页分支。

```c
int cow_resolve_write(struct mm_struct *mm, uintptr_t addr);
bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len);
```

#### [SPECIFICATION]

##### 共享映射与写缺页

- **Pre-Condition**　非 `CLONE_VM` 的用户 fork 已为子进程建立独立的 `mm` 和页表。
- **Post-Condition**　父子共享源物理页。原可写页在双方 PTE 中清除 W 并设置 `PTE_COW`，原只读页保留原权限。父映射降权后使其 TLB 项失效。
- **Case 1**　用户触发写缺页时，要求目标位于可写 VMA，且 PTE 有效、用户可读、带 COW 标记并且 W 已清除。物理页仍有多个映射时复制到新页，引用只剩一个时原地恢复写权限。成功后保留原 `epc`，重试原写指令。
- **Case 2**　只读页、空洞和栈保护页上的非法写入交给既有异常退出路径。写缺页分配失败时保留原映射及引用数。fork 中途失败时撤销子映射，已降权的父页可在下次合法写入时恢复写权限。

##### `copy_to_user()`

- **Pre-Condition**　调用方提供目的地址空间、范围和可读的内核源缓冲区。调用时本地中断可能已经关闭。
- **Post-Condition**　先检查整个范围，逐页准备写权限或完成 COW 分离，再通过物理页的内核映射分段写入。即使后续页无法写入，先前页的用户数据仍保持原值。
- **Requirements**　保存并恢复调用方的中断状态。检查、分离和实际写入在单 hart 的同一临界区内完成。

##### 验收

运行 `fork_isolation`、`cow_multi`、`cow_wait` 和 `cow_readonly`。用探针验证父子共享及首次写入分离、父页降权后的 TLB 行为、独占页恢复、跨页写回和分配失败回滚。检查退出与 exec 后的引用和资源回收。 [A 组探针](records/task-a/probe.sh)

### A 组协作与验证记录

`copy_to_user` 首次使用未定义的 `MIN` 宏，编译后改成显式计算页内长度。A1 测试调整活动页表和 SUM 后通过探针。A2 用未激活的 mm 检查跨页写回，另测 PTE 降权、TLB、引用数和失败回滚。整机测试接通前存在 C2 处理器未声明的编译错误，最终验收按不同版本记录。 [任务 A 实测](task-a.md#验证结果) · [原始测试输出](records/task-a/results.txt)

<a id="prompts-b"></a>

## B · 王子楸（2412712）

以下两节来自 B 组个人文档中的可复用提示词。B1 实施时整理稿全文见本文附录。

<a id="prompt-b1"></a>

### B1 首个用户程序与子进程回收

#### [PROMPT]

##### 任务

请完成 Lab5 模块二，让 `init_main()` 创建的 `user_main()` 能从内核线程切换为用户进程，装载镜像内嵌的 ELF，从入口执行。实现父进程等待退出的直接子进程，并取得退出码和回收资源。

##### 操作要求

在 `lab5_ziqiu_b1b2` 的 `code/kern/process/proc.c` 补齐 B1，实现时保留课程标记并填写学号 `2412712`。沿用已有 PCB 初始化与内核线程入口，和 A 的 `do_fork()`、C 的 `sys_wait()` 与 `do_exit()` 按现有接口对接。

##### 输出要求

交付可运行的装载与回收代码。用 `hello` 验证首次进入用户态，用 `testbss` 验证 BSS 清零，用 `exit` 验证退出码、重复等待和回收。若 A/C 尚未具备，在记录中注明对应的测试依赖和实际验证范围。

#### [RELY]

- 启动链路是 `init_main → user_main → kernel_execve → do_execve → load_icode`。加载成功后复用 `forkrets → __trapret → sret`。
- `elf.h` 给出 ELF 头、`PT_LOAD` 和段权限。`KERNEL_EXECVE` 选择默认内嵌程序，`KERNEL_EXECVE2` 接收 `make build-<program>` 提供的镜像符号。
- 父子链和 PID 哈希用于定位直接子进程。`PROC_ZOMBIE`、`WT_CHILD`、`PF_EXITING` 与退出路径配合，`copy_to_user()` 用于写回退出码。

#### [GUARANTEE]

```c
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);
```

#### [SPECIFICATION]

##### 首次进入用户态与映像替换

- **Pre-Condition**　内核线程能正常启动。其初始栈指针应让函数栈在预留的陷阱帧以下增长，使 `kernel_execve()` 可以填写内核栈顶的帧。
- **Post-Condition**　校验 ELF 头、程序头表和段范围，按 `PT_LOAD` 的权限映射并复制数据，清零文件内容未覆盖的内存。建立带未映射保护页的用户栈，将入口和用户栈顶写入陷阱帧，切换页表后用 `sret` 进入 U 态。
- **Case**　已有用户映像时，在释放旧地址空间前先将程序名和用户提供的 ELF 拷入内核。有效映像替换成功后保留 PID。参数检查失败时返回错误，开始加载后失败时清理已分配资源并走退出路径。

##### `do_wait()`

- **Pre-Condition**　`pid == 0` 表示等待任意直接子进程，正 PID 表示等待指定的直接子进程。退出码指针允许为 `NULL`。
- **Post-Condition**　子进程退出后，先按需写回退出码，再解除 PID 哈希和父子链，释放内核栈与 PCB。写回失败时保留僵尸进程，允许重试。没有匹配的直接子进程以及负 PID 返回 `-E_BAD_PROC`。
- **Requirements**　在同一中断保护范围内检查子进程状态并转入 `WT_CHILD`，恢复执行后重新检查状态和 `PF_EXITING`。

<a id="prompt-b2"></a>

### B2 用户程序何时被预加载

#### [PROMPT]

##### 任务

请完成 Lab5 Challenge 2。以 `hello` 为例，解释完整 ELF 何时随内核镜像进入物理内存，以及可加载段何时被复制到用户地址空间。

##### 操作要求

从 `Makefile`、启动加载参数和 B1 装载链路取证，分析同一次构建生成的文件和符号。用本次构建实际得到的地址。

##### 输出要求

交付一份简明的预加载说明，包含构建和运行观察。说明教学内核采用内嵌 ELF 的原因，以及它与通过文件系统加载程序的区别。

#### [RELY]

- 构建时按 `tools/user.ld` 将 `hello` 链接为 `obj/__user_hello.out`。内核链接使用 `--format=binary` 将它嵌入，随后从 `bin/kernel` 生成 `bin/ucore.img`。
- QEMU loader 将镜像装入物理内存。B1 的 `load_icode()` 从镜像中的 ELF 读取 `PT_LOAD` 段。

#### [GUARANTEE]

给出从独立用户 ELF、内嵌镜像到首次 U 态指令的证据链。记录内嵌 ELF 的镜像偏移、物理地址，以及用户 ELF 的虚拟入口。

#### [SPECIFICATION]

- **Case 1**　用 `nm` 查找 `_binary_obj___user_hello_out_start` 和 `_binary_obj___user_hello_out_size`，核对镜像偏移及对应内容。让 QEMU 在复位时暂停，检查对应物理地址处的 ELF 魔数。
- **Case 2**　用 `readelf` 核对用户入口，用 GDB 对照 `sret` 前的 `sepc` 及进入 U 态后的 PC。指出 `load_icode()` 何时解析并映射程序段。

### B 组协作与验证记录

B1 调整内核线程的初始栈以保护预留陷阱帧。联调时发现 SLOB 会把扩充的三张堆页留作后续分配，因此内存验收同时比较物理空闲页加堆页和当前堆占用量。B2 以同一份 `hello` ELF 比对镜像字节、复位时物理内存和用户入口。 [B1 联调记录](records/b1-change-log.md) · [B2 实测](challenge2.md)

<a id="prompts-c"></a>

## C · 向宇航（2413318）

<a id="prompt-c1"></a>

### C1 历史回填与 S/U 态异常返回

可复用提示词，依据 C1 的回填提交、历史实验提示词和实测整理。Lab5 仓库未保留这一阶段的逐轮对话。 [C1 回填与复现记录](c1-reproduction.md)

#### [PROMPT]

**任务**

在 Lab5 模板的 `lab2`、`lab3`、`lab4` 标记处复用此前实验的规格和实现，恢复物理页管理、陷阱入口、Sv39 映射、内核线程和调度。扩展异常恢复路径，使当前框架能从 `sret` 返回 U 态和 S 态。

**操作要求**

以模板 `8f371b7` 为基线，识别九处历史标记。按 Lab5 的头文件、直接映射范围、父子链和帧布局适配旧实现。保留课程注释。先交付可独立验证的 C1 回填版本，再记录与 A、B、C2 的交接点。

**输出要求**

交付回填位置与来源提交对照、干净构建和启动结果、S/U 态陷阱往返探针，以及交接版本的实际依赖和编译结果。

#### [RELY]

- Lab2 `ba88bea` 提供 First-Fit 和物理页初始化。Lab3 `007a2b9` 提供中断、时钟、陷阱入口与历史上下文恢复。Lab4 `ea846f5` 提供页表、内核线程和调度。
- `trapentry.S` 的陷阱帧通过 `sp` 传给 `trap`，帧中的 SPP 描述返回目标。U 态运行时 `sscratch` 保存内核栈顶，S 态内核上下文使用 `sscratch=0`。
- 旧提示词可通过以下命令读取。Lab4 的三个文件分别覆盖页表、进程创建和调度。

```bash
git show ba88bea:report/prompt.md
git show 007a2b9:report/prompt.md
git ls-tree -r --name-only ea846f5 -- report/prompts
git show ea846f5:report/prompts/prompt_wj.md
git show ea846f5:report/prompts/prompt_yh.md
git show ea846f5:report/prompts/prompt_zq_c1.md
```

#### [GUARANTEE]

完成物理页和空闲链表初始化、陷阱分派与恢复、Sv39 页表建立与回收、idle/init 创建、`switch_to` 和轮转调度的回填。初始内核通过分配器和页表自检，两个特权级均恢复相应的栈和执行地址。

#### [SPECIFICATION]

- **Case 1**　按设备树和 Lab5 的直接映射边界初始化可用页。页表回收只释放已无有效映射的目录，验证相邻区域仍可查到原映射及回收后的空闲页数。
- **Case 2**　从 S 态陷入时使用原内核栈。返回前保持 `sscratch=0` 并恢复原 SP。对 16 位断点与 32 位非法指令按其实际宽度推进 `epc`。
- **Case 3**　从 U 态陷入时切换到内核栈，将用户 SP 存入陷阱帧。准备返回 U 态时把内核栈顶写入 `sscratch`、恢复用户 SP；在设置现场期间关闭 SIE，由 `sret` 按 SPIE 恢复中断状态。用首次返回 U 态及定时器触发的往返覆盖该路径。
- **验收**　在隔离副本做干净构建和 QEMU 启动。记录三个 GDB 探针结果，交接版若受待接入的 syscall 处理器阻塞，写明具体报错与验证范围。

#### 协作与验证记录

回填前构建报告 `free_list` 和 `nr_free` 未声明。恢复三轮依赖后，回收探针发现 `exit_range` 会影响相邻映射，最终补上上级目录检查。独立验证版本 `e34c7a6` 的 S/U 态探针连跑三次均通过。交接版本 `4f33b31` 已接入分发表，完整构建需等待 C2 实现九个处理器。 [C1 实测与提交](c1-reproduction.md)

以下 C2、C3 两节来自 C 组个人文档中的可复用提示词。对应实施时整理稿和实际协作摘要全文收于本文附录。

<a id="prompt-c2"></a>

### C2 系统调用与进程控制

#### [PROMPT]

##### 任务

请完成 Lab5 模块一和模块四。让用户程序通过 `ecall` 调用内核服务，并能正常退出、主动让出 CPU、终止其他进程以及等待子进程回收。

##### 操作要求

在 `work/lab5/yuhang/c2-c3` 上接通 `trap.c`、内核系统调用分发和用户库，在 `proc.c` 补齐退出、让出与终止。保留课程标记，填入学号 `2413318`。沿用 A 的 fork/COW 和 B 的 exec/wait 接口。

##### 输出要求

交付 C2 单独提交，写明寄存器约定、进程状态转换和实际测试结果。覆盖非法调用号、用户指针、退出码、忙等进程和睡眠中的等待者。

#### [RELY]

- `unistd.h` 提供调用号。用户库按 RV64 约定使用 `a0` 传调用号、`a1` 至 `a5` 传参数，从 `a0` 取返回值。
- `trap()` 在分发期间把帧挂到 `current->tf`，`__trapret` 用更新后的帧恢复寄存器。A 用传入的帧构造子进程，B 的 `do_execve()` 设置新映像入口。
- `do_exit()` 与 `do_wait()` 通过僵尸状态、退出码和 `WT_CHILD` 协作；`PF_EXITING` 用于标记待终止的进程。

#### [GUARANTEE]

```c
void exception_handler(struct trapframe *tf);
void syscall(void);
int do_exit(int error_code);
int do_yield(void);
int do_kill(int pid);
```

接通 C2 阶段的九个调用 `exit`、`fork`、`wait`、`exec`、`yield`、`kill`、`getpid`、`putc` 和 `pgdir`。用户库用定长、显式的寄存器操作数保存 RV64 参数和返回值。提供接收内存中 ELF 的 `exec(name, binary, size)`。

#### [SPECIFICATION]

##### 分发与返回

- **Pre-Condition**　用户态 `ecall` 已保存现场，`current->tf` 是本次陷入的帧。
- **Post-Condition**　分发前将 `epc` 前进 4 字节，用原始寄存器宽度检查调用号范围和空表项。无效调用返回 `-E_INVAL`，有效调用的返回值写入帧中的 `a0`。
- **Case 1**　fork 的父子从 `ecall` 下一条指令继续。exec 成功后从新 ELF 的入口执行。页表查看按实际 PTE 输出用户映射和权限。
- **Case 2**　保留 A 的 COW 写缺页分支。成功解析时重试原指令，无法恢复的用户异常走进程退出路径。

##### 退出、让出与终止

- **Post-Condition**　退出时切回内核页表并按 `mm` 引用计数释放用户地址空间，发布退出码和僵尸状态，唤醒等待的父进程并将子进程交给 `initproc`。退出者的内核栈与 PCB 交由等待者释放。
- **Case 1**　`yield` 设置 `need_resched`，用户态时钟中断也请求调度，使忙等进程可以让出 CPU。
- **Case 2**　`kill` 设置 `PF_EXITING`，唤醒处于可中断等待的目标。目标在等待、首次调度或返回用户态的检查点以 `-E_KILLED` 退出。

<a id="prompt-c3"></a>

### C3 集成验证与双 GDB

#### [PROMPT]

##### 任务

请在 A、B 和 C2 接通后完成普通 fork 与默认 COW 的联调。在同一次 `hello` 的首个 `putc('H')` 调用中，同时追踪 ucore 客体和 QEMU 宿主，解释一次系统调用如何陷入、被分发并返回。

##### 操作要求

使用带符号的 QEMU 4.1.1 和 RISC-V GDB。用本次构建的 `bin/kernel` 和 `hello` ELF 定位断点，宿主端按本次调用的 PC 筛选。客体先单步执行 `ecall`，进入 S 态后再设置内核断点。

##### 输出要求

交付可复现的评分、扩展用例和双 GDB 记录。保存命令、停点、寄存器和串口输出。用 QEMU 源码区分 TCG 翻译、生成代码的执行和特权级恢复，并联系 Lab2 的软件 TLB 调试。

#### [RELY]

- 用 `make build-hello` 生成客体镜像，使用内核符号和 `obj/__user_hello.out` 定位 `sys_putc`、`__alltraps`、`syscall` 和 `sret`。
- QEMU 的 `generate_exception`、`helper_raise_exception`、`riscv_cpu_do_interrupt`、`trans_sret` 和 `helper_sret` 可分别观察翻译、执行、异常委托和返回。
- `make grade` 使用原有测试。评分入口传入 `DEFS=-DDEBUG_GRADE`，让首次内核构建启用原有评分计时结束点。普通复制构建再加 `-DLAB5_COW=0`。

#### [GUARANTEE]

两种 fork 模式各交付一次课程评分和必要的扩展用例记录。双 GDB 记录须对应同一次 `SYS_putc` 调用，覆盖 U → S → U 的关键状态。

#### [SPECIFICATION]

- **Case 1**　对两种模式分别做干净构建，运行课程评分和适用的扩展用例。检查 `fork_isolation`、`forktree`、`waitkill`，并在 COW 模式运行 `cow_multi`、`cow_wait` 和 `cow_readonly`，核对退出后的内存检查。
- **Case 2**　在用户 `ecall` 记录 `a0`、`a1`、PC 和用户栈。在宿主区分异常操作生成、helper 执行以及按 `medeleg` 进入 S 态的步骤，在客体核对 `scause`、`sepc`、SPP 和内核栈切换。
- **Case 3**　在内核分发处核对陷阱帧的 `epc` 已前进 4 字节。返回时对照宿主 `helper_sret` 的特权级变化和客体 `sret` 前后的 PC、SP、`a0`，最后让 `hello` 完成回收。

<a id="prompt-closeout"></a>

## 最终收尾 · 2026-12-06

### 原始指令与协作记录

用户先要求对照 `requirement.md` 检查整个实验，并交付完整的运行测试和 GDB 调试说明。基线在普通 fork 和 COW 模式各出现一次 `123/130` 后，用户明确保留原课程评分。

> 不允许你通过修改 make grade的逻辑来解决问题，因为这是一个课程实验，，请你看看怎么通过优化现有代码逻辑来解决你所说到的123/130的问题。

协作时先比对两轮失败的 `.exit.log`。两次都能看到 `waitpid`、`exit pass.` 和内存回收，缺失行被子进程的输出插断。随后检查用户 `cprintf` 的逐字符系统调用，确认抢占可以发生在一行内部。讨论接入方式时，用户选择新增独立的批量控制台系统调用，保留 `SYS_putc` 的语义。

按确认后的方案，Codex 增加有界的批量写入、用户输出缓冲和逐页的用户读取检查。用原评分验证普通 fork 和 COW 各连续两轮，再跟踪 `hello` 首次批量输出的 U → S → U 往返。复现时从当前 ELF 推导地址。GDB 在宿主侧用 `generate_exception` 捕捉被内联的 `trans_ecall` 路径，在客体侧进入 S 态后才布置内核断点。

[最终运行与调试命令](lab5-reproduction.md) · [实测结果](records/closeout-results.txt)

以下为 C 组个人文档中的收尾可复用提示词。

### 收尾 原评分复测与控制台输出

#### [PROMPT]

##### 任务

请定位普通 fork 和默认 COW 都曾出现的 `123/130`。先对照失败轮次的 `.exit.log`，核实 `waitpid`、`exit pass.` 和内存检查，再检查父进程的一行输出为什么会被子进程插断。修复代码后交付完整的运行、评分和 GDB 复现步骤。

##### 操作要求

保留课程 `make grade`、评分脚本和用例断言。沿用户 `cprintf()` 的逐字符输出追踪抢占点，增加独立的批量控制台调用。保留 `SYS_putc` 的单字符语义。

##### 输出要求

保存修复前的失败日志、修复后的四轮评分及扩展测试结果。补充单 GDB 和双 GDB 的命令，使用收尾版本的 `hello` 首次批量输出作为调试样本，从本次 ELF 提取地址。

#### [RELY]

- 用户库的 `vprintfmt()` 经字符回调产生输出。单 hart 进入系统调用后 S 态中断关闭，有界写入可在一次调用内完成。
- `user_mem_check()` 检查用户虚拟地址范围和 VMA 权限，实际可读性还需通过各页的 PTE 确认。
- C3 已有 `ecall`、分发和 `sret` 的观察路径。收尾时沿用该路径，断点以新构建的用户库为准。

#### [GUARANTEE]

在现有分发表中新增 `SYS_console_write`（29），批量上限 `CONSOLE_WRITE_MAX` 为 256 字节，并接通用户库。用原评分在两种 fork 模式下各连续两轮达到 `130/130`，完成扩展用例和批量输出的 GDB 复测。

```c
int sys_console_write(const char *buffer, size_t len); /* 用户库 */
bool copy_from_user(struct mm_struct *mm, void *dst, const void *src,
                    size_t len, bool writable);
```

#### [SPECIFICATION]

- **Case 1**　先检查失败输出是否由逐字符 `SYS_putc` 间的进程切换造成。在用户库缓冲格式化结果，遇到换行、缓冲区填满或格式化结束时提交，保留长行分批与写入结果反馈。
- **Case 2**　零长度调用返回 0。长度超限、用户缓冲区不可读或缺少用户地址空间时返回 `-E_INVAL`。先确认整个源范围及各页 PTE 的有效、用户、可读位，再把数据复制到内核缓冲并输出。`do_execve()` 也沿用这个逐页检查来读取用户传入的 ELF。
- **Case 3**　用原评分复测，并检查单字符输出、批量输出、长行分批、跨不可读页和正常 exec。用单 GDB 和双 GDB 分别跟踪首次 `SYS_console_write`，核对调用号、缓冲区、长度、`epc` 前进和返回的字节数。

<a id="historical-prompts"></a>

## 附录 · 实施时整理稿

以下两份来自对应任务分支的 Git 提交快照。移入本页时调整了标题层级和相对链接。

<a id="historical-b1"></a>

### B1 实施时整理稿

来源为 `9477263:report/prompt/prompt_ziqiu.md`。

#### [PROMPT]

**任务**

在当前 Lab5 工作分支实现 B1「创建和加载第一个用户进程，以及等待回收子进程」。以 `report/requirement.md` 的「功能模块二」和「第一次进入用户态」为规格依据，以 `report/division.md` 为协作范围。目标是让 `init_main` 创建的 `user_main` 从内核线程转换为用户进程，从 ELF 入口开始执行，并由父进程等待和回收。

**操作要求**

直接修改 `code/kern/process/proc.c` 中 B1 对应的位置，复用 C1 已有的进程初始化、内核线程和异常返回代码。保留课程注释和模块标记，将 B1 位置的 `YOUR CODE` 替换为 `<学号>`。A 负责 fork 和 COW，C 负责系统调用分发、`sys_wait` 和 `do_exit`，按现有接口与它们对接。若当前分支尚缺联调依赖，说明具体缺项和受影响的验证。

**输出要求**

完成实际文件修改后，汇报关键改动、执行过的验证命令和实际结果。记录遇到的错误、定位依据和修正过程，供实验报告使用。

#### [RELY]

- `proc.c`、`proc.h` 和 `entry.S` 定义进程结构、父子链、PID 哈希、内核线程入口及 `forkrets`。当前 `alloc_proc` 和 `kernel_thread` 已有 C1 基线，先核对其行为，再补充必要的 Lab5 适配。
- `trapentry.S` 已提供 `forkrets → __trapret → sret` 路径。核对陷阱帧在内核栈顶的布局、`sstatus` 和 `sscratch` 的约定。
- `elf.h` 定义 `elfhdr`、`proghdr`、`ELF_PT_LOAD` 和段权限。`vmm.*`、`pmm.*`、`memlayout.h` 提供 VMA、页表、物理页、用户地址范围和用户内存访问检查。以仓库中的函数签名及地址类型为准。
- `proc.c` 中的 `KERNEL_EXECVE`、`KERNEL_EXECVE2` 和 `code/Makefile` 的 `build-%` 规则约定了内嵌程序的选择方式。核对 `TEST`、`TESTSTART`、`TESTSIZE` 以及评分脚本依赖的输出。
- `do_wait` 与 C 的 `do_exit` 按 `PROC_ZOMBIE`、`exit_code`、`WT_CHILD`、`PF_EXITING` 和父子链协作。参考 `code/tools/test_lab5.c`、`code/tools/grade.sh` 和 `code/user/exit.c` 确认外部行为。

#### [GUARANTEE]

完成或核对以下接口，保持已有函数签名和调用约定：

```c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);
```

#### [SPECIFICATION]

##### alloc_proc / kernel_thread

- 核对新 PCB 的初态、无效 PID、默认内核页表、链表节点、`mm`、等待状态和父子关系字段。
- 按 `kernel_thread_entry` 的寄存器约定传入函数和参数。保留内核线程从 S 态入口启动、通过 `do_fork` 创建的行为。用户程序的 U 态执行上下文由加载路径建立。

##### init_main / user_main

- `init_main` 创建 `user_main` 内核线程并处理创建失败。随后循环等待并回收子进程，直至没有可等待的子进程。
- `user_main` 通过现有宏选择镜像内嵌的 ELF。支持默认程序和 `make build-<program>` 指定的程序，保留评分脚本依赖的启动、退出和内存检查输出。内存检查应建立在真实的回收结果上。

##### kernel_execve

- 在当前进程内核栈顶准备可供 `do_execve` 和异常返回路径使用的 `trapframe`。加载成功后，通过已有 `forkrets` 进入 `__trapret`，由 `sret` 从 ELF 入口进入 U 态。
- 检查切换陷阱帧时的中断状态和栈布局，保证用户态下次陷入时能切回正确的内核栈。加载失败时按约定处理错误，避免返回到无效的用户上下文。

##### do_execve

- 按现有约定处理进程名的长度、访问权限和终止符。若需要在销毁旧地址空间后使用调用参数或 ELF 数据，先确认它们在切换后仍然有效。
- 处理 `current->mm == NULL` 的首次加载，以及已有用户地址空间的映像替换。先切换到安全页表，再按引用计数释放旧地址空间。加载成功后更新进程名，保持 `current->mm`、`current->pgdir` 和实际启用的页表一致。
- 区分参数校验失败和旧映像已释放后加载失败。后者按实验约定走退出路径。

##### load_icode

- 检查 ELF 头、程序头表、文件内段范围及用户虚拟地址范围。按 `ELF_PT_LOAD` 建立 VMA 和页映射，处理跨页及非页对齐的段，按段权限映射用户页。复制文件数据并将 `p_memsz` 超出 `p_filesz` 的区域清零。
- 建立用户栈，设置陷阱帧的 `epc` 为 ELF 入口、`sp` 为用户栈顶，并正确设置 `sstatus`，使 `sret` 进入 U 态。用仓库的页表和 TLB 接口完成切换。
- 格式错误或内存分配失败时，按本次已取得的资源回滚页面、页表和 `mm`，避免留下半初始化的进程映像。

##### do_wait

- `pid == 0` 等待任意直接子进程，`pid > 0` 等待指定的直接子进程。负 PID、非子进程或没有可等待子进程时，按实验约定返回 `-E_BAD_PROC`。
- `code_store` 可以为 `NULL`。非空时，按调用者地址空间检查写入权限。写回失败时保留僵尸子进程，允许调用者重试。
- 有匹配子进程但尚未退出时，以 `WT_CHILD` 进入等待。保证检查子进程状态和进入睡眠之间不会丢失唤醒。调度返回后重新检查子进程状态，并按 `PF_EXITING` 约定处理被终止的等待者。
- 找到僵尸子进程后写回退出码，在所需的中断保护下解除 PID 哈希和进程链关系，再释放其内核栈和 PCB。成功返回 `0`，再次等待同一子进程应失败。

##### 验收

1. 使用 `hello` 检查启动链。通过 GDB 对照 ELF 入口和 `sret` 前的 `sepc`、SPP、用户栈指针，或提供等效的用户态执行证据。
2. 使用 `testbss` 检查 ELF 的 BSS 清零，记录与该用例预期相符的输出。
3. A 的普通 fork 和 C 的 `sys_wait`、`do_exit` 可用后，运行现有 `exit` 用例，验证父进程等待后被唤醒、`waitpid` 取得正确退出码、重复等待失败。检查用户进程退出后的资源回收。
4. 使用仓库现有构建和评分入口验证。记录实际通过项和被依赖阻塞的项目。

<a id="historical-c2c3"></a>

### C2/C3 实施时整理稿

来源为 `823ac63:report/prompt/prompt_yuhang.md`。

#### [PROMPT]

**任务**

按 `report/requirement.md` 的模块一、模块四及双 GDB 调试要求完成 `report/division.md` 的 C2 和 C3。目标是让用户程序通过 `ecall` 使用内核服务，从 `sret` 恢复执行，并通过退出、等待和回收完成进程生命周期。

**操作要求**

在 `work/lab5/yuhang/c2-c3` 上补齐代码，保留课程标记，将 C2 对应的 `YOUR CODE` 替换为 `2413318`。复用已合入的程序加载、等待、fork 和 COW 实现。完成普通 fork 与 COW 的集成验证，分开提交 C2 实现与 C3 记录，交付本地 commit。

**输出要求**

提交实现、可复现的测试命令、双 GDB 实测记录和 C2/C3 报告。记录实际遇到的错误、定位依据、修改和复测结果，供总报告引用。

#### [RELY]

- `code/libs/unistd.h`、`code/user/libs/syscall.c` 和 `trapframe` 定义系统调用号及寄存器约定。`trap` 暂时将当前陷阱帧挂到 `current->tf`，`RESTORE_ALL` 使用该帧恢复现场。
- A 的 `do_fork` 使用传入的用户栈和陷阱帧建立子进程，使子进程返回 `0`。`LAB5_COW=0` 可验证普通复制路径，默认开启 COW。
- B 的 `do_execve`、`do_wait` 负责校验用户指针、替换映像和回收僵尸进程。`copy_to_user` 负责 COW 页的写回。退出通过 `PROC_ZOMBIE`、`WT_CHILD`、`PF_EXITING` 和父子链与等待协作。
- `code/tools/grade.sh` 与 `code/tools/test_lab5.c` 定义必做验收。`code/user/` 中的 fork 和 COW 用例用于验证完整的启动、陷入、返回与回收。
- 客体 GDB 需要同时加载 `bin/kernel` 和所选程序的用户 ELF 符号。宿主 GDB 使用本机带调试信息的 QEMU 4.1.1。

#### [GUARANTEE]

- 完成 `exception_handler`、`syscall`、九个内核 `sys_*` 处理函数及 `do_exit`、`do_yield`、`do_kill`，沿用现有内核接口。
- 用户库按 `a0` 传调用号、`a1` 至 `a5` 传参数，并从 `a0` 取返回值。提供 `exec(name, binary, size)` 入口，使用内存中的 ELF 映像。
- 在一次 `hello` 的 `putc` 调用中，串联客体的 `ecall`、陷阱帧和 `sret`，以及宿主的 TCG 翻译、异常委托和特权级恢复。

#### [SPECIFICATION]

##### C2 · 系统调用与进程控制

1. 用户 `ecall` 先推进 `epc` 四字节，再分发。以寄存器原始宽度校验调用号和空表项，非法调用返回 `-E_INVAL`。fork 使用已推进的 `epc`，exec 的新入口由加载路径设置。
2. 直接转接已有的 fork、wait 和 exec 语义。用户库使用显式寄存器传参和 RV64 返回值，页表查看输出当前进程的用户映射与权限。
3. 退出时先切换到内核页表并按引用计数释放用户地址空间，再发布退出码和僵尸状态、唤醒等待者并将子进程交给 `initproc`。父进程通过 `wait` 回收退出者的内核栈和 PCB。
4. `yield` 请求调度。`kill` 标记目标退出并唤醒可中断的等待者。检查用户态返回、首次调度和时钟抢占路径，验证正在忙等和正在等待的进程都能结束。
5. 用户异常在无法恢复时退出。能够解析的 COW 写缺页保留原 `epc` 并重试原指令。

##### C3 · 双 GDB 与验收

1. 分别用普通 fork 和默认 COW 构建运行 `make grade`，再运行 fork 和 COW 扩展用例。验证非法调用号、用户指针、退出码、重复等待、只读页和内存回收。
2. 定位 `hello` 中第一次 `putc` 的 `ecall`，记录参数、陷入原因、`epc` 推进及 `sret` 后的地址和返回值。用 QEMU 断点按本次调用的 PC 筛选宿主端记录。
3. 查阅 QEMU 4.1.1 对应源码，说明 `ecall`、`sret` 的 TCG 翻译与执行过程，并联系 Lab2 的软件 TLB 调试。记录实测断点、寄存器、启动和评分输出，以及 AI 协作排查过程。

#### 实际协作记录

- 用户要求根据实验要求和分工完成 C2/C3，沿用个人任务分支和已有 Prompt 模板。核对分支后，用户确认交付范围为本地提交。
- 干净构建在分发表处报 `sys_exit` 等九个处理函数未声明。对照内核入口和用户封装时，发现原封装每次读取五个变参，还用 `sd` 写入 `int` 类型的返回槽。实现时改为显式寄存器操作数，并补做调用号边界和 exec 实测。
- 首轮 `badsegment` 的断言已通过，评分却耗时 `90.9s`。Codex 对照串口的连续 `100 ticks`、`interrupt_handler` 反汇编及评分脚本的初次构建，定位到计时退出宏未进入陷阱目标文件。在评分入口传入 `-DDEBUG_GRADE` 后，两轮均得到 `130/130`。
- GDB 在 U 态设置内核断点时报告 `Cannot access memory`。一次提前布置也在 GDB 尝试从 U 态重插内核断点时失败。参照 C1 的调试记录，改用 `si` 穿过 `ecall`，等客体进入 S 态再设置内核断点。宿主端对内联 `riscv_cpu_set_mode` 的条件读取遇到 `value has been optimized out`，改用 `riscv_cpu_do_interrupt` 的入口状态和客体读出的陷阱 CSR 相互印证。完整数据见 [C2/C3 验收记录](c2-c3.md)。
