# 操作系统实验报告 · Lab5 用户程序

[实验目的](#purpose) · [实验环境](#environment) · [整体逻辑](#workflow) · [内容与实现](#implementation) · [测试与验证](#verification) · [实验总结](#summary) · [证据索引](#evidence) · [提示词汇总](prompt.md)

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| 实验名称 | Lab5 用户程序 |
| 小组成员 | 2412700 甘文杰、2412712 王子楸、2413318 向宇航 |
| 收尾验收日期 | 2026-12-06（Asia/Shanghai） |
| 报告核对版本 | `work/lab5/yuhang/finialize` 合并 `lab5` 后的提交 `c676077` |
| 收尾实测版本 | `92cc39a`，与 `c676077` 的源码差异限于注释和空白 |
| 课程评分 | 普通 fork 和默认 COW 各两轮 `130/130` |

### 小组分工

| 成员 | 实现与验证 | 报告材料 |
| --- | --- | --- |
| A · 甘文杰 | A1 普通 fork，A2 写时复制，验证页共享、写入隔离、权限、失败回滚与回收 | 模块三、Challenge 1、任务 A spec 和探针 |
| B · 王子楸 | B1 首个用户程序与等待回收，B2 验证预置 ELF 的物理加载与用户地址空间装载 | 模块二、Challenge 2、装载与等待联调记录 |
| C · 向宇航 | C1 历史代码回填和异常返回，C2 系统调用与进程控制，C3 双 GDB 和集成验证 | 模块一和四、双 GDB 记录、收尾验收与本版报告整理 |

[分工原始记录](division.md) · [课程实验要求](requirement.md)

<a id="purpose"></a>

## 一、实验目的

1. 把 Lab4 的内核线程扩展为可在 U 态运行的用户进程，理解 ELF、用户页表、用户栈和首次异常返回之间的关系。
2. 追踪用户态 `ecall` 的传参、陷入、分发和返回，用双 GDB 观察 QEMU 如何翻译并执行 `ecall` 与 `sret`。
3. 实现进程复制、换映像、等待、退出、让出与终止。通过父子隔离、退出码、进程树和内存统计验证进程生命周期。
4. 用普通 fork 和 COW 对照页分配、写缺页和引用数变化，理解如何在延迟复制的同时维护写权限。

<a id="environment"></a>

## 二、实验环境

| 项目 | 实测环境 |
| --- | --- |
| 构建环境 | Ubuntu x86_64、GNU Make、SiFive RISC-V GCC 10.2.0 |
| 模拟环境 | QEMU 4.1.1、OpenSBI 0.4，`virt` 机器，双 GDB 配置为单 hart、128 MiB |
| 调试工具 | 客体 RISC-V GDB 10.1、宿主 GDB 15.1，宿主加载带调试符号的 QEMU |
| 构建产物 | `bin/kernel` 提供调试符号，`bin/ucore.img` 供 QEMU 启动，`obj/__user_hello.out` 提供用户程序符号 |
| AI 协作 | C2/C3 与收尾使用 Codex。A 组保留原始请求和实施方案，B1 保留实施提示词。A/B 的工具和模型、C2/C3 的具体模型版本在 Lab5 仓库中无记录。 |

普通运行默认选择 `hello`。调试时从本次构建的 ELF 提取断点地址。课程评分从入口传入已有的 `-DDEBUG_GRADE`，普通复制模式再加 `-DLAB5_COW=0`。更换模式前使用干净对象文件。 [工具链、运行与评分步骤](lab5-reproduction.md)

<a id="workflow"></a>

## 三、实验整体逻辑分析

`proc_init` 将启动执行流登记为 `idleproc`，再通过 `kernel_thread` 和 `do_fork` 创建 `initproc`。`copy_thread` 将初始陷阱帧放到新线程的内核栈顶，并把 `forkret` 设为初始上下文的返回地址。`cpu_idle` 看到重新调度标记后调用 `schedule`，由调度器选中可运行的 `initproc`。`proc_run` 把目标页表根写入 `satp` 并刷新 TLB，再由 `switch_to` 保存 idle 的上下文、恢复 init 的初始上下文。 [进程初始化与切换](../code/kern/process/proc.c) · [调度器](../code/kern/schedule/sched.c)

`switch_to` 的 `ret` 进入 `forkret`。`forkrets` 将 SP 指向陷阱帧，经 `__trapret` 恢复寄存器后，`sret` 在 S 态进入 `kernel_thread_entry`。线程入口把 `s1` 中的参数移入 `a0`，通过 `jalr s0` 调用 `init_main`。 [内核线程入口](../code/kern/process/entry.S) · [陷阱恢复入口](../code/kern/trap/trapentry.S)

`init_main` 创建 `user_main`。后者装入镜像中预置的 ELF，建立页表和用户陷阱帧，经 `forkrets → __trapret → sret` 进入 U 态。用户程序随后用 `ecall` 请求内核服务。fork 产生可独立调度的子进程，exec 替换进程映像。退出者释放用户地址空间并发布退出状态，等待者取得退出码并回收内核栈和 PCB。

| 阶段 | 代码与集成顺序 |
| --- | --- |
| C1 基线 | 在 Lab5 模板上回填物理页、陷阱和进程管理。`e34c7a6` 用于独立构建与异常返回探针，预接系统调用表的 `4f33b31` 等待 C2 接通后才能完整构建。 |
| B 装载与等待 | B1/B2 通过 `3e159b1` 合入，以临时联调路径先验证 ELF 入口、退出和回收。 |
| A 复制地址空间 | `d966b43` 保留普通 fork，`7405c99` 纳入 COW 与回归用例，A 组通过 `04321a9` 合入。 |
| C2/C3 与收尾 | `66be96b` 接通系统调用并用于首次集成验收。`823ac63` 是收尾对照基线，`92cc39a` 修复控制台交错，随 C2/C3 经 `2ea3de3` 合入。 |

[协作时序](division.md) · [C1 验证](c1-reproduction.md) · [任务 A](task-a.md) · [B1 变更记录](records/b1-change-log.md) · [C2/C3 验收](c2-c3.md)

<a id="implementation"></a>

## 四、实验内容与实现

### 4.1 C1 · 历史代码回填与异常返回

| 来源 | Lab5 的复用与适配 |
| --- | --- |
| Lab2 `ba88bea` | 恢复 First-Fit 分配、拆分与合并，从设备树取得物理内存范围，预留内核和页描述符后登记空闲页。 |
| Lab3 `007a2b9` | 恢复异常分派、时钟重设和陷阱帧入口。S 态的软件断点和非法指令按实际指令宽度推进 PC。 |
| Lab4 `ea846f5` | 恢复 Sv39 页表项插入与移除、PCB 和内核线程初始化、轮转调度与 `switch_to`，使用 Lab5 的父子链登记接口。 |

- **物理内存初始化**　`page_init` 取设备树内存末端与内核直接映射上界中的较低地址，并向下按页对齐，在内核结束地址之后按页对齐放置 `Page` 描述符，再把描述符之后的完整空闲页交给 First-Fit。 [物理页初始化](../code/kern/mm/pmm.c)
- **Sv39 查找与映射**　`get_pte` 按 VPN 逐级查找，按需补齐下级页表，遇到上级大页叶子时停止。`page_insert` 在末级 PTE 写入物理页号和权限，更新映射引用数并使对应的 TLB 项失效。 [页表操作](../code/kern/mm/pmm.c)
- **虚拟内存区域**　`mm_struct` 持有页表根和按起始地址排序的 VMA 链表。每个 VMA 描述左闭右开区间 `[vm_start, vm_end)` 及访问权限。`find_vma` 先检查最近命中的区域，未命中再遍历链表。插入时检查相邻区间是否重叠。 [VMA 结构](../code/kern/mm/vmm.h) · [查找与插入](../code/kern/mm/vmm.c)

`SAVE_ALL` 通过 `csrrw sp, sscratch, sp` 交换栈指针。U 态进入时取得内核栈顶并保存用户栈指针。S 态进入时读回原内核栈指针。保存现场后清零 `sscratch`，并把帧地址交给 `trap`。`RESTORE_ALL` 用保存的 SPP 决定 `sscratch` 的值。返回 S 态时为 0，返回 U 态时为陷阱帧末端的内核栈顶。`forkrets` 切换栈前关闭 SIE，`RESTORE_ALL` 在恢复现场期间保持 SIE 关闭，最后由 `sret` 根据 SPIE 恢复中断状态。

C1 探针发现 `exit_range` 释放空页表后可能误删仍有其他映射的上级目录。`e34c7a6` 增加对整个上级目录的检查，保留相邻有效映射，清除确实已空的表项并刷新 TLB 后归还页表页。 [九处历史标记与交接验证](c1-reproduction.md) · [陷阱入口源码](../code/kern/trap/trapentry.S)

### 4.2 模块一 · 用户态系统调用

用户库使用显式 RV64 寄存器操作数，`a0` 放调用号，`a1–a5` 放参数，`ecall` 后从 `a0` 读回结果。`trap` 在处理期间挂接 `current->tf`。`exception_handler` 收到 Cause 8 后把 `epc` 加 4，`syscall` 以原始寄存器宽度检查编号和分发表空槽，非法请求返回 `-E_INVAL`。合法请求通过封装调用内核服务，结果写回陷阱帧。fork 的父子从推进后的 PC 返回，exec 成功时改从新 ELF 的入口执行。

课程的九个调用是 `exit`、`fork`、`wait`、`exec`、`yield`、`kill`、`getpid`、`putc` 和 `pgdir`。`sys_wait` 将请求交给 B1 的 `do_wait`，`sys_exec` 接收指向内存中 ELF 的参数，`sys_pgdir` 按用户 PTE 输出权限。显式寄存器传参修复了旧封装读取未传入的变参、用 `sd` 向 `int` 返回槽写 8 字节的问题。 [系统调用源码](../code/kern/syscall/syscall.c) · [C2 实现与探针](c2-c3.md#c2--模块一与模块四)

收尾版增加 `SYS_console_write`（29）。用户库将格式化结果在换行、填满 256 字节缓冲区或格式化结束时提交。内核校验长度和缓冲区，完整复制到内核栈后才输出，每次返回写入字节数。单 hart 下一个块里的字符连续输出，长行分块，因此连续性以块为单位。`SYS_putc` 仍提供单字符调用。控制台写入和 exec 的读取路径都逐页核对 VMA 与 PTE 的可读性。 [用户格式化输出源码](../code/user/libs/stdio.c) · [收尾日志与探针](records/closeout-results.txt)

### 4.3 模块二 · 首个用户进程、映像替换与等待

1. `alloc_proc` 初始化 PCB。`kernel_thread` 构造 S 态的初始现场并复用 `do_fork`。`copy_thread` 让内核线程从预留陷阱帧的低地址一侧向下使用栈，给随后由 `kernel_execve` 填写的陷阱帧留出空间。`user_main` 通过 `KERNEL_EXECVE` 或测试宏取得预置 ELF。
2. `load_icode` 检查 ELF 头、程序头边界、`PT_LOAD` 大小和重叠、用户区域及可执行入口。根据段权限建立 VMA 与 PTE，复制文件内容并清零 BSS。建立用户栈并留出未映射的保护页。在陷阱帧写入 `e_entry` 和 `USTACKTOP`，设置 `SPP=0`、`SPIE=1`。切换页表、刷新 TLB 并同步取指后，`kernel_execve` 经异常返回进入用户态。
3. 已有用户进程调用 `do_execve` 时，先将程序名和 ELF 复制到内核，再切回内核页表，按引用数释放旧地址空间。跨保护页的无效输入在换映像前返回 `-E_INVAL`，临时缓冲区按错误路径释放。旧映像释放后若装载失败，清理新映射并退出。成功时更新进程名，PID 保持原值。
4. `do_wait` 在关中断期间检查直接子进程，支持传入指定 PID 或 0。仍有子进程且均未退出时，以 `WT_CHILD` 睡眠并在唤醒后重查。找到僵尸后先写回退出码，再移除 PID 哈希和进程链，释放栈与 PCB。写回失败时保留僵尸供重试。init 最终检查进程数、物理空闲页加 SLOB 堆页数，以及仍占用的堆字节数。

[进程管理源码](../code/kern/process/proc.c) · [B1 改动与联调记录](records/b1-change-log.md) · [最终系统调用探针](records/c2-c3/syscall-probe.c)

### 4.4 模块三 · 普通 fork

`do_fork` 申请子 PCB、内核栈与地址空间，构造子陷阱帧和首次运行上下文，最后登记 PID、进程链并唤醒子进程。父进程得到子 PID，子进程恢复的 `a0=0`。子进程从父进程的用户栈位置和系统调用返回点继续执行。

`copy_mm → dup_mmap → copy_range` 为子进程建立独立的 mm、VMA 和页表。普通路径为有效的用户映射分配新物理页、复制内容并保留权限。`CLONE_VM` 路径共享整个 mm 并增加 `mm_count`。没有用户 mm 的内核线程使用启动页表。复制失败时通过已登记的子 VMA 撤销部分映射，并释放页表、mm、内核栈和 PCB。子进程此时尚未发布。 [地址空间源码](../code/kern/mm/vmm.c) · [物理页复制源码](../code/kern/mm/pmm.c) · [任务 A 设计和探针](task-a.md)

### 4.5 模块四 · 退出、让出与终止

| 操作 | 进程状态和资源变化 |
| --- | --- |
| `do_exit` | 保护 idle 和 init。退出者切换到内核页表，按 mm 引用数释放用户映像，登记退出码并转为 `PROC_ZOMBIE`。唤醒等待的父进程，把子进程交给 init。切走后由等待者释放其内核栈和 PCB。 |
| `do_yield` | 设置当前进程的 `need_resched`。用户态陷阱返回路径据此调度。时钟中断也会请求调度，使忙等进程能够被抢占。 |
| `do_kill` | 查找目标，设置 `PF_EXITING` 并唤醒可中断等待者。目标在等待、首次调度或返回用户态时检查标志并以 `-E_KILLED` 退出。 |

PCB 的 `parent` 指向父进程，`cptr` 指向子进程链首，`yptr` 和 `optr` 分别指向链中较新和较旧的相邻兄弟。等待任意子进程时，`do_wait(0, ...)` 从 `cptr` 沿 `optr` 查找僵尸进程，取出退出码后摘链回收。父进程退出时，`do_exit` 将其子进程逐个接入 `initproc` 的子链，并更新父指针。 [进程关系与回收源码](../code/kern/process/proc.c)

`exit` 通过退出码和重复等待检查回收顺序，`spin` 验证抢占与终止，`waitkill` 验证终止处于等待的父进程以及孤儿回收。 [进程控制与用例](c2-c3.md) · [最终串口结果](records/closeout-results.txt)

### 4.6 Challenge 1 · 写时复制

默认 fork 仍建立独立页表。原可写私有页在父子 PTE 中清除 W 并设置 `PTE_COW`，增加物理页的映射引用数并刷新父侧 TLB。原只读页共享时保留权限。`mm_count` 跟踪持有同一 mm 的进程，物理页引用数跟踪同一页的映射。

```mermaid
stateDiagram-v2
    [*] --> Writable: 私有可写页
    [*] --> ReadOnly: 原只读页
    Writable --> SharedCOW: fork 降权并共享
    SharedCOW --> SharedCOW: 再次 fork
    SharedCOW --> Writable: 写缺页时复制
    SharedCOW --> SoleCOW: 其他映射解除
    SoleCOW --> Writable: 写缺页时原地恢复 W
    SoleCOW --> SharedCOW: 再次 fork
    ReadOnly --> ReadOnly: fork 保持权限
    ReadOnly --> Rejected: 拒绝写入
    Writable --> Unmapped: exit 或 exec
    SharedCOW --> Unmapped: exit 或 exec
    SoleCOW --> Unmapped: exit 或 exec
    ReadOnly --> Unmapped: exit 或 exec
    Unmapped --> [*]: 引用归零后归还物理页
```

U 态 Store Page Fault 使用 `tval` 找到允许写入的 VMA，再检查有效的用户叶子 PTE。多个引用时分配并拷贝新页，单引用时原地恢复 W。成功后保留 `epc`，由用户态重试原指令。分配失败保留原映射与引用数。fork 失败回滚后，若父页仍为独占 COW，下一次合法写入可原地恢复。内核 `copy_to_user` 先检查整个目的区间、准备所有页的写权限，再通过物理页的内核映射分段写入，覆盖 wait 跨页写回的隔离要求。

Dirty COW 对照关注写意图、权限检查和当前 PTE 状态的一致性。实验内核采用单 hart 无睡眠临界区保护检查、分离与内核写入。探针覆盖只读、空洞和保护页拒绝、共享页写前分离以及分配失败时的映射保持。Linux 原问题涉及文件后备私有映射和 GUP，ucore Lab5 缺少相应路径。若讨论 SMP，还需考虑同一 mm 的并发修改和跨 hart TLB 失效。 [状态、探针与权限分析](task-a.md#challenge-1--写时复制) · [COW 原始测试摘录](records/task-a/results.txt)

### 4.7 Challenge 2 · 预加载与进程装载

| 阶段 | 实现与观测 |
| --- | --- |
| 构建 | `tools/user.ld` 将用户代码链接为 `obj/__user_hello.out`。内核链接经 `ld --format=binary` 嵌入完整 ELF。B2 构建的 `nm` 记录中，起始符号为 `0xffffffffc026f870`，大小为 `0x8818`。从镜像偏移 `0x6f870` 取出的字节与用户 ELF 一致。 |
| QEMU 预加载 | loader 将 `bin/ucore.img` 放入从 `0x80200000` 开始的物理内存。CPU 停在复位入口 `0x1000` 时，已从物理地址 `0x8026f870` 读到 `7f 45 4c 46`。 |
| ucore 进程装载 | `load_icode` 按 `PT_LOAD` 将所需内容复制到用户地址空间。B2 的 `readelf`、`sret` 前的 `sepc` 和进入用户态后的 PC 均给出入口 `0x800020`。这些数值对应 B2 当次构建。 |

课程通过预置映像在尚无文件系统的环境下完成 exec。常见通用系统可从文件系统选择目标 ELF，把段建立为文件后备映射并按需调页。Lab5 的预置方式省去了文件查找与磁盘读取，同时增大内核镜像，更换默认程序需重新生成镜像。 [预加载专项记录](challenge2.md) · [镜像构建规则](../code/Makefile)

<a id="verification"></a>

## 五、测试与验证

### 5.1 分阶段验证

| 阶段 | 实测证据 |
| --- | --- |
| C1 回填 | `e34c7a6` 干净构建通过，启动验证物理页与页表自检。独立 GDB 探针测试 S 态 16 位断点和 32 位非法指令、首次 U 态返回、U 态时钟陷入和原栈恢复。三次均输出 `C1 trap round trip passed`。 [C1 记录](c1-reproduction.md) |
| B1 装载和等待 | 隔离联调中的 `hello`、`testbss`、`exit`、`forktest` 均见内存检查通过。观测用户 SP 为 `0x80000000`，并验证退出码指针无效后可以重试，以及 exec 保留 PID。 [B1 记录](records/b1-change-log.md#构建与验证) |
| A1/A2 页级探针 | `d966b43 eager`、`7405c99 cow`、`7405c99 eager` 均通过探针。相同 A2 版本的普通复制净用 9 页、COW 净用 6 页，计入页表和内核栈。COW 父子初始 PPN 均为 `0x804e7`、ref=2，子写后 PPN 为 `0x804ec`、ref=1，产生一次写缺页。普通复制的探针未出现写缺页。 [A 组输出](records/task-a/results.txt) · [收尾复测](records/closeout-results.txt) |
| C2/C3 首次集成 | `66be96b` 的普通 fork 与默认 COW 各一轮 `130/130`。日志另有进程树、waitkill、COW、页表和系统调用探针结果。 [早期评分和串口](records/c2-c3/results.txt) |
| 收尾基线复测 | `823ac63` 的普通 fork 与默认 COW 各有一次 `123/130`。`exit` 串口仍显示 `waitpid 3 ok.`、`exit pass.` 与 `init check memory pass.`。 [故障日志](records/closeout-results.txt) |

任务 A 的开发分支曾因 C2 的九个系统调用处理器尚未声明而中止整机评分，独立探针仍可运行。B1 使用隔离副本的临时 fork、syscall 和 exit 路径完成阶段验证。阶段性证据与集成结果分别对应上表所列代码。

### 5.2 收尾评分、串口与回收

基线失败时，每字符 `SYS_putc` 之间发生调度，子进程的整行输出嵌进父进程尚未打印完的行。普通复制复测串口出现下列日志，评分脚本在两轮中都报告缺少 `I am the parent, waiting now..`。 [修复前后日志](records/closeout-results.txt)

```text
I am the parent, waiI am the child.
ting now..
waitpid 3 ok.
exit pass.
init check memory pass.
```

`92cc39a` 引入有界批量输出和逐页用户读取。四轮使用同一课程 `Makefile`、`code/tools/` 评分逻辑和原用例，每轮 13 项的结果与输出检查均通过。

| fork 模式 | 第 1 轮 | 第 2 轮 |
| --- | --- | --- |
| 普通复制 | `130/130` | `130/130` |
| 默认 COW | `130/130` | `130/130` |

评分包括 `badsegment`、`divzero`、`softint`、`faultread`、`faultreadkernel`、`hello`、`testbss`、`pgdir`、`yield`、`badarg`、`exit`、`spin`、`forktest`。`testbss` 的故意越界写会产生数组下标警告，评分对其实际执行结果进行检查。

按复现文档准备临时副本并设置 `LAB5_RUN`。启动验证后按 Ctrl+A，再按 X 退出 QEMU。确认评分使用的 1234 端口空闲后串行执行，两种模式及各轮使用独立的注入目录。

```bash
cd "$LAB5_RUN/code"
make clean
make -j"$(nproc)"
make qemu

(
    set -e -o pipefail
    for round in 1 2; do
        make grade DEFS='-DDEBUG_GRADE -DLAB5_COW=0' \
            GRADE_TMP="$LAB5_RUN/grade-plain-$round" 2>&1 | tee "$LAB5_RUN/plain-$round.log"
        make grade DEFS=-DDEBUG_GRADE \
            GRADE_TMP="$LAB5_RUN/grade-cow-$round" 2>&1 | tee "$LAB5_RUN/cow-$round.log"
    done
)
```

| 扩展用例 | 最终实测 |
| --- | --- |
| `fork_isolation`、`forktree`、`waitkill` | 父子数据隔离通过，进程树有 31 条完整记录，终止等待者和孤儿回收通过。 |
| `cow_multi`、`cow_wait`、`cow_readonly` | 多代共享与回收通过，wait 写回与其他共享进程隔离，原只读页写入被拒绝。 |
| `pgdir` | 用户代码段为 `r-x`，用户栈为 `rw-`。 |
| `c2_probe` | 检查非法调用号、单字符和批量输出、长行分批、保护页、重复终止和退出码。合法 exec 保留 PID，最终完成 `hello` 和回收。 |

干净启动的 `hello` 与上述扩展用例均见 `init check memory pass.`。 [完整命令](lab5-reproduction.md#2-干净构建启动与课程评分) · [扩展探针复现](lab5-reproduction.md#3-扩展用例与系统调用探针) · [收尾日志](records/closeout-results.txt)

![干净构建与 QEMU 串口日志摘录](images/01-build-and-boot.png)

![普通 fork 与 COW 各两轮课程评分](images/02-grade-results.png)

### 5.3 分支任务 · 单 GDB、双 GDB 与 TCG

表中 `console_write` 一列来自收尾提交 `92cc39a` 的单 GDB 与双 GDB 实测。 [收尾调试摘录](records/closeout-results.txt)

| 观察点 | C2/C3 的 `putc('H')` | 收尾的 `console_write` |
| --- | --- | --- |
| 用户 `ecall` | PC `0x8000aa`，`a0=30`，`a1=0x48`，SP `0x7ffffef0` | PC `0x800134`，`a0=29`，`a1=0x7ffffe50`，`a2=15`，SP `0x7ffffdc0` |
| 陷阱入口 | `scause=8`，`sepc=0x8000aa`，SPP 为 0，换入内核栈 | `scause=8`，`sepc=0x800134`，SPP 为 0，换栈后 `sp=0xffffffffc04fb000`，`sscratch` 保存原用户 SP |
| 内核分发 | 帧中 `epc=0x8000ae`，调用号和参数仍为 30、72 | 帧中 `epc=0x800138`，调用号和长度仍为 29、15 |
| `sret` 前后 | `SPP=0`、`SPIE=1`、`SIE=0`，回到 `0x8000ae`，`a0=0` | `sstatus & 0x122 = 0x20`，`sscratch` 保存内核栈顶，回到 `0x800138`，`a0=15` |
| 用户返回 | 恢复原用户 SP，宿主 `priv=1 → 0` | 恢复原用户 SP，宿主 `priv=1 → 0`，同样的 PC、SP 和返回值也通过单 GDB 核对 |

宿主翻译阶段的调用栈经过 `decode_insn32 → trans_ecall → generate_exception`。生成的翻译块运行到 `code_gen_buffer` 时才进入 `helper_raise_exception`，随后 `riscv_cpu_do_interrupt` 读取 `medeleg=0xb109`。第 8 位为 1，异常被委托到 S 态，客体从 `stvec` 进入 ucore。返回时，`trans_sret` 生成对 `helper_sret` 的调用，执行 helper 后以 `sepc` 恢复 PC，并根据 SPP、SPIE 恢复特权级和中断状态。收尾宿主记录的 `mstatus` 从 `0x8000000000046020` 变为 `0x8000000000046002`。

客体 GDB 从 U 态重插内核断点曾报告 `Cannot access memory`。实测流程先单步跨过 `ecall`，到 S 态再安装内核分发和 `sret` 断点。宿主跟踪内联的翻译路径时通过 `generate_exception` 获取回溯，并用 `riscv_cpu_do_interrupt` 入口和客体 CSR 对照异常委托。Lab2 在同一 TCG 软件模拟环境观察访存引起的 TLB 填充和 Sv39 遍历。Lab5 取证的是翻译块中处理特权指令的过程，Lab2 取证的是访存使用的地址转换。 [早期 putc 记录](c2-c3.md) · [收尾宿主与客体记录](records/closeout-results.txt) · [双 GDB 命令](lab5-reproduction.md#5-双-gdb-同时观察-qemu-和-ucore)

宿主回溯定位到 QEMU 4.1.1 的 `target/riscv/` 目录。`translate.c:88` 是异常生成入口，`insn_trans/trans_privileged.inc.c:24` 和 `:43` 对应 `ecall`、`sret` 翻译。实际执行停在 `op_helper.c:38` 和 `:75`，异常委托停在 `cpu_helper.c:504`。 [宿主停点原始摘录](records/closeout-results.txt)

![双 GDB 宿主回溯和客体寄存器](images/03-dual-gdb.png)

<a id="summary"></a>

## 六、实验总结与收获

### 6.1 Spec、提示词与实现迭代

| 任务 | Spec 与提示词的组织 | 故障、定位与修正 |
| --- | --- | --- |
| C1 | 以历史 Lab2/3/4 的模板标记为依赖清单，按 S/U 返回列出 `SPP`、`sscratch`、栈和中断约束。 | 相邻映射探针定位到过早释放上级页表，加入全目录检查。探针改用在当时 QEMU 上确实触发非法指令的编码。 |
| A1/A2 | 原始请求以实施 spec 限定任务范围，规定 fork 回滚、COW 权限、跨页写回和回收的验收条件。 | 初次编译引用未定义的 `MIN`，改为显式计算页内长度。A1 探针按活动用户页表与 SUM 约定修正，A2 再验证通过物理页映射复制。 |
| B1/B2 | 按入口、可复用接口、保证和函数行为约定装载与等待。预加载规格要求用同一 ELF 核对镜像、物理内存和用户入口。 | 通过首次执行现场调整内核线程的初始 SP，避免覆盖预留陷阱帧。`forktest` 后 SLOB 保留三张堆页，使用空闲页加堆页和活跃堆占用两项统计核对回收。 |
| C2/C3 | 按 RV64 ABI、调度和父子状态约定接口，按同一次调用的 PC 对齐宿主和客体停点。 | 改用显式寄存器传参。评分日志中的 `90.9s` 和重复 ticks 对应首次构建未启用结束点，从评分入口传入既有宏。GDB 断点改到客体进入 S 态后布置。 |
| 收尾 | 保留原课程评分，以原始串口、退出状态和内存检查判定失败。 | 两种模式的 `exit` 输出都出现父子字符交错。逐字符陷入改为有界批量输出，使用相同评分复验并核对返回字节数。 |

合并后的任务 A 文档保留了 A1 普通 fork 和 A2 写时复制的结构化提示词，并纳入 A 组交叉验证要求。交叉验证把 B 的 ELF 装载和等待回收、C 的系统调用和进程控制与 A 的两种复制模式串起来，重点核对父子返回值、退出码、COW 下的用户内存写回和资源回收。 [提示词汇总](prompt.md) · [任务 A 原始请求](prompt/prompt_wenjie.md#task-a-original) · [交叉验证提示词](prompt.md#lab5-a交叉验证提示词) · [A 组实测](task-a.md#验证结果)

### 6.2 与操作系统原理的对应

| OS 原理 | Lab5 的实现与边界 |
| --- | --- |
| 特权隔离与系统调用 | RISC-V 陷阱指令和 CSR 建立特权边界。ucore 的陷阱帧保存上下文，ABI 约定参数与返回值。QEMU 的 TCG 通过软件实现对应的机器行为。 |
| 进程与调度 | PCB、内核栈、上下文和页表共同描述一个执行实体。离开 CPU 时保存上下文，陷阱返回路径执行时钟抢占或主动让出。 |
| 虚拟内存与 COW | VMA 描述区间策略，PTE 描述映射和实际权限。写缺页、引用数和 TLB 失效共同维持进程隔离。 |
| 装载与回收 | ELF 描述新映像，exec 更新地址空间并保留进程身份。exit 和 wait 分两步释放用户地址空间、内核栈与 PCB。 |
| 单 hart 临界区 | 关闭本 hart 的中断使页表复制、状态发布和有界输出可在各自的临界区内完成。并行执行的系统还需要同步和跨核 TLB 管理。 |

文件系统和按路径执行、文件描述符继承与管道、通用按需调页与页面换出、SMP 同步、完整信号机制及其他调度策略，在 Lab5 中缺少相应实现。AI 协作的经验是先用 spec 写清接口和失败语义，再用编译诊断、串口、内存统计和两端寄存器验证因果关系。

<a id="evidence"></a>

## 附录 · 证据与复现索引

| 材料 | 对应证据 |
| --- | --- |
| 课程约定 | [实验要求](requirement.md) · [分工与协作时序](division.md) |
| 阶段记录 | [C1 回填和独立 GDB](c1-reproduction.md) · [任务 A 设计](task-a.md) · [B1 联调](records/b1-change-log.md) · [B2 预加载](challenge2.md) · [C2/C3 集成](c2-c3.md) |
| 测试摘录 | [A1/A2 探针](records/task-a/results.txt) · [C2/C3 原集成](records/c2-c3/results.txt) · [最终评分、串口和 GDB](records/closeout-results.txt) |
| 完整复现与 Prompt | [运行、评分及 GDB 指南](lab5-reproduction.md) · [提示词汇总](prompt.md) |
