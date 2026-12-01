/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Exynos5420 very-early init + pre-console debug.  __cpu_early_init runs from
 * crt0 before relocation: masks IRQs, stops the BL watchdog, finds the BL
 * framebuffer in FIMD0 and paints a magenta stripe.
 *
 * Pre-console debug: post codes and an exception dump drawn
 * straight into the bootloader's framebuffer.  No stack, no C, ARM state.
 *
 * Panel layout (assumes 2560 px stride, 32 bpp - what the v1awifi BL sets):
 *   y  0..15  magenta stripe            (__cpu_early_init ran)
 *   y 20..43  post-code squares         early_mark(idx, color)
 *             idx 0..15 green = stages, idx 16+type red = exception
 *   y 96..    exception dump in large hex text (early_exc.c), or the C
 *             panel console once it is up
 */

#define STRIDE		(2560 * 4)
#define MARK_Y		20
#define MARK_SZ		24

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
#define FIMD0_BASE	0x14400000	/* FIMD1 on Exynos5420 */
#define WDT_BASE	0x101D0000
#define STRIPE_BYTES	(2560 * 4 * 16)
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
	cmp	r0, #0x20000000
	blo	3f
	cmp	r0, #0xE0000000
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

/*
 * Early exception vectors, installed by crt0 right after relocation (LK
 * switches VBAR to its own table in arch_early_init).  Each stub saves the
 * unbanked registers before touching anything, then exynos_early_exc_dump()
 * (C, early_exc.c) prints them in large text on the panel.
 */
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

/* sp is banked in every exception mode, so it is free to use as a pointer */
/* A fault inside the dump must not overwrite the first frame: if the busy
 * flag is set, go straight to nested_exc (orange square 31, spin). */
#define EXC_STUB(name, type)		\
name:					\
	ldr	sp, =exynos_exc_busy;	\
	ldr	sp, [sp];		\
	cmp	sp, #0;			\
	bne	nested_exc;		\
	ldr	sp, =exynos_exc_frame;	\
	stmia	sp, {r0-r12};		\
	mov	r0, #(type);		\
	b	early_exc

EXC_STUB(exc_reset, 0)
EXC_STUB(exc_undef, 1)
EXC_STUB(exc_svc, 2)
EXC_STUB(exc_pabt, 3)
EXC_STUB(exc_dabt, 4)
EXC_STUB(exc_rsvd, 5)
EXC_STUB(exc_irq, 6)
EXC_STUB(exc_fiq, 7)

/* frame layout: r0-r12, lr, spsr, dfar, dfsr, ifar, ifsr, type (see early_exc.c) */
nested_exc:
	cpsid	aif
	mov	r0, #31
	ldr	r1, =0xFFFF8000
	bl	early_mark
7:	wfi
	b	7b

early_exc:
	cpsid	aif
	ldr	r4, =exynos_exc_busy
	mov	r1, #1
	str	r1, [r4]
	ldr	r4, =exynos_exc_frame
	str	lr, [r4, #(13 * 4)]
	mrs	r1, spsr
	str	r1, [r4, #(14 * 4)]
	mrc	p15, 0, r1, c6, c0, 0		/* DFAR */
	str	r1, [r4, #(15 * 4)]
	mrc	p15, 0, r1, c5, c0, 0		/* DFSR */
	str	r1, [r4, #(16 * 4)]
	mrc	p15, 0, r1, c6, c0, 2		/* IFAR */
	str	r1, [r4, #(17 * 4)]
	mrc	p15, 0, r1, c5, c0, 1		/* IFSR */
	str	r1, [r4, #(18 * 4)]
	str	r0, [r4, #(19 * 4)]
	/* red post-code square at 16 + type */
	add	r0, r0, #16
	ldr	r1, =0xFFFF0000
	bl	early_mark
	ldr	sp, =exynos_exc_stack_top
	mov	r0, r4
	blx	exynos_early_exc_dump
6:	wfi
	b	6b

.ltorg

.bss
.align 3
exynos_exc_busy:
	.space	4
.align 3
.globl exynos_exc_frame
exynos_exc_frame:
	.space	(20 * 4)
.align 3
exynos_exc_stack:
	.space	2048
exynos_exc_stack_top:
