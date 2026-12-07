	.def	@feat.00;
	.scl	3;
	.type	0;
	.endef
	.globl	@feat.00
@feat.00 = 0
	.att_syntax
	.file	"LLVMDialectModule"
	.def	measure_round;
	.scl	3;
	.type	32;
	.endef
	.text
	.p2align	4                               # -- Begin function measure_round
measure_round:                          # @measure_round
.seh_proc measure_round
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
	subq	$104, %rsp
	.seh_stackalloc 104
	.seh_endprologue
	movq	%rcx, 96(%rsp)                  # 8-byte Spill
	callq	nrq_time_now_ms
	movq	%rax, 88(%rsp)                  # 8-byte Spill
	callq	nrq_gc_root_frame_begin
	movq	%rax, %rbx
	movq	$0, 56(%rsp)
	movq	$0, 48(%rsp)
	leaq	56(%rsp), %r13
	movq	%r13, 64(%rsp)
	leaq	48(%rsp), %r14
	movq	%r14, 72(%rsp)
	leaq	.Lnrq_gc_roots_2_8_8_1_0_8_1_0(%rip), %r8
	leaq	64(%rsp), %rcx
	movl	$2, %edx
	callq	nrq_gc_root_register_frame_static
	callq	nrq_gc_root_frame_begin
	movq	%rax, %rbp
	movq	$0, 80(%rsp)
	leaq	.Lnrq_gc_layout_0(%rip), %r15
	leaq	80(%rsp), %r12
	movl	$1, %edi
	movl	$8, %edx
	movl	$1, %r9d
	movq	%r12, %rcx
	movq	%r15, %r8
	callq	nrq_gc_root_register_typed
	movq	$1, 32(%rsp)
	movl	$1, %edx
	movl	$16, %r8d
	movq	%r12, %rcx
	movq	%r15, %r9
	callq	nrq_gc_allocate_array_typed_rooted
	movq	%rax, %rsi
	movq	$0, 8(%rax)
	movq	%rax, %rcx
	callq	nrq_gc_pin_transfer
	movq	%rbp, %rcx
	callq	nrq_gc_root_frame_end
	movq	$0, 56(%rsp)
	movq	%r13, %rcx
	movq	%rsi, %rdx
	callq	nrq_gc_root_store
	movq	$0, 48(%rsp)
	movq	%r14, %rcx
	movq	%rsi, %rdx
	callq	nrq_gc_root_store
	movq	%rsi, %rcx
	callq	nrq_gc_unpin
	movl	$64, %ebp
	jmp	.LBB0_1
	.p2align	4
.LBB0_2:                                #   in Loop: Header=BB0_1 Depth=1
	decq	%rbp
.LBB0_3:                                # %.backedge.i
                                        #   in Loop: Header=BB0_1 Depth=1
	incq	%rdi
	cmpq	$1000000, %rdi                  # imm = 0xF4240
	je	.LBB0_4
.LBB0_1:                                # =>This Inner Loop Header: Depth=1
	callq	nrq_gc_root_frame_begin
	movq	%rax, %rsi
	movq	$0, 80(%rsp)
	movl	$8, %edx
	movl	$1, %r9d
	movq	%r12, %rcx
	movq	%r15, %r8
	callq	nrq_gc_root_register_typed
	movq	$1, 32(%rsp)
	movl	$1, %edx
	movl	$16, %r8d
	movq	%r12, %rcx
	movq	%r15, %r9
	callq	nrq_gc_allocate_array_typed_rooted
	movq	%rax, %r13
	movq	%rdi, 8(%rax)
	movq	%rax, %rcx
	callq	nrq_gc_pin_transfer
	movq	%rsi, %rcx
	callq	nrq_gc_root_frame_end
	movq	48(%rsp), %rcx
	movq	%r13, %rdx
	callq	nrq_gc_root_store
	movq	48(%rsp), %rax
	movq	(%rax), %rdx
	movq	%r14, %rcx
	callq	nrq_gc_root_store
	movq	%r13, %rcx
	callq	nrq_gc_unpin
	cmpq	$2, %rbp
	jge	.LBB0_2
# %bb.11:                               #   in Loop: Header=BB0_1 Depth=1
	callq	nrq_gc_safepoint
	movl	$64, %ebp
	jmp	.LBB0_3
