# Lab5 C2/C3 与收尾提示词

负责人：向宇航（2413318）。以下为根据 Lab5 实现整理的模拟提示词。

## C2 系统调用与进程控制

### [PROMPT]

#### 任务

请完成 Lab5 模块一和模块四。让用户程序通过 `ecall` 调用内核服务，并能正常退出、主动让出 CPU、终止其他进程以及等待子进程回收。

#### 操作要求

在 `work/lab5/yuhang/c2-c3` 上接通 `trap.c`、内核系统调用分发和用户库，在 `proc.c` 补齐退出、让出与终止。保留课程标记，填入学号 `2413318`。沿用 A 的 fork/COW 和 B 的 exec/wait 接口。

#### 输出要求

交付 C2 单独提交，写明寄存器约定、进程状态转换和实际测试结果。覆盖非法调用号、用户指针、退出码、忙等进程和睡眠中的等待者。

### [RELY]

- `unistd.h` 提供调用号。用户库按 RV64 约定使用 `a0` 传调用号、`a1` 至 `a5` 传参数，从 `a0` 取返回值。
- `trap()` 在分发期间把帧挂到 `current->tf`，`__trapret` 用更新后的帧恢复寄存器。A 用传入的帧构造子进程，B 的 `do_execve()` 设置新映像入口。
- `do_exit()` 与 `do_wait()` 通过僵尸状态、退出码和 `WT_CHILD` 协作；`PF_EXITING` 用于标记待终止的进程。

### [GUARANTEE]

```c
void exception_handler(struct trapframe *tf);
void syscall(void);
int do_exit(int error_code);
int do_yield(void);
int do_kill(int pid);
```

接通 C2 阶段的九个调用 `exit`、`fork`、`wait`、`exec`、`yield`、`kill`、`getpid`、`putc` 和 `pgdir`。用户库用定长、显式的寄存器操作数保存 RV64 参数和返回值。提供接收内存中 ELF 的 `exec(name, binary, size)`。

### [SPECIFICATION]

#### 分发与返回

- **Pre-Condition**　用户态 `ecall` 已保存现场，`current->tf` 是本次陷入的帧。
- **Post-Condition**　分发前将 `epc` 前进 4 字节，用原始寄存器宽度检查调用号范围和空表项。无效调用返回 `-E_INVAL`，有效调用的返回值写入帧中的 `a0`。
- **Case 1**　fork 的父子从 `ecall` 下一条指令继续。exec 成功后从新 ELF 的入口执行。页表查看按实际 PTE 输出用户映射和权限。
- **Case 2**　保留 A 的 COW 写缺页分支。成功解析时重试原指令，无法恢复的用户异常走进程退出路径。

#### 退出、让出与终止

- **Post-Condition**　退出时切回内核页表并按 `mm` 引用计数释放用户地址空间，发布退出码和僵尸状态，唤醒等待的父进程并将子进程交给 `initproc`。退出者的内核栈与 PCB 交由等待者释放。
- **Case 1**　`yield` 设置 `need_resched`，用户态时钟中断也请求调度，使忙等进程可以让出 CPU。
- **Case 2**　`kill` 设置 `PF_EXITING`，唤醒处于可中断等待的目标。目标在等待、首次调度或返回用户态的检查点以 `-E_KILLED` 退出。

## C3 集成验证与双 GDB

### [PROMPT]

#### 任务

请在 A、B 和 C2 接通后完成普通 fork 与默认 COW 的联调。在同一次 `hello` 的首个 `putc('H')` 调用中，同时追踪 ucore 客体和 QEMU 宿主，解释一次系统调用如何陷入、被分发并返回。

#### 操作要求

使用带符号的 QEMU 4.1.1 和 RISC-V GDB。用本次构建的 `bin/kernel` 和 `hello` ELF 定位断点，宿主端按本次调用的 PC 筛选。客体先单步执行 `ecall`，进入 S 态后再设置内核断点。

#### 输出要求

交付可复现的评分、扩展用例和双 GDB 记录。保存命令、停点、寄存器和串口输出。用 QEMU 源码区分 TCG 翻译、生成代码的执行和特权级恢复，并联系 Lab2 的软件 TLB 调试。

### [RELY]

