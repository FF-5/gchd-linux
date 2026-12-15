// SPDX-License-Identifier: GPL-2.0
/* Remembered settings: module parameters, settings per output mode. */
#include "gchd_core.h"

/*
 * Remembered settings. The module parameters hold the settings in use; on
 * every change the driver updates them and sends a "change" uevent with
 * all values (GCHD_*), from which a udev rule writes them to modprobe.d,
 * so the next load starts with them. HDMI and the defaults on first use.
 */
DEFINE_MUTEX(gchd_last_input_lock);
unsigned int gchd_last_input;
module_param_named(input, gchd_last_input, uint, 0644);
MODULE_PARM_DESC(input, "Input: 0 HDMI, 1 component, 2 composite, 3 S-video");
static unsigned int gchd_set_output;
module_param_named(output, gchd_set_output, uint, 0644);
MODULE_PARM_DESC(output, "Composite/S-video output size: 0 source size, 1 640x480, 2 480x360");
static unsigned int gchd_set_format;
module_param_named(format, gchd_set_format, uint, 0644);
MODULE_PARM_DESC(format, "Pixel format: 0 H.264, 1 MPEG transport stream");
static unsigned int gchd_set_stretch;
module_param_named(stretch, gchd_set_stretch, uint, 0644);
MODULE_PARM_DESC(stretch, "Stretch SD input (composite/S-video): 0 off, 1 on");
static unsigned int gchd_set_hd_output;
module_param_named(hd_output, gchd_set_hd_output, uint, 0644);
MODULE_PARM_DESC(hd_output, "Component output size: 0 source size, 1 640x480, 2 480x360, 3 1280x720");
/* 2: not given (older settings files: allow_5060, its inverse). */
static unsigned int gchd_set_level31 = 2;
module_param_named(level31, gchd_set_level31, uint, 0644);
MODULE_PARM_DESC(level31, "HDMI/component: H.264 level 3.1 encoding for 480p/576p/720p (0 off, 1 on)");
static unsigned int gchd_set_allow_5060 = 1;
module_param_named(allow_5060, gchd_set_allow_5060, uint, 0444);
MODULE_PARM_DESC(allow_5060, "Older settings files: 'Allow 50/60 fps', the inverse of level31");
static unsigned int gchd_set_hdmi_range;
module_param_named(hdmi_range, gchd_set_hdmi_range, uint, 0644);
MODULE_PARM_DESC(hdmi_range, "HDMI color range of RGB sources: 0 standard, 1 expanded");
static int gchd_set_picture[4];
static int gchd_set_picture_n;
module_param_array_named(picture, gchd_set_picture, int, &gchd_set_picture_n, 0644);
MODULE_PARM_DESC(picture, "Brightness, contrast, saturation (-100 ... 100), hue (-180 ... 180 degrees)");
static int gchd_set_audio_gain;
module_param_named(audio_gain, gchd_set_audio_gain, int, 0644);
MODULE_PARM_DESC(audio_gain, "Analog audio gain in dB (-12 ... 12)");
/*
 * Detailed messages for troubleshooting and tests (gchd_dbg()): off by
 * default, switchable while the driver runs.
 */
bool gchd_debug;
module_param_named(debug, gchd_debug, bool, 0644);
MODULE_PARM_DESC(debug, "Log detailed messages for troubleshooting (0 off, 1 on)");

/*
 * Latency marks for benchmarks: "gchd-timing: <microseconds> <event>" at
 * requests, device commands and their completion, and the first stream
 * data after START.
 */
bool gchd_timing;
module_param_named(timing, gchd_timing, bool, 0644);
MODULE_PARM_DESC(timing, "Log latency marks (gchd-timing) and data-path statistics (gchd-perf) for benchmarks");

void gchd_mark(struct gchd *d, const char *fmt, ...)
{
 char event[96];
 va_list ap;

 if (!READ_ONCE(gchd_timing))
  return;
 va_start(ap, fmt);
 vsnprintf(event, sizeof(event), fmt, ap);
 va_end(ap);
 dev_info(&d->intf->dev, "gchd-timing: %llu %s\n",
          (unsigned long long)(ktime_get_ns() / 1000), event);
}

/* After START: mark the first stream data and the first buffer. */
void gchd_mark_start(struct gchd *d)
{
 if (!READ_ONCE(gchd_timing))
  return;
 WRITE_ONCE(d->mark_rx, true);
 WRITE_ONCE(d->mark_user, true);
}

