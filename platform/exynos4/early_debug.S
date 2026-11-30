/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Exynos4 very-early init + pre-console debug.  __cpu_early_init runs from
 * crt0 before relocation: masks IRQs, stops the BL watchdog, finds the BL
 * framebuffer in FIMD0 and paints a magenta stripe.
 *
 * Pre-console debug: post codes and an exception dump drawn
 * straight into the bootloader's framebuffer.  No stack, no C, ARM state.
 *
 * Panel layout (assumes 800 px stride, 32 bpp - what the N7000 BL sets):
 *   y  0..15  magenta stripe            (__cpu_early_init ran)
 *   y 20..43  post-code squares         early_mark(idx, color)
 *             idx 0..15 green = stages, idx 16+type red = exception
 *   y 50..57  faulting PC (lr), 32 bits, MSB left: white = 1, grey = 0
 *   y 62..69  DFAR
 *   y 74..81  DFSR
 *   y 86..93  IFSR
 *   y 96..    C panel console
 */

#define STRIDE		(800 * 4)
#define MARK_Y		20
#define MARK_SZ		24
#define BIT_SZ		8

.text
.arm

/* Framebuffer base found by __cpu_early_init (0 = none).  Lives in .text so
 * the pre-relocation store is carried along by crt0's relocation copy. */
.globl exynos_early_fb
.align 2
exynos_early_fb:
	.word	0

/*
 * Very-early CPU init (merged from cpu_early_init.S, see header there).
 */
#define FIMD0_BASE	0x11C00000
#define WDT_BASE	0x10060000
#define STRIPE_BYTES	(800 * 4 * 16)
#define STRIPE_COLOR	0xFFFF00FF

.globl __cpu_early_init
__cpu_early_init:
	cpsid	if

	/* WTCON: bit5 = timer enable, bit0 = reset enable */
	ldr	r1, =WDT_BASE
	ldr	r0, [r1]
	bic	r0, r0, #(1 << 5)
	bic	r0, r0, #(1 << 0)
	str	r0, [r1]

	/* Scan FIMD0 windows 0..4 for the first enabled one with a sane
	 * buffer address in DRAM. */
	ldr	r4, =FIMD0_BASE
	mov	r5, #0
1:
	add	r6, r4, #0x20
	ldr	r0, [r6, r5, lsl #2]		/* WINCON<n> */
	tst	r0, #1
	beq	3f
	/* VIDW<n>ADD0B0: 0xA0 + 8n for win0/1, 0xB0 + 8(n-2) for win2..4,
	 * which is the same thing: 0xA0 + 8n. */
	add	r6, r4, #0xA0
	ldr	r0, [r6, r5, lsl #3]
	cmp	r0, #0x40000000
	blo	3f
	cmp	r0, #0x80000000
	bhs	3f

	/* remember it for early_mark()/early_exc (pc-relative: we run
	 * from the load address here, relocation copies the word along) */
	adr	r1, exynos_early_fb
	str	r0, [r1]

	/* paint */
	ldr	r1, =STRIPE_COLOR
	ldr	r2, =STRIPE_BYTES
2:
	str	r1, [r0], #4
	subs	r2, r2, #4
	bgt	2b
	b	4f
3:
	add	r5, r5, #1
	cmp	r5, #5
	blo	1b
4:
	dsb
	bx	lr


/* void early_mark(unsigned idx, uint32_t color)  - clobbers r0-r3, r12 */
.globl early_mark
.type early_mark, %function
early_mark:
	adr	r2, exynos_early_fb
	ldr	r2, [r2]
	cmp	r2, #0
	bxeq	lr
	ldr	r3, =(MARK_Y * STRIDE + 8 * 4)
	add	r2, r2, r3
	add	r2, r2, r0, lsl #7		/* idx * 32 px * 4 bytes */
	mov	r3, #MARK_SZ
1:	mov	r12, #0
2:	str	r1, [r2, r12, lsl #2]
	add	r12, r12, #1
	cmp	r12, #MARK_SZ
	blo	2b
	add	r2, r2, #(STRIDE & 0xff00)
	add	r2, r2, #(STRIDE & 0x00ff)
	subs	r3, r3, #1
	bne	1b
	dsb
	bx	lr

/* early_word: r0 = value, r1 = y.  Clobbers r0-r3, r5, r6, r12. */
early_word:
	adr	r2, exynos_early_fb
	ldr	r2, [r2]
	cmp	r2, #0
	bxeq	lr
	ldr	r3, =STRIDE
	mla	r2, r1, r3, r2			/* row start */
	add	r2, r2, #(8 * 4)
	mov	r5, #32				/* bits left */
3:	tst	r0, #0x80000000
	ldrne	r6, =0xFFFFFFFF
	ldreq	r6, =0xFF404040
	mov	r3, #BIT_SZ			/* rows */
	mov	r1, r2
4:	mov	r12, #0
5:	str	r6, [r1, r12, lsl #2]
	add	r12, r12, #1
	cmp	r12, #BIT_SZ
	blo	5b
	add	r1, r1, #(STRIDE & 0xff00)
	add	r1, r1, #(STRIDE & 0x00ff)
	subs	r3, r3, #1
	bne	4b
	add	r2, r2, #(12 * 4)		/* next bit: 12 px right */
	lsl	r0, r0, #1
	subs	r5, r5, #1
	bne	3b
	bx	lr

/* Early exception vectors, installed by crt0 right after relocation. */
.globl exynos_early_vectors
.align 5
exynos_early_vectors:
	b	exc_reset
	b	exc_undef
	b	exc_svc
	b	exc_pabt
	b	exc_dabt
	b	exc_rsvd
	b	exc_irq
	b	exc_fiq

exc_reset:	mov r7, #0
		b early_exc
exc_undef:	mov r7, #1
		b early_exc
exc_svc:	mov r7, #2
		b early_exc
exc_pabt:	mov r7, #3
		b early_exc
exc_dabt:	mov r7, #4
		b early_exc
exc_rsvd:	mov r7, #5
		b early_exc
exc_irq:	mov r7, #6
		b early_exc
exc_fiq:	mov r7, #7
		b early_exc

early_exc:
	cpsid	aif
	mov	r4, lr
	add	r0, r7, #16
	ldr	r1, =0xFFFF0000
	bl	early_mark
	mov	r0, r4
	mov	r1, #50
	bl	early_word
	mrc	p15, 0, r0, c6, c0, 0		/* DFAR */
	mov	r1, #62
	bl	early_word
	mrc	p15, 0, r0, c5, c0, 0		/* DFSR */
	mov	r1, #74
	bl	early_word
	mrc	p15, 0, r0, c5, c0, 1		/* IFSR */
	mov	r1, #86
	bl	early_word
6:	wfi
	b	6b

.ltorg
