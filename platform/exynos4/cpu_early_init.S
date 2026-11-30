/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Exynos4 very-early CPU init, called from crt0 *before* relocation, with no
 * stack and the MMU/D-cache off.  Position independent.
 *
 *  1. mask IRQ/FIQ (the Samsung BL does not guarantee it),
 *  2. stop the watchdog the BL may have left armed,
 *  3. paint a magenta stripe across the top of the framebuffer the BL left
 *     programmed in FIMD0, so "LK got control" is visible on the panel even
 *     if we die before the C console comes up.
 *
 * The FIMD scan mirrors Exynos441xPkg BootShim.S.
 */

#define FIMD0_BASE	0x11C00000
#define WDT_BASE	0x10060000

#define STRIPE_BYTES	(800 * 4 * 16)	/* 16 lines at 32bpp (32 at 16bpp) */
#define STRIPE_COLOR	0xFFFF00FF	/* magenta in both RGB and BGR order */

.text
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

.ltorg
