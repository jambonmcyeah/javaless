	.file	"ref-core-abi.cpp"
	.text
	.globl	main                            # -- Begin function main
	.p2align	4
	.type	main,@function
main:                                   # @main
	.cfi_startproc
# %bb.0:
	pushq	%rbp
	.cfi_def_cfa_offset 16
	.cfi_offset %rbp, -16
	movq	%rsp, %rbp
	.cfi_def_cfa_register %rbp
	subq	$48, %rsp
	movl	_ZN12_GLOBAL__N_16checksE(%rip), %esi
	movabsq	$122511465736202, %rax          # imm = 0x6F6C6C65680A
	movq	%rax, -24(%rbp)
	movl	$1819043176, %eax               # imm = 0x6C6C6568
	xorl	-23(%rbp), %eax
	movzbl	-19(%rbp), %ecx
	xorl	$111, %ecx
	addl	$13, %esi
	orl	%eax, %ecx
	movl	%esi, _ZN12_GLOBAL__N_16checksE(%rip)
	jne	.LBB0_1
.LBB0_2:
	movb	$100, -43(%rbp)
	movl	$1819438967, -47(%rbp)          # imm = 0x6C726F77
	movl	-23(%rbp), %eax
	bswapl	%eax
	cmpl	$2003792492, %eax               # imm = 0x776F726C
	jne	.LBB0_3
# %bb.4:
	movzbl	-19(%rbp), %eax
	movzbl	-43(%rbp), %ecx
	subl	%ecx, %eax
	jmp	.LBB0_5
.LBB0_3:
	xorl	%ecx, %ecx
	cmpl	$2003792492, %eax               # imm = 0x776F726C
	setae	%cl
	leal	-1(,%rcx,2), %eax
.LBB0_5:
	leal	1(%rsi), %ecx
	movl	%ecx, _ZN12_GLOBAL__N_16checksE(%rip)
	testl	%eax, %eax
	je	.LBB0_6
# %bb.7:
	addl	$2, %esi
	testl	%eax, %eax
	jns	.LBB0_8
.LBB0_9:
	movl	$0, _ZN14reference_test11NativeOwner5movesE(%rip)
	movl	$1, _ZN14reference_test11NativeOwner8releasesE(%rip)
	movl	$0, _ZN14reference_test12IntegerOwner5movesE(%rip)
	movl	$1, _ZN14reference_test12IntegerOwner8releasesE(%rip)
	movl	$0, _ZN14reference_test9SmallData5movesE(%rip)
	movl	$1, _ZN14reference_test9SmallData12destructionsE(%rip)
	movl	$0, _ZN14reference_test13CompositeData5movesE(%rip)
	movl	$1, _ZN14reference_test13CompositeData12destructionsE(%rip)
	addl	$36, %esi
	movl	%esi, _ZN12_GLOBAL__N_16checksE(%rip)
	movl	_ZN12_GLOBAL__N_18failuresE(%rip), %edx
	leaq	.L.str(%rip), %rdi
                                        # kill: def $esi killed $esi killed $rsi
	xorl	%eax, %eax
	callq	printf@PLT
	xorl	%eax, %eax
	cmpl	$0, _ZN12_GLOBAL__N_18failuresE(%rip)
	setne	%al
	addq	$48, %rsp
	popq	%rbp
	.cfi_def_cfa %rsp, 8
	retq
.LBB0_1:
	.cfi_def_cfa %rbp, 16
	incl	_ZN12_GLOBAL__N_18failuresE(%rip)
	movq	stderr@GOTPCREL(%rip), %rax
	movq	(%rax), %rdi
	leaq	.L.str.11(%rip), %rsi
	leaq	.L.str.15(%rip), %rdx
	xorl	%eax, %eax
	callq	fprintf@PLT
	movl	_ZN12_GLOBAL__N_16checksE(%rip), %esi
	jmp	.LBB0_2
.LBB0_6:
	incl	_ZN12_GLOBAL__N_18failuresE(%rip)
	movq	stderr@GOTPCREL(%rip), %rax
	movq	(%rax), %rdi
	leaq	.L.str.11(%rip), %rsi
	leaq	.L.str.17(%rip), %rdx
	xorl	%eax, %eax
	callq	fprintf@PLT
	movl	_ZN12_GLOBAL__N_16checksE(%rip), %esi
	incl	%esi
.LBB0_8:
	incl	_ZN12_GLOBAL__N_18failuresE(%rip)
	movl	%esi, _ZN12_GLOBAL__N_16checksE(%rip)
	movq	stderr@GOTPCREL(%rip), %rax
	movq	(%rax), %rdi
	leaq	.L.str.11(%rip), %rsi
	leaq	.L.str.18(%rip), %rdx
	xorl	%eax, %eax
	callq	fprintf@PLT
	movl	_ZN12_GLOBAL__N_16checksE(%rip), %esi
	jmp	.LBB0_9
.Lfunc_end0:
	.size	main, .Lfunc_end0-main
	.cfi_endproc
                                        # -- End function
	.globl	pointer_read                    # -- Begin function pointer_read
	.p2align	4
	.type	pointer_read,@function
pointer_read:                           # @pointer_read
	.cfi_startproc
# %bb.0:
	movl	(%rdi), %eax
	retq
.Lfunc_end1:
	.size	pointer_read, .Lfunc_end1-pointer_read
	.cfi_endproc
                                        # -- End function
	.globl	raw_pointer_read                # -- Begin function raw_pointer_read
	.p2align	4
	.type	raw_pointer_read,@function
raw_pointer_read:                       # @raw_pointer_read
	.cfi_startproc
# %bb.0:
	movl	(%rdi), %eax
	retq
.Lfunc_end2:
	.size	raw_pointer_read, .Lfunc_end2-raw_pointer_read
	.cfi_endproc
                                        # -- End function
	.globl	pointer_borrow                  # -- Begin function pointer_borrow
	.p2align	4
	.type	pointer_borrow,@function
pointer_borrow:                         # @pointer_borrow
	.cfi_startproc
# %bb.0:
	movq	(%rdi), %rdi
	jmp	pointer_read                    # TAILCALL
.Lfunc_end3:
	.size	pointer_borrow, .Lfunc_end3-pointer_borrow
	.cfi_endproc
                                        # -- End function
	.globl	raw_pointer_borrow              # -- Begin function raw_pointer_borrow
	.p2align	4
	.type	raw_pointer_borrow,@function
raw_pointer_borrow:                     # @raw_pointer_borrow
	.cfi_startproc
# %bb.0:
	movq	(%rdi), %rdi
	jmp	raw_pointer_read                # TAILCALL
.Lfunc_end4:
	.size	raw_pointer_borrow, .Lfunc_end4-raw_pointer_borrow
	.cfi_endproc
                                        # -- End function
	.globl	pointer_copy                    # -- Begin function pointer_copy
	.p2align	4
	.type	pointer_copy,@function
pointer_copy:                           # @pointer_copy
	.cfi_startproc
# %bb.0:
	jmp	pointer_read                    # TAILCALL
.Lfunc_end5:
	.size	pointer_copy, .Lfunc_end5-pointer_copy
	.cfi_endproc
                                        # -- End function
	.globl	raw_pointer_copy                # -- Begin function raw_pointer_copy
	.p2align	4
	.type	raw_pointer_copy,@function
raw_pointer_copy:                       # @raw_pointer_copy
	.cfi_startproc
# %bb.0:
	jmp	raw_pointer_read                # TAILCALL
.Lfunc_end6:
	.size	raw_pointer_copy, .Lfunc_end6-raw_pointer_copy
	.cfi_endproc
                                        # -- End function
	.globl	integer_read                    # -- Begin function integer_read
	.p2align	4
	.type	integer_read,@function
integer_read:                           # @integer_read
	.cfi_startproc
# %bb.0:
	movl	%edi, %eax
	retq
