	.def	@feat.00;
	.scl	3;
	.type	0;
	.endef
	.globl	@feat.00
@feat.00 = 0
	.att_syntax
	.file	"LLVMDialectModule"
	.def	build_tree;
	.scl	3;
	.type	32;
	.endef
	.text
	.p2align	4                               # -- Begin function build_tree
build_tree:                             # @build_tree
.seh_proc build_tree
# %bb.0:
	pushq	%r15
	.seh_pushreg %r15
	pushq	%r14
	.seh_pushreg %r14
	pushq	%rsi
	.seh_pushreg %rsi
	pushq	%rdi
	.seh_pushreg %rdi
	pushq	%rbx
	.seh_pushreg %rbx
	subq	$80, %rsp
	.seh_stackalloc 80
	.seh_endprologue
	movq	%rdx, %rbx
	movq	%rcx, %rdi
	callq	nrq_gc_root_frame_begin
	movq	%rax, %rsi
	movq	$0, 56(%rsp)
	movq	$0, 48(%rsp)
	leaq	56(%rsp), %r14
	movq	%r14, 64(%rsp)
	leaq	48(%rsp), %r15
	movq	%r15, 72(%rsp)
	leaq	.Lnrq_gc_roots_2_8_8_1_0_8_1_0(%rip), %r8
	leaq	64(%rsp), %rcx
	movl	$2, %edx
	callq	nrq_gc_root_register_frame_static
	movq	$2, 32(%rsp)
	leaq	.Lnrq_gc_layout_0_8(%rip), %r9
	movl	$1, %edx
	movl	$24, %r8d
	movq	%r14, %rcx
	callq	nrq_gc_allocate_array_typed_rooted
	movq	%rax, %r14
	movq	$0, 48(%rsp)
	movq	%r15, %rcx
	movq	%rax, %rdx
	callq	nrq_gc_root_store
	movq	%rbx, 16(%r14)
	testq	%rdi, %rdi
	jle	.LBB0_2
# %bb.1:
	decq	%rdi
	leaq	(%rbx,%rbx), %rdx
	movq	%rdi, %rcx
	callq	build_tree
	movq	%rax, %r14
	movq	48(%rsp), %rcx
	movq	%rax, %rdx
	callq	nrq_gc_root_store
	leaq	1(%rbx,%rbx), %rdx
	movq	%rdi, %rcx
	callq	build_tree
	movq	%rax, %rdi
	movq	%r14, %rcx
	callq	nrq_gc_unpin
	movq	48(%rsp), %rcx
	addq	$8, %rcx
	movq	%rdi, %rdx
	callq	nrq_gc_root_store
	movq	%rdi, %rcx
	callq	nrq_gc_unpin
.LBB0_2:
	movq	48(%rsp), %rdi
	movq	%rdi, %rcx
	callq	nrq_gc_pin_transfer
	movq	%rsi, %rcx
	callq	nrq_gc_root_frame_end
	movq	%rdi, %rax
	.seh_startepilogue
	addq	$80, %rsp
	popq	%rbx
	popq	%rdi
	popq	%rsi
	popq	%r14
	popq	%r15
	.seh_endepilogue
	retq
	.seh_endproc
                                        # -- End function
	.def	sum_tree;
	.scl	3;
	.type	32;
	.endef
	.p2align	4                               # -- Begin function sum_tree
sum_tree:                               # @sum_tree
# %bb.0:
	pushq	%rsi
	pushq	%rdi
	pushq	%rbx
	subq	$32, %rsp
	movq	%rcx, %rsi
	testq	%rdx, %rdx
	je	.LBB1_1
# %bb.3:                                # %tailrecurse.preheader
	movq	%rdx, %rdi
	decq	%rdi
	xorl	%ebx, %ebx
	.p2align	4
.LBB1_4:                                # %tailrecurse
                                        # =>This Inner Loop Header: Depth=1
	movq	(%rsi), %rcx
	addq	16(%rsi), %rbx
	movq	%rdi, %rdx
	callq	sum_tree
	movq	8(%rsi), %rsi
	addq	%rbx, %rax
	addq	$-1, %rdi
	movq	%rax, %rbx
	jb	.LBB1_4
	jmp	.LBB1_2
.LBB1_1:
	xorl	%eax, %eax
.LBB1_2:                                # %common.ret
	addq	16(%rsi), %rax
	addq	$32, %rsp
	popq	%rbx
	popq	%rdi
	popq	%rsi
	retq
                                        # -- End function
	.def	main;
	.scl	2;
	.type	32;
	.endef
	.globl	main                            # -- Begin function main
	.p2align	4