.LBB0_4:                                # %build_chain.exit
	movq	56(%rsp), %r15
	movq	%r15, %rcx
	callq	nrq_gc_pin_transfer
	movq	%rbx, %rcx
	callq	nrq_gc_root_frame_end
	callq	nrq_time_now_ms
	movq	%rax, %r14
	callq	nrq_time_now_ms
	movq	%rax, %rbx
	callq	nrq_gc_root_frame_begin
	movq	%rax, %r13
	movq	$0, 64(%rsp)
	leaq	.Lnrq_gc_layout_0(%rip), %r8
	leaq	64(%rsp), %rbp
	movl	$8, %edx
	movl	$1, %r9d
	movq	%rbp, %rcx
	callq	nrq_gc_root_register_typed
	movq	$0, 64(%rsp)
	movq	%rbp, %rcx
	movq	%r15, %rdx
	callq	nrq_gc_root_store
	movl	$64, %edi
	movl	$1000000, %esi                  # imm = 0xF4240
	xorl	%r12d, %r12d
	jmp	.LBB0_5
	.p2align	4
.LBB0_6:                                #   in Loop: Header=BB0_5 Depth=1
	decq	%rdi
	decq	%rsi
	je	.LBB0_8
.LBB0_5:                                # =>This Inner Loop Header: Depth=1
	movq	64(%rsp), %rax
	movq	(%rax), %rdx
	addq	8(%rax), %r12
	movq	%rbp, %rcx
	callq	nrq_gc_root_store
	cmpq	$2, %rdi
	jge	.LBB0_6
# %bb.12:                               #   in Loop: Header=BB0_5 Depth=1
	callq	nrq_gc_safepoint
	movl	$64, %edi
	decq	%rsi
	jne	.LBB0_5
.LBB0_8:                                # %sum_chain.exit
	movq	%r13, %rcx
	callq	nrq_gc_root_frame_end
	callq	nrq_time_now_ms
	movq	%rax, %r13
	movq	%r15, %rcx
	callq	nrq_gc_unpin
	cmpq	$0, 96(%rsp)                    # 8-byte Folded Reload
	je	.LBB0_10
# %bb.9:
	leaq	.L__nrq_str_0(%rip), %rcx
	movl	$8, %edx
	callq	nrq_print_string
	subq	88(%rsp), %r14                  # 8-byte Folded Reload
	movq	%r14, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_1(%rip), %rcx
	movl	$11, %edx
	callq	nrq_print_string
	subq	%rbx, %r13
	movq	%r13, %rcx
	callq	nrq_print_int