.Lfunc_end7:
	.size	integer_read, .Lfunc_end7-integer_read
	.cfi_endproc
                                        # -- End function
	.globl	raw_integer_read                # -- Begin function raw_integer_read
	.p2align	4
	.type	raw_integer_read,@function
raw_integer_read:                       # @raw_integer_read
	.cfi_startproc
# %bb.0:
	movl	%edi, %eax
	retq
.Lfunc_end8:
	.size	raw_integer_read, .Lfunc_end8-raw_integer_read
	.cfi_endproc
                                        # -- End function
	.globl	integer_borrow                  # -- Begin function integer_borrow
	.p2align	4
	.type	integer_borrow,@function
integer_borrow:                         # @integer_borrow
	.cfi_startproc
# %bb.0:
	movl	(%rdi), %eax
	retq
.Lfunc_end9:
	.size	integer_borrow, .Lfunc_end9-integer_borrow
	.cfi_endproc
                                        # -- End function
	.globl	raw_integer_borrow              # -- Begin function raw_integer_borrow
	.p2align	4
	.type	raw_integer_borrow,@function
raw_integer_borrow:                     # @raw_integer_borrow
	.cfi_startproc
# %bb.0:
	movl	(%rdi), %eax
	retq
.Lfunc_end10:
	.size	raw_integer_borrow, .Lfunc_end10-raw_integer_borrow
	.cfi_endproc
                                        # -- End function
	.globl	integer_copy                    # -- Begin function integer_copy
	.p2align	4
	.type	integer_copy,@function
integer_copy:                           # @integer_copy
	.cfi_startproc
# %bb.0:
	movl	%edi, %eax
	retq
.Lfunc_end11:
	.size	integer_copy, .Lfunc_end11-integer_copy
	.cfi_endproc
                                        # -- End function
	.globl	raw_integer_copy                # -- Begin function raw_integer_copy
	.p2align	4
	.type	raw_integer_copy,@function
raw_integer_copy:                       # @raw_integer_copy
	.cfi_startproc
# %bb.0:
	movl	%edi, %eax
	retq
.Lfunc_end12:
	.size	raw_integer_copy, .Lfunc_end12-raw_integer_copy
	.cfi_endproc
                                        # -- End function
	.globl	nested_read                     # -- Begin function nested_read
	.p2align	4
	.type	nested_read,@function
nested_read:                            # @nested_read
	.cfi_startproc
# %bb.0:
	movl	(%rdi), %eax
	retq
.Lfunc_end13:
	.size	nested_read, .Lfunc_end13-nested_read
	.cfi_endproc
                                        # -- End function
	.globl	nested_borrow                   # -- Begin function nested_borrow
	.p2align	4
	.type	nested_borrow,@function
nested_borrow:                          # @nested_borrow
	.cfi_startproc
# %bb.0:
	movq	(%rdi), %rdi
	jmp	nested_read                     # TAILCALL
.Lfunc_end14:
	.size	nested_borrow, .Lfunc_end14-nested_borrow
	.cfi_endproc
                                        # -- End function
	.globl	nested_copy                     # -- Begin function nested_copy
	.p2align	4
	.type	nested_copy,@function
nested_copy:                            # @nested_copy
	.cfi_startproc
# %bb.0:
	jmp	nested_read                     # TAILCALL
.Lfunc_end15:
	.size	nested_copy, .Lfunc_end15-nested_copy
	.cfi_endproc
                                        # -- End function
	.globl	small_read                      # -- Begin function small_read
	.p2align	4
	.type	small_read,@function
small_read:                             # @small_read
	.cfi_startproc
# %bb.0:
	movl	(%rdi), %eax
	retq
.Lfunc_end16:
	.size	small_read, .Lfunc_end16-small_read
	.cfi_endproc
                                        # -- End function
	.globl	direct_small_read               # -- Begin function direct_small_read
	.p2align	4
	.type	direct_small_read,@function
direct_small_read:                      # @direct_small_read
	.cfi_startproc
# %bb.0:
	movl	(%rdi), %eax
	retq
