	.file	"ref-core-abi.cpp"
	.text
	.globl	main                            // -- Begin function main
	.p2align	2
	.type	main,@function
main:                                   // @main
	.cfi_startproc
// %bb.0:
	sub	sp, sp, #80
	.cfi_def_cfa_offset 80
	stp	x29, x30, [sp, #48]             // 16-byte Folded Spill
	stp	x20, x19, [sp, #64]             // 16-byte Folded Spill
	add	x29, sp, #48
	.cfi_def_cfa w29, 32
	.cfi_offset w19, -8
	.cfi_offset w20, -16
	.cfi_offset w30, -24
	.cfi_offset w29, -32
	.cfi_remember_state
	mov	x8, #26634                      // =0x680a
	adrp	x19, _ZN12_GLOBAL__N_16checksE
	mov	w11, #25960                     // =0x6568
	movk	x8, #27749, lsl #16
	ldr	w9, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	movk	w11, #27756, lsl #16
	movk	x8, #28524, lsl #32
	adrp	x20, _ZN12_GLOBAL__N_18failuresE
	str	x8, [sp, #24]
	ldur	w8, [sp, #25]
	ldrb	w10, [sp, #29]
	cmp	w8, w11
	mov	w8, #111                        // =0x6f
	ccmp	w10, w8, #0, eq
	add	w8, w9, #13
	str	w8, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	b.ne	.LBB0_4
.LBB0_1:
	mov	w9, #100                        // =0x64
	ldur	w10, [sp, #25]
	mov	w12, #28535                     // =0x6f77
	strb	w9, [sp, #5]
	ldrb	w9, [sp, #29]
	movk	w12, #27762, lsl #16
	ldrb	w11, [sp, #5]
	stur	w12, [sp, #1]
	orr	x9, x10, x9, lsl #32
	orr	x10, x12, x11, lsl #32
	rev	x9, x9
	rev	x10, x10
	cmp	x9, x10
	add	w10, w8, #1
	cset	w9, hi
	str	w10, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	csinv	w9, w9, wzr, hs
	cbz	w9, .LBB0_5
// %bb.2:
	add	w8, w8, #2
	tbz	w9, #31, .LBB0_6
.LBB0_3:
	adrp	x9, _ZN14reference_test11NativeOwner5movesE
	adrp	x10, _ZN14reference_test11NativeOwner8releasesE
	ldr	w2, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	str	wzr, [x9, :lo12:_ZN14reference_test11NativeOwner5movesE]
	mov	w9, #1                          // =0x1
	add	w1, w8, #36
	str	w9, [x10, :lo12:_ZN14reference_test11NativeOwner8releasesE]
	adrp	x10, _ZN14reference_test12IntegerOwner5movesE
	adrp	x0, .L.str
	add	x0, x0, :lo12:.L.str
	str	wzr, [x10, :lo12:_ZN14reference_test12IntegerOwner5movesE]
	adrp	x10, _ZN14reference_test12IntegerOwner8releasesE
	str	w9, [x10, :lo12:_ZN14reference_test12IntegerOwner8releasesE]
	adrp	x10, _ZN14reference_test9SmallData5movesE
	str	wzr, [x10, :lo12:_ZN14reference_test9SmallData5movesE]
	adrp	x10, _ZN14reference_test9SmallData12destructionsE
	str	w9, [x10, :lo12:_ZN14reference_test9SmallData12destructionsE]
	adrp	x10, _ZN14reference_test13CompositeData5movesE
	str	wzr, [x10, :lo12:_ZN14reference_test13CompositeData5movesE]
	adrp	x10, _ZN14reference_test13CompositeData12destructionsE
	str	w9, [x10, :lo12:_ZN14reference_test13CompositeData12destructionsE]
	str	w1, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	bl	printf
	ldr	w8, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	cmp	w8, #0
	cset	w0, ne
	.cfi_def_cfa wsp, 80
	ldp	x20, x19, [sp, #64]             // 16-byte Folded Reload
	ldp	x29, x30, [sp, #48]             // 16-byte Folded Reload
	add	sp, sp, #80
	.cfi_def_cfa_offset 0
	.cfi_restore w19
	.cfi_restore w20
	.cfi_restore w30
	.cfi_restore w29
	ret
.LBB0_4:
	.cfi_restore_state
	adrp	x9, :got:stderr
	ldr	w8, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	adrp	x1, .L.str.11
	add	x1, x1, :lo12:.L.str.11
	ldr	x9, [x9, :got_lo12:stderr]
	adrp	x2, .L.str.15
	add	x2, x2, :lo12:.L.str.15
	add	w8, w8, #1
	ldr	x0, [x9]
	str	w8, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	bl	fprintf
	ldr	w8, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	b	.LBB0_1
.LBB0_5:
	adrp	x9, :got:stderr
	ldr	w8, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	adrp	x1, .L.str.11
	add	x1, x1, :lo12:.L.str.11
	ldr	x9, [x9, :got_lo12:stderr]
	adrp	x2, .L.str.17
	add	x2, x2, :lo12:.L.str.17
	add	w8, w8, #1
	ldr	x0, [x9]
	str	w8, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	bl	fprintf
	ldr	w8, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	add	w8, w8, #1
.LBB0_6:
	adrp	x10, :got:stderr
	ldr	w9, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	adrp	x1, .L.str.11
	add	x1, x1, :lo12:.L.str.11
	ldr	x10, [x10, :got_lo12:stderr]
	str	w8, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	add	w8, w9, #1
	adrp	x2, .L.str.18
	add	x2, x2, :lo12:.L.str.18
	ldr	x0, [x10]
	str	w8, [x20, :lo12:_ZN12_GLOBAL__N_18failuresE]
	bl	fprintf
	ldr	w8, [x19, :lo12:_ZN12_GLOBAL__N_16checksE]
	b	.LBB0_3
.Lfunc_end0:
	.size	main, .Lfunc_end0-main
	.cfi_endproc
                                        // -- End function
	.globl	pointer_read                    // -- Begin function pointer_read
	.p2align	2
	.type	pointer_read,@function
pointer_read:                           // @pointer_read
	.cfi_startproc
// %bb.0:
	ldr	w0, [x0]
	ret
.Lfunc_end1:
	.size	pointer_read, .Lfunc_end1-pointer_read
	.cfi_endproc
                                        // -- End function
	.globl	raw_pointer_read                // -- Begin function raw_pointer_read
	.p2align	2
	.type	raw_pointer_read,@function
raw_pointer_read:                       // @raw_pointer_read
	.cfi_startproc
// %bb.0:
	ldr	w0, [x0]
	ret
.Lfunc_end2:
	.size	raw_pointer_read, .Lfunc_end2-raw_pointer_read
	.cfi_endproc
                                        // -- End function
	.globl	pointer_borrow                  // -- Begin function pointer_borrow
	.p2align	2
	.type	pointer_borrow,@function
pointer_borrow:                         // @pointer_borrow
	.cfi_startproc
// %bb.0:
	ldr	x0, [x0]
	b	pointer_read
.Lfunc_end3:
	.size	pointer_borrow, .Lfunc_end3-pointer_borrow
	.cfi_endproc
                                        // -- End function
	.globl	raw_pointer_borrow              // -- Begin function raw_pointer_borrow
	.p2align	2
	.type	raw_pointer_borrow,@function
raw_pointer_borrow:                     // @raw_pointer_borrow
	.cfi_startproc
// %bb.0:
	ldr	x0, [x0]
	b	raw_pointer_read
.Lfunc_end4:
	.size	raw_pointer_borrow, .Lfunc_end4-raw_pointer_borrow
	.cfi_endproc
                                        // -- End function
	.globl	pointer_copy                    // -- Begin function pointer_copy
	.p2align	2
	.type	pointer_copy,@function
pointer_copy:                           // @pointer_copy
	.cfi_startproc
// %bb.0:
	b	pointer_read
.Lfunc_end5:
	.size	pointer_copy, .Lfunc_end5-pointer_copy
	.cfi_endproc
                                        // -- End function
	.globl	raw_pointer_copy                // -- Begin function raw_pointer_copy
	.p2align	2
	.type	raw_pointer_copy,@function
raw_pointer_copy:                       // @raw_pointer_copy
	.cfi_startproc
// %bb.0:
	b	raw_pointer_read
.Lfunc_end6:
	.size	raw_pointer_copy, .Lfunc_end6-raw_pointer_copy
	.cfi_endproc
                                        // -- End function
	.globl	integer_read                    // -- Begin function integer_read
	.p2align	2
	.type	integer_read,@function
integer_read:                           // @integer_read
	.cfi_startproc
// %bb.0:
                                        // kill: def $w0 killed $w0 killed $x0
	ret
.Lfunc_end7:
	.size	integer_read, .Lfunc_end7-integer_read
	.cfi_endproc
                                        // -- End function
	.globl	raw_integer_read                // -- Begin function raw_integer_read
	.p2align	2
	.type	raw_integer_read,@function
raw_integer_read:                       // @raw_integer_read
	.cfi_startproc
// %bb.0:
	ret
.Lfunc_end8:
	.size	raw_integer_read, .Lfunc_end8-raw_integer_read
	.cfi_endproc
                                        // -- End function
	.globl	integer_borrow                  // -- Begin function integer_borrow
	.p2align	2
	.type	integer_borrow,@function
integer_borrow:                         // @integer_borrow
	.cfi_startproc
// %bb.0:
	ldr	w0, [x0]
	b	integer_read
.Lfunc_end9:
	.size	integer_borrow, .Lfunc_end9-integer_borrow
	.cfi_endproc
                                        // -- End function
	.globl	raw_integer_borrow              // -- Begin function raw_integer_borrow
	.p2align	2
	.type	raw_integer_borrow,@function
raw_integer_borrow:                     // @raw_integer_borrow
	.cfi_startproc
// %bb.0:
	ldr	w0, [x0]
	ret
.Lfunc_end10:
	.size	raw_integer_borrow, .Lfunc_end10-raw_integer_borrow
	.cfi_endproc
                                        // -- End function
	.globl	integer_copy                    // -- Begin function integer_copy
	.p2align	2
	.type	integer_copy,@function
integer_copy:                           // @integer_copy
	.cfi_startproc
// %bb.0:
	mov	w0, w0
	b	integer_read
.Lfunc_end11:
	.size	integer_copy, .Lfunc_end11-integer_copy
	.cfi_endproc
                                        // -- End function
	.globl	raw_integer_copy                // -- Begin function raw_integer_copy
	.p2align	2
	.type	raw_integer_copy,@function
raw_integer_copy:                       // @raw_integer_copy
	.cfi_startproc
// %bb.0:
	ret
.Lfunc_end12:
	.size	raw_integer_copy, .Lfunc_end12-raw_integer_copy
	.cfi_endproc
                                        // -- End function
	.globl	nested_read                     // -- Begin function nested_read
	.p2align	2
	.type	nested_read,@function
nested_read:                            // @nested_read
	.cfi_startproc
// %bb.0:
	ldr	w0, [x0]
	ret
.Lfunc_end13:
	.size	nested_read, .Lfunc_end13-nested_read
	.cfi_endproc
                                        // -- End function
	.globl	nested_borrow                   // -- Begin function nested_borrow
	.p2align	2
	.type	nested_borrow,@function
nested_borrow:                          // @nested_borrow
	.cfi_startproc
// %bb.0:
	ldr	x0, [x0]
	b	nested_read
.Lfunc_end14:
	.size	nested_borrow, .Lfunc_end14-nested_borrow
	.cfi_endproc
                                        // -- End function
	.globl	nested_copy                     // -- Begin function nested_copy
	.p2align	2
	.type	nested_copy,@function
nested_copy:                            // @nested_copy
	.cfi_startproc
// %bb.0:
	b	nested_read
.Lfunc_end15:
	.size	nested_copy, .Lfunc_end15-nested_copy
	.cfi_endproc
                                        // -- End function
	.globl	small_read                      // -- Begin function small_read
	.p2align	2
	.type	small_read,@function
small_read:                             // @small_read
	.cfi_startproc
// %bb.0:
	ldr	w0, [x0]
	ret
.Lfunc_end16:
	.size	small_read, .Lfunc_end16-small_read
	.cfi_endproc
                                        // -- End function
	.globl	direct_small_read               // -- Begin function direct_small_read
	.p2align	2
	.type	direct_small_read,@function
direct_small_read:                      // @direct_small_read
	.cfi_startproc
// %bb.0:
	ldr	w0, [x0]
	ret
.Lfunc_end17:
	.size	direct_small_read, .Lfunc_end17-direct_small_read
	.cfi_endproc
                                        // -- End function
	.globl	small_borrow                    // -- Begin function small_borrow
	.p2align	2
	.type	small_borrow,@function
small_borrow:                           // @small_borrow
	.cfi_startproc
// %bb.0:
	b	small_read
.Lfunc_end18:
	.size	small_borrow, .Lfunc_end18-small_borrow
	.cfi_endproc
                                        // -- End function
	.globl	direct_small_borrow             // -- Begin function direct_small_borrow
	.p2align	2
	.type	direct_small_borrow,@function
direct_small_borrow:                    // @direct_small_borrow
	.cfi_startproc
// %bb.0:
	b	direct_small_read
.Lfunc_end19:
	.size	direct_small_borrow, .Lfunc_end19-direct_small_borrow
	.cfi_endproc
                                        // -- End function
	.globl	small_copy                      // -- Begin function small_copy
	.p2align	2
	.type	small_copy,@function
small_copy:                             // @small_copy
	.cfi_startproc
// %bb.0:
	b	small_read
.Lfunc_end20:
	.size	small_copy, .Lfunc_end20-small_copy
	.cfi_endproc
                                        // -- End function
	.globl	direct_small_copy               // -- Begin function direct_small_copy
	.p2align	2
	.type	direct_small_copy,@function
direct_small_copy:                      // @direct_small_copy
	.cfi_startproc
// %bb.0:
	b	direct_small_read
.Lfunc_end21:
	.size	direct_small_copy, .Lfunc_end21-direct_small_copy
	.cfi_endproc
                                        // -- End function
	.globl	data_read                       // -- Begin function data_read
	.p2align	2
	.type	data_read,@function
data_read:                              // @data_read
	.cfi_startproc
// %bb.0:
	ldr	x8, [x0]
	ldr	w0, [x8]
	ret
.Lfunc_end22:
	.size	data_read, .Lfunc_end22-data_read
	.cfi_endproc
                                        // -- End function
	.globl	direct_data_read                // -- Begin function direct_data_read
	.p2align	2
	.type	direct_data_read,@function
direct_data_read:                       // @direct_data_read
	.cfi_startproc
// %bb.0:
	ldr	x8, [x0]
	ldr	w0, [x8]
	ret
.Lfunc_end23:
	.size	direct_data_read, .Lfunc_end23-direct_data_read
	.cfi_endproc
                                        // -- End function
	.globl	data_borrow                     // -- Begin function data_borrow
	.p2align	2
	.type	data_borrow,@function
data_borrow:                            // @data_borrow
	.cfi_startproc
// %bb.0:
	b	data_read
.Lfunc_end24:
	.size	data_borrow, .Lfunc_end24-data_borrow
	.cfi_endproc
                                        // -- End function
	.globl	direct_data_borrow              // -- Begin function direct_data_borrow
	.p2align	2
	.type	direct_data_borrow,@function
direct_data_borrow:                     // @direct_data_borrow
	.cfi_startproc
// %bb.0:
	b	direct_data_read
.Lfunc_end25:
	.size	direct_data_borrow, .Lfunc_end25-direct_data_borrow
	.cfi_endproc
                                        // -- End function
	.globl	data_copy                       // -- Begin function data_copy
	.p2align	2
	.type	data_copy,@function
data_copy:                              // @data_copy
	.cfi_startproc
// %bb.0:
	b	data_read
.Lfunc_end26:
	.size	data_copy, .Lfunc_end26-data_copy
	.cfi_endproc
                                        // -- End function
	.globl	direct_data_copy                // -- Begin function direct_data_copy
	.p2align	2
	.type	direct_data_copy,@function
direct_data_copy:                       // @direct_data_copy
	.cfi_startproc
// %bb.0:
	b	direct_data_read
.Lfunc_end27:
	.size	direct_data_copy, .Lfunc_end27-direct_data_copy
	.cfi_endproc
                                        // -- End function
	.globl	identity_read                   // -- Begin function identity_read
	.p2align	2
	.type	identity_read,@function
identity_read:                          // @identity_read
	.cfi_startproc
// %bb.0:
	ret
.Lfunc_end28:
	.size	identity_read, .Lfunc_end28-identity_read
	.cfi_endproc
                                        // -- End function
	.globl	raw_identity_read               // -- Begin function raw_identity_read
	.p2align	2
	.type	raw_identity_read,@function
raw_identity_read:                      // @raw_identity_read
	.cfi_startproc
// %bb.0:
	ret
.Lfunc_end29:
	.size	raw_identity_read, .Lfunc_end29-raw_identity_read
	.cfi_endproc
                                        // -- End function
	.globl	identity_copy                   // -- Begin function identity_copy
	.p2align	2
	.type	identity_copy,@function
identity_copy:                          // @identity_copy
	.cfi_startproc
// %bb.0:
	b	identity_read
.Lfunc_end30:
	.size	identity_copy, .Lfunc_end30-identity_copy
	.cfi_endproc
                                        // -- End function
	.globl	raw_identity_copy               // -- Begin function raw_identity_copy
	.p2align	2
	.type	raw_identity_copy,@function
raw_identity_copy:                      // @raw_identity_copy
	.cfi_startproc
// %bb.0:
	ret
.Lfunc_end31:
	.size	raw_identity_copy, .Lfunc_end31-raw_identity_copy
	.cfi_endproc
                                        // -- End function
	.type	.L.str,@object                  // @.str
	.section	.rodata.str1.1,"aMS",@progbits,1
.L.str:
	.asciz	"Reference values: %d checks, %d failures\n"
	.size	.L.str, 42

	.type	_ZN12_GLOBAL__N_16checksE,@object // @_ZN12_GLOBAL__N_16checksE
	.local	_ZN12_GLOBAL__N_16checksE
	.comm	_ZN12_GLOBAL__N_16checksE,4,4
	.type	_ZN12_GLOBAL__N_18failuresE,@object // @_ZN12_GLOBAL__N_18failuresE
	.local	_ZN12_GLOBAL__N_18failuresE
	.comm	_ZN12_GLOBAL__N_18failuresE,4,4
	.type	.L.str.11,@object               // @.str.11
.L.str.11:
	.asciz	"FAIL: %s\n"
	.size	.L.str.11, 10

	.type	.L.str.14,@object               // @.str.14
.L.str.14:
	.asciz	"hello"
	.size	.L.str.14, 6

	.type	.L.str.15,@object               // @.str.15
.L.str.15:
	.asciz	"assignment to an owning ordinary type mutates the original owner"
	.size	.L.str.15, 65

	.type	.L.str.16,@object               // @.str.16
.L.str.16:
	.asciz	"world"
	.size	.L.str.16, 6

	.type	.L.str.17,@object               // @.str.17
.L.str.17:
	.asciz	"equality works for refs, underlying values, and reversed operands"
	.size	.L.str.17, 66

	.type	.L.str.18,@object               // @.str.18
.L.str.18:
	.asciz	"three-way comparison forwards heterogeneous and reversed operands"
	.size	.L.str.18, 66

	.type	_ZN14reference_test11NativeOwner5movesE,@object // @_ZN14reference_test11NativeOwner5movesE
	.section	.bss._ZN14reference_test11NativeOwner5movesE,"awG",@nobits,_ZN14reference_test11NativeOwner5movesE,comdat
	.weak	_ZN14reference_test11NativeOwner5movesE
	.p2align	2, 0x0
_ZN14reference_test11NativeOwner5movesE:
	.word	0                               // 0x0
	.size	_ZN14reference_test11NativeOwner5movesE, 4

	.type	_ZN14reference_test11NativeOwner8releasesE,@object // @_ZN14reference_test11NativeOwner8releasesE
	.section	.bss._ZN14reference_test11NativeOwner8releasesE,"awG",@nobits,_ZN14reference_test11NativeOwner8releasesE,comdat
	.weak	_ZN14reference_test11NativeOwner8releasesE
	.p2align	2, 0x0
_ZN14reference_test11NativeOwner8releasesE:
	.word	0                               // 0x0
	.size	_ZN14reference_test11NativeOwner8releasesE, 4

	.type	_ZN14reference_test12IntegerOwner5movesE,@object // @_ZN14reference_test12IntegerOwner5movesE
	.section	.bss._ZN14reference_test12IntegerOwner5movesE,"awG",@nobits,_ZN14reference_test12IntegerOwner5movesE,comdat
	.weak	_ZN14reference_test12IntegerOwner5movesE
	.p2align	2, 0x0
_ZN14reference_test12IntegerOwner5movesE:
	.word	0                               // 0x0
	.size	_ZN14reference_test12IntegerOwner5movesE, 4

	.type	_ZN14reference_test12IntegerOwner8releasesE,@object // @_ZN14reference_test12IntegerOwner8releasesE
	.section	.bss._ZN14reference_test12IntegerOwner8releasesE,"awG",@nobits,_ZN14reference_test12IntegerOwner8releasesE,comdat
	.weak	_ZN14reference_test12IntegerOwner8releasesE
	.p2align	2, 0x0
_ZN14reference_test12IntegerOwner8releasesE:
	.word	0                               // 0x0
	.size	_ZN14reference_test12IntegerOwner8releasesE, 4

	.type	_ZN14reference_test9SmallData5movesE,@object // @_ZN14reference_test9SmallData5movesE
	.section	.bss._ZN14reference_test9SmallData5movesE,"awG",@nobits,_ZN14reference_test9SmallData5movesE,comdat
	.weak	_ZN14reference_test9SmallData5movesE
	.p2align	2, 0x0
_ZN14reference_test9SmallData5movesE:
	.word	0                               // 0x0
	.size	_ZN14reference_test9SmallData5movesE, 4

	.type	_ZN14reference_test9SmallData12destructionsE,@object // @_ZN14reference_test9SmallData12destructionsE
	.section	.bss._ZN14reference_test9SmallData12destructionsE,"awG",@nobits,_ZN14reference_test9SmallData12destructionsE,comdat
	.weak	_ZN14reference_test9SmallData12destructionsE
	.p2align	2, 0x0
_ZN14reference_test9SmallData12destructionsE:
	.word	0                               // 0x0
	.size	_ZN14reference_test9SmallData12destructionsE, 4

	.type	_ZN14reference_test13CompositeData5movesE,@object // @_ZN14reference_test13CompositeData5movesE
	.section	.bss._ZN14reference_test13CompositeData5movesE,"awG",@nobits,_ZN14reference_test13CompositeData5movesE,comdat
	.weak	_ZN14reference_test13CompositeData5movesE
	.p2align	2, 0x0
_ZN14reference_test13CompositeData5movesE:
	.word	0                               // 0x0
	.size	_ZN14reference_test13CompositeData5movesE, 4

	.type	_ZN14reference_test13CompositeData12destructionsE,@object // @_ZN14reference_test13CompositeData12destructionsE
	.section	.bss._ZN14reference_test13CompositeData12destructionsE,"awG",@nobits,_ZN14reference_test13CompositeData12destructionsE,comdat
	.weak	_ZN14reference_test13CompositeData12destructionsE
	.p2align	2, 0x0
_ZN14reference_test13CompositeData12destructionsE:
	.word	0                               // 0x0
	.size	_ZN14reference_test13CompositeData12destructionsE, 4

	.section	".linker-options","e",@llvm_linker_options
	.ident	"Android (16134705, +pgo, +bolt, +lto, +mlgo, based on r574158c) clang version 21.0.0 (https://android.googlesource.com/toolchain/llvm-project 9f872551d3c681d06fd303b36f16ed5c274735eb)"
	.section	".note.GNU-stack","",@progbits
