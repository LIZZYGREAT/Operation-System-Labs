# Lab5 提示词与 AI 协作记录

这里汇总仓库已保存的 A、B、C 提示词与最终收尾对话。任务 A 保留原始请求，B1 与 C2/C3 保留实施时整理的结构化提示词。历史记录中的分支、旧依赖和未联调状态反映当时的环境。

C1 的历史回填来源、失败输出和适配过程见 [C1 复现记录](c1-reproduction.md)。Lab2、Lab3、Lab4 的提示词记录可通过 `git ls-tree -r --name-only lab2 -- report` 等命令查找对应分支中的 `report/`，再用 `git show <分支>:<文件>` 读取。Lab5 仓库未保存 C1 单独的逐轮对话。

## 任务 A · 甘文杰

实施方案见 [lab5-task-A-plan.md 的原文快照](records/task-a/spec.md)。

### 原始请求

> 我拉取了远端最新的lab5分支，你帮我进行在本地基于该分支创建work/lab5/wenjie,然后'/home/lenovo/projects/os-lab/workspace/docs/lab5/lab5-task-A-plan.md' 按照该文档进行实现所有与A相关的内容，如果有的部分与其他当前未完成的内容有依赖，那么你就假设已经完成对应的部分，以尽量更好和其他任务衔接的方式完成代码。然后完成的代码的地方进行批注//2412700。此外，禁止改动我队友的代码。每完成一部分及时进行commit。  如果你有不了解的或者不清晰的地方，查看和阅读docs/lab5下的文档，不要猜测和乱写。

### 仓库位置补充

> 仓库在workspace/Operations-System-Labs/下，主要是code目录下的代码。

实际目录名是 `Operation-System-Labs`。继续实施时已有 A1 的两个本地提交，保留用于对照。

[来源](prompt/prompt_wenjie.md)

## 任务 B1 · 王子楸

[PROMPT]

**任务**

在当前 Lab5 工作分支实现 B1「创建和加载第一个用户进程，以及等待回收子进程」。以 `report/requirement.md` 的「功能模块二」和「第一次进入用户态」为规格依据，以 `report/division.md` 为协作范围。目标是让 `init_main` 创建的 `user_main` 从内核线程转换为用户进程，从 ELF 入口开始执行，并由父进程等待和回收。

**操作要求**

直接修改 `code/kern/process/proc.c` 中 B1 对应的位置，复用 C1 已有的进程初始化、内核线程和异常返回代码。保留课程注释和模块标记，将 B1 位置的 `YOUR CODE` 替换为 `<学号>`。A 负责 fork 和 COW，C 负责系统调用分发、`sys_wait` 和 `do_exit`，按现有接口与它们对接。若当前分支尚缺联调依赖，说明具体缺项和受影响的验证。

**输出要求**

完成实际文件修改后，汇报关键改动、执行过的验证命令和实际结果。记录遇到的错误、定位依据和修正过程，供实验报告使用。

[RELY]

- `proc.c`、`proc.h` 和 `entry.S` 定义进程结构、父子链、PID 哈希、内核线程入口及 `forkrets`。当前 `alloc_proc` 和 `kernel_thread` 已有 C1 基线，先核对其行为，再补充必要的 Lab5 适配。
- `trapentry.S` 已提供 `forkrets → __trapret → sret` 路径。核对陷阱帧在内核栈顶的布局、`sstatus` 和 `sscratch` 的约定。
- `elf.h` 定义 `elfhdr`、`proghdr`、`ELF_PT_LOAD` 和段权限。`vmm.*`、`pmm.*`、`memlayout.h` 提供 VMA、页表、物理页、用户地址范围和用户内存访问检查。以仓库中的函数签名及地址类型为准。
- `proc.c` 中的 `KERNEL_EXECVE`、`KERNEL_EXECVE2` 和 `code/Makefile` 的 `build-%` 规则约定了内嵌程序的选择方式。核对 `TEST`、`TESTSTART`、`TESTSIZE` 以及评分脚本依赖的输出。
- `do_wait` 与 C 的 `do_exit` 按 `PROC_ZOMBIE`、`exit_code`、`WT_CHILD`、`PF_EXITING` 和父子链协作。参考 `code/tools/test_lab5.c`、`code/tools/grade.sh` 和 `code/user/exit.c` 确认外部行为。

