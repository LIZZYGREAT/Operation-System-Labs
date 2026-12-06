# Lab5 任务 A · 用户进程复制与写时复制

实现基于 `origin/lab5` 的 `3e159b1`。`d966b43` 保留普通 fork 对照，`7405c99` 包含默认启用 COW 的实现和用户用例。后者可用 `-DLAB5_COW=0` 构建普通复制版本，切换前需清理旧对象文件。

## 模块三 · 普通 fork

`do_fork` 建立子 PCB、内核栈和 trapframe，完成地址空间复制之后才发布 PID 并把子进程置为可运行。系统调用返回时父进程取得子 PID，子 trapframe 的 `a0=0`，用户 SP 和恢复地址取自父 trapframe 与调用参数。没有用户 mm 的内核线程继续使用启动页表。指定 `CLONE_VM` 时共享整个 mm，只增加 `mm_count`。

普通 fork 通过 `copy_mm → dup_mmap → copy_range` 创建新页表和 VMA，并逐页复制有效的用户映射。父子具有相同的用户虚拟地址和初始内容，各自映射独立的物理页。子 VMA 先加入链表，复制途中失败时 `exit_mmap` 可以撤销当前区间已经建立的映射。随后释放根页表、mm、内核栈和 PCB，失败的子进程不会出现在进程树中。

## Challenge 1 · 写时复制

COW 仍给子进程独立的 mm 和页表。原可写页在父子 PTE 中均清除 W，设置 RSW 中的 `PTE_COW`，并刷新父映射对应的 TLB。原只读页可以共享，仍保持原权限。共享或更换物理页时由 `page_insert` 管理映射引用数，`mm_count` 只记录有多少 PCB 持有同一个 mm。

用户态 Store Page Fault 用 `tval` 查找允许写入的 VMA，并检查用户叶子 PTE 的 V、U、R、COW 和 W 位。共享页复制到新页，独占页直接恢复 W。成功后保留原 `epc`，由 CPU 重试写指令。非法用户写入进入现有的进程退出路径。分配失败时原 PTE 和引用数保留。若 fork 中途失败，清理子映射后父 PTE 可能暂时仍处于 COW 状态，下一次合法写入会按剩余引用数处理。

`copy_to_user` 先验证整个目的区间，再准备各页的写权限，最后通过物理页的内核映射分段写入。跨页写如果发现后续页不可写，先前页的内容也不会被修改。整个过程保存并恢复中断状态，能在 `do_wait` 已关中断的上下文中调用。

```mermaid
stateDiagram-v2
    [*] --> Writable: 私有可写映射
    [*] --> ReadOnly: 原只读或执行映射
    Writable --> SharedCOW: fork 降权并增加引用
    SharedCOW --> SharedCOW: 再次 fork
    SharedCOW --> Writable: 写入时复制到新页
    SharedCOW --> SoleCOW: 其他映射解除后只剩一份引用
    SoleCOW --> Writable: 写入时原地恢复权限
    SoleCOW --> SharedCOW: 再次 fork
    ReadOnly --> ReadOnly: fork 共享并保持权限
    ReadOnly --> Rejected: 试图写入
    Writable --> Unmapped: exit 或 exec
    SharedCOW --> Unmapped: exit 或 exec
    SoleCOW --> Unmapped: exit 或 exec
    ReadOnly --> Unmapped: exit 或 exec
    Unmapped --> [*]: 引用归零时物理页释放
```

### Dirty COW 与本实验的权限检查

