/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * fck-nrf - the radio settings of the firmware, all of them, in this one table.
 *
 * The table is open: 2400 to 2500 MHz, the firmware's channels 0 to 100, up to the nRF54L15's
 * highest power. Which frequencies and power are allowed depends on where the module is used, and keeping
 * to them is the responsibility of whoever uses it. What stays is that no unmodulated carrier is
 * left on the air after a packet. rf.c reads every one of these numbers from here and holds none
 * of its own.
 *
 * A fork that needs other limits changes them here, and only here.
 */
#ifndef FCK_NRF_LIMITS_H
#define FCK_NRF_LIMITS_H

#include <stdint.h>

struct fck_nrf_limits {
	/* Transmitting (rf ping, rf echo): the centre frequencies it may use, in MHz. */
	uint16_t tx_mhz_min;
	uint16_t tx_mhz_max;
	/* The highest TX power it sets, in dBm. A request above it is brought down to it. */
	int8_t tx_dbm_max;
	/* No unmodulated carrier: a transmitter that is still on this long after its packet
	 * should have left the air is switched off, in microseconds. (After a packet the RADIO
	 * would otherwise idle on its carrier.) */
	uint16_t tx_overrun_us;
	/* Receiving (rf spec, rf sniff): the centre frequencies it may listen on, in MHz. */
	uint16_t rx_mhz_min;
	uint16_t rx_mhz_max;
};

static const struct fck_nrf_limits fck_nrf_limits = {
	.tx_mhz_min = 2400,
	.tx_mhz_max = 2500,
	.tx_dbm_max = 8,
	.tx_overrun_us = 300,
	.rx_mhz_min = 2400,
	.rx_mhz_max = 2500,
};

#endif /* FCK_NRF_LIMITS_H */