.Lfunc_end17:
	.size	direct_small_read, .Lfunc_end17-direct_small_read
	.cfi_endproc
                                        # -- End function
	.globl	small_borrow                    # -- Begin function small_borrow
	.p2align	4
	.type	small_borrow,@function
small_borrow:                           # @small_borrow
	.cfi_startproc
# %bb.0:
	jmp	small_read                      # TAILCALL
.Lfunc_end18:
	.size	small_borrow, .Lfunc_end18-small_borrow
	.cfi_endproc
                                        # -- End function
	.globl	direct_small_borrow             # -- Begin function direct_small_borrow
	.p2align	4
	.type	direct_small_borrow,@function
direct_small_borrow:                    # @direct_small_borrow
	.cfi_startproc
# %bb.0:
	jmp	direct_small_read               # TAILCALL
.Lfunc_end19:
	.size	direct_small_borrow, .Lfunc_end19-direct_small_borrow
	.cfi_endproc
                                        # -- End function
	.globl	small_copy                      # -- Begin function small_copy
	.p2align	4
	.type	small_copy,@function
small_copy:                             # @small_copy
	.cfi_startproc
# %bb.0:
	jmp	small_read                      # TAILCALL
.Lfunc_end20:
	.size	small_copy, .Lfunc_end20-small_copy
	.cfi_endproc
                                        # -- End function
	.globl	direct_small_copy               # -- Begin function direct_small_copy
	.p2align	4
	.type	direct_small_copy,@function
direct_small_copy:                      # @direct_small_copy
	.cfi_startproc
# %bb.0:
	jmp	direct_small_read               # TAILCALL
.Lfunc_end21:
	.size	direct_small_copy, .Lfunc_end21-direct_small_copy
	.cfi_endproc
                                        # -- End function
	.globl	data_read                       # -- Begin function data_read
	.p2align	4
	.type	data_read,@function
data_read:                              # @data_read
	.cfi_startproc
# %bb.0:
	movq	(%rdi), %rax
	movl	(%rax), %eax
	retq
.Lfunc_end22:
	.size	data_read, .Lfunc_end22-data_read
	.cfi_endproc
                                        # -- End function
	.globl	direct_data_read                # -- Begin function direct_data_read
	.p2align	4
	.type	direct_data_read,@function
direct_data_read:                       # @direct_data_read
	.cfi_startproc
# %bb.0:
	movq	(%rdi), %rax
	movl	(%rax), %eax
	retq
.Lfunc_end23:
	.size	direct_data_read, .Lfunc_end23-direct_data_read
	.cfi_endproc
                                        # -- End function
	.globl	data_borrow                     # -- Begin function data_borrow
	.p2align	4
	.type	data_borrow,@function
data_borrow:                            # @data_borrow
	.cfi_startproc
# %bb.0:
	jmp	data_read                       # TAILCALL
.Lfunc_end24:
	.size	data_borrow, .Lfunc_end24-data_borrow
	.cfi_endproc
                                        # -- End function
	.globl	direct_data_borrow              # -- Begin function direct_data_borrow
	.p2align	4
	.type	direct_data_borrow,@function
direct_data_borrow:                     # @direct_data_borrow
	.cfi_startproc
# %bb.0:
	jmp	direct_data_read                # TAILCALL
.Lfunc_end25:
	.size	direct_data_borrow, .Lfunc_end25-direct_data_borrow
	.cfi_endproc
                                        # -- End function
	.globl	data_copy                       # -- Begin function data_copy
	.p2align	4
	.type	data_copy,@function
data_copy:                              # @data_copy
	.cfi_startproc
# %bb.0:
	jmp	data_read                       # TAILCALL
.Lfunc_end26:
	.size	data_copy, .Lfunc_end26-data_copy
	.cfi_endproc
                                        # -- End function
	.globl	direct_data_copy                # -- Begin function direct_data_copy
	.p2align	4
	.type	direct_data_copy,@function
direct_data_copy:                       # @direct_data_copy
	.cfi_startproc
# %bb.0:
	jmp	direct_data_read                # TAILCALL
