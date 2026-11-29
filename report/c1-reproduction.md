# Lab5 C1 复现记录

## 历史回填与提交

从 `work/lab5/yuhang/refill` 的 `8f371b7` 开始，复用 Lab2、Lab3、Lab4 的已验证实现以及旧 C1 分支的适配。回填前在干净副本构建，首先遇到 `default_pmm.c` 的 `free_list`、`nr_free` 未声明，同时编译器报告 `page_init` 和 trap 处理函数的隐式声明。旧 C1 的 `0f31b87` 在同一工具链下通过干净构建和三档内存启动，作为对照。

| 模板标记 | 历史来源 | 本次提交 | 回填与适配 |
| --- | --- | --- | --- |
| Lab2 · `default_pmm.c` | `ba88bea`、`3e157e1` | `d761912` | 恢复 first-fit 分配、拆分、合并和管理器注册。按 Lab5 头文件导出 `free_area`，沿用模板自检。 |
| Lab2 · `pmm.c` | `ba88bea`、`3e157e1` | `d761912` | 从 DTB 获取物理内存，按 Lab5 的直接映射范围计算上界，预留内核和页描述符，再注册空闲页。 |
| Lab3 · `trap.c` | `007a2b9`、`95c0dd2` | `bd71b04` | 恢复中断分派和时钟重设。S 态断点和非法指令按指令宽度推进 `epc`。U 态的这两类异常交给退出路径。 |
| Lab3 · `trapentry.S` 的 `RESTORE_ALL` | `007a2b9`、`95c0dd2` | `bd71b04`、`ae02ca9` | 恢复 `sstatus`、`sepc` 和通用寄存器，并根据返回特权级维护 `sscratch`。 |
| Lab3 · `trapentry.S` 的 `__alltraps` | `007a2b9`、`95c0dd2` | `bd71b04` | 将保存后的 `sp` 作为 `struct trapframe *` 传给 `trap()`。 |
| Lab4 · `pmm.c` | `ea846f5`、`cf0a17b`、`a955896` | `43cbf60` | 恢复 4 KiB 页映射插入和删除。拒绝把大页当作下一级页表，建立符合 Sv39 的非叶子项，在第二级分配失败时回滚，并检查实际内存范围的内核直接映射。 |
| Lab4 · `proc.c` | `ea846f5`、`cf0a17b`、`7f85533` | `43cbf60` | 恢复内核线程、PCB、内核栈和 idle/init 初始化。采用有界进程名复制，并通过 Lab5 的 `set_links` 维护全局链及父子链。 |
| Lab4 · `switch.S` | `ea846f5`、`cf0a17b` | `43cbf60` | 恢复 `ra`、`sp`、`s0–s11` 的上下文切换。 |
| Lab4 · `sched.c` | `ea846f5`、`cf0a17b` | `43cbf60` | 恢复轮转选择可运行进程的逻辑，复用模板的 `wakeup_proc`。 |

`ae02ca9` 延续旧 C1 的 `9d9c61b` 和 `6273bdf`。返回 S 态时 `sscratch=0`。返回 U 态时，`sscratch` 保存陷阱帧末端的内核栈顶，供 `SAVE_ALL` 在下次陷入时换栈。`forkrets` 在换栈前关闭当前 SIE，`RESTORE_ALL` 在写入 `sscratch` 前也确保 SIE 为 0，最后恢复目标 `sp` 并由 `sret` 按 SPIE 恢复中断状态。

`bf84a58` 给模板 syscall 分发表和计数宏加了编译隔离。表项引用 C2 才会定义的处理器，C2 接通分发时移除 `#if 0`。逐提交对比确认原有注释文本和顺序均保留，唯一新增的一行紧接着 `trap()` 的 `iret` 说明，注明 RISC-V 使用 `sret`。9 处历史标记均保留在原来的代码位置，`git diff --check 8f371b7..bf84a58` 通过。

## 干净构建与启动

使用 SiFive RISC-V GCC 10.2.0、QEMU 4.1.1、QEMU 默认 OpenSBI 0.4 和 SiFive GDB 10.1。以下 Bash 命令从仓库根目录执行，日志留在临时目录。