static unsigned int gchd_set_std[2];
module_param_named(std_composite, gchd_set_std[0], uint, 0644);
MODULE_PARM_DESC(std_composite, "Last standard on composite: 0 unknown, 1 NTSC (60 Hz), 2 PAL (50 Hz)");
module_param_named(std_svideo, gchd_set_std[1], uint, 0644);
MODULE_PARM_DESC(std_svideo, "Last standard on S-video: 0 unknown, 1 NTSC (60 Hz), 2 PAL (50 Hz)");

/*
 * Bitrate settings per output mode, the same for every input: the mode last
 * used there and a bitrate per mode (kbit/s, 0 automatic). Order: 480x360,
 * 640x480 and 720x480i/576i, 720x480p/576p, 1280x720 at 60 frames per
 * second, 1280x720 at 30 and scaled from 1080, 1920x1080.
 */
static unsigned int gchd_set_out_mode[GCHD_RATE_SLOTS] = { 0, 1, 1, 1, 1, 1 };
static int gchd_set_out_mode_n;
module_param_array_named(out_bitrate_mode, gchd_set_out_mode, uint,
                         &gchd_set_out_mode_n, 0644);
MODULE_PARM_DESC(out_bitrate_mode, "Bitrate mode per output mode (0 VBR, 1 CBR): 480x360 (VBR only), 640x480 and 720x480i/576i, 720x480p/576p, 1280x720 at 60 fps, 1280x720 at 30 fps and scaled from 1080, 1920x1080");
static unsigned int gchd_set_out_cbr[GCHD_RATE_SLOTS];
static int gchd_set_out_cbr_n;
module_param_array_named(out_bitrate_cbr, gchd_set_out_cbr, uint,
                         &gchd_set_out_cbr_n, 0644);
MODULE_PARM_DESC(out_bitrate_cbr, "Last CBR bitrate per output mode (as out_bitrate_mode) in kbit/s, 0 automatic");
static unsigned int gchd_set_out_vbr[GCHD_RATE_SLOTS];
static int gchd_set_out_vbr_n;
module_param_array_named(out_bitrate_vbr, gchd_set_out_vbr, uint,
                         &gchd_set_out_vbr_n, 0644);
MODULE_PARM_DESC(out_bitrate_vbr, "Last VBR bitrate per output mode (as out_bitrate_mode) in kbit/s, 0 automatic");

/*
 * Older settings files (read when the out_bitrate_* parameters are not
 * given): bitrate settings per group, composite/S-video and HDMI/component.
 */
static unsigned int gchd_set_bitrate;
module_param_named(bitrate, gchd_set_bitrate, uint, 0444);
MODULE_PARM_DESC(bitrate, "Older settings files: composite/S-video bitrate in kbit/s");
static unsigned int gchd_set_bitrate_mode = V4L2_MPEG_VIDEO_BITRATE_MODE_CBR;
module_param_named(bitrate_mode, gchd_set_bitrate_mode, uint, 0444);
MODULE_PARM_DESC(bitrate_mode, "Older settings files: composite/S-video bitrate mode");
static unsigned int gchd_set_bitrate_cbr;
module_param_named(bitrate_cbr, gchd_set_bitrate_cbr, uint, 0444);
MODULE_PARM_DESC(bitrate_cbr, "Older settings files: composite/S-video CBR bitrate");
static unsigned int gchd_set_bitrate_vbr;
module_param_named(bitrate_vbr, gchd_set_bitrate_vbr, uint, 0444);
MODULE_PARM_DESC(bitrate_vbr, "Older settings files: composite/S-video VBR bitrate");
static unsigned int gchd_set_bitrate_small;
module_param_named(bitrate_small, gchd_set_bitrate_small, uint, 0444);
MODULE_PARM_DESC(bitrate_small, "Older settings files: composite/S-video 480x360 bitrate");
static unsigned int gchd_set_hd_bitrate_mode = V4L2_MPEG_VIDEO_BITRATE_MODE_CBR;
module_param_named(hd_bitrate_mode, gchd_set_hd_bitrate_mode, uint, 0444);
MODULE_PARM_DESC(hd_bitrate_mode, "Older settings files: HDMI/component bitrate mode");
static unsigned int gchd_set_hd_bitrate_cbr;
module_param_named(hd_bitrate_cbr, gchd_set_hd_bitrate_cbr, uint, 0444);
MODULE_PARM_DESC(hd_bitrate_cbr, "Older settings files: HDMI/component CBR bitrate");
static unsigned int gchd_set_hd_bitrate_vbr;
module_param_named(hd_bitrate_vbr, gchd_set_hd_bitrate_vbr, uint, 0444);
MODULE_PARM_DESC(hd_bitrate_vbr, "Older settings files: HDMI/component VBR bitrate");

