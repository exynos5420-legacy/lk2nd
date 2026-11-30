// SPDX-License-Identifier: BSD-3-Clause
/*
 * GT-N7000 bring-up app: proves LK is alive (threads, timer IRQ, heap) and
 * dumps what the Samsung bootloader handed over.
 */
#include <app.h>
#include <debug.h>
#include <string.h>
#include <kernel/thread.h>
#include <platform.h>
#include <platform/timer.h>

/* crt0.S: r0..r3 at entry, then the load address */
extern uint32_t lk_boot_args[4];
extern uint32_t lk_boot_addr;

#define ATAG_NONE	0x00000000
#define ATAG_CORE	0x54410001
#define ATAG_MEM	0x54410002
#define ATAG_CMDLINE	0x54410009

static void dump_atags(uint32_t addr)
{
	uint32_t *t = (uint32_t *)addr;
	int n = 0;

	if (addr < 0x40000000 || addr >= 0x7C000000 || t[1] != ATAG_CORE) {
		dprintf(INFO, "atags: none at 0x%08x\n", addr);
		return;
	}

	while (t[0] && n++ < 64) {
		switch (t[1]) {
		case ATAG_MEM:
			dprintf(INFO, "atag mem: 0x%08x @ 0x%08x\n", t[2], t[3]);
			break;
		case ATAG_CMDLINE:
			dprintf(INFO, "atag cmdline: %s\n", (char *)&t[2]);
			break;
		default:
			dprintf(INFO, "atag 0x%08x (%u words)\n", t[1], t[0]);
			break;
		}
		t += t[0];
	}
}

static int heartbeat(void *arg)
{
	unsigned n = 0;

	for (;;) {
		dprintf(INFO, "alive %u: %u ms, %llu us\n", n++,
			(unsigned)current_time(),
			(unsigned long long)current_time_hires());
		thread_sleep(1000);
	}
	return 0;
}

static void bringup_init(const struct app_descriptor *app)
{
	dprintf(ALWAYS, "\nlk2nd-n7000 bring-up\n");
	dprintf(INFO, "loaded @ 0x%08x, r0=0x%x r1(mach)=0x%x r2(atags)=0x%x\n",
		lk_boot_addr, lk_boot_args[0], lk_boot_args[1], lk_boot_args[2]);
	dump_atags(lk_boot_args[2]);

	thread_resume(thread_create("heartbeat", heartbeat, NULL,
				    DEFAULT_PRIORITY, DEFAULT_STACK_SIZE));
}

APP_START(n7000_bringup)
	.init = bringup_init,
APP_END