```bash
set -e -o pipefail
c1_repro=$(mktemp -d /tmp/lab5-c1.XXXXXX)
printf 'C1 logs: %s\n' "$c1_repro"
git archive --format=tar bf84a58 code | tar -xf - -C "$c1_repro"
cd "$c1_repro/code"

make -j4 > ../build-clean.log 2>&1
test -s bin/kernel
test -s bin/ucore.img

for mib in 64 128 256; do
    c1_boot_log="../boot-$mib.log"
    timeout 15s qemu-system-riscv64 -machine virt -m "$mib" -nographic -bios default \
        -device loader,file=bin/ucore.img,addr=0x80200000 </dev/null > "$c1_boot_log" 2>&1
    case "$mib" in 64) c1_managed_end=84000000 ;; *) c1_managed_end=88000000 ;; esac
    rg -Fq "Managed physical memory end: 0x00000000$c1_managed_end" "$c1_boot_log"
    for marker in 'check_alloc_page() succeeded' 'check_pgdir() succeeded' \
        'check_boot_pgdir() succeeded' 'kmalloc_init() succeeded' \
        'check_vma_struct() succeeded' 'check_vmm() succeeded' \
        'setup timer interrupts' 'this initproc, pid = 1' 'process exit!!.'; do
        rg -Fq "$marker" "$c1_boot_log"
    done
done

timeout 15s make qemu </dev/null > ../make-qemu.log 2>&1
rg -F 'this initproc, pid = 1' ../make-qemu.log
```

构建退出码为 0，生成 `bin/kernel` 和 `bin/ucore.img`。构建输出有模板原有的两处警告，分别是 `kmalloc.c:92` 的 `kva2page` 参数类型和 `testbss.c:29` 的数组越界用例。

| QEMU 内存 | DTB 物理内存上界 | 实际管理上界 | 初始空闲页 | 结果 |
| --- | --- | --- | ---: | --- |
| 64 MiB | `0x84000000` | `0x84000000` | 15446 | 自检通过，调度到 PID 1 |
| 128 MiB | `0x88000000` | `0x88000000` | 31574 | 自检通过，调度到 PID 1 |
| 256 MiB | `0x90000000` | `0x88000000` | 31574 | 自检通过，调度到 PID 1 |

256 MiB 配置的内存管理上界受 Lab5 `KERNTOP` 限制。页表自检覆盖大页保护、更新同页权限时引用计数不变、分配失败回滚和 4 KiB 页的别名读写。进程初始化断言可通过 PID 找到 init，且 idle 与 init 的父子关系正确。三次 QEMU 启动和 `make qemu` 均以 0 退出。128 MiB 的关键串口输出如下。

```text
Page descriptors: PA [0x00000000802aa000, 0x00000000804aa000)
Free physical pages: [0x00000000804aa000, 0x0000000088000000), 31574 pages
check_alloc_page() succeeded!
check_pgdir() succeeded!
check_boot_pgdir() succeeded!
kmalloc_init() succeeded!
check_vma_struct() succeeded!
check_vmm() succeeded.
++ setup timer interrupts
this initproc, pid = 1, name = "init"
    process exit!!.
```

PID 1 的内核线程正常返回后进入历史 `do_exit` 占位并关机。用户地址空间复制、ELF 加载、等待回收、syscall 分发及全量 `make grade` 属于 A、B、C2 合入后的联调。

## S 态与 U 态异常返回

继续在上述临时副本的 `code` 目录执行。探针依次触发 S 态的压缩断点和 32 位非法指令，再构造带独立内核栈和用户栈的 U 态陷阱帧。用户代码在 `UTEXT` 循环等待时钟中断。探针主动设置当前 SIE 和构造帧的 SIE，分别检查 `forkrets` 换栈前和 `RESTORE_ALL` 返回前的屏蔽。

