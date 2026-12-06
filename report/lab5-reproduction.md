# Lab5 运行、测试与 GDB 复现

## make grade

每个测试点约 90 秒是课程评分脚本的构建顺序导致的。它首次编译时没启用 DEBUG_GRADE，后续加上这个宏时又没重新编译 trap.c，所以评分脚本等不到结束断点，只能等超时。实验用例本身通常早已跑完。

需要使用下述命令

```bash
make grade DEFS=-DDEBUG_GRADE
```

---

以下命令使用 Linux x86_64 和 Bash。每段代码标出执行位置。实测组合是 SiFive RISC-V GCC 10.2.0、客体 GDB 10.1、宿主 GDB 15.1、QEMU 4.1.1 和 QEMU 自带的 OpenSBI。单 GDB 调试 ucore，双 GDB 同时调试 ucore 和模拟它的 QEMU 进程。

## 1. 准备工具与临时工作区

已经具备课程工具链和带调试符号的 QEMU 时，直接设置路径。以下是本次复测使用的路径。`LAB5_QEMU` 和 `LAB5_QEMU_SOURCE` 分别指向可执行文件和对应源码。

```bash
export PATH="/opt/riscv/toolchain/bin:$PATH"
export LAB5_QEMU_SOURCE="$HOME/qemu-4.1.1"
export LAB5_QEMU="$LAB5_QEMU_SOURCE/riscv64-softmmu/qemu-system-riscv64"
```