/* Older settings files: H.264 profile and level, now automatic (ignored). */
static unsigned int gchd_set_old_h264[4];
module_param_named(h264_profile, gchd_set_old_h264[0], uint, 0444);
MODULE_PARM_DESC(h264_profile, "Older settings files: ignored");
module_param_named(h264_level, gchd_set_old_h264[1], uint, 0444);
MODULE_PARM_DESC(h264_level, "Older settings files: ignored");
module_param_named(hd_h264_profile, gchd_set_old_h264[2], uint, 0444);
MODULE_PARM_DESC(hd_h264_profile, "Older settings files: ignored");
module_param_named(hd_h264_level, gchd_set_old_h264[3], uint, 0444);
MODULE_PARM_DESC(hd_h264_level, "Older settings files: ignored");

static unsigned int gchd_std_param(v4l2_std_id std)
{
 return !std ? 0 : gchd_std_is_50hz(std) ? 2 : 1;
}

/*
 * Output mode of the picture encoded (GCHD_RATE_*): the output size, and
 * at the source size the source mode (component: the one detected last
 * while none is detected; unknown: 1920 x 1080).
 */
unsigned int gchd_rate_slot(const struct gchd *d)
{
 u8 out = gchd_out_target(d);
 u32 h = gchd_hd(d) ? gchd_hd_src_height(d) : d->input_height;
 bool il = gchd_hd(d) ? gchd_hd_src_interlaced(d) : d->input_interlaced;

 if (out == GCHD_OUT_480X360)
  return GCHD_RATE_360;
 if (out == GCHD_OUT_640X480 || d->input >= 2)
  return GCHD_RATE_SD;
 if (out == GCHD_OUT_1280X720)
  return GCHD_RATE_720;
 if (!h || h == 1080)
  return GCHD_RATE_1080;
 if (h == 720)
  return d->level31 ? GCHD_RATE_720 : GCHD_RATE_720_60;
 return il ? GCHD_RATE_SD : GCHD_RATE_SDP;
}

/* Kept bitrate of the mode in use: [0] VBR, [1] CBR; 480 x 360 is VBR only. */
static unsigned int gchd_rate_index(const struct gchd *d)
{
 return d->rate_slot != GCHD_RATE_360 && d->bitrate_mode ? 1 : 0;
}

/* Keep the bitrate settings in use for their output mode. */
void gchd_rate_store(struct gchd *d)
{
 struct gchd_rates *r = &d->rates[d->rate_slot];

 if (d->rate_slot != GCHD_RATE_360)
  r->bitrate_mode = d->bitrate_mode;
 r->bitrate[gchd_rate_index(d)] = d->bitrate_forced ? d->bitrate : 0;
}

/* Use the bitrate kept for the mode in use. */
void gchd_rate_load_bitrate(struct gchd *d)
{
 u16 b = d->rates[d->rate_slot].bitrate[gchd_rate_index(d)];

 d->bitrate_forced = b != 0;
 d->bitrate = b ? b : 40000;
}

/* Use the bitrate settings (mode, bitrate) of the output mode in effect. */
void gchd_rate_load(struct gchd *d)
{
 d->rate_slot = gchd_rate_slot(d);
 d->bitrate_mode = d->rates[d->rate_slot].bitrate_mode;
 gchd_rate_load_bitrate(d);
}


