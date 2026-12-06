# Lab5 B1/B2 用户程序装载与预加载提示词

负责人：王子楸（2412712）。以下为根据 Lab5 实现整理的模拟提示词。

## B1 首个用户程序与子进程回收

### [PROMPT]

#### 任务

请完成 Lab5 模块二，让 `init_main()` 创建的 `user_main()` 能从内核线程切换为用户进程，装载镜像内嵌的 ELF，从入口执行。实现父进程等待退出的直接子进程，并取得退出码和回收资源。

#### 操作要求

在 `lab5_ziqiu_b1b2` 的 `code/kern/process/proc.c` 补齐 B1，实现时保留课程标记并填写学号 `2412712`。沿用已有 PCB 初始化与内核线程入口，和 A 的 `do_fork()`、C 的 `sys_wait()` 与 `do_exit()` 按现有接口对接。

#### 输出要求

交付可运行的装载与回收代码。用 `hello` 验证首次进入用户态，用 `testbss` 验证 BSS 清零，用 `exit` 验证退出码、重复等待和回收。若 A/C 尚未具备，在记录中注明对应的测试依赖和实际验证范围。

### [RELY]

- 启动链路是 `init_main → user_main → kernel_execve → do_execve → load_icode`。加载成功后复用 `forkrets → __trapret → sret`。
- `elf.h` 给出 ELF 头、`PT_LOAD` 和段权限。`KERNEL_EXECVE` 选择默认内嵌程序，`KERNEL_EXECVE2` 接收 `make build-<program>` 提供的镜像符号。
- 父子链和 PID 哈希用于定位直接子进程。`PROC_ZOMBIE`、`WT_CHILD`、`PF_EXITING` 与退出路径配合，`copy_to_user()` 用于写回退出码。

### [GUARANTEE]

```c
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);
```

### [SPECIFICATION]

#### 首次进入用户态与映像替换

- **Pre-Condition**　内核线程能正常启动。其初始栈指针应让函数栈在预留的陷阱帧以下增长，使 `kernel_execve()` 可以填写内核栈顶的帧。
- **Post-Condition**　校验 ELF 头、程序头表和段范围，按 `PT_LOAD` 的权限映射并复制数据，清零文件内容未覆盖的内存。建立带未映射保护页的用户栈，将入口和用户栈顶写入陷阱帧，切换页表后用 `sret` 进入 U 态。
- **Case**　已有用户映像时，在释放旧地址空间前先将程序名和用户提供的 ELF 拷入内核。有效映像替换成功后保留 PID。参数检查失败时返回错误，开始加载后失败时清理已分配资源并走退出路径。

#### `do_wait()`

- **Pre-Condition**　`pid == 0` 表示等待任意直接子进程，正 PID 表示等待指定的直接子进程。退出码指针允许为 `NULL`。
- **Post-Condition**　子进程退出后，先按需写回退出码，再解除 PID 哈希和父子链，释放内核栈与 PCB。写回失败时保留僵尸进程，允许重试。没有匹配的直接子进程以及负 PID 返回 `-E_BAD_PROC`。
- **Requirements**　在同一中断保护范围内检查子进程状态并转入 `WT_CHILD`，恢复执行后重新检查状态和 `PF_EXITING`。

## B2 用户程序何时被预加载

### [PROMPT]

#### 任务

请完成 Lab5 Challenge 2。以 `hello` 为例，解释完整 ELF 何时随内核镜像进入物理内存，以及可加载段何时被复制到用户地址空间。

#### 操作要求

从 `Makefile`、启动加载参数和 B1 装载链路取证，分析同一次构建生成的文件和符号。用本次构建实际得到的地址。

#### 输出要求

交付一份简明的预加载说明，包含构建和运行观察。说明教学内核采用内嵌 ELF 的原因，以及它与通过文件系统加载程序的区别。

### [RELY]

- 构建时按 `tools/user.ld` 将 `hello` 链接为 `obj/__user_hello.out`。内核链接使用 `--format=binary` 将它嵌入，随后从 `bin/kernel` 生成 `bin/ucore.img`。
- QEMU loader 将镜像装入物理内存。B1 的 `load_icode()` 从镜像中的 ELF 读取 `PT_LOAD` 段。

### [GUARANTEE]

给出从独立用户 ELF、内嵌镜像到首次 U 态指令的证据链。记录内嵌 ELF 的镜像偏移、物理地址，以及用户 ELF 的虚拟入口。

### [SPECIFICATION]

- **Case 1**　用 `nm` 查找 `_binary_obj___user_hello_out_start` 和 `_binary_obj___user_hello_out_size`，核对镜像偏移及对应内容。让 QEMU 在复位时暂停，检查对应物理地址处的 ELF 魔数。
- **Case 2**　用 `readelf` 核对用户入口，用 GDB 对照 `sret` 前的 `sepc` 及进入 U 态后的 PC。指出 `load_icode()` 何时解析并映射程序段。
