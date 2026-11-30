/* SPDX-License-Identifier: BSD-3-Clause */
/* Same reason names as platform/msm_shared/reboot.h so generic lk2nd code builds. */
#ifndef __REBOOT_H__
#define __REBOOT_H__

enum reboot_reason {
	REBOOT_MODE_UNKNOWN	= 0x00,
	RECOVERY_MODE		= 0x77665502,
	FASTBOOT_MODE		= 0x77665500,
	ALARM_BOOT		= 0x77665503,
	NORMAL_DLOAD		= 0xF0000001,
	EMERGENCY_DLOAD,
	NORMAL_MODE		= 0x0,
	DLOAD			= 0x1,
};

#endif
