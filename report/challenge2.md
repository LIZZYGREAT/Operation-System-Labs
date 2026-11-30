# Lab5 Challenge 2：用户程序何时被预加载

## 1. 用户程序何时被预加载到内存

以 `hello` 为例，用户程序的加载分为两个阶段。QEMU 启动时，完整的 ELF 文件随内核镜像进入物理内存，此时内核还没开始执行。之后，`user_main` 启动该程序，`load_icode` 才解析 ELF 并将可加载段装入用户进程的地址空间。

### （1）预加载阶段：随内核镜像进入物理内存

查看 `code/Makefile` 可以看到，`user/hello.c` 对应的目标文件和用户库会按 `tools/user.ld` 的规则链接成独立的用户态 ELF 文件 `obj/__user_hello.out`。链接内核 `bin/kernel` 时，Makefile 使用 `ld --format=binary` 把这个 ELF 文件作为原始二进制数据嵌入内核。链接器生成 `_binary_obj___user_hello_out_start` 和 `_binary_obj___user_hello_out_size`，分别给出这段数据的起始地址和大小。最后，`objcopy -O binary` 生成 `bin/ucore.img`，内嵌的用户程序也保留在镜像中。

启动时，QEMU 通过 `-device loader,file=bin/ucore.img,addr=0x80200000` 把镜像加载到从 `0x80200000` 开始的物理内存。实测结果如下。

- 用 `nm` 查到 `_binary_obj___user_hello_out_start` 位于 `0xffffffffc026f870`，`_binary_obj___user_hello_out_size` 的值为 `0x8818` 字节。
- 根据内核链接基址 `0xffffffffc0200000`，算出 ELF 在镜像中的偏移为 `0x6f870`，对应物理地址为 `0x8026f870`。
- 从 `bin/ucore.img` 的偏移 `0x6f870` 处提取对应字节，与原始的 `obj/__user_hello.out` 逐字节比对，结果完全一致。
- 启动 QEMU 4.1.1 时加上 `-S` 暂停 CPU。此时 PC 还停在复位入口 `0x1000`，内核尚未运行，但已经能从物理地址 `0x8026f870` 读到 ELF 文件头魔数 `7f 45 4c 46`。

这些结果表明，用户程序的二进制内容在内核启动之前就已进入物理内存。具体地址会随编译链接布局变化。

### （2）进程装载阶段：映射到用户虚拟地址空间

内核初始化完成后，`init_main` 创建内核线程 `user_main`。`user_main` 通过 `KERNEL_EXECVE(hello)` 将内嵌 ELF 的起始地址和大小传给 `kernel_execve`。`kernel_execve` 在内核态直接调用 `do_execve`，再由 `do_execve` 调用 `load_icode`。

此时内核才为该进程创建用户页表，解析 ELF 的 `PT_LOAD` 程序头，分配新的物理页并建立虚拟地址映射，将内嵌 ELF 中的段数据复制进去，并把段内超出文件大小的部分清零，例如 BSS。内核同时建立用户栈。最后，`load_icode` 把 ELF 入口地址 `e_entry` 写入陷阱帧，`kernel_execve` 经 `forkrets → __trapret → sret` 进入 U 态执行。

`readelf` 查到 `hello` 的入口为 `0x800020`，GDB 观察到 `sret` 前的 `sepc` 和进入用户态后的 PC 也都为 `0x800020`。这是进程的用户虚拟地址。前面测得的 `0x8026f870` 是内嵌 ELF 的物理存放地址，两者分别对应进程装载和镜像预加载阶段。

## 2. 与常用操作系统的区别及原因

### 主要区别

以 Linux 为例，普通可执行程序作为独立文件保存在文件系统中。调用 `execve` 时，内核通过文件系统定位到目标文件，解析 ELF 头，并为可加载段建立文件映射。程序随后按需调页，访问尚未驻留的页面触发缺页异常时，内核可利用页缓存中的数据，必要时从存储设备读取。ucore Lab5 直接从已经随内核镜像进入内存的 ELF 读取数据，并在 `load_icode` 中为可加载段分配物理页、建立映射和复制段内容。

### 原因与代价

Lab5 采用这种方式是为了与文件系统和磁盘 I/O 解耦。当前实验的启动路径没有通过文件系统按路径读取程序的能力。把用户程序嵌入内核镜像后，可以绕过文件系统查找和磁盘读取，把实验重点放在用户进程管理、ELF 装载、用户页表构建和特权级切换上。

这种设计会增大内核镜像，并把通过这条启动路径运行的程序限定为构建时嵌入的程序。要更换或新增镜像中的用户程序，需要重新链接内核并生成镜像。通用操作系统则可以独立安装和更新应用，运行时通过文件系统选择要执行的程序。
