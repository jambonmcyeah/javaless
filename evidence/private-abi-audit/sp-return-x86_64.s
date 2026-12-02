	.file	"sp-return-abi-probe.cpp"
	.text
	.globl	callDefault                     # -- Begin function callDefault
	.p2align	4
	.type	callDefault,@function
callDefault:                            # @callDefault
	.cfi_startproc
# %bb.0:
	pushq	%rbp
	.cfi_def_cfa_offset 16
	.cfi_offset %rbp, -16
	movq	%rsp, %rbp
	.cfi_def_cfa_register %rbp
	subq	$16, %rsp
	movq	%rdi, %rax
	leaq	-8(%rbp), %rdi
	callq	*%rax
	movq	-8(%rbp), %rax
	addq	$16, %rsp
	popq	%rbp
	.cfi_def_cfa %rsp, 8
	retq
.Lfunc_end0:
	.size	callDefault, .Lfunc_end0-callDefault
	.cfi_endproc
                                        # -- End function
	.ident	"Android (16134705, +pgo, +bolt, +lto, +mlgo, based on r574158c) clang version 21.0.0 (https://android.googlesource.com/toolchain/llvm-project 9f872551d3c681d06fd303b36f16ed5c274735eb)"
	.section	".note.GNU-stack","",@progbits