/* Store the device's settings in the parameters and announce them. */
void gchd_settings_save(struct gchd *d)
{
 char (*e)[64] = kmalloc_array(14, sizeof(*e), GFP_KERNEL);
 char *envp[15];
 const struct gchd_rates *r = d->rates;
 int i;

 gchd_rate_store(d);
 gchd_set_output = d->analog_out;
 gchd_set_format = d->pixfmt == V4L2_PIX_FMT_MPEG;
 for (i = 0; i < GCHD_RATE_SLOTS; ++i) {
  gchd_set_out_mode[i] = r[i].bitrate_mode == V4L2_MPEG_VIDEO_BITRATE_MODE_CBR;
  gchd_set_out_cbr[i] = r[i].bitrate[1];
  gchd_set_out_vbr[i] = r[i].bitrate[0];
 }
 gchd_set_stretch = d->stretch;
 gchd_set_hd_output = d->hd_out;
 gchd_set_level31 = d->level31;
 gchd_set_hdmi_range = d->hdmi_range;
 gchd_set_picture[0] = d->brightness;
 gchd_set_picture[1] = d->contrast;
 gchd_set_picture[2] = d->saturation;
 gchd_set_picture[3] = d->hue;
 gchd_set_audio_gain = d->audio_gain;
 gchd_set_std[0] = gchd_std_param(d->analog_std[0]);
 gchd_set_std[1] = gchd_std_param(d->analog_std[1]);

 if (!e)
  return;
 snprintf(e[0], sizeof(e[0]), "GCHD_INPUT=%u", d->input);
 snprintf(e[1], sizeof(e[1]), "GCHD_OUTPUT=%u", gchd_set_output);
 snprintf(e[2], sizeof(e[2]), "GCHD_FORMAT=%u", gchd_set_format);
 snprintf(e[3], sizeof(e[3]), "GCHD_OUT_BITRATE_MODE=%u,%u,%u,%u,%u,%u",
          gchd_set_out_mode[0], gchd_set_out_mode[1], gchd_set_out_mode[2],
          gchd_set_out_mode[3], gchd_set_out_mode[4], gchd_set_out_mode[5]);
 snprintf(e[4], sizeof(e[4]), "GCHD_OUT_BITRATE_CBR=%u,%u,%u,%u,%u,%u",
          gchd_set_out_cbr[0], gchd_set_out_cbr[1], gchd_set_out_cbr[2],
          gchd_set_out_cbr[3], gchd_set_out_cbr[4], gchd_set_out_cbr[5]);
 snprintf(e[5], sizeof(e[5]), "GCHD_OUT_BITRATE_VBR=%u,%u,%u,%u,%u,%u",
          gchd_set_out_vbr[0], gchd_set_out_vbr[1], gchd_set_out_vbr[2],
          gchd_set_out_vbr[3], gchd_set_out_vbr[4], gchd_set_out_vbr[5]);
 snprintf(e[6], sizeof(e[6]), "GCHD_STRETCH=%u", gchd_set_stretch);
 snprintf(e[7], sizeof(e[7]), "GCHD_STD_COMPOSITE=%u", gchd_set_std[0]);
 snprintf(e[8], sizeof(e[8]), "GCHD_STD_SVIDEO=%u", gchd_set_std[1]);
 snprintf(e[9], sizeof(e[9]), "GCHD_HD_OUTPUT=%u", gchd_set_hd_output);
 snprintf(e[10], sizeof(e[10]), "GCHD_LEVEL31=%u", gchd_set_level31);
 snprintf(e[11], sizeof(e[11]), "GCHD_HDMI_RANGE=%u", gchd_set_hdmi_range);
 snprintf(e[12], sizeof(e[12]), "GCHD_PICTURE=%d,%d,%d,%d", gchd_set_picture[0],
          gchd_set_picture[1], gchd_set_picture[2], gchd_set_picture[3]);
 snprintf(e[13], sizeof(e[13]), "GCHD_AUDIO_GAIN=%d", gchd_set_audio_gain);
 for (i = 0; i < 14; ++i)
  envp[i] = e[i];
 envp[14] = NULL;
 kobject_uevent_env(&d->intf->dev.kobj, KOBJ_CHANGE, envp);
 kfree(e);
}

/* Remember a newly detected composite/S-video standard (process context). */
/*
 * The decoder's hue has no effect with a PAL source (the register is
 * written, the picture does not change): the control is
 * inactive while composite/S-video has a PAL source; its value is kept.
 */
void gchd_hue_active(struct gchd *d)
{
 if (!d->ctrl_hue)
  return;
 mutex_lock(d->ctrls.lock);
 v4l2_ctrl_activate(d->ctrl_hue,
                    !(d->input >= 2 && gchd_std_is_50hz(gchd_analog_std(d))));
 mutex_unlock(d->ctrls.lock);
}

void gchd_remember_std(struct gchd *d)
{
 if (READ_ONCE(d->disconnected))
  return;
 if (gchd_set_std[0] != gchd_std_param(d->analog_std[0]) ||
     gchd_set_std[1] != gchd_std_param(d->analog_std[1]))
  gchd_settings_save(d);
}

static u16 gchd_rate_param(unsigned int kb)
{
 return kb ? clamp_t(unsigned int, kb, 32, 40000) : 0;
}

/*
 * Older settings files: the composite/S-video group for 480 x 360 and
 * 640 x 480 / 480i / 576i (and the single "bitrate" for its mode in use),
 * the HDMI/component group for the other output modes.
 */
