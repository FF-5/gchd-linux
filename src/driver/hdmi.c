// SPDX-License-Identifier: GPL-2.0
/* HDMI input: receiver setup, signal measurement, modes. */
#include "gchd_input.h"


/*
 * Signal-measurement polling policy. A source with recognizable timing gets
 * the longer window; a source without recognizable timing gets the short
 * window. These limits are independent of the hardware setup sequence.
 */
unsigned int signal_active_retries = 3;
unsigned int signal_inactive_retries = 1;
unsigned int signal_poll_delay_ms = 200;
module_param(signal_active_retries, uint, 0644);
MODULE_PARM_DESC(signal_active_retries, "Signal measurement retries when timing is detected (1-20)");
module_param(signal_inactive_retries, uint, 0644);
MODULE_PARM_DESC(signal_inactive_retries, "Signal measurement retries when timing is not detected (1-20)");
module_param(signal_poll_delay_ms, uint, 0644);

MODULE_PARM_DESC(signal_poll_delay_ms, "Delay in milliseconds between signal measurement batches (0-2000)");

static bool gchd_hdmi_timing_valid(u32 value)
{
 return (value >= 0xb6cd && value <= 0xb6e1) ||
        (value >= 0xb077 && value <= 0xb08b) ||
        (value >= 0xb052 && value <= 0xb066) ||
        (value >= 0xb0b5 && value <= 0xb0cd);
}

int gchd_hdmi_read_signal(struct gchd *d, u32 *sum6463, u32 *count6463,
                                  u32 *sum6665, u32 *count6665, bool *rgb)
{
 u8 v;
 u16 a, b;
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 GCHD_FE_R(d, 0x66, v); b = (u16)v << 8;
 GCHD_FE_R(d, 0x65, v); b |= v;
 *sum6665 += b; (*count6665)++;
 GCHD_FE_R(d, 0x64, v); a = (u16)v << 8;
 GCHD_FE_R(d, 0x63, v); a |= v;
 *sum6463 += a; (*count6463)++;
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 GCHD_FE_R(d, 0x34, v);
 *rgb = !!(v & BIT(2));
 return 0;
}

/*
 * HDMI mode from the receiver's measurements: 0x9C:64/63 (lines) and
 * 0x9C:66/65 (field rate: about BA95 60 Hz, BB75 50 Hz, A2F9 30 Hz, A13C
 * 25 Hz; AD4D no signal). False if no mode is recognized.
 */
static bool gchd_hdmi_classify(u32 lines, u32 rate, struct gchd_seen *m)
{
 m->fps = abs((int)rate - 0xbb75) < 10 ? 50 :
          abs((int)rate - 0xa2f9) < 10 ? 30 :
          abs((int)rate - 0xa13c) < 10 ? 25 : 60;
 if (!gchd_hdmi_timing_valid(lines) || abs((int)rate - 0xad4d) < 10)
  return false;
 m->interlaced = false;
 if (lines >= 0xb6cd && lines <= 0xb6e1) {
  m->width = 1920; m->height = 1080;
 } else if (lines >= 0xb077 && lines <= 0xb08b) {
  m->width = 1920; m->height = 1080; m->interlaced = true;
 } else if (lines >= 0xb052 && lines <= 0xb066) {
  m->width = 1280; m->height = 720;
 } else {
  m->width = 720; m->height = m->fps == 50 ? 576 : 480;
 }
 return true;
}

/* Use the measured HDMI mode; false if none is recognized. */
bool gchd_hdmi_mode(struct gchd *d, u32 lines, u32 rate)
{
 struct gchd_seen m;

 if (!gchd_hdmi_classify(lines, rate, &m))
  return false;
 d->input_width = m.width;
 d->input_height = m.height;
 d->input_interlaced = m.interlaced;
 d->input_fps_num = m.fps;
 d->input_fps_den = 1;
 d->seen[0] = m;
 return true;
}

/*
 * HDMI while capturing: read the receiver's lock and the timing
 * measurement once (mode worker). The encoder goes on sending pictures
 * and the timing registers keep their values after the source is gone:
 * the lock shows the loss. Returns 2 when there is no signal, 1 for another mode than the
 * configured one, 0 when it matches, a negative error code when the read
 * fails.
 */