```bash
cat > ../inject-probe.py <<'PY'
from pathlib import Path

path = Path("kern/process/proc.c")
source = path.read_text()
header = "#include <proc.h>\n"
entry = "init_main(void *arg)\n{\n"
assert source.count(header) == source.count(entry) == 1
probe = """    clear_csr(sstatus, SSTATUS_SIE);
    asm volatile(".2byte 0x9002");
    asm volatile(".4byte 0x0000007b");

    struct Page *text = pgdir_alloc_page(boot_pgdir_va, UTEXT, PTE_U | PTE_R | PTE_X);
    assert(text != NULL);
    *(uint32_t *)page2kva(text) = 0x0000006f;
    assert(pgdir_alloc_page(boot_pgdir_va, USTACKTOP - PGSIZE,
                            PTE_U | PTE_R | PTE_W) != NULL);
    asm volatile("fence.i" ::: "memory");

    static char probe_stack[KSTACKSIZE] __attribute__((aligned(16)));
    struct trapframe *frame = (struct trapframe *)(probe_stack + KSTACKSIZE) - 1;
    frame->epc = UTEXT;
    frame->gpr.sp = USTACKTOP;
    frame->gpr.t0 = 0x13579bdf;
    frame->gpr.s1 = 0x2468ace0;
    frame->status = (read_csr(sstatus) & ~SSTATUS_SPP) | SSTATUS_SPIE | SSTATUS_SIE;

    clock_set_next_event();
    set_csr(sstatus, SSTATUS_SIE);
    forkrets(frame);

"""
path.write_text(source.replace(header, header + "#include <clock.h>\n", 1)
                      .replace(entry, entry + probe, 1))
PY
python3 ../inject-probe.py
make -j4 > ../build-probe.log 2>&1

cat > ../return.gdb <<'GDB'
set pagination off
set confirm off
set breakpoint always-inserted on
target remote 127.0.0.1:12475

define check_supervisor_return
  if $pc != (unsigned long)&trap
    quit 1
  end
  set $frame = (struct trapframe *)$a0
  set $saved_pc = $frame->epc
  set $saved_sp = $frame->gpr.sp
  set $next_pc = $saved_pc + $arg1
  printf "S trap cause=%lx epc=%lx sp=%lx sscratch=%lx status=%lx\n", $frame->cause, $saved_pc, $saved_sp, $sscratch, $frame->status
  if $frame->cause != $arg0 || ($frame->status & 0x122) != 0x100 || $sscratch != 0
    quit 1
  end
  continue
  if $pc != $sret_pc || $sp != $saved_sp || $sepc != $next_pc || $sscratch != 0 || ($sstatus & 0x122) != 0x100
    quit 1
  end
  si
  printf "S resumed pc=%lx sp=%lx status=%lx\n", $pc, $sp, $sstatus
  if $pc != $next_pc || $sp != $saved_sp || ($sstatus & 0x102) != 0
    quit 1
  end
end

define check_user_return
  printf "U sret target=%lx sp=%lx sscratch=%lx status=%lx\n", $sepc, $sp, $sscratch, $sstatus
  if $pc != $sret_pc || $sepc != 0x800000 || $sp != 0x80000000 || $sscratch != $kernel_top || ($sstatus & 0x122) != 0x20
    quit 1
  end
  disable 3
  si
  printf "U resumed pc=%lx sp=%lx t0=%lx s1=%lx\n", $pc, $sp, $t0, $s1
  if $pc != 0x800000 || $sp != 0x80000000 || $t0 != 0x13579bdf || $s1 != 0x2468ace0
    quit 1
  end
end

hbreak *init_main
continue
printf "S init entry status=%lx sscratch=%lx\n", $sstatus, $sscratch
if ($sstatus & 0x102) != 2 || $sscratch != 0
  quit 1
end
delete 1
hbreak *trap
hbreak *$sret_pc
continue
check_supervisor_return 3 2
continue
check_supervisor_return 2 4

condition 2 (((struct trapframe *)$a0)->status & 0x100) == 0
disable 3
hbreak *forkrets
continue
set $frame = (struct trapframe *)$a0
set $kernel_top = (unsigned long)($frame + 1)
set $caller_sp = $sp
printf "forkrets entry status=%lx synthetic status=%lx\n", $sstatus, $frame->status
if ($sstatus & 2) != 2 || ($frame->status & 0x122) != 0x22 || $sscratch != 0
  quit 1
end
si
printf "forkrets after mask status=%lx sp=%lx\n", $sstatus, $sp
if ($sstatus & 2) != 0 || $sp != $caller_sp
  quit 1
end
delete 4
enable 3
continue
check_user_return

continue
set $frame = (struct trapframe *)$a0
set $old_ticks = ticks
printf "U trap cause=%lx epc=%lx frame=%lx saved_sp=%lx sscratch=%lx status=%lx ticks=%lu\n", $frame->cause, $frame->epc, $a0, $frame->gpr.sp, $sscratch, $frame->status, ticks
if $frame->cause != 0x8000000000000005 || $frame->epc != 0x800000 || $frame->gpr.sp != 0x80000000 || $sp != $a0 || (unsigned long)($frame + 1) != $kernel_top || $sscratch != 0 || ($frame->status & 0x122) != 0x20
  quit 1
end
enable 3
continue
printf "U return ticks=%lu\n", ticks
if ticks != $old_ticks + 1
  quit 1
end
check_user_return
delete breakpoints
printf "C1 trap round trip passed\n"
detach
quit
GDB

c1_sret_pc=$(riscv64-unknown-elf-objdump -d bin/kernel | awk '/[[:space:]]sret([[:space:]]|$)/ {sub(/:$/, "", $1); print "0x" $1}')
test "$(printf '%s\n' "$c1_sret_pc" | wc -w)" = 1

c1_qemu_pid=
cleanup_qemu() {
    if test -n "$c1_qemu_pid"; then
        kill "$c1_qemu_pid" 2>/dev/null || true
        wait "$c1_qemu_pid" 2>/dev/null || true
    fi
}
trap cleanup_qemu EXIT

for run in 1 2 3; do
    qemu-system-riscv64 -machine virt -nographic -bios default \
        -device loader,file=bin/ucore.img,addr=0x80200000 \
        -S -gdb tcp:127.0.0.1:12475 </dev/null > "../qemu-$run.log" 2>&1 &
    c1_qemu_pid=$!
    sleep 0.3
    timeout 25s riscv64-unknown-elf-gdb -nx -batch \
        -ex "set \$sret_pc = $c1_sret_pc" -x ../return.gdb bin/kernel \
        > "../gdb-$run.log" 2>&1 || { cat "../gdb-$run.log" "../qemu-$run.log"; exit 1; }
    rg '^[SU] |^forkrets |round trip passed' "../gdb-$run.log"
    rg -Fxq 'C1 trap round trip passed' "../gdb-$run.log"
    cleanup_qemu
    c1_qemu_pid=
done
```