.Lfunc_end27:
	.size	direct_data_copy, .Lfunc_end27-direct_data_copy
	.cfi_endproc
                                        # -- End function
	.globl	identity_read                   # -- Begin function identity_read
	.p2align	4
	.type	identity_read,@function
identity_read:                          # @identity_read
	.cfi_startproc
# %bb.0:
	movq	%rdi, %rax
	retq
.Lfunc_end28:
	.size	identity_read, .Lfunc_end28-identity_read
	.cfi_endproc
                                        # -- End function
	.globl	raw_identity_read               # -- Begin function raw_identity_read
	.p2align	4
	.type	raw_identity_read,@function
raw_identity_read:                      # @raw_identity_read
	.cfi_startproc
# %bb.0:
	movq	%rdi, %rax
	retq
.Lfunc_end29:
	.size	raw_identity_read, .Lfunc_end29-raw_identity_read
	.cfi_endproc
                                        # -- End function
	.globl	identity_copy                   # -- Begin function identity_copy
	.p2align	4
	.type	identity_copy,@function
identity_copy:                          # @identity_copy
	.cfi_startproc
# %bb.0:
	movq	%rdi, %rax
	retq
.Lfunc_end30:
	.size	identity_copy, .Lfunc_end30-identity_copy
	.cfi_endproc
                                        # -- End function
	.globl	raw_identity_copy               # -- Begin function raw_identity_copy
	.p2align	4
	.type	raw_identity_copy,@function
raw_identity_copy:                      # @raw_identity_copy
	.cfi_startproc
# %bb.0:
	movq	%rdi, %rax
	retq
.Lfunc_end31:
	.size	raw_identity_copy, .Lfunc_end31-raw_identity_copy
	.cfi_endproc
                                        # -- End function
	.type	.L.str,@object                  # @.str
	.section	.rodata.str1.1,"aMS",@progbits,1
.L.str:
	.asciz	"Reference values: %d checks, %d failures\n"
	.size	.L.str, 42

	.type	_ZN12_GLOBAL__N_16checksE,@object # @_ZN12_GLOBAL__N_16checksE
	.local	_ZN12_GLOBAL__N_16checksE
	.comm	_ZN12_GLOBAL__N_16checksE,4,4
	.type	_ZN12_GLOBAL__N_18failuresE,@object # @_ZN12_GLOBAL__N_18failuresE
	.local	_ZN12_GLOBAL__N_18failuresE
	.comm	_ZN12_GLOBAL__N_18failuresE,4,4
	.type	.L.str.11,@object               # @.str.11
.L.str.11:
	.asciz	"FAIL: %s\n"
	.size	.L.str.11, 10

	.type	.L.str.14,@object               # @.str.14
.L.str.14:
	.asciz	"hello"
	.size	.L.str.14, 6

	.type	.L.str.15,@object               # @.str.15
.L.str.15:
	.asciz	"assignment to an owning ordinary type mutates the original owner"
	.size	.L.str.15, 65

	.type	.L.str.16,@object               # @.str.16
.L.str.16:
	.asciz	"world"
	.size	.L.str.16, 6

	.type	.L.str.17,@object               # @.str.17
.L.str.17:
	.asciz	"equality works for refs, underlying values, and reversed operands"
	.size	.L.str.17, 66

	.type	.L.str.18,@object               # @.str.18
.L.str.18:
	.asciz	"three-way comparison forwards heterogeneous and reversed operands"
	.size	.L.str.18, 66

	.type	_ZN14reference_test11NativeOwner5movesE,@object # @_ZN14reference_test11NativeOwner5movesE
	.section	.bss._ZN14reference_test11NativeOwner5movesE,"awG",@nobits,_ZN14reference_test11NativeOwner5movesE,comdat
	.weak	_ZN14reference_test11NativeOwner5movesE
	.p2align	2, 0x0
_ZN14reference_test11NativeOwner5movesE:
	.long	0                               # 0x0
	.size	_ZN14reference_test11NativeOwner5movesE, 4

	.type	_ZN14reference_test11NativeOwner8releasesE,@object # @_ZN14reference_test11NativeOwner8releasesE
	.section	.bss._ZN14reference_test11NativeOwner8releasesE,"awG",@nobits,_ZN14reference_test11NativeOwner8releasesE,comdat
	.weak	_ZN14reference_test11NativeOwner8releasesE
	.p2align	2, 0x0
