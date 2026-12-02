.text
.globl kernel_thread_entry
kernel_thread_entry:        # void kernel_thread(void)
	move a0, s1    # s1 保存参数，s0 保存线程函数地址（initproc 首次执行时是 init_main）。
	jalr s0

	jal do_exit
