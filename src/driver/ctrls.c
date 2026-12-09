// SPDX-License-Identifier: GPL-2.0
/* Controls: bitrate range and value, H.264 Level 3.1, control handler. */
#include "gchd_core.h"

/* Bitrate control value (bit/s): the bitrate in use (gchd_bitrate_eff()). */
s32 gchd_ctrl_bitrate_value(const struct gchd *d)
{
 if (gchd_bitrate_top(d))
  return gchd_bitrate_eff(d) * 1000;
 return d->bitrate_forced ? d->bitrate * 1000 : 11250000;
}

/*
 * The bitrate control's current value, kept at the bitrate in use (control
 * handler lock held). V4L2 never updates the current value of a volatile
 * control (not on a set, not on a range change), but VIDIOC_S_CTRL returns
 * it: without this, a set returned the value from when the driver was
 * loaded, outside the range of some inputs.
 */
static void gchd_bitrate_cur(struct gchd *d)
{
 struct v4l2_ctrl *c = d->ctrl_bitrate;

 if (c)
  c->cur.val = clamp_t(s32, gchd_ctrl_bitrate_value(d), c->minimum,
                       c->maximum);
}

/*
 * "H.264 Level 3.1" changes only progressive 480p/576p/720p sources of
 * HDMI/component; active there, and while no source is known there.
 */
void gchd_level31_active(struct gchd *d)
{
 u32 h;

 if (!d->ctrl_level31)
  return;
 h = gchd_hd(d) ? gchd_hd_src_height(d) : 0;
 v4l2_ctrl_activate(d->ctrl_level31,
                    gchd_hd(d) && (!h || ((h == 480 || h == 576 || h == 720) &&
                                          !gchd_hd_src_interlaced(d))));
}

/*
 * Bitrate settings of the output mode in effect, and the range of the
 * bitrate control: both parts of the slider (VBR and CBR, see
 * gchd_bitrate_eff()); the default is the output's highest bitrate. Before
 * an HDMI/component source was seen: 32 kbit/s to 40 Mbit/s. The kept
 * bitrate itself is not changed.
 */
void gchd_bitrate_range_locked(struct gchd *d)
{
 s64 lo = 32000, hi = 40000000, def = 11250000;

 if (!d->ctrl_bitrate)
  return;
 /* Another output mode (input, output size, source mode, option): its
  * bitrate mode and bitrate; the mode control shows it. */
 if (gchd_rate_slot(d) != d->rate_slot) {
  gchd_rate_load(d);
  if (d->ctrl_mode) {
   WRITE_ONCE(d->ctrl_sync, true);
   __v4l2_ctrl_s_ctrl(d->ctrl_mode, d->bitrate_mode);
   WRITE_ONCE(d->ctrl_sync, false);
  }
 }
 gchd_level31_active(d);
 if (gchd_bitrate_top(d)) {
  lo = (s64)min(gchd_bitrate_lo(d, true), gchd_bitrate_lo(d, false)) * 1000;
  hi = (s64)max(gchd_bitrate_hi(d, true), gchd_bitrate_hi(d, false)) * 1000;
  def = (s64)gchd_bitrate_top(d) * 1000;
 }
 WRITE_ONCE(d->ctrl_sync, true);
 __v4l2_ctrl_modify_range(d->ctrl_bitrate, lo, hi, 1000, def);
 WRITE_ONCE(d->ctrl_sync, false);
 gchd_bitrate_cur(d);
}

void gchd_bitrate_range(struct gchd *d)
{
 if (!d->ctrl_bitrate)
  return;
 mutex_lock(d->ctrls.lock);
 gchd_bitrate_range_locked(d);
 mutex_unlock(d->ctrls.lock);
}

/*
 * Show the settings in use in the controls (after a change of the input or
 * the output size). Not called from a control handler (takes the handler
 * lock).
 */
void gchd_ctrls_show(struct gchd *d)
{
 WRITE_ONCE(d->ctrl_sync, true);
 if (d->ctrl_mode)
  v4l2_ctrl_s_ctrl(d->ctrl_mode, d->bitrate_mode);
 WRITE_ONCE(d->ctrl_sync, false);
}

static int gchd_ctrl(struct v4l2_ctrl *c)
{
 struct gchd *d = container_of(c->handler, struct gchd, ctrls);

 /* Values shown by the driver itself (input or output size change). */
 if (READ_ONCE(d->ctrl_sync))
  return 0;

 /*
  * Encoder settings: a change while capturing restarts the encoder (mode
  * worker).
  */

 switch (c->id) {
 case V4L2_CID_MPEG_VIDEO_BITRATE_MODE:
  if (c->val != d->bitrate_mode) {
   /*
    * Keep the bitrate of the previous mode and use the one last set
    * in the new mode (the volatile bitrate control shows it).
    */
   gchd_rate_store(d);
   d->bitrate_mode = c->val;
   gchd_rate_load_bitrate(d);
   gchd_bitrate_cur(d);
  }
  break;
 case V4L2_CID_GCHD_STRETCH:
  d->stretch = c->val;
  break;
 case V4L2_CID_GCHD_LEVEL31:
  d->level31 = c->val;
  gchd_bitrate_range_locked(d);
  break;
 case V4L2_CID_GCHD_HDMI_RANGE:
 case V4L2_CID_BRIGHTNESS:
 case V4L2_CID_CONTRAST:
 case V4L2_CID_SATURATION:
 case V4L2_CID_HUE:
  /* Only the color conversion changes: no encoder restart. */
  if (c->id == V4L2_CID_GCHD_HDMI_RANGE)
   d->hdmi_range = c->val;
  else if (c->id == V4L2_CID_BRIGHTNESS)
   d->brightness = c->val;
  else if (c->id == V4L2_CID_CONTRAST)
   d->contrast = c->val;
  else if (c->id == V4L2_CID_SATURATION)
   d->saturation = c->val;
  else
   d->hue = c->val;
  gchd_settings_save(d);
  if (d->streaming) {
   WRITE_ONCE(d->csc_dirty, true);
   mod_delayed_work(system_wq, &d->mode_work, 0);
  }
  return 0;
 case V4L2_CID_GCHD_AUDIO_GAIN:
  /* Only the audio gain registers: no encoder restart. */
  d->audio_gain = c->val;
  gchd_settings_save(d);
  if (d->streaming) {
   WRITE_ONCE(d->audio_dirty, true);
   mod_delayed_work(system_wq, &d->mode_work, 0);
  }
  return 0;
 case V4L2_CID_MPEG_VIDEO_BITRATE:
  d->bitrate = c->val / 1000;
  d->bitrate_forced = true;
  if (d->bitrate < 1)
   d->bitrate = 1;
  gchd_rate_store(d);
  /* VIDIOC_S_CTRL returns the bitrate in use (the value set, or the top
   * of the range when the value is outside the bitrate mode's part). */
  gchd_bitrate_cur(d);
  break;
 default:
  return -EINVAL;
 }
 gchd_settings_save(d);
 if (d->streaming) {
  WRITE_ONCE(d->enc_dirty, true);
  gchd_mark(d, "request control 0x%x", c->id);
  mod_delayed_work(system_wq, &d->mode_work, 0);
 }
 return 0;
}
/*
 * V4L2_CID_DV_RX_POWER_PRESENT: a signal on the selected HDMI/component
 * input. V4L2_CID_MPEG_VIDEO_BITRATE: the bitrate in use (it follows the
 * bitrate mode, the output size and the input).
 */
static int gchd_g_volatile_ctrl(struct v4l2_ctrl *c)
{
 struct gchd *d = container_of(c->handler, struct gchd, ctrls);

 if (c->id == V4L2_CID_MPEG_VIDEO_BITRATE)
  c->val = gchd_ctrl_bitrate_value(d);
 if (c->id == V4L2_CID_DV_RX_POWER_PRESENT)
  c->val = d->input < 2 && READ_ONCE(d->signal_present);
 return 0;
}
const struct v4l2_ctrl_ops gchd_ctrl_ops = {
 .s_ctrl = gchd_ctrl, .g_volatile_ctrl = gchd_g_volatile_ctrl,
};

