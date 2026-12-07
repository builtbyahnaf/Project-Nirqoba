	.def	@feat.00;
	.scl	3;
	.type	0;
	.endef
	.globl	@feat.00
@feat.00 = 0
	.att_syntax
	.file	"LLVMDialectModule"
	.def	build_cycles;
	.scl	3;
	.type	32;
	.endef
	.text
	.p2align	4                               # -- Begin function build_cycles
build_cycles:                           # @build_cycles
.seh_proc build_cycles
# %bb.0:
	pushq	%r15
	.seh_pushreg %r15
	pushq	%r14
	.seh_pushreg %r14
	pushq	%r13
	.seh_pushreg %r13
	pushq	%r12
	.seh_pushreg %r12
	pushq	%rsi
	.seh_pushreg %rsi
	pushq	%rdi
	.seh_pushreg %rdi
	pushq	%rbp
	.seh_pushreg %rbp
	pushq	%rbx
	.seh_pushreg %rbx
	subq	$88, %rsp
	.seh_stackalloc 88
	.seh_endprologue
	movl	$64, %r15d
	xorl	%r14d, %r14d
	leaq	48(%rsp), %rsi
	leaq	40(%rsp), %rdi
	leaq	56(%rsp), %rbx
	leaq	.Lnrq_gc_layout_0(%rip), %r12
	jmp	.LBB0_1
	.p2align	4
.LBB0_2:                                #   in Loop: Header=BB0_1 Depth=1
	decq	%r15
.LBB0_3:                                # %.backedge
                                        #   in Loop: Header=BB0_1 Depth=1
	addq	$2, %r14
	cmpq	$1000000, %r14                  # imm = 0xF4240
	je	.LBB0_4
.LBB0_1:                                # =>This Inner Loop Header: Depth=1
	callq	nrq_gc_root_frame_begin
	movq	%rax, %r13
	movq	$0, 48(%rsp)
	movq	$0, 40(%rsp)
	movq	$0, 56(%rsp)
	movq	%rsi, 64(%rsp)
	movq	%rdi, 72(%rsp)
	movq	%rbx, 80(%rsp)
	movl	$3, %edx
	leaq	64(%rsp), %rcx
	leaq	.Lnrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0(%rip), %r8
	callq	nrq_gc_root_register_frame_static
	movq	$1, 32(%rsp)
	movl	$1, %edx
	movl	$16, %r8d
	movq	%rsi, %rcx
	movq	%r12, %r9
	callq	nrq_gc_allocate_array_typed_rooted
	movq	$0, 40(%rsp)
	movq	%rdi, %rcx
	movq	%rax, %rdx
	callq	nrq_gc_root_store
	movq	$1, 32(%rsp)
	movl	$1, %edx
	movl	$16, %r8d
	movq	%rbx, %rcx
	movq	%r12, %r9
	callq	nrq_gc_allocate_array_typed_rooted
	movq	%rax, %rbp
	movq	40(%rsp), %rax
	movq	%r14, 8(%rax)
	leaq	1(%r14), %rax
	movq	%rax, 8(%rbp)
	movq	40(%rsp), %rcx
	movq	%rbp, %rdx
	callq	nrq_gc_root_store
	movq	40(%rsp), %rdx
	movq	%rbp, %rcx
	callq	nrq_gc_root_store
	movq	%r13, %rcx
	callq	nrq_gc_root_frame_end
	cmpq	$2, %r15
	jge	.LBB0_2
# %bb.5:                                #   in Loop: Header=BB0_1 Depth=1
	callq	nrq_gc_safepoint
	movl	$64, %r15d
	jmp	.LBB0_3
.LBB0_4:
	movabsq	$499999500000, %rax             # imm = 0x746A4AE6E0
	.seh_startepilogue
	addq	$88, %rsp
	popq	%rbx
	popq	%rbp
	popq	%rdi
	popq	%rsi
	popq	%r12
	popq	%r13
	popq	%r14
	popq	%r15
	.seh_endepilogue
	retq
	.seh_endproc
                                        # -- End function
	.def	main;
	.scl	2;
	.type	32;
	.endef
	.globl	main                            # -- Begin function main
	.p2align	4
