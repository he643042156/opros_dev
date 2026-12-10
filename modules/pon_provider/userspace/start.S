/* Minimal ARM EABI startup for a RouterOS userland binary.
 *
 * Matches the classic ARM crt1 sequence used by /nova/bin/mproxy:
 *   __libc_start_main(main, argc, argv, init, fini, rtld_fini, stack_end)
 * RouterOS' /lib/libc.so exports __libc_start_main; init/fini are 0 because
 * this provider has no static constructors.
 */
	.syntax unified
	.arm
	.text
	.global _start
	.extern main
	.extern __libc_start_main

_start:
	mov	fp, #0
	mov	lr, #0
	pop	{r1}			/* argc */
	mov	r2, sp			/* argv */
	ldr	r3, =fini
	push	{fp}			/* stack_end */
	push	{r0}			/* rtld_fini */
	push	{r3}			/* fini */
	ldr	r3, =init
	ldr	r0, =main
	bl	__libc_start_main
1:	b	1b

	.align	2
init:	.word	0
fini:	.word	0

	.section .note.GNU-stack,"",%progbits
