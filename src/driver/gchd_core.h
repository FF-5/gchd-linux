/* SPDX-License-Identifier: GPL-2.0 */
/* Shared by the files of the former core.c (not the protocol code). */
#ifndef GCHD_CORE_H
#define GCHD_CORE_H

#include <linux/kthread.h>
#include <linux/v4l2-dv-timings.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/timekeeping.h>
#include <linux/jiffies.h>
#include <linux/workqueue.h>
#include "elgato_gchd.h"

/* Private V4L2 control "Stretch SD Input". */
#define V4L2_CID_GCHD_STRETCH (V4L2_CID_USER_BASE + 0x10f1)
/* 0x10f2: "Allow 50/60 fps" until 0.5.25 (the inverse of 0x10f5). */
#define V4L2_CID_GCHD_LEVEL31 (V4L2_CID_USER_BASE + 0x10f5)
#define V4L2_CID_GCHD_HDMI_RANGE (V4L2_CID_USER_BASE + 0x10f3)
#define V4L2_CID_GCHD_AUDIO_GAIN (V4L2_CID_USER_BASE + 0x10f4)

struct gchd_mode {
 u32 width;
 u32 height;
 u32 fps_num;
 u32 fps_den;
 bool interlaced;
};

void gchd_release_ref(struct kref *ref);
void gchd_set_negotiated(struct gchd *d, u32 width, u32 height);
bool gchd_std_is_50hz(v4l2_std_id std);
v4l2_std_id gchd_analog_std(const struct gchd *d);
void gchd_update_tvnorms(struct gchd *d);
enum v4l2_field gchd_field(const struct gchd *d);
extern struct mutex gchd_last_input_lock;
extern unsigned int gchd_last_input;
unsigned int gchd_rate_slot(const struct gchd *d);
void gchd_rate_store(struct gchd *d);
void gchd_rate_load_bitrate(struct gchd *d);
void gchd_rate_load(struct gchd *d);
void gchd_settings_save(struct gchd *d);
void gchd_settings_load(struct gchd *d);
void gchd_set_lifecycle(struct gchd *d, enum gchd_state state);
void gchd_input_selection_enter(struct gchd *d);
void gchd_deliver(struct gchd *d);
int gchd_rx(void *arg);
int gchd_capture_stop(struct gchd *d);
void gchd_detection_worker(struct work_struct *work);
void gchd_mode_workfn(struct work_struct *work);
u32 gchd_fmt_sizeimage(u32 pixfmt);
s32 gchd_ctrl_bitrate_value(const struct gchd *d);
void gchd_level31_active(struct gchd *d);
void gchd_bitrate_range_locked(struct gchd *d);
void gchd_ctrls_show(struct gchd *d);
extern const struct v4l2_ctrl_ops gchd_ctrl_ops;

#endif