main:                                   # @main
.seh_proc main
# %bb.0:                                # %.backedge.4
	pushq	%r15
	.seh_pushreg %r15
	pushq	%r14
	.seh_pushreg %r14
	pushq	%r13
	.seh_pushreg %r13
	pushq	%r12
	.seh_pushreg %r12
	pushq	%rsi
	.seh_pushreg %rsi
	pushq	%rdi
	.seh_pushreg %rdi
	pushq	%rbp
	.seh_pushreg %rbp
	pushq	%rbx
	.seh_pushreg %rbx
	subq	$40, %rsp
	.seh_stackalloc 40
	.seh_endprologue
	callq	nrq_runtime_abi_v1_production
	callq	nrq_gc_mutator_enter
	callq	nrq_gc_disable
	callq	nrq_gc_collect
	callq	build_cycles
	callq	nrq_gc_collect
	callq	build_cycles
	callq	nrq_gc_collect
	leaq	.L__nrq_str_0(%rip), %rcx
	movl	$4, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_1(%rip), %rcx
	movl	$24, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_2(%rip), %rcx
	movl	$4, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_3(%rip), %rcx
	movl	$7, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_4(%rip), %rcx
	movl	$7, %edx
	callq	nrq_print_string
	movl	$1000000, %ecx                  # imm = 0xF4240
	callq	nrq_print_int
	leaq	.L__nrq_str_5(%rip), %rcx
	movl	$13, %edx
	callq	nrq_print_string
	movl	$2, %ecx
	callq	nrq_print_int
	leaq	.L__nrq_str_6(%rip), %rcx
	movl	$14, %edx
	callq	nrq_print_string
	movl	$5, %ecx
	callq	nrq_print_int
	callq	nrq_time_now_ms
	movq	%rax, %rbx
	callq	build_cycles
	movq	%rax, %r15
	callq	nrq_time_now_ms
	movq	%rax, %rsi
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %r13
	callq	nrq_time_now_ms
	movq	%rax, %rdi
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r14
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %r12
	subq	%rax, %r13
	leaq	.L__nrq_str_7(%rip), %rcx
	movl	$5, %edx
	callq	nrq_print_string
	xorl	%ecx, %ecx
	callq	nrq_print_int
	leaq	.L__nrq_str_8(%rip), %rcx
	movl	$8, %edx
	callq	nrq_print_string
	subq	%rbx, %rsi
	movq	%rsi, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_9(%rip), %rcx
	movl	$10, %edx
	callq	nrq_print_string
	subq	%rdi, %r14
	movq	%r14, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_10(%rip), %rcx
	movl	$8, %edx
	callq	nrq_print_string
	movq	%r15, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_11(%rip), %rcx
	movl	$10, %edx
	callq	nrq_print_string
	movq	%r12, %rcx
	callq	nrq_print_uint
	leaq	.L__nrq_str_12(%rip), %rcx
	movl	$14, %edx
	callq	nrq_print_string
	movq	%r13, %rcx
	shrq	$63, %rcx
	addq	%r13, %rcx
	sarq	%rcx
	callq	nrq_print_int
	callq	nrq_time_now_ms
	movq	%rax, %rsi
	callq	build_cycles
	movq	%rax, %rbp
	callq	nrq_time_now_ms
	movq	%rax, %rdi
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %r13
	callq	nrq_time_now_ms
	movq	%rax, %r14
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r15
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rbx
	subq	%rax, %r13
	movl	$5, %edx
	leaq	.L__nrq_str_7(%rip), %r12
	movq	%r12, %rcx
	callq	nrq_print_string
	movl	$1, %ecx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_8(%rip), %rcx
	callq	nrq_print_string
	subq	%rsi, %rdi
	movq	%rdi, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_9(%rip), %rcx
	callq	nrq_print_string
	subq	%r14, %r15
	movq	%r15, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_10(%rip), %rcx
	callq	nrq_print_string
	movq	%rbp, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_11(%rip), %rcx
	callq	nrq_print_string
	movq	%rbx, %rcx
	callq	nrq_print_uint
	movl	$14, %edx
	leaq	.L__nrq_str_12(%rip), %rcx
	callq	nrq_print_string
	movq	%r13, %rcx
	shrq	$63, %rcx
	addq	%r13, %rcx
	sarq	%rcx
	callq	nrq_print_int
	callq	nrq_time_now_ms
	movq	%rax, %rsi
	callq	build_cycles
	movq	%rax, %rbp
	callq	nrq_time_now_ms
	movq	%rax, %rdi
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %r13
	callq	nrq_time_now_ms
	movq	%rax, %r14
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r15
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rbx
	subq	%rax, %r13
	movl	$5, %edx
	movq	%r12, %rcx
	callq	nrq_print_string
	movl	$2, %ecx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_8(%rip), %rcx
	callq	nrq_print_string
	subq	%rsi, %rdi
	movq	%rdi, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_9(%rip), %rcx
	callq	nrq_print_string
	subq	%r14, %r15
	movq	%r15, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_10(%rip), %rcx
	callq	nrq_print_string
	movq	%rbp, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_11(%rip), %rcx
	callq	nrq_print_string
	movq	%rbx, %rcx
	callq	nrq_print_uint
	movl	$14, %edx
	leaq	.L__nrq_str_12(%rip), %r12
	movq	%r12, %rcx
	callq	nrq_print_string
	movq	%r13, %rcx
	shrq	$63, %rcx
	addq	%r13, %rcx
	sarq	%rcx
	callq	nrq_print_int
	callq	nrq_time_now_ms
	movq	%rax, %rsi
	callq	build_cycles
	movq	%rax, %rbp
	callq	nrq_time_now_ms
	movq	%rax, %rdi
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %r13
	callq	nrq_time_now_ms
	movq	%rax, %r14
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r15
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rbx
	subq	%rax, %r13
	movl	$5, %edx
	leaq	.L__nrq_str_7(%rip), %rcx
	callq	nrq_print_string
	movl	$3, %ecx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_8(%rip), %rcx
	callq	nrq_print_string
	subq	%rsi, %rdi
	movq	%rdi, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_9(%rip), %rcx
	callq	nrq_print_string
	subq	%r14, %r15
	movq	%r15, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_10(%rip), %rcx
	callq	nrq_print_string
	movq	%rbp, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_11(%rip), %rcx
	callq	nrq_print_string
	movq	%rbx, %rcx
	callq	nrq_print_uint
	movl	$14, %edx
	movq	%r12, %rcx
	callq	nrq_print_string
	movq	%r13, %rcx
	shrq	$63, %rcx
	addq	%r13, %rcx
	sarq	%rcx
	callq	nrq_print_int
	callq	nrq_time_now_ms
	movq	%rax, %rsi
	callq	build_cycles
	movq	%rax, %rbp
	callq	nrq_time_now_ms
	movq	%rax, %rdi
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %r13
	callq	nrq_time_now_ms
	movq	%rax, %r14
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r15
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rbx
	subq	%rax, %r13
	movl	$5, %edx
	leaq	.L__nrq_str_7(%rip), %rcx
	callq	nrq_print_string
	movl	$4, %ecx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_8(%rip), %rcx
	callq	nrq_print_string
	subq	%rsi, %rdi
	movq	%rdi, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_9(%rip), %rcx
	callq	nrq_print_string
	subq	%r14, %r15
	movq	%r15, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	leaq	.L__nrq_str_10(%rip), %rcx
	callq	nrq_print_string
	movq	%rbp, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_11(%rip), %rcx
	callq	nrq_print_string
	movq	%rbx, %rcx
	callq	nrq_print_uint
	movl	$14, %edx
	movq	%r12, %rcx
	callq	nrq_print_string
	movq	%r13, %rcx
	shrq	$63, %rcx
	addq	%r13, %rcx
	sarq	%rcx
	callq	nrq_print_int
	callq	nrq_gc_mutator_leave
	xorl	%eax, %eax
	.seh_startepilogue
	addq	$40, %rsp
	popq	%rbx
	popq	%rbp
	popq	%rdi
	popq	%rsi
	popq	%r12
	popq	%r13
	popq	%r14
	popq	%r15
	.seh_endepilogue
	retq
	.seh_endproc
                                        # -- End function
	.section	.rdata,"dr"