CVE-2016-5195 涉及 Linux 内核获取用户页时对私有映射的 COW 状态判断。写意图与正在被检查的 PTE 状态可能失去一致性，导致内核写到原本只读映射对应的底层页。上游修复保留写意图，并重新核对当前页表项的状态。 [CVE 记录](https://www.cve.org/CVERecord?id=CVE-2016-5195) · [上游修复](https://github.com/torvalds/linux/commit/19be0eaffa3ac7d8eb6784ad9bdbc7d67ed8e619)

本实验的 ucore 缺少 Linux 的文件后备私有映射和 GUP 机制，原漏洞的触发条件在这里不具备。探针检查了同类权限不变式。只读页、未映射页和 guard 页不能被升级。合法共享页在写前分离。分配失败保持原 PTE 和引用。单 hart 上的无睡眠临界区覆盖检查、分离及内核写入，避免这些步骤被其他进程的页表操作打断。这些结论只适用于当前单 hart 实现。若扩展到 SMP，需要对同一个 mm 的并发修改加锁，并让其他 hart 的 TLB 同步失效。

任务 A 当时记录了 C2 用户指针路径的待检查项。收尾版已令 `copy_from_user` 逐页确认 PTE 存在且用户可读，`do_execve` 通过同一路径复制用户 ELF。收尾探针验证了跨栈保护页的程序名与 ELF 输入被拒绝，正常 exec 仍可替换映像。 [收尾实测](records/closeout-results.txt)

## 验证结果

使用 RISC-V GCC 10.2.0 和 QEMU 4.1.1，单 hart，128 MiB。独立探针使用实际的 `do_fork`、页表管理、`do_wait`、`do_execve` 和用户 Store Page Fault 路径。测试入口在独立构建中由链接包装接入，由探针提供待回收进程的退出状态和发起测试的 ecall。 [探针脚本](records/task-a/probe.sh) · [探针源码](records/task-a/probe.c) · [原始结果摘录](records/task-a/results.txt)

| 测项 | 结果 |
| --- | --- |
| A1 普通 fork | 父子根页表和数据 PPN 不同，子写入未触发写缺页，父子内容隔离 |
| A2 COW 共享与首次写 | 初始父子 PPN 同为 `0x804e7`，COW 置位、W 清零、ref=2；子写后 PPN 为 `0x804ec`，W 恢复、ref=1，写缺页处理前后 `epc` 不变 |
| 父先写与 TLB | 父先在用户态访问并写入以预热 TLB，fork 后在原页表继续写；产生一次写缺页，尚未运行的子进程保留原值 |
| `CLONE_VM`、多代 fork、等待与回收 | 共用 mm 时引用增减正确；四路共享后 `do_wait` 写回不污染其他进程，回收后空闲页数恢复 |
| `exec` | COW 子进程从合法用户 ELF 装入新地址空间，旧页面引用回落为 1，父数据未改变，栈 guard 未映射 |
| 跨页、只读及空洞 | 跨两页的写回正确分离；第二页无映射时首段数据保持原值；只读、guard 和空洞均被 resolver 拒绝 |
| OOM | fork 已使父页降权后注入页表分配失败，没有发布子进程或泄漏空闲页；父独占 COW 页可以原地恢复。写缺页分配失败保留原映射和引用数 |
| 同一 A2 版本的开关对照 | 探针映射两张数据页和一张指令页，fork 净消耗从普通复制的 9 个物理页降至 COW 的 6 个；统计包含页表和内核栈等开销 |

复现命令在仓库根目录执行。

```bash
bash report/records/task-a/probe.sh d966b43 eager
bash report/records/task-a/probe.sh 7405c99 cow
bash report/records/task-a/probe.sh 7405c99 eager
```

`fork_isolation`、`cow_multi`、`cow_wait`、`cow_readonly` 已编译成用户 ELF，`readelf` 确认 `cow_readonly` 的目标在 R/E 段。任务 A 阶段的整机评分曾因 C2 的 `sys_exit`、`sys_fork` 等处理函数未声明而中止。后来 C2 合入，整机复测已覆盖系统调用到退出的全链路、只读例程被终止以及 `init check memory pass.`。这里的页级探针使用 QEMU 直接采集 PTE、PPN 和 trapframe。 [整机复测与复现步骤](lab5-reproduction.md#3-扩展用例与系统调用探针)

## 使用的输入与调试记录

- [实施时实际使用的任务 A 计划](records/task-a/spec.md)
- [实际对话提示词](prompt/prompt_wenjie.md)
- 初次编译时 `copy_to_user` 采用了仓库未定义的 `MIN` 宏。编译器报告隐式声明后，改为显式计算页内复制长度，重新编译通过。
- A1 探针最初向未激活的用户地址空间调用旧 `copy_to_user`，并在一次 U 态切换后漏设 SUM，触发内核写缺页。修正探针，使 A1 调用时的活动页表与 SUM 符合该函数契约。A2 的跨页测试另外使用未激活的 mm，验证通过物理页映射写入。