_ZN14reference_test11NativeOwner8releasesE:
	.long	0                               # 0x0
	.size	_ZN14reference_test11NativeOwner8releasesE, 4

	.type	_ZN14reference_test12IntegerOwner5movesE,@object # @_ZN14reference_test12IntegerOwner5movesE
	.section	.bss._ZN14reference_test12IntegerOwner5movesE,"awG",@nobits,_ZN14reference_test12IntegerOwner5movesE,comdat
	.weak	_ZN14reference_test12IntegerOwner5movesE
	.p2align	2, 0x0
_ZN14reference_test12IntegerOwner5movesE:
	.long	0                               # 0x0
	.size	_ZN14reference_test12IntegerOwner5movesE, 4

	.type	_ZN14reference_test12IntegerOwner8releasesE,@object # @_ZN14reference_test12IntegerOwner8releasesE
	.section	.bss._ZN14reference_test12IntegerOwner8releasesE,"awG",@nobits,_ZN14reference_test12IntegerOwner8releasesE,comdat
	.weak	_ZN14reference_test12IntegerOwner8releasesE
	.p2align	2, 0x0
_ZN14reference_test12IntegerOwner8releasesE:
	.long	0                               # 0x0
	.size	_ZN14reference_test12IntegerOwner8releasesE, 4

	.type	_ZN14reference_test9SmallData5movesE,@object # @_ZN14reference_test9SmallData5movesE
	.section	.bss._ZN14reference_test9SmallData5movesE,"awG",@nobits,_ZN14reference_test9SmallData5movesE,comdat
	.weak	_ZN14reference_test9SmallData5movesE
	.p2align	2, 0x0
_ZN14reference_test9SmallData5movesE:
	.long	0                               # 0x0
	.size	_ZN14reference_test9SmallData5movesE, 4

	.type	_ZN14reference_test9SmallData12destructionsE,@object # @_ZN14reference_test9SmallData12destructionsE
	.section	.bss._ZN14reference_test9SmallData12destructionsE,"awG",@nobits,_ZN14reference_test9SmallData12destructionsE,comdat
	.weak	_ZN14reference_test9SmallData12destructionsE
	.p2align	2, 0x0
_ZN14reference_test9SmallData12destructionsE:
	.long	0                               # 0x0
	.size	_ZN14reference_test9SmallData12destructionsE, 4

	.type	_ZN14reference_test13CompositeData5movesE,@object # @_ZN14reference_test13CompositeData5movesE
	.section	.bss._ZN14reference_test13CompositeData5movesE,"awG",@nobits,_ZN14reference_test13CompositeData5movesE,comdat
	.weak	_ZN14reference_test13CompositeData5movesE
	.p2align	2, 0x0
_ZN14reference_test13CompositeData5movesE:
	.long	0                               # 0x0
	.size	_ZN14reference_test13CompositeData5movesE, 4

	.type	_ZN14reference_test13CompositeData12destructionsE,@object # @_ZN14reference_test13CompositeData12destructionsE
	.section	.bss._ZN14reference_test13CompositeData12destructionsE,"awG",@nobits,_ZN14reference_test13CompositeData12destructionsE,comdat
	.weak	_ZN14reference_test13CompositeData12destructionsE
	.p2align	2, 0x0
_ZN14reference_test13CompositeData12destructionsE:
	.long	0                               # 0x0
	.size	_ZN14reference_test13CompositeData12destructionsE, 4

	.section	".linker-options","e",@llvm_linker_options
	.ident	"Android (16134705, +pgo, +bolt, +lto, +mlgo, based on r574158c) clang version 21.0.0 (https://android.googlesource.com/toolchain/llvm-project 9f872551d3c681d06fd303b36f16ed5c274735eb)"
	.section	".note.GNU-stack","",@progbits