.LBB0_10:
	movq	%r12, %rax
	.seh_startepilogue
	addq	$104, %rsp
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
	pushq	%rbx
	.seh_pushreg %rbx
	subq	$32, %rsp
	.seh_stackalloc 32
	.seh_endprologue
	callq	nrq_runtime_abi_v1_production
	callq	nrq_gc_mutator_enter
	callq	nrq_gc_disable
	callq	nrq_gc_collect
	xorl	%ecx, %ecx
	callq	measure_round
	callq	nrq_gc_collect
	xorl	%ecx, %ecx
	callq	measure_round
	callq	nrq_gc_collect
	leaq	.L__nrq_str_2(%rip), %rcx
	movl	$4, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_3(%rip), %rcx
	movl	$25, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_4(%rip), %rcx
	movl	$4, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_5(%rip), %rcx
	movl	$7, %edx
	callq	nrq_print_string
	leaq	.L__nrq_str_6(%rip), %rcx
	movl	$7, %edx
	callq	nrq_print_string
	movl	$1000000, %ecx                  # imm = 0xF4240
	callq	nrq_print_int
	leaq	.L__nrq_str_7(%rip), %rcx
	movl	$13, %edx
	callq	nrq_print_string
	movl	$2, %ecx
	callq	nrq_print_int
	leaq	.L__nrq_str_8(%rip), %rcx
	movl	$14, %edx
	callq	nrq_print_string
	movl	$5, %ecx
	callq	nrq_print_int
	leaq	.L__nrq_str_9(%rip), %rsi
	movl	$5, %edx
	movq	%rsi, %rcx
	callq	nrq_print_string
	xorl	%ecx, %ecx
	callq	nrq_print_int
	movl	$1, %ecx
	callq	measure_round
	movq	%rax, %r14
	callq	nrq_time_now_ms
	movq	%rax, %rbx
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r15
	leaq	.L__nrq_str_10(%rip), %rdi
	movl	$10, %edx
	movq	%rdi, %rcx
	callq	nrq_print_string
	subq	%rbx, %r15
	movq	%r15, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_11(%rip), %rbx
	movl	$8, %edx
	movq	%rbx, %rcx
	callq	nrq_print_string
	movq	%r14, %rcx
	callq	nrq_print_int
	leaq	.L__nrq_str_12(%rip), %r14
	movl	$10, %edx
	movq	%r14, %rcx
	callq	nrq_print_string
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rcx
	callq	nrq_print_uint
	movl	$5, %edx
	movq	%rsi, %rcx
	callq	nrq_print_string
	movl	$1, %ecx
	callq	nrq_print_int
	movl	$1, %ecx
	callq	measure_round
	movq	%rax, %r15
	callq	nrq_time_now_ms
	movq	%rax, %r12
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r13
	movl	$10, %edx
	movq	%rdi, %rcx
	callq	nrq_print_string
	subq	%r12, %r13
	movq	%r13, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	movq	%rbx, %rcx
	callq	nrq_print_string
	movq	%r15, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	movq	%r14, %rcx
	callq	nrq_print_string
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rcx
	callq	nrq_print_uint
	movl	$5, %edx
	movq	%rsi, %rcx
	callq	nrq_print_string
	movl	$2, %ecx
	callq	nrq_print_int
	movl	$1, %ecx
	callq	measure_round
	movq	%rax, %r15
	callq	nrq_time_now_ms
	movq	%rax, %r12
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r13
	movl	$10, %edx
	movq	%rdi, %rcx
	callq	nrq_print_string
	subq	%r12, %r13
	movq	%r13, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	movq	%rbx, %rcx
	callq	nrq_print_string
	movq	%r15, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	movq	%r14, %rcx
	callq	nrq_print_string
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rcx
	callq	nrq_print_uint
	movl	$5, %edx
	movq	%rsi, %rcx
	callq	nrq_print_string
	movl	$3, %ecx
	callq	nrq_print_int
	movl	$1, %ecx
	callq	measure_round
	movq	%rax, %r15
	callq	nrq_time_now_ms
	movq	%rax, %r12
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r13
	movl	$10, %edx
	movq	%rdi, %rcx
	callq	nrq_print_string
	subq	%r12, %r13
	movq	%r13, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	movq	%rbx, %rcx
	callq	nrq_print_string
	movq	%r15, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	movq	%r14, %rcx
	callq	nrq_print_string
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rcx
	callq	nrq_print_uint
	movl	$5, %edx
	movq	%rsi, %rcx
	callq	nrq_print_string
	movl	$4, %ecx
	callq	nrq_print_int
	movl	$1, %ecx
	callq	measure_round
	movq	%rax, %rsi
	callq	nrq_time_now_ms
	movq	%rax, %r15
	callq	nrq_gc_collect
	callq	nrq_time_now_ms
	movq	%rax, %r12
	movl	$10, %edx
	movq	%rdi, %rcx
	callq	nrq_print_string
	subq	%r15, %r12
	movq	%r12, %rcx
	callq	nrq_print_int
	movl	$8, %edx
	movq	%rbx, %rcx
	callq	nrq_print_string
	movq	%rsi, %rcx
	callq	nrq_print_int
	movl	$10, %edx
	movq	%r14, %rcx
	callq	nrq_print_string
	callq	nrq_gc_get_allocated_bytes
	callq	nrq_gc_get_collected_bytes
	callq	nrq_gc_get_collection_count
	callq	nrq_gc_get_live_objects
	movq	%rax, %rcx
	callq	nrq_print_uint
	callq	nrq_gc_mutator_leave
	xorl	%eax, %eax
	.seh_startepilogue
	addq	$32, %rsp
	popq	%rbx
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
	.asciz	"LIVE_AFTER"

.L__nrq_str_11:                         # @__nrq_str_11
	.asciz	"CHECKSUM"

.L__nrq_str_10:                         # @__nrq_str_10
	.asciz	"COLLECT_MS"

.L__nrq_str_9:                          # @__nrq_str_9
	.asciz	"ROUND"

.L__nrq_str_8:                          # @__nrq_str_8
	.asciz	"MEASURE_ROUNDS"

.L__nrq_str_7:                          # @__nrq_str_7
	.asciz	"WARMUP_ROUNDS"

.L__nrq_str_6:                          # @__nrq_str_6
	.asciz	"OBJECTS"

.L__nrq_str_5:                          # @__nrq_str_5
	.asciz	"nirqoba"

.L__nrq_str_4:                          # @__nrq_str_4
	.asciz	"IMPL"

	.p2align	4, 0x0                          # @__nrq_str_3
.L__nrq_str_3:
	.asciz	"managed_object_allocation"

.L__nrq_str_2:                          # @__nrq_str_2
	.asciz	"TEST"

.L__nrq_str_1:                          # @__nrq_str_1
	.asciz	"TRAVERSE_MS"

.L__nrq_str_0:                          # @__nrq_str_0
	.asciz	"ALLOC_MS"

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

	.p2align	3, 0x0                          # @nrq_gc_layout_0
.Lnrq_gc_layout_0:
	.zero	8

