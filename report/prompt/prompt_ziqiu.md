# Lab5 B1 实现提示词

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

## alloc_proc / kernel_thread

- 核对新 PCB 的初态、无效 PID、默认内核页表、链表节点、`mm`、等待状态和父子关系字段。
- 按 `kernel_thread_entry` 的寄存器约定传入函数和参数。保留内核线程从 S 态入口启动、通过 `do_fork` 创建的行为。用户程序的 U 态执行上下文由加载路径建立。

## init_main / user_main

- `init_main` 创建 `user_main` 内核线程并处理创建失败。随后循环等待并回收子进程，直至没有可等待的子进程。
- `user_main` 通过现有宏选择镜像内嵌的 ELF。支持默认程序和 `make build-<program>` 指定的程序，保留评分脚本依赖的启动、退出和内存检查输出。内存检查应建立在真实的回收结果上。

## kernel_execve

- 在当前进程内核栈顶准备可供 `do_execve` 和异常返回路径使用的 `trapframe`。加载成功后，通过已有 `forkrets` 进入 `__trapret`，由 `sret` 从 ELF 入口进入 U 态。
- 检查切换陷阱帧时的中断状态和栈布局，保证用户态下次陷入时能切回正确的内核栈。加载失败时按约定处理错误，避免返回到无效的用户上下文。

## do_execve

- 按现有约定处理进程名的长度、访问权限和终止符。若需要在销毁旧地址空间后使用调用参数或 ELF 数据，先确认它们在切换后仍然有效。
- 处理 `current->mm == NULL` 的首次加载，以及已有用户地址空间的映像替换。先切换到安全页表，再按引用计数释放旧地址空间。加载成功后更新进程名，保持 `current->mm`、`current->pgdir` 和实际启用的页表一致。
- 区分参数校验失败和旧映像已释放后加载失败。后者按实验约定走退出路径。

## load_icode

- 检查 ELF 头、程序头表、文件内段范围及用户虚拟地址范围。按 `ELF_PT_LOAD` 建立 VMA 和页映射，处理跨页及非页对齐的段，按段权限映射用户页。复制文件数据并将 `p_memsz` 超出 `p_filesz` 的区域清零。
- 建立用户栈，设置陷阱帧的 `epc` 为 ELF 入口、`sp` 为用户栈顶，并正确设置 `sstatus`，使 `sret` 进入 U 态。用仓库的页表和 TLB 接口完成切换。
- 格式错误或内存分配失败时，按本次已取得的资源回滚页面、页表和 `mm`，避免留下半初始化的进程映像。

## do_wait

- `pid == 0` 等待任意直接子进程，`pid > 0` 等待指定的直接子进程。负 PID、非子进程或没有可等待子进程时，按实验约定返回 `-E_BAD_PROC`。
- `code_store` 可以为 `NULL`。非空时，按调用者地址空间检查写入权限。写回失败时保留僵尸子进程，允许调用者重试。
- 有匹配子进程但尚未退出时，以 `WT_CHILD` 进入等待。保证检查子进程状态和进入睡眠之间不会丢失唤醒。调度返回后重新检查子进程状态，并按 `PF_EXITING` 约定处理被终止的等待者。
- 找到僵尸子进程后写回退出码，在所需的中断保护下解除 PID 哈希和进程链关系，再释放其内核栈和 PCB。成功返回 `0`，再次等待同一子进程应失败。

## 验收

1. 使用 `hello` 检查启动链。通过 GDB 对照 ELF 入口和 `sret` 前的 `sepc`、SPP、用户栈指针，或提供等效的用户态执行证据。
2. 使用 `testbss` 检查 ELF 的 BSS 清零，记录与该用例预期相符的输出。
3. A 的普通 fork 和 C 的 `sys_wait`、`do_exit` 可用后，运行现有 `exit` 用例，验证父进程等待后被唤醒、`waitpid` 取得正确退出码、重复等待失败。检查用户进程退出后的资源回收。
4. 使用仓库现有构建和评分入口验证。记录实际通过项和被依赖阻塞的项目。
