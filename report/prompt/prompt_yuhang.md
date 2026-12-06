# Lab5 C2/C3 实现提示词

由向宇航（2413318）负责。以下提示词根据本次任务和确认后的实施方案整理，用于指导实现和验证。

## [PROMPT]

**任务**

按 `report/requirement.md` 的模块一、模块四及双 GDB 调试要求完成 `report/division.md` 的 C2 和 C3。目标是让用户程序通过 `ecall` 使用内核服务，从 `sret` 恢复执行，并通过退出、等待和回收完成进程生命周期。

**操作要求**

在 `work/lab5/yuhang/c2-c3` 上补齐代码，保留课程标记，将 C2 对应的 `YOUR CODE` 替换为 `2413318`。复用已合入的程序加载、等待、fork 和 COW 实现。完成普通 fork 与 COW 的集成验证，分开提交 C2 实现与 C3 记录，交付本地 commit。

**输出要求**

提交实现、可复现的测试命令、双 GDB 实测记录和 C2/C3 报告。记录实际遇到的错误、定位依据、修改和复测结果，供总报告引用。

## [RELY]

- `code/libs/unistd.h`、`code/user/libs/syscall.c` 和 `trapframe` 定义系统调用号及寄存器约定。`trap` 暂时将当前陷阱帧挂到 `current->tf`，`RESTORE_ALL` 使用该帧恢复现场。
- A 的 `do_fork` 使用传入的用户栈和陷阱帧建立子进程，使子进程返回 `0`。`LAB5_COW=0` 可验证普通复制路径，默认开启 COW。
- B 的 `do_execve`、`do_wait` 负责校验用户指针、替换映像和回收僵尸进程。`copy_to_user` 负责 COW 页的写回。退出通过 `PROC_ZOMBIE`、`WT_CHILD`、`PF_EXITING` 和父子链与等待协作。
- `code/tools/grade.sh` 与 `code/tools/test_lab5.c` 定义必做验收。`code/user/` 中的 fork 和 COW 用例用于验证完整的启动、陷入、返回与回收。
- 客体 GDB 需要同时加载 `bin/kernel` 和所选程序的用户 ELF 符号。宿主 GDB 使用本机带调试信息的 QEMU 4.1.1。

## [GUARANTEE]

- 完成 `exception_handler`、`syscall`、九个内核 `sys_*` 处理函数及 `do_exit`、`do_yield`、`do_kill`，沿用现有内核接口。
- 用户库按 `a0` 传调用号、`a1` 至 `a5` 传参数，并从 `a0` 取返回值。提供 `exec(name, binary, size)` 入口，使用内存中的 ELF 映像。
- 在一次 `hello` 的 `putc` 调用中，串联客体的 `ecall`、陷阱帧和 `sret`，以及宿主的 TCG 翻译、异常委托和特权级恢复。

## [SPECIFICATION]

### C2 · 系统调用与进程控制

1. 用户 `ecall` 先推进 `epc` 四字节，再分发。以寄存器原始宽度校验调用号和空表项，非法调用返回 `-E_INVAL`。fork 使用已推进的 `epc`，exec 的新入口由加载路径设置。
2. 直接转接已有的 fork、wait 和 exec 语义。用户库使用显式寄存器传参和 RV64 返回值，页表查看输出当前进程的用户映射与权限。
3. 退出时先切换到内核页表并按引用计数释放用户地址空间，再发布退出码和僵尸状态、唤醒等待者并将子进程交给 `initproc`。父进程通过 `wait` 回收退出者的内核栈和 PCB。
4. `yield` 请求调度。`kill` 标记目标退出并唤醒可中断的等待者。检查用户态返回、首次调度和时钟抢占路径，验证正在忙等和正在等待的进程都能结束。
5. 用户异常在无法恢复时退出。能够解析的 COW 写缺页保留原 `epc` 并重试原指令。

### C3 · 双 GDB 与验收

1. 分别用普通 fork 和默认 COW 构建运行 `make grade`，再运行 fork 和 COW 扩展用例。验证非法调用号、用户指针、退出码、重复等待、只读页和内存回收。
2. 定位 `hello` 中第一次 `putc` 的 `ecall`，记录参数、陷入原因、`epc` 推进及 `sret` 后的地址和返回值。用 QEMU 断点按本次调用的 PC 筛选宿主端记录。
3. 查阅 QEMU 4.1.1 对应源码，说明 `ecall`、`sret` 的 TCG 翻译与执行过程，并联系 Lab2 的软件 TLB 调试。记录实测断点、寄存器、启动和评分输出，以及 AI 协作排查过程。

## 实际协作记录

- 用户要求根据实验要求和分工完成 C2/C3，沿用个人任务分支和已有 Prompt 模板。核对分支后，用户确认交付范围为本地提交。
- 干净构建在分发表处报 `sys_exit` 等九个处理函数未声明。对照内核入口和用户封装时，发现原封装每次读取五个变参，还用 `sd` 写入 `int` 类型的返回槽。实现时改为显式寄存器操作数，并补做调用号边界和 exec 实测。
- 首轮 `badsegment` 的断言已通过，评分却耗时 `90.9s`。Codex 对照串口的连续 `100 ticks`、`interrupt_handler` 反汇编及评分脚本的初次构建，定位到计时退出宏未进入陷阱目标文件。在评分入口传入 `-DDEBUG_GRADE` 后，两轮均得到 `130/130`。
- GDB 在 U 态设置内核断点时报告 `Cannot access memory`。一次提前布置也在 GDB 尝试从 U 态重插内核断点时失败。参照 C1 的调试记录，改用 `si` 穿过 `ecall`，等客体进入 S 态再设置内核断点。宿主端对内联 `riscv_cpu_set_mode` 的条件读取遇到 `value has been optimized out`，改用 `riscv_cpu_do_interrupt` 的入口状态和客体读出的陷阱 CSR 相互印证。完整数据见 [C2/C3 验收记录](../c2-c3.md)。