int gchd_hdmi_mode_changed(struct gchd *d)
{
 struct gchd_seen m;
 u8 hi, lo, lock;
 u32 lines, rate;

 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 GCHD_FE_R(d, 0x6a, lock);
 if ((lock & 0xf0) != 0xc0) {
  if (d->poll_last[0] || d->poll_last[1])
   gchd_dbg(&d->intf->dev, "HDMI poll: receiver not locked (6A=%02x)\n",
            lock);
  d->poll_last[0] = 0;
  d->poll_last[1] = 0;
  return 2;
 }
 GCHD_FE_R(d, 0x64, hi);
 GCHD_FE_R(d, 0x63, lo);
 lines = (u32)hi << 8 | lo;
 GCHD_FE_R(d, 0x66, hi);
 GCHD_FE_R(d, 0x65, lo);
 rate = (u32)hi << 8 | lo;
 if (abs((int)lines - (int)d->poll_last[0]) >= 10 ||
     abs((int)rate - (int)d->poll_last[1]) >= 10) {
  gchd_dbg(&d->intf->dev, "HDMI poll: lines6463=0x%04x rate6665=0x%04x\n",
           lines, rate);
  d->poll_last[0] = lines;
  d->poll_last[1] = rate;
 }
 if (!gchd_hdmi_classify(lines, rate, &m))
  return 2;
 return m.height != d->input_height || m.interlaced != d->input_interlaced ||
        m.fps != d->input_fps_num;
}

/* Status reads of the receiver between the configuration steps. */
static int gchd_hdmi_status(struct gchd *d)
{
 u8 v;

 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcd);
 GCHD_FE_R(d, 0x3e, v); GCHD_FE_R(d, 0x0b, v);
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 GCHD_FE_R(d, 0x34, v); GCHD_FE_R(d, 0x33, v);
 GCHD_FE_R(d, 0x31, v); GCHD_FE_R(d, 0x31, v);
 GCHD_FE_W(d, 0x1b, 0x30);
 GCHD_FE_R(d, 0x2b, v); GCHD_FE_R(d, 0x77, v);
 GCHD_FE_R(d, 0x74, v); GCHD_FE_R(d, 0x76, v);
 return 0;
}

/* Conversion table in the receiver's parameter window (B0 = E8 ... E9). */
static int gchd_hdmi_csc_window(struct gchd *d, const struct gchd_csc *c)
{
 u8 v;
 int r;

 GCHD_FE_W(d, 0xb0, 0xe8); GCHD_FE_W(d, 0xb1, 0x0c);
 r = gchd_csc_put(d, c, 0x0400);
 if (r)
  return r;
 GCHD_FE_W(d, 0xad, 0xc9);
 GCHD_FE_R(d, 0x8f, v);
 GCHD_FE_W(d, 0xb0, 0xe9);
 return 0;
}

/*
 * Receiver setup after selecting HDMI (once per selection): input select,
 * receiver registers and an initial BT.601 conversion in the parameter
 * window. The back end (device 0x98) is not used by HDMI.
 */
static int gchd_hdmi_rx_setup(struct gchd *d)
{
 u8 v;
 int r;

 r = gchd_fe_hd_common(d);
 if (r)
  return r;
 GCHD_FE_W(d, GCHD_FE_REG_INPUT_SEL, GCHD_FE_SEL_HDMI);
 GCHD_FE_R(d, 0x88, v); GCHD_FE_W(d, 0xb7, 0xcc);
 r = gchd_do_enable(d, 0, 0);
 if (r)
  return r;
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce); GCHD_FE_R(d, 0x3e, v); GCHD_FE_W(d, 0x01, 0xad);
 GCHD_FE_R(d, 0x3b, v); GCHD_FE_W(d, 0x04, 0xcd); GCHD_FE_W(d, 0x06, 0xc4); GCHD_FE_R(d, 0x36, v);
 GCHD_FE_W(d, 0x09, 0xe4); GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc); GCHD_FE_R(d, 0x6b, v);
 GCHD_FE_W(d, 0x54, 0xec); GCHD_FE_R(d, 0x93, v); GCHD_FE_W(d, 0xac, 0x4c); GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0x4c); GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc); GCHD_FE_R(d, 0xf1, v);
 GCHD_FE_W(d, 0xce, 0x4c); GCHD_FE_R(d, 0xf0, v); GCHD_FE_W(d, 0xcf, 0xce); GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc); GCHD_FE_R(d, 0x6a, v);
 r = gchd_hdmi_csc_window(d, &gchd_csc_rgb[0][0]);
 if (r)
  return r;
 d->hdmi_rx_ready = true;
 return 0;
}

/* HDMI before the source detection (after gchd_route_hd()): the receiver. */
int gchd_prepare_hdmi_detection(struct gchd *d)
{
 int r = gchd_hdmi_rx_setup(d);

 if (r)
  return r;
 d->input_detect_prepared = true;
 return 0;
}