static void gchd_rate_params_old(void)
{
 unsigned int i;

 if (gchd_set_bitrate && !gchd_set_bitrate_cbr && !gchd_set_bitrate_vbr) {
  if (gchd_set_bitrate_mode)
   gchd_set_bitrate_cbr = gchd_set_bitrate;
  else
   gchd_set_bitrate_vbr = gchd_set_bitrate;
 }
 for (i = 0; i < GCHD_RATE_SLOTS; ++i) {
  bool hd = i > GCHD_RATE_SD;

  gchd_set_out_mode[i] = hd ? gchd_set_hd_bitrate_mode : gchd_set_bitrate_mode;
  gchd_set_out_cbr[i] = hd ? gchd_set_hd_bitrate_cbr : gchd_set_bitrate_cbr;
  gchd_set_out_vbr[i] = hd ? gchd_set_hd_bitrate_vbr :
                        i == GCHD_RATE_360 ? gchd_set_bitrate_small :
                                             gchd_set_bitrate_vbr;
 }
}

/* Settings from the parameters at probe time. */
void gchd_settings_load(struct gchd *d)
{
 unsigned int i;

 d->analog_out = gchd_set_output <= GCHD_OUT_480X360 ? gchd_set_output :
                                                      GCHD_OUT_STANDARD;
 d->pixfmt = gchd_set_format ? V4L2_PIX_FMT_MPEG : V4L2_PIX_FMT_H264;
 d->stretch = !!gchd_set_stretch;
 d->hd_out = gchd_set_hd_output <= GCHD_OUT_1280X720 ? gchd_set_hd_output :
                                                       GCHD_OUT_STANDARD;
 d->level31 = gchd_set_level31 <= 1 ? gchd_set_level31 : !gchd_set_allow_5060;
 d->hdmi_range = !!gchd_set_hdmi_range;
 d->brightness = clamp(gchd_set_picture[0], -100, 100);
 d->contrast = clamp(gchd_set_picture[1], -100, 100);
 d->saturation = clamp(gchd_set_picture[2], -100, 100);
 d->hue = clamp(gchd_set_picture[3], -180, 180);
 d->audio_gain = clamp(gchd_set_audio_gain, -12, 12);
 for (i = 0; i < 2; ++i)
  d->analog_std[i] = gchd_set_std[i] == 2 ? V4L2_STD_PAL :
                     gchd_set_std[i] == 1 ? V4L2_STD_NTSC_M : 0;
 if (!gchd_set_out_mode_n && !gchd_set_out_cbr_n && !gchd_set_out_vbr_n)
  gchd_rate_params_old();
 for (i = 0; i < GCHD_RATE_SLOTS; ++i) {
  struct gchd_rates *r = &d->rates[i];

  r->bitrate_mode = gchd_set_out_mode[i] && i != GCHD_RATE_360 ?
                    V4L2_MPEG_VIDEO_BITRATE_MODE_CBR :
                    V4L2_MPEG_VIDEO_BITRATE_MODE_VBR;
  r->bitrate[0] = gchd_rate_param(gchd_set_out_vbr[i]);
  r->bitrate[1] = gchd_rate_param(gchd_set_out_cbr[i]);
 }
 gchd_rate_load(d);
}

/* GCHD_* tracks driver lifecycle; HW_* names device protocol states/commands. */
void gchd_set_lifecycle(struct gchd *d, enum gchd_state state)
{
 enum gchd_state old = READ_ONCE(d->lifecycle_state);

 if (old == state)
  return;
 WRITE_ONCE(d->lifecycle_state, state);
 dev_dbg(&d->intf->dev, "lifecycle: %u -> %u\n", old, state);
}

/*
 * Enter INPUT_SELECTION only after boot/init has completed. This is the
 * single place that resolves the remembered input (HDMI on first use), then
 * hands control to the independent source-detection state.
 */
void gchd_input_selection_enter(struct gchd *d)
{
 mutex_lock(&gchd_last_input_lock);
 d->input = gchd_last_input <= 3 ? gchd_last_input : 0;
 gchd_update_tvnorms(d);
 mutex_unlock(&gchd_last_input_lock);

 /* A new open starts from the common HDMI/default route. */
 d->previous_input = 0;
 d->pal60_since = 0;
 d->pal60_logged = false;
 gchd_set_lifecycle(d, GCHD_INPUT_SELECTION);
 WRITE_ONCE(d->detect_requested, true);
 schedule_delayed_work(&d->detect_work, 0);
}