[GUARANTEE]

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

[SPECIFICATION]

### alloc_proc / kernel_thread

- 核对新 PCB 的初态、无效 PID、默认内核页表、链表节点、`mm`、等待状态和父子关系字段。
- 按 `kernel_thread_entry` 的寄存器约定传入函数和参数。保留内核线程从 S 态入口启动、通过 `do_fork` 创建的行为。用户程序的 U 态执行上下文由加载路径建立。

### init_main / user_main

- `init_main` 创建 `user_main` 内核线程并处理创建失败。随后循环等待并回收子进程，直至没有可等待的子进程。
- `user_main` 通过现有宏选择镜像内嵌的 ELF。支持默认程序和 `make build-<program>` 指定的程序，保留评分脚本依赖的启动、退出和内存检查输出。内存检查应建立在真实的回收结果上。

### kernel_execve

- 在当前进程内核栈顶准备可供 `do_execve` 和异常返回路径使用的 `trapframe`。加载成功后，通过已有 `forkrets` 进入 `__trapret`，由 `sret` 从 ELF 入口进入 U 态。
- 检查切换陷阱帧时的中断状态和栈布局，保证用户态下次陷入时能切回正确的内核栈。加载失败时按约定处理错误，避免返回到无效的用户上下文。

### do_execve

- 按现有约定处理进程名的长度、访问权限和终止符。若需要在销毁旧地址空间后使用调用参数或 ELF 数据，先确认它们在切换后仍然有效。
- 处理 `current->mm == NULL` 的首次加载，以及已有用户地址空间的映像替换。先切换到安全页表，再按引用计数释放旧地址空间。加载成功后更新进程名，保持 `current->mm`、`current->pgdir` 和实际启用的页表一致。
- 区分参数校验失败和旧映像已释放后加载失败。后者按实验约定走退出路径。

### load_icode

- 检查 ELF 头、程序头表、文件内段范围及用户虚拟地址范围。按 `ELF_PT_LOAD` 建立 VMA 和页映射，处理跨页及非页对齐的段，按段权限映射用户页。复制文件数据并将 `p_memsz` 超出 `p_filesz` 的区域清零。
- 建立用户栈，设置陷阱帧的 `epc` 为 ELF 入口、`sp` 为用户栈顶，并正确设置 `sstatus`，使 `sret` 进入 U 态。用仓库的页表和 TLB 接口完成切换。
- 格式错误或内存分配失败时，按本次已取得的资源回滚页面、页表和 `mm`，避免留下半初始化的进程映像。

### do_wait

- `pid == 0` 等待任意直接子进程，`pid > 0` 等待指定的直接子进程。负 PID、非子进程或没有可等待子进程时，按实验约定返回 `-E_BAD_PROC`。
- `code_store` 可以为 `NULL`。非空时，按调用者地址空间检查写入权限。写回失败时保留僵尸子进程，允许调用者重试。
- 有匹配子进程但尚未退出时，以 `WT_CHILD` 进入等待。保证检查子进程状态和进入睡眠之间不会丢失唤醒。调度返回后重新检查子进程状态，并按 `PF_EXITING` 约定处理被终止的等待者。
- 找到僵尸子进程后写回退出码，在所需的中断保护下解除 PID 哈希和进程链关系，再释放其内核栈和 PCB。成功返回 `0`，再次等待同一子进程应失败。

### 验收