/*
 * HDMI configuration for the measured mode (first start and every source
 * change): timing measurement, per-mode receiver values, conversion of the
 * source (BT.709 in the parameter window, then the source's own).
 */
int gchd_configure_hdmi(struct gchd *d)
{
 u32 sum6665 = 0, sum6463 = 0, count6665 = 0, count6463 = 0;
 u32 value6665, value6463;
 bool hd, mode, first = !d->hdmi_rx_ready;
 u8 v;
 int r, i, j;

 if (first) {
  r = gchd_hdmi_rx_setup(d);
  if (r)
   return r;
 }
 GCHD_FE_R(d, 0x94, v); GCHD_FE_W(d, 0xab, 0x4c);

 for (i = 0; i < gchd_signal_retries(signal_active_retries); i++) {
  unsigned int retry_limit;

  sum6665 = sum6463 = count6665 = count6463 = 0;
  for (j = 0; j < 10; j++) {
   r = gchd_hdmi_read_signal(d, &sum6463, &count6463, &sum6665,
                             &count6665, &d->rgb_input);
   if (r)
    return r;
  }
  value6665 = sum6665 / count6665;
  value6463 = sum6463 / count6463;
  retry_limit = gchd_hdmi_timing_valid(value6463) ?
   gchd_signal_retries(signal_active_retries) :
   gchd_signal_retries(signal_inactive_retries);
  if (i >= 2 && (value6665 < 0xad43 || value6665 > 0xad57))
   break;
  if (i + 1 >= retry_limit)
   break;
  if (gchd_signal_delay_ms())
   msleep(gchd_signal_delay_ms());
 }
 value6665 = sum6665 / count6665;
 value6463 = sum6463 / count6463;
 mode = gchd_hdmi_mode(d, value6463, value6665);
 d->signal_present = mode;
 if (!mode) {
  /* The receiver stays set up; the measurement is repeated later. */
  if (!d->input_width) {
   d->input_width = 1280; d->input_height = 720;
   d->input_interlaced = false; d->input_fps_num = 60; d->input_fps_den = 1;
  }
  return -ENOLINK;
 }

 hd = d->input_height > 576;
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 /* Per mode: 1080 at 50/60 Hz, other HD, standard definition. */
 if (d->input_width == 1920 && d->input_fps_num >= 50) { GCHD_FE_W(d, 0xb2, 0xc4); GCHD_FE_W(d, 0xb5, 0xd0); }
 else if (hd) { GCHD_FE_W(d, 0xb2, 0xcc); GCHD_FE_W(d, 0xb5, 0xcc); }
 else { GCHD_FE_W(d, 0xb2, 0xcf); GCHD_FE_W(d, 0xb5, 0xcc); }
 r = gchd_hdmi_status(d);
 if (r)
  return r;
 /* After the receiver setup, below 1080: equalizer reset pulses. */
 if (first && d->input_width != 1920) {
  GCHD_FE_R(d, 0x20, v);
  GCHD_FE_W(d, 0x1f, 0xdc); GCHD_FE_R(d, 0x29, v); GCHD_FE_W(d, 0x1f, 0xcc);
  GCHD_FE_R(d, 0x3b, v); GCHD_FE_W(d, 0x04, 0xcf); GCHD_FE_W(d, 0x04, 0xcd);
 }
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc); GCHD_FE_W(d, 0x40, 0xcc);
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcd);
 GCHD_FE_R(d, 0x3e, v); GCHD_FE_R(d, 0x0b, v);
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 r = gchd_hdmi_csc_window(d, &gchd_csc_rgb[hd][0]);
 if (r)
  return r;
 GCHD_FE_W(d, 0xab, 0xcc);
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 GCHD_FE_R(d, 0x6a, v); GCHD_FE_R(d, 0xa7, v); GCHD_FE_R(d, 0x69, v);
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 r = gchd_hdmi_read_signal(d, &sum6463, &count6463, &sum6665, &count6665,
                           &d->rgb_input);
 if (r)
  return r;
 r = gchd_hdmi_status(d);
 if (r)
  return r;
 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 r = gchd_csc_apply(d);
 if (r)
  return r;
 GCHD_FE_R(d, 0x8d, v); GCHD_FE_R(d, 0x8a, v);
 GCHD_FE_W(d, 0xb2, hd ? 0xcc : 0xcf);
 GCHD_FE_W(d, 0xb5, 0xc4);
 return 0;
}