main:                                   # @main
.seh_proc main
# %bb.0:                                # %.backedge27.2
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
	subq	$56, %rsp
	.seh_stackalloc 56
	.seh_endprologue
	callq	nrq_runtime_abi_v1_production
	callq	nrq_gc_mutator_enter
	callq	nrq_gc_root_frame_begin
	movq	%rax, 48(%rsp)                  # 8-byte Spill
	movq	$0, 40(%rsp)
	leaq	.Lnrq_gc_layout_0(%rip), %r8
	leaq	40(%rsp), %rsi
	movl	$8, %edx
	movl	$1, %r9d
	movq	%rsi, %rcx
	callq	nrq_gc_root_register_typed
	callq	nrq_gc_disable
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %rdi
	movl	$20, %ecx
	movl	$1, %edx
	callq	build_tree
	movq	%rax, %r13
	movq	$0, 40(%rsp)
	movq	%rsi, %rcx
	movq	%rax, %rdx
	callq	nrq_gc_root_store
	callq	nrq_time_now_ms
	movq	%rax, %r15
	callq	nrq_time_now_ms
	movq	%rax, %r14
	movq	40(%rsp), %rcx
	movl	$20, %edx
	callq	sum_tree
	movq	%rax, %rbx
	callq	nrq_time_now_ms
	movq	%rax, %r12
	movq	%r13, %rcx
	callq	nrq_gc_unpin
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	callq	nrq_gc_collect
	leaq	.L__nrq_str_0(%rip), %rcx
	movl	$4, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_1(%rip), %rcx
	movl	$14, %edx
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
	movl	$2097151, %ecx                  # imm = 0x1FFFFF
	callq	nrq_print_int
	leaq	.L__nrq_str_5(%rip), %rcx
	movl	$14, %edx
	callq	nrq_print_string
	movl	$3, %ecx
	callq	nrq_print_int
	leaq	.L__nrq_str_6(%rip), %rcx
	movl	$13, %edx
	callq	nrq_print_string
	movl	$5, %ecx
	callq	nrq_print_int
	leaq	.L__nrq_str_7(%rip), %rcx
	movl	$14, %edx
	callq	nrq_print_string
	movl	$5, %ecx
	callq	nrq_print_int
	leaq	.L__nrq_str_8(%rip), %rcx
	movl	$8, %edx
	callq	nrq_print_string
	subq	%rdi, %r15
	movq	%r15, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_9(%rip), %rcx
	movl	$11, %edx
	callq	nrq_print_string
	subq	%r14, %r12
	movq	%r12, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_10(%rip), %rcx
	movl	$8, %edx
	callq	nrq_print_string
	movq	%rbx, %rcx
	callq	nrq_print_int
	movl	$46, %r15d
	xorl	%edi, %edi
	leaq	.L__nrq_str_15(%rip), %r12
	jmp	.LBB2_3
	.p2align	4
.LBB2_1:                                #   in Loop: Header=BB2_3 Depth=1
	decq	%r15
.LBB2_2:                                # %.backedge25
                                        #   in Loop: Header=BB2_3 Depth=1
	incq	%rdi
	cmpq	$5, %rdi
	je	.LBB2_17
.LBB2_3:                                # =>This Inner Loop Header: Depth=1
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	movq	%rax, %r13
	callq	nrq_gc_get_live_objects
	callq	nrq_time_now_ms
	movq	%rax, %rbp
	callq	nrq_gc_collect
	cmpq	$2, %r15
	jge	.LBB2_5
# %bb.4:                                # %.backedge.thread
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_safepoint
	callq	nrq_gc_collect
	movl	$60, %r15d
	jmp	.LBB2_7
	.p2align	4
.LBB2_5:                                # %.backedge
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_collect
	cmpq	$2, %r15
	jne	.LBB2_9
# %bb.6:                                #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_safepoint
	movl	$61, %r15d
.LBB2_7:                                # %.backedge.4
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_collect
.LBB2_8:                                # %.backedge.4
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_collect
	callq	nrq_gc_collect