- 用 `make build-hello` 生成客体镜像，使用内核符号和 `obj/__user_hello.out` 定位 `sys_putc`、`__alltraps`、`syscall` 和 `sret`。
- QEMU 的 `generate_exception`、`helper_raise_exception`、`riscv_cpu_do_interrupt`、`trans_sret` 和 `helper_sret` 可分别观察翻译、执行、异常委托和返回。
- `make grade` 使用原有测试。评分入口传入 `DEFS=-DDEBUG_GRADE`，让首次内核构建启用原有评分计时结束点。普通复制构建再加 `-DLAB5_COW=0`。

### [GUARANTEE]

两种 fork 模式各交付一次课程评分和必要的扩展用例记录。双 GDB 记录须对应同一次 `SYS_putc` 调用，覆盖 U → S → U 的关键状态。

### [SPECIFICATION]

- **Case 1**　对两种模式分别做干净构建，运行课程评分和适用的扩展用例。检查 `fork_isolation`、`forktree`、`waitkill`，并在 COW 模式运行 `cow_multi`、`cow_wait` 和 `cow_readonly`，核对退出后的内存检查。
- **Case 2**　在用户 `ecall` 记录 `a0`、`a1`、PC 和用户栈。在宿主区分异常操作生成、helper 执行以及按 `medeleg` 进入 S 态的步骤，在客体核对 `scause`、`sepc`、SPP 和内核栈切换。
- **Case 3**　在内核分发处核对陷阱帧的 `epc` 已前进 4 字节。返回时对照宿主 `helper_sret` 的特权级变化和客体 `sret` 前后的 PC、SP、`a0`，最后让 `hello` 完成回收。

## 收尾 原评分复测与控制台输出

### [PROMPT]

#### 任务

请定位普通 fork 和默认 COW 都曾出现的 `123/130`。先对照失败轮次的 `.exit.log`，核实 `waitpid`、`exit pass.` 和内存检查，再检查父进程的一行输出为什么会被子进程插断。修复代码后交付完整的运行、评分和 GDB 复现步骤。

#### 操作要求

保留课程 `make grade`、评分脚本和用例断言。沿用户 `cprintf()` 的逐字符输出追踪抢占点，增加独立的批量控制台调用。保留 `SYS_putc` 的单字符语义。

#### 输出要求

保存修复前的失败日志、修复后的四轮评分及扩展测试结果。补充单 GDB 和双 GDB 的命令，使用收尾版本的 `hello` 首次批量输出作为调试样本，从本次 ELF 提取地址。

### [RELY]

- 用户库的 `vprintfmt()` 经字符回调产生输出。单 hart 进入系统调用后 S 态中断关闭，有界写入可在一次调用内完成。
- `user_mem_check()` 检查用户虚拟地址范围和 VMA 权限，实际可读性还需通过各页的 PTE 确认。
- C3 已有 `ecall`、分发和 `sret` 的观察路径。收尾时沿用该路径，断点以新构建的用户库为准。

### [GUARANTEE]

在现有分发表中新增 `SYS_console_write`（29），批量上限 `CONSOLE_WRITE_MAX` 为 256 字节，并接通用户库。用原评分在两种 fork 模式下各连续两轮达到 `130/130`，完成扩展用例和批量输出的 GDB 复测。

```c
int sys_console_write(const char *buffer, size_t len); /* 用户库 */
bool copy_from_user(struct mm_struct *mm, void *dst, const void *src,
                    size_t len, bool writable);
```

### [SPECIFICATION]

- **Case 1**　先检查失败输出是否由逐字符 `SYS_putc` 间的进程切换造成。在用户库缓冲格式化结果，遇到换行、缓冲区填满或格式化结束时提交，保留长行分批与写入结果反馈。
- **Case 2**　零长度调用返回 0。长度超限、用户缓冲区不可读或缺少用户地址空间时返回 `-E_INVAL`。先确认整个源范围及各页 PTE 的有效、用户、可读位，再把数据复制到内核缓冲并输出。`do_execve()` 也沿用这个逐页检查来读取用户传入的 ELF。
- **Case 3**　用原评分复测，并检查单字符输出、批量输出、长行分批、跨不可读页和正常 exec。用单 GDB 和双 GDB 分别跟踪首次 `SYS_console_write`，核对调用号、缓冲区、长度、`epc` 前进和返回的字节数。