在新 Ubuntu 环境中，可用下列命令安装本机依赖并构建同版本 QEMU。`--enable-debug-info` 保留源码和变量信息，`--disable-strip` 保留安装后的符号。`-L` 在后续 GDB 命令中显式指定固件目录，普通运行和评分由 QEMU 自动从构建树中查找固件。 [SiFive 工具链发布页](https://github.com/sifive/freedom-tools/releases/tag/v2020.12.0) · [QEMU 官方源码归档](https://download.qemu.org/)

```bash
sudo apt-get update
sudo apt-get install -y build-essential bc bison flex gdb iproute2 libglib2.0-dev \
    libpixman-1-dev pkg-config python3 curl xz-utils ripgrep
lab5_tools="$HOME/.local/lab5-tools"
mkdir -p "$lab5_tools"
(
    set -e
    cd "$lab5_tools"
    toolchain=riscv64-unknown-elf-toolchain-10.2.0-2020.12.8-x86_64-linux-ubuntu14
    curl -fLO "https://static.dev.sifive.com/dev-tools/freedom-tools/v2020.12/$toolchain.tar.gz"
    tar -xzf "$toolchain.tar.gz"
    curl -fLO https://download.qemu.org/qemu-4.1.1.tar.xz
    tar -xJf qemu-4.1.1.tar.xz
    mkdir -p qemu-build
    cd qemu-build
    ../qemu-4.1.1/configure --target-list=riscv64-softmmu --enable-debug-info \
        --disable-strip --disable-werror
    make -j"$(nproc)"
)
export PATH="$lab5_tools/riscv64-unknown-elf-toolchain-10.2.0-2020.12.8-x86_64-linux-ubuntu14/bin:$PATH"
export LAB5_QEMU_SOURCE="$lab5_tools/qemu-4.1.1"
export LAB5_QEMU="$lab5_tools/qemu-build/riscv64-softmmu/qemu-system-riscv64"
```

确认实际找到的工具。宿主 GDB 应能读出 QEMU 的两个翻译符号。`QEMU` 是仓库 Makefile 已有的模拟器选项，导出后 `make qemu` 和 `make grade` 使用同一个程序。

```bash
export QEMU="$LAB5_QEMU"
command -v make bc rg python3 riscv64-unknown-elf-gcc riscv64-unknown-elf-gdb gdb
riscv64-unknown-elf-gcc --version | head -n 1
riscv64-unknown-elf-gdb --version | head -n 1
gdb --version | head -n 1
"$LAB5_QEMU" --version
gdb -nx -q -batch "$LAB5_QEMU" \
    -ex 'info address generate_exception' -ex 'info address trans_sret'
```

在仓库根目录开始。`git archive HEAD` 取当前已提交版本，避免评分清理构建目录或探针生成文件影响原有工作区。后续每个新终端先粘贴最后打印的两行 `export` 命令，确保使用同一临时目录和工具链。

```bash
set -o pipefail
git status --short --branch
git rev-parse --short HEAD
export LAB5_RUN="$(mktemp -d /tmp/lab5-repro.XXXXXX)"
git archive HEAD code report/records/c2-c3/syscall-probe.c | tar -xf - -C "$LAB5_RUN"
printf '复现目录 %s\n' "$LAB5_RUN"
printf 'export LAB5_RUN=%q LAB5_QEMU=%q LAB5_QEMU_SOURCE=%q\nexport PATH=%q\n' \
    "$LAB5_RUN" "$LAB5_QEMU" "$LAB5_QEMU_SOURCE" "$PATH"
```

## 2. 干净构建、启动与课程评分

在上述终端执行。`bin/kernel` 是带符号的内核 ELF，`bin/ucore.img` 是交给 QEMU loader 的内核镜像。默认用户程序是 `hello`。`testbss.c` 有意保留越界写测试，参考工具链会给出数组越界警告。

```bash
cd "$LAB5_RUN/code"
make clean
make -j"$(nproc)" 2>&1 | tee "$LAB5_RUN/build.log"
test -s bin/kernel && test -s bin/ucore.img
make qemu
```

看到 `Hello world!!.`、`hello pass.`、`all user-mode processes have quit.` 和 `init check memory pass.` 即完成这次启动。init 会继续调度，按 Ctrl+A 后按 X 退出 QEMU。批量运行时可以使用 `timeout 5s make qemu </dev/null > "$LAB5_RUN/hello.log" 2>&1`，超时退出码为 124 时仍需用日志判定是否在超时前通过。

保持评分所用的 1234 端口空闲，在 `"$LAB5_RUN/code"` 串行执行四轮。`DEBUG_GRADE` 是原有宏，从外层传入，让评分脚本首次构建内核时也启用原有计时结束点。`LAB5_COW=0` 选择普通页复制，省略时使用默认 COW。`GRADE_TMP` 为每轮分配独立的注入目录，评分本身会在成功后清理该目录。

```bash
cd "$LAB5_RUN/code"
(
    set -e -o pipefail
    for round in 1 2; do
        make grade DEFS='-DDEBUG_GRADE -DLAB5_COW=0' \
            GRADE_TMP="$LAB5_RUN/grade-plain-$round" 2>&1 | tee "$LAB5_RUN/grade-plain-$round.log"
        rg -x 'Total Score: 130/130' "$LAB5_RUN/grade-plain-$round.log"
        make grade DEFS=-DDEBUG_GRADE \
            GRADE_TMP="$LAB5_RUN/grade-cow-$round" 2>&1 | tee "$LAB5_RUN/grade-cow-$round.log"
        rg -x 'Total Score: 130/130' "$LAB5_RUN/grade-cow-$round.log"
    done
)
```

评分覆盖 13 个用户程序和注入的内核检查。失败时，先从本轮日志找 `WRONG` 与缺失的具体行，再用 `ls -a "$LAB5_RUN/grade-plain-1"` 或相应目录查看 `.exit.log` 等串口文件。`ss -ltn 'sport = :1234'` 可确认端口是否被上一轮的 QEMU 占用。评分后应重新 `make clean` 再构建调试或手动运行版本，以免混用编译宏。

## 3. 扩展用例与系统调用探针

继续在临时副本的 `code/`。`make build-程序名` 选择本次启动的内嵌用户 ELF，`make qemu` 负责启动。先构建一次，再串行选择各程序。下面的函数检查用例结束、内存回收以及意外 panic，串口原始日志留在复现目录中。

```bash
cd "$LAB5_RUN/code"
make clean
make -j"$(nproc)" 2>&1 | tee "$LAB5_RUN/build-cases.log"

run_lab5_case() {
    local program=$1 rc=0 log="$LAB5_RUN/$1.log"
    make -j"$(nproc)" "build-$program" >>"$LAB5_RUN/build-cases.log" 2>&1 || return
    timeout 5s make qemu </dev/null >"$log" 2>&1 || rc=$?
    if [ "$rc" -ne 0 ] && [ "$rc" -ne 124 ]; then
        cat "$log"
        return "$rc"
    fi
    rg -F 'all user-mode processes have quit.' "$log" &&
        rg -F 'init check memory pass.' "$log" &&
        ! rg -i 'kernel panic|user panic' "$log"
}

(
    set -e
    for program in hello fork_isolation forktree waitkill cow_multi cow_wait cow_readonly pgdir; do
        run_lab5_case "$program"
    done
    rg -F 'hello pass.' "$LAB5_RUN/hello.log"
    rg -F 'fork isolation pass.' "$LAB5_RUN/fork_isolation.log"
    test "$(rg -c "^[[:xdigit:]]{4}: I am '[01]*'\r?$" "$LAB5_RUN/forktree.log")" -eq 31
    rg -F 'kill parent ok.' "$LAB5_RUN/waitkill.log"
    rg -F 'kill child1 ok.' "$LAB5_RUN/waitkill.log"
    rg -F 'cow multi and reclaim pass.' "$LAB5_RUN/cow_multi.log"
    rg -F 'cow wait pass.' "$LAB5_RUN/cow_wait.log"
    rg -F 'cow readonly pass.' "$LAB5_RUN/cow_readonly.log"
    rg -F 'pgdir pass.' "$LAB5_RUN/pgdir.log"
)
```

额外探针先把同一次构建的 `hello` ELF 转成 C 字节数组，再让它成为 `exec` 的输入。探针源码和生成头文件只复制到临时构建树。它还检查单字符输出、批量输出计数、跨栈保护页的读取拒绝和超长请求。

```bash
cd "$LAB5_RUN/code"
(
    set -e
    make build-hello
    python3 - obj/__user_hello.out user/c2_probe_elf.h <<'PY'
from pathlib import Path
import sys

image = Path(sys.argv[1]).read_bytes()
rows = (", ".join(map(str, image[i:i + 24])) for i in range(0, len(image), 24))
Path(sys.argv[2]).write_text(",\n".join(rows) + "\n")
PY
    cp "$LAB5_RUN/report/records/c2-c3/syscall-probe.c" user/c2_probe.c
    run_lab5_case c2_probe
    python3 - "$LAB5_RUN/c2_probe.log" <<'PY'
from pathlib import Path
import sys

lines = Path(sys.argv[1]).read_text().splitlines()
expected = (
    "[console batch]",
    "long:" + "0" * 256 + "1:end",
    "c2 syscall and kill checks pass.",
    "I am process 2.",
    "hello pass.",
)
for line in expected:
    if line not in lines:
        raise SystemExit(f"Missing output: {line}")
    print(line)
PY
)
```

`I am process 2.` 表明换入 `hello` 后保留了原 PID。若需单独复测 fork 的 PTE、引用计数、首次写入和分配失败路径，可从**仓库根目录**运行任务 A 的历史探针。探针使用它自己的干净构建目录。 [历史探针设计与结果](task-a.md)

```bash
bash report/records/task-a/probe.sh d966b43 eager
bash report/records/task-a/probe.sh 7405c99 cow
bash report/records/task-a/probe.sh 7405c99 eager
```

## 4. 单 GDB 观察 ucore 的一次系统调用

### 构建 `hello` 并提取本次地址

在 `"$LAB5_RUN/code"` 执行。`readelf` 给出用户入口，`objdump` 选出批量输出封装里的 `ecall` 和内核的 `sret`，`nm` 取得内核分发地址。GDB 的便利变量文件供客体和宿主共用，用户返回点为 `ecall+4`。

```bash
(
    set -e -o pipefail
    cd "$LAB5_RUN/code"
    make clean
    make -j"$(nproc)" build-hello
    user_entry=$(riscv64-unknown-elf-readelf -h obj/__user_hello.out |
        awk '/Entry point address/ {print $NF}')
    ecall_pc=$(riscv64-unknown-elf-objdump -d --disassemble=sys_console_write obj/__user_hello.out |
        awk '$NF == "ecall" {sub(/:$/, "", $1); print "0x" $1}')
    sret_pc=$(riscv64-unknown-elf-objdump -d bin/kernel |
        awk '$NF == "sret" {sub(/:$/, "", $1); print "0x" $1}')
    kernel_syscall=$(riscv64-unknown-elf-nm -n bin/kernel |
        awk '$NF == "syscall" && $2 == "T" {print "0x" $1}')
    for address in "$user_entry" "$ecall_pc" "$sret_pc" "$kernel_syscall"; do
        [[ "$address" =~ ^0x[[:xdigit:]]+$ ]] || { printf '地址解析失败：%s\n' "$address"; exit 1; }
    done
    cat > ../debug-addresses.gdb <<EOF
set \$user_entry = $user_entry
set \$ecall_pc = $ecall_pc
set \$resume_pc = \$ecall_pc + 4
set \$sret_pc = $sret_pc
set \$kernel_syscall = $kernel_syscall
EOF
    cat ../debug-addresses.gdb
)
```

### 终端 A：启动等待连接的 QEMU

新终端先设置同一个 `LAB5_RUN` 和 `LAB5_QEMU`，然后进入 `code/`。`-S` 在复位位置暂停，`-gdb` 只在本机 12346 端口接受连接。串口保存到 `single-serial.log`。

```bash
cd "$LAB5_RUN/code"
"$LAB5_QEMU" -machine virt -m 128M -smp 1 -display none -monitor none \
    -serial file:../single-serial.log -bios default \
    -device loader,file=bin/ucore.img,addr=0x80200000 -gdb tcp:127.0.0.1:12346 -S
```

### 终端 B：连接客体并定位 `ecall`

在另一个终端设置同一个 `LAB5_RUN`，进入 `code/` 后启动客体 GDB。下一个代码块的命令都在 `(gdb)` 提示符执行。到 `forkrets` 时 ELF 已经装入且用户页表已启用，这时加载 `hello` 的符号。

```bash
cd "$LAB5_RUN/code"
riscv64-unknown-elf-gdb -nx -q bin/kernel
```

```gdb
set pagination off
set confirm off
set logging file ../single-guest.gdb.log
set logging on
set architecture riscv:rv64
source ../debug-addresses.gdb
target remote 127.0.0.1:12346
tbreak *forkrets if ((struct trapframe *)$a0)->epc == $user_entry
continue
add-symbol-file obj/__user_hello.out
tbreak *$ecall_pc
continue
x/i $pc
info registers pc a0 a1 a2 a3 a4 a5 sp
x/15cb $a1
set $user_sp = $sp
```

`a0=29` 是 `SYS_console_write`，`a1` 指向用于输出的缓冲区，`a2=15`。检查缓冲区的 15 个字节组成 `Hello world!!.\n`。在用户态的断点只查看通用寄存器，特权 CSR 到 S 态后读取。

### 终端 B：穿过陷阱并检查返回

```gdb
si
x/i $pc
info registers scause sepc sstatus sscratch sp
p/x $sstatus & 0x100
tbreak *$kernel_syscall
continue
p/x current->tf->epc
p/x current->tf->cause
p/x current->tf->gpr.sp
p/d current->tf->gpr.a0
p/d current->tf->gpr.a2
tbreak *$sret_pc if $sepc == $resume_pc
continue
x/i $pc
info registers sepc sstatus sscratch sp a0
p/x $sstatus & 0x122
tbreak *$resume_pc
continue
x/i $pc
info registers pc sp a0
p $sp == $user_sp
detach
set logging off
quit
```

`si` 穿过 `ecall` 后应看到 `scause=8`、`sepc=ecall` 和 `SPP=0`。检查分发入口时，陷阱帧的 `epc` 已前移 4 字节。`sret` 前，`sstatus & 0x122` 应为 `0x20`，即 `SPIE=1`、`SPP=0`、`SIE=0`。`sscratch` 此时保存内核栈顶，`sp` 已恢复为用户栈。返回点应满足 `pc=ecall+4`、`a0=15` 且用户 `sp` 与调用前相等。

分离 GDB 后，在任意终端确认用户程序正常跑完，再回到终端 A 按 Ctrl+C 退出 QEMU。

```bash
rg -F -e 'Hello world!!.' -e 'hello pass.' -e 'init check memory pass.' \
    "$LAB5_RUN/single-serial.log"
```

## 5. 双 GDB 同时观察 QEMU 和 ucore

继续使用上一节生成的镜像和地址文件。QEMU 进程启动一次，整个实验过程中观察同一个 `ecall`。先确保上一节的 QEMU 已退出，`ss -ltn 'sport = :12346'` 无监听进程。

### 终端 A：宿主 GDB 启动带符号的 QEMU

```bash
cd "$LAB5_RUN/code"
gdb -nx -q --args "$LAB5_QEMU" -L "$LAB5_QEMU_SOURCE/pc-bios" -machine virt \
    -m 128M -smp 1 -display none -monitor none -serial file:../dual-serial.log \
    -bios default -device loader,file=bin/ucore.img,addr=0x80200000 \
    -gdb tcp:127.0.0.1:12346 -S
```

```gdb
set pagination off
set confirm off
set logging file ../dual-host.gdb.log
set logging on
source ../debug-addresses.gdb
run
```

### 终端 B：客体 GDB 停在 `ecall`

重做第 4 节“连接客体并定位 `ecall`”，把日志文件改为 `../dual-guest.gdb.log`。观测 `a0`、`a1`、`a2` 后停在 `ecall`，此时先切到终端 A。

### 终端 A 和 B：追踪 `ecall` 的翻译与异常委托

在终端 A 按 Ctrl+C 暂停宿主进程，输入以下命令。条件将三个断点限制在同一个用户 `ecall`。宿主 `continue` 后，切换到终端 B 执行 `si`。

```gdb
tbreak generate_exception if ctx->base.pc_next == $ecall_pc && excp == 8
tbreak helper_raise_exception if env->pc == $ecall_pc && exception == 8
tbreak riscv_cpu_do_interrupt if ((RISCVCPU *)cs)->env.pc == $ecall_pc && cs->exception_index == 8
continue
```

终端 B 的 `si` 等待 QEMU 完成这条指令。回到终端 A，三个断点依次命中。在每个断点输入对应一组命令，组末的 `continue` 会让宿主运行到下一处。

```gdb
bt 4
p/x ctx->base.pc_next
p excp
continue
```

```gdb
bt 4
p/x env->pc
p env->priv
p exception
continue
```

```gdb
bt 4
set $trap_env = &((RISCVCPU *)cs)->env
p/x $trap_env->pc
p $trap_env->priv
p/x $trap_env->medeleg
p (($trap_env->medeleg >> 8) & 1)
p/x $trap_env->stvec
continue
```

第一处回溯在 `trans_ecall` 和 `decode_insn32` 路径上。TCG 生成的是宿主代码里的异常 helper 调用，运行该翻译块后才到第二处。第三处根据 `medeleg` 第 8 位把 U 态 ecall 委托给 S 态，随后写入陷阱 CSR 并进入 `stvec`。终端 B 的 `si` 返回时即可用 `scause` 和 `sepc` 印证。 [QEMU 4.1.1 特权指令翻译](https://github.com/qemu/qemu/blob/v4.1.1/target/riscv/insn_trans/trans_privileged.inc.c) · [RISC-V 陷阱委托](https://github.com/qemu/qemu/blob/v4.1.1/target/riscv/cpu_helper.c)

### 终端 A 和 B：追踪 `sret`

终端 B 按第 4 节检查陷入后的寄存器、内核分发和 `sret` 前状态。设置 `tbreak *$resume_pc` 后保持客体暂停。切到终端 A 按 Ctrl+C，然后布置返回断点。`op_helper.c:101` 对应此版本的 `helper_sret` 完成模式和状态更新后的返回行。

```gdb
set $ret_env = (CPURISCVState *)0
tbreak trans_sret if ctx->base.pc_next == $sret_pc
tbreak helper_sret if env->sepc == $resume_pc
tbreak op_helper.c:101 if $ret_env != 0
continue
```

终端 B 执行 `continue`。终端 A 依次在三个断点处执行以下各组命令。

```gdb
bt 4
p/x ctx->base.pc_next
continue
```

```gdb
bt 4
set $ret_env = env
p/x env->sepc
p env->priv
p/x env->mstatus
p/d env->gpr[10]
continue
```

```gdb
p/x $ret_env->sepc
p $ret_env->priv
p/x $ret_env->mstatus
p/d $ret_env->gpr[10]
continue
```

`trans_sret` 生成对 `helper_sret` 的调用。执行 helper 时，`env->priv` 从 1 变为 0，依据 `SPP` 和 `SPIE` 恢复特权级和中断使能，使用 `sepc` 作为返回地址。回到终端 B，检查 `pc`、`sp`、`a0` 后执行 `detach`、`set logging off`、`quit`。待串口出现内存回收标记后，在宿主 GDB 按 Ctrl+C，执行 `kill`、`set logging off`、`quit`。 [QEMU 4.1.1 的 `helper_sret`](https://github.com/qemu/qemu/blob/v4.1.1/target/riscv/op_helper.c#L74)

```bash
rg -F -e 'Hello world!!.' -e 'hello pass.' -e 'init check memory pass.' \
    "$LAB5_RUN/dual-serial.log"
```

### 常见停点问题

- `No source file named user/libs/syscall.c`。先检查是否用 `build-hello` 构建并在 `forkrets` 加载同一构建生成的 `obj/__user_hello.out`。
- `Cannot insert breakpoint` 或读取 CSR 返回 `E14`。先从 U 态用 `si` 进入 S 态，再设置内核地址断点或读取特权 CSR。用临时断点依次观察两种特权级。
- 宿主 GDB 报 `No symbol` 或 `optimized out`。用第 1 节的 `info address` 确认带调试符号的 QEMU。在 `trans_ecall` 被内联时，使用 `generate_exception` 的入口及回溯。源码目录移动后，在宿主 GDB 使用 `set substitute-path <旧源码目录> <现源码目录>`。
- 终端 B 的 `si` 或 `continue` 等待很久。查看终端 A 是否命中宿主断点，按步骤查看现场并继续。若 QEMU 提示地址被占用，先用 `ss -ltn 'sport = :12346'` 核对上一轮是否还在运行。
- 实测中的用户入口、陷阱地址和栈指针可作为对照，每次复现以当前 ELF 和寄存器为准。C1 的 S 态和 U 态异常返回探针，以及旧版 `putc('H')` 双 GDB 记录可用于交叉阅读。 [C1 复现](c1-reproduction.md) · [历史 C2/C3 实验](c2-c3.md) · [收尾实测记录](records/closeout-results.txt)