.LBB2_15:                               # %.backedge.4
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_time_now_ms
	movq	%rax, %r14
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	movq	%rax, %rsi
	callq	nrq_gc_get_live_objects
	movq	%rax, %rbx
	movl	$5, %edx
	leaq	.L__nrq_str_12(%rip), %rcx
	callq	nrq_print_string
	movq	%rdi, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_13(%rip), %rcx
	callq	nrq_print_string
	subq	%rbp, %r14
	movq	%r14, %rax
	movabsq	$7378697629483820647, %rcx      # imm = 0x6666666666666667
	imulq	%rcx
	movq	%rdx, %rcx
	shrq	$63, %rcx
	sarq	%rdx
	addq	%rdx, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	leaq	.L__nrq_str_14(%rip), %rcx
	callq	nrq_print_string
	movq	%rbx, %rcx
	callq	nrq_print_uint
	movl	$17, %edx
	movq	%r12, %rcx
	callq	nrq_print_string
	subq	%r13, %rsi
	movq	%rsi, %rcx
	callq	nrq_print_uint
	cmpq	$2, %r15
	jae	.LBB2_1
# %bb.16:                               #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_safepoint
	movl	$64, %r15d
	jmp	.LBB2_2
	.p2align	4
.LBB2_9:                                # %.backedge.1
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_collect
	cmpq	$3, %r15
	jg	.LBB2_11
# %bb.10:                               #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_safepoint
	movl	$62, %r15d
	jmp	.LBB2_8
.LBB2_11:                               # %.backedge.2
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_collect
	cmpq	$4, %r15
	jne	.LBB2_13
# %bb.12:                               #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_safepoint
	movl	$63, %r15d
	callq	nrq_gc_collect
	jmp	.LBB2_15
.LBB2_13:                               # %.backedge.3
                                        #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_collect
	subq	$5, %r15
	jg	.LBB2_15
# %bb.14:                               #   in Loop: Header=BB2_3 Depth=1
	callq	nrq_gc_safepoint
	movl	$64, %r15d
	jmp	.LBB2_15
.LBB2_17:
	leaq	.L__nrq_str_11(%rip), %rcx
	movl	$10, %edx
	callq	nrq_print_string
	movq	40(%rsp), %rax
	movq	16(%rax), %rcx
	callq	nrq_print_int
	movq	48(%rsp), %rcx                  # 8-byte Reload
	callq	nrq_gc_root_frame_end
	callq	nrq_gc_mutator_leave
	xorl	%eax, %eax
	.seh_startepilogue
	addq	$56, %rsp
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
	.p2align	4, 0x0                          # @__nrq_str_15
.L__nrq_str_15:
	.asciz	"COLLECTIONS_DELTA"

.L__nrq_str_14:                         # @__nrq_str_14
	.asciz	"LIVE_AFTER"

.L__nrq_str_13:                         # @__nrq_str_13
	.asciz	"COLLECT_MS"

.L__nrq_str_12:                         # @__nrq_str_12
	.asciz	"ROUND"

.L__nrq_str_11:                         # @__nrq_str_11
	.asciz	"ROOT_VALUE"

.L__nrq_str_10:                         # @__nrq_str_10
	.asciz	"CHECKSUM"

.L__nrq_str_9:                          # @__nrq_str_9
	.asciz	"TRAVERSE_MS"

.L__nrq_str_8:                          # @__nrq_str_8
	.asciz	"BUILD_MS"

.L__nrq_str_7:                          # @__nrq_str_7
	.asciz	"MEASURE_ROUNDS"

.L__nrq_str_6:                          # @__nrq_str_6
	.asciz	"COLLECT_BATCH"

.L__nrq_str_5:                          # @__nrq_str_5
	.asciz	"WARMUP_BATCHES"

.L__nrq_str_4:                          # @__nrq_str_4
	.asciz	"OBJECTS"

.L__nrq_str_3:                          # @__nrq_str_3
	.asciz	"nirqoba"

.L__nrq_str_2:                          # @__nrq_str_2
	.asciz	"IMPL"

.L__nrq_str_1:                          # @__nrq_str_1
	.asciz	"mark_and_sweep"

.L__nrq_str_0:                          # @__nrq_str_0
	.asciz	"TEST"

	.p2align	3, 0x0                          # @nrq_gc_layout_0
.Lnrq_gc_layout_0:
	.zero	8

	.p2align	3, 0x0                          # @nrq_gc_roots_2_8_8_1_0_8_1_0
.Lnrq_gc_roots_2_8_8_1_0_8_1_0:
	.quad	2                               # 0x2
	.quad	8                               # 0x8
	.quad	8                               # 0x8
	.quad	1                               # 0x1
	.quad	0                               # 0x0
	.quad	8                               # 0x8
	.quad	1                               # 0x1
	.quad	0                               # 0x0

	.p2align	3, 0x0                          # @nrq_gc_layout_0_8
.Lnrq_gc_layout_0_8:
	.quad	0                               # 0x0
	.quad	8                               # 0x8