1. 使用 `hello` 检查启动链。通过 GDB 对照 ELF 入口和 `sret` 前的 `sepc`、SPP、用户栈指针，或提供等效的用户态执行证据。
2. 使用 `testbss` 检查 ELF 的 BSS 清零，记录与该用例预期相符的输出。
3. A 的普通 fork 和 C 的 `sys_wait`、`do_exit` 可用后，运行现有 `exit` 用例，验证父进程等待后被唤醒、`waitpid` 取得正确退出码、重复等待失败。检查用户进程退出后的资源回收。
4. 使用仓库现有构建和评分入口验证。记录实际通过项和被依赖阻塞的项目。

[来源](prompt/prompt_ziqiu.md)

## 任务 C2/C3 · 向宇航

由向宇航（2413318）负责。以下提示词根据本次任务和确认后的实施方案整理，用于指导实现和验证。

### [PROMPT]

**任务**

按 `report/requirement.md` 的模块一、模块四及双 GDB 调试要求完成 `report/division.md` 的 C2 和 C3。目标是让用户程序通过 `ecall` 使用内核服务，从 `sret` 恢复执行，并通过退出、等待和回收完成进程生命周期。

**操作要求**

在 `work/lab5/yuhang/c2-c3` 上补齐代码，保留课程标记，将 C2 对应的 `YOUR CODE` 替换为 `2413318`。复用已合入的程序加载、等待、fork 和 COW 实现。完成普通 fork 与 COW 的集成验证，分开提交 C2 实现与 C3 记录，交付本地 commit。

**输出要求**

提交实现、可复现的测试命令、双 GDB 实测记录和 C2/C3 报告。记录实际遇到的错误、定位依据、修改和复测结果，供总报告引用。

### [RELY]

- `code/libs/unistd.h`、`code/user/libs/syscall.c` 和 `trapframe` 定义系统调用号及寄存器约定。`trap` 暂时将当前陷阱帧挂到 `current->tf`，`RESTORE_ALL` 使用该帧恢复现场。
- A 的 `do_fork` 使用传入的用户栈和陷阱帧建立子进程，使子进程返回 `0`。`LAB5_COW=0` 可验证普通复制路径，默认开启 COW。
- B 的 `do_execve`、`do_wait` 负责校验用户指针、替换映像和回收僵尸进程。`copy_to_user` 负责 COW 页的写回。退出通过 `PROC_ZOMBIE`、`WT_CHILD`、`PF_EXITING` 和父子链与等待协作。
- `code/tools/grade.sh` 与 `code/tools/test_lab5.c` 定义必做验收。`code/user/` 中的 fork 和 COW 用例用于验证完整的启动、陷入、返回与回收。
- 客体 GDB 需要同时加载 `bin/kernel` 和所选程序的用户 ELF 符号。宿主 GDB 使用本机带调试信息的 QEMU 4.1.1。

### [GUARANTEE]

- 完成 `exception_handler`、`syscall`、九个内核 `sys_*` 处理函数及 `do_exit`、`do_yield`、`do_kill`，沿用现有内核接口。
- 用户库按 `a0` 传调用号、`a1` 至 `a5` 传参数，并从 `a0` 取返回值。提供 `exec(name, binary, size)` 入口，使用内存中的 ELF 映像。
- 在一次 `hello` 的 `putc` 调用中，串联客体的 `ecall`、陷阱帧和 `sret`，以及宿主的 TCG 翻译、异常委托和特权级恢复。

### [SPECIFICATION]

#### C2 · 系统调用与进程控制

1. 用户 `ecall` 先推进 `epc` 四字节，再分发。以寄存器原始宽度校验调用号和空表项，非法调用返回 `-E_INVAL`。fork 使用已推进的 `epc`，exec 的新入口由加载路径设置。
2. 直接转接已有的 fork、wait 和 exec 语义。用户库使用显式寄存器传参和 RV64 返回值，页表查看输出当前进程的用户映射与权限。
3. 退出时先切换到内核页表并按引用计数释放用户地址空间，再发布退出码和僵尸状态、唤醒等待者并将子进程交给 `initproc`。父进程通过 `wait` 回收退出者的内核栈和 PCB。
4. `yield` 请求调度。`kill` 标记目标退出并唤醒可中断的等待者。检查用户态返回、首次调度和时钟抢占路径，验证正在忙等和正在等待的进程都能结束。
5. 用户异常在无法恢复时退出。能够解析的 COW 写缺页保留原 `epc` 并重试原指令。

