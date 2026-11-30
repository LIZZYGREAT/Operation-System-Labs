# Lab5 B1 改动记录

2026-11-30，分支 `lab5_ziqiu_b1b2`，基线 `lab5` 的 `7c63386`。

## code/kern/process/proc.c

- **`alloc_proc` 和 `kernel_thread`**。核对并沿用 C1 已有的 PCB 初始化和内核线程入口逻辑。B1 的课程标记填入学号 `2412712`。
- **`copy_thread`**。内核线程的初始栈指针设为预留陷阱帧的起始地址，函数栈从这里向低地址增长。这样 `kernel_execve` 可以在内核栈顶填写陷阱帧，避免覆盖当前函数的栈内容。用户进程仍使用传入的栈指针。
- **`init_main` 和 `user_main`**。`init_main` 创建 `user_main`，等待并回收退出的子进程，最后检查进程链、PID 和内存统计。`user_main` 通过现有的镜像符号选择 ELF，默认执行 `hello`，也支持 `make build-<program>` 选择测试程序。
- **`kernel_execve`**。在当前进程的内核栈顶准备陷阱帧，调用 `do_execve`。加载成功后复用 `forkrets → __trapret → sret`，从 S 态切换到 U 态。
- **`do_execve`**。检查进程名和 ELF 缓冲区的可读范围。替换已有用户映像时，先把仍需使用的 ELF 数据复制到内核页，再切到内核页表，按引用计数释放旧地址空间。新映像加载成功后更新进程名。进入加载阶段后若失败，则释放临时缓冲区并走退出路径。
- **`load_icode`**。检查 ELF 头、程序头及段范围，按 `PT_LOAD` 建立 VMA 和用户页映射，复制文件数据并清零 BSS。建立带未映射保护页的用户栈，设置入口、栈指针和特权级，再装载新页表、刷新 TLB，并通过 `fence.i` 同步取指。加载失败时回滚已经建立的映射和内存管理结构。
- **`do_wait`**。支持等待指定的直接子进程或任意直接子进程。在关中断的区间检查子进程状态并进入 `WT_CHILD` 等待，调度返回后重新检查。找到僵尸子进程时先写回退出码，再解除 PID 哈希和进程链关系，释放内核栈与 PCB。退出码指针无效时保留子进程，父进程可用正确地址重试。

## code/kern/mm/kmalloc.c 和 kmalloc.h

- **`kmalloc.c`**。记录 SLOB 向物理页分配器取得的堆页数，以及当前仍占用的小块和大块字节数。`kallocated()` 从原先固定返回 `0` 改为返回实际占用量。`__slob_free_pages` 将保存为 `unsigned long` 的内核虚拟地址显式转为 `void *` 后传给 `kva2page()`，解决 GCC 14.2 的类型错误。
- **`kmalloc.h`**。新增 `kmalloc_heap_pages()` 声明，供 `init_main` 读取 SLOB 保留的堆页数。

这部分是联调时追加的改动。SLOB 已包含在 Lab5 起始提交 `d682b86` 中。运行 `forktest` 时，32 个子进程都已回收，物理空闲页仍少了 3 页，因为 SLOB 会保留扩充的堆页供后续分配。现在 `init_main` 分别比较运行前后的「物理空闲页数 + SLOB 堆页数」和「堆内占用字节数」，两项都恢复才输出 `init check memory pass.`。

## 构建与验证

- GCC 14.2 还报告默认目标 ISA 缺少 `Zifencei`，汇编器无法接受 `fence.i` 助记符。`proc.c` 通过仓库已有的 `MATCH_FENCE_I` 发出相同的指令编码。`proc.c` 和 `kmalloc.c` 使用默认编译参数通过，`git diff --check` 通过。
- 在隔离副本中用 **QEMU 4.1.1** 验证了 `hello`、`testbss`、`exit`、`forktest`，四个用例均完成内存检查。GDB 确认首个用户程序从 ELF 入口 `0x800020` 开始执行，用户栈顶为 `0x80000000`。
- 额外验证了退出码地址无效后仍可重试等待，以及 `exec` 在同一 PID 下成功替换映像。隔离副本临时接入了测试用的 fork、syscall 和 exit 路径。正式 `make grade` 待 A 的 fork 和 C2 的系统调用、退出路径合入后运行。