.L__nrq_str_12:                         # @__nrq_str_12
	.asciz	"CYCLES_CLEARED"

.L__nrq_str_11:                         # @__nrq_str_11
	.asciz	"LIVE_AFTER"

.L__nrq_str_10:                         # @__nrq_str_10
	.asciz	"CHECKSUM"

.L__nrq_str_9:                          # @__nrq_str_9
	.asciz	"COLLECT_MS"

.L__nrq_str_8:                          # @__nrq_str_8
	.asciz	"BUILD_MS"

.L__nrq_str_7:                          # @__nrq_str_7
	.asciz	"ROUND"

.L__nrq_str_6:                          # @__nrq_str_6
	.asciz	"MEASURE_ROUNDS"

.L__nrq_str_5:                          # @__nrq_str_5
	.asciz	"WARMUP_ROUNDS"

.L__nrq_str_4:                          # @__nrq_str_4
	.asciz	"OBJECTS"

.L__nrq_str_3:                          # @__nrq_str_3
	.asciz	"nirqoba"

.L__nrq_str_2:                          # @__nrq_str_2
	.asciz	"IMPL"

	.p2align	4, 0x0                          # @__nrq_str_1
.L__nrq_str_1:
	.asciz	"cyclic_graph_reclamation"

.L__nrq_str_0:                          # @__nrq_str_0
	.asciz	"TEST"

	.p2align	3, 0x0                          # @nrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0
.Lnrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0:
	.quad	3                               # 0x3
	.quad	11                              # 0xb
	.quad	8                               # 0x8
	.quad	1                               # 0x1
	.quad	0                               # 0x0
	.quad	8                               # 0x8
	.quad	1                               # 0x1
	.quad	0                               # 0x0
	.quad	8                               # 0x8
	.quad	1                               # 0x1
	.quad	0                               # 0x0

	.p2align	3, 0x0                          # @nrq_gc_layout_0
.Lnrq_gc_layout_0:
	.zero	8