#### C3 · 双 GDB 与验收

1. 分别用普通 fork 和默认 COW 构建运行 `make grade`，再运行 fork 和 COW 扩展用例。验证非法调用号、用户指针、退出码、重复等待、只读页和内存回收。
2. 定位 `hello` 中第一次 `putc` 的 `ecall`，记录参数、陷入原因、`epc` 推进及 `sret` 后的地址和返回值。用 QEMU 断点按本次调用的 PC 筛选宿主端记录。
3. 查阅 QEMU 4.1.1 对应源码，说明 `ecall`、`sret` 的 TCG 翻译与执行过程，并联系 Lab2 的软件 TLB 调试。记录实测断点、寄存器、启动和评分输出，以及 AI 协作排查过程。

### 实际协作记录

- 用户要求根据实验要求和分工完成 C2/C3，沿用个人任务分支和已有 Prompt 模板。核对分支后，用户确认交付范围为本地提交。
- 干净构建在分发表处报 `sys_exit` 等九个处理函数未声明。对照内核入口和用户封装时，发现原封装每次读取五个变参，还用 `sd` 写入 `int` 类型的返回槽。实现时改为显式寄存器操作数，并补做调用号边界和 exec 实测。
- 首轮 `badsegment` 的断言已通过，评分却耗时 `90.9s`。Codex 对照串口的连续 `100 ticks`、`interrupt_handler` 反汇编及评分脚本的初次构建，定位到计时退出宏未进入陷阱目标文件。在评分入口传入 `-DDEBUG_GRADE` 后，两轮均得到 `130/130`。
- GDB 在 U 态设置内核断点时报告 `Cannot access memory`。一次提前布置也在 GDB 尝试从 U 态重插内核断点时失败。参照 C1 的调试记录，改用 `si` 穿过 `ecall`，等客体进入 S 态再设置内核断点。宿主端对内联 `riscv_cpu_set_mode` 的条件读取遇到 `value has been optimized out`，改用 `riscv_cpu_do_interrupt` 的入口状态和客体读出的陷阱 CSR 相互印证。完整数据见 [C2/C3 验收记录](c2-c3.md)。

[来源](prompt/prompt_yuhang.md)

## 最终收尾 · 2026-12-06

用户先要求对照 `requirement.md` 检查整个实验，并交付完整的运行测试和 GDB 调试说明。基线在普通 fork 和 COW 模式各出现一次 `123/130` 后，用户明确保留原课程评分。

> 不允许你通过修改 make grade的逻辑来解决问题，因为这是一个课程实验，，请你看看怎么通过优化现有代码逻辑来解决你所说到的123/130的问题。

协作时先比对两轮失败的 `.exit.log`。两次都能看到 `waitpid`、`exit pass.` 和内存回收，缺失行被子进程的输出插断。随后检查用户 `cprintf` 的逐字符系统调用，确认抢占可以发生在一行内部。讨论接入方式时，用户选择新增独立的批量控制台系统调用，保留 `SYS_putc` 的语义。

按确认后的方案，Codex 增加有界的批量写入、用户输出缓冲和逐页的用户读取检查。用原评分验证普通 fork 和 COW 各连续两轮，再跟踪 `hello` 首次批量输出的 U → S → U 往返。复现时从当前 ELF 推导地址。GDB 在宿主侧用 `generate_exception` 捕捉被内联的 `trans_ecall` 路径，在客体侧进入 S 态后才布置内核断点。

[最终运行与调试命令](lab5-reproduction.md) · [实测结果](records/closeout-results.txt)