最初使用的 `0xc0001073` 在本机没有触发课程内核的非法指令异常。改用 QEMU 4.1.1 未实现的 32 位编码 `0x0000007b` 后，实测 `cause=2`。该版本的 GDB stub 在 U 态读取 `sstatus` 返回 `E14`，恢复点断点也需在 S 态安装。脚本在 `sret` 前检查 SPP、SIE 和 SPIE，在 U 态检查 PC、栈和通用寄存器，并在随后的 S 态陷阱帧中复核来源与状态。

| 观测点 | 实测结果 |
| --- | --- |
| S 态内核线程入口 | `sstatus=0x8000000000046002`，SIE 为 1，`sscratch=0`。 |
| S 态压缩断点 | `cause=3`，PC 从 `0xffffffffc02039d6` 前进 2 字节，`sp=0xffffffffc04affe0`。返回前 `SPP=1`、`sscratch=0`。 |
| S 态非法指令 | `cause=2`，PC 从 `0xffffffffc02039d8` 前进 4 字节，恢复同一个内核栈。 |
| `forkrets` 直接进入 U 态 | 入口 SIE 为 1，执行首条指令后 SIE 为 0，`sp` 未变。`sret` 前 `SPP=0`、`SIE=0`、`SPIE=1`，`sscratch=0xffffffffc02ab6c0` 等于探针内核栈顶。 |
| U 态时钟中断与返回 | `cause=0x8000000000000005`，陷进内核后帧地址为 `0xffffffffc02ab5a0`，原用户 `sp=0x80000000`，`sscratch=0`。处理后 `ticks` 从 0 增至 1，`sret` 恢复 `pc=0x800000`、`sp=0x80000000`、`t0=0x13579bdf` 和 `s1=0x2468ace0`。 |

连续三次从复位运行，每次 GDB 都以 0 退出并输出 `C1 trap round trip passed`。内核虚拟地址随链接布局变化，脚本用运行时陷阱帧计算期望内核栈顶。
