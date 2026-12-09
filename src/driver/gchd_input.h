/* SPDX-License-Identifier: GPL-2.0 */
/* Shared by the input files (input, hdmi, component, analog, picture). */
#ifndef GCHD_INPUT_H
#define GCHD_INPUT_H

#include <linux/module.h>
#include <linux/delay.h>
#include "elgato_gchd.h"
#include "gchd_mailbox.h"

struct gchd_csc {
 u8 header;
 s16 m[9];
};

extern unsigned int signal_active_retries;
extern unsigned int signal_inactive_retries;
extern unsigned int signal_poll_delay_ms;

/* The signal parameters within their range (they can be changed at any time). */
static inline unsigned int gchd_signal_retries(unsigned int retries)
{
 return clamp(retries, 1U, 20U);
}

static inline unsigned int gchd_signal_delay_ms(void)
{
 return min(READ_ONCE(signal_poll_delay_ms), 2000U);
}
bool gchd_component_rate_valid(u32 value);
bool gchd_component_timing_valid(u32 value);
int gchd_mail_seq(struct gchd *d, const struct gchd_mail_cmd *s, size_t n);
int gchd_hdmi_read_signal(struct gchd *d, u32 *sum6463, u32 *count6463,
                                  u32 *sum6665, u32 *count6665, bool *rgb);
int gchd_be_poll_status(struct gchd *d, u8 *status);
int gchd_prepare_analog_detection(struct gchd *d);
extern const struct gchd_csc gchd_csc_rgb[2][2];
int gchd_csc_put(struct gchd *d, const struct gchd_csc *c, u16 y_offset);
bool gchd_hdmi_mode(struct gchd *d, u32 lines, u32 rate);
int gchd_setup_subblock(struct gchd *d);
int gchd_configure_hdmi(struct gchd *d);
int gchd_be_retrigger(struct gchd *d);
int gchd_be_wait_status(struct gchd *d, unsigned int timeout_ms, u8 *status);
int gchd_be_retrigger_settle(struct gchd *d);
int gchd_analog_backend_table(struct gchd *d, bool pal);
void gchd_analog_note_std(struct gchd *d, u8 family);
int gchd_configure_composite(struct gchd *d);
int gchd_configure_component(struct gchd *d);
int gchd_prepare_component_detection(struct gchd *d);
int gchd_prepare_hdmi_detection(struct gchd *d);
int gchd_fe_hd_common(struct gchd *d);
int gchd_encoder_program(struct gchd *d);

#endif
