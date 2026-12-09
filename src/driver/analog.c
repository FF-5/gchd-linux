// SPDX-License-Identifier: GPL-2.0
/* Composite and S-video: decoder, back end, standards and mode changes. */
#include "gchd_input.h"

/*
 * Put the selected analog decoder on its documented route before polling it.
 * Detection runs before encoder configuration by design, so it cannot rely
 * on gchd_input_finalize() having run yet.
 */
int gchd_prepare_analog_detection(struct gchd *d)
{
 int r;
 u8 reply;

 /*
  * Match the common NTSC/PAL analog selection order. These status reads are
  * present in the captured NTSC setup and do not choose the video family.
  */
 GCHD_DEC_R(d, 0xfd, reply);

 /*
  * Do not write the composite discriminator (0x02=C9) during the shared
  * HDMI/component -> composite detection prefix: the sequence goes from the
  * initial FD poll directly to 0x06=08 and the F8 read.
  * The discriminator is applied in late configuration after detection.
  *
  * S-video needs its distinct decoder mode before detection. The decoder
  * keeps its setting until the device loses power (also across closing and
  * reopening). After S-video, composite gets the S-video-to-composite
  * sequence instead: 02 = C9, 14 = D2, 3C = 6B, a pause, 28 = 88, 03 = 28.
  */
 if (d->input == 3) {
  GCHD_DEC_W(d, 0x02, 0xdc);
  d->dec_svideo = true;
  GCHD_DEC_W(d, 0x14, 0xd2);
  GCHD_DEC_W(d, 0x28, 0x88);
 } else if (d->input == 2 && d->dec_svideo) {
  GCHD_DEC_W(d, 0x02, 0xc9);
  d->dec_svideo = false;
  GCHD_DEC_W(d, 0x14, 0xd2);
  GCHD_DEC_W(d, 0x3c, 0x6b);
  msleep(220);
  GCHD_DEC_W(d, 0x28, 0x88);
  goto route;
 }
 GCHD_DEC_W(d, 0x06, 0x08);

 GCHD_DEC_R(d, 0xf8, reply);

route:
 GCHD_DEC_W(d, 0x03, 0x28);
 GCHD_FE_W(d, 0xb3, 0x33);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 GCHD_FE_W(d, 0x27, 0x33);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);

 if (d->previous_input == 0)
  r = gchd_mail_write(d, GCHD_PORT_FRONTEND,
                      (u8[]){0x51, 0x44}, 2);
 else
  GCHD_FE_W(d, GCHD_FE_REG_INPUT_SEL, GCHD_FE_SEL_ANALOG_ALT);

 /*
  * Apply connector routing before looking for a source. The three masked
  * writes preserve unrelated enable bits and produce the
  * 02 0E -> 03 0E -> 03 0E routing progression for analog inputs.
  */
 r = gchd_do_enable(d, GCHD_EB_COMPOSITE_MUX, GCHD_EB_COMPOSITE_MUX);
 if (r) return r;
 r = gchd_do_enable(d, GCHD_EB_ANALOG_INPUT, GCHD_EB_ANALOG_INPUT);
 if (r) return r;
 r = gchd_do_enable(d, GCHD_EB_ANALOG_MUX, GCHD_EB_ANALOG_MUX);
 if (r) return r;

 /*
  * Pre-tuning idle sequence: two FA/F5 cycles. FA replies (for example 1F,
  * then 3E) are ordinary poll results,
  * not the later CA source-found marker. Always consume both cycles here;
  * SOURCE_DETECTION owns the subsequent CA/E7/F1 polling and retries.
  */
 {
  int cycle;
  for (cycle = 0; cycle < 2; ++cycle) {
   GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, reply);
   r = gchd_be_poll_status(d, NULL);
   if (r)
    return r;
   if (cycle == 0)
    usleep_range(50000, 70000);
  }
 }

 /*
  * 240p/288p detection is order-dependent: the family nibble only becomes
  * recognizable after the decoder tuning passes and 0x94 prime. Run these
  * before SOURCE_DETECTION instead of waiting for a reply that cannot arrive.
  */
 {
  static const struct gchd_mail_cmd tune[] = {
   GCHD_SEQ_DEC(0x10, 0x6f),
   GCHD_SEQ_DEC(0x11, 0xd4),
   GCHD_SEQ_DEC(0x12, 0xd0),
   GCHD_SEQ_DEC(0x13, 0x08),
   GCHD_SEQ_DEC(0x14, 0x08),
   GCHD_SEQ_DEC(0x15, 0x88),
   GCHD_SEQ_DEC(0x10, 0x6f),
   GCHD_SEQ_DEC(0x11, 0xea),
   GCHD_SEQ_DEC(0x12, 0xd0),
   GCHD_SEQ_DEC(0x13, 0x08),
   GCHD_SEQ_DEC(0x14, 0x08),
   GCHD_SEQ_DEC(0x15, 0x88),
  };
  r = gchd_mail_seq(d, tune, ARRAY_SIZE(tune));
  if (r) return r;
 }
 /* Third pass: the picture settings (neutral 6F EA D0 1B 1B 88). */
 r = gchd_dec_picture(d);
 if (r) return r;
 r = gchd_audio_put(d);
 if (r)
  return r;

 d->input_detect_prepared = true;
 return 0;
}

/*
 * Back-end retrigger: read 0x98:FD/FC/F3, then 0x98:0D = C8 and two writes
 * to 0x98:0E (value, then value with bit 0 cleared).
 */
int gchd_be_retrigger(struct gchd *d)
{
 u8 v;
 u8 pulse;

 GCHD_BE_R(d, GCHD_BE_REG_STATUS, v);
 GCHD_BE_R(d, 0xfd, v);
 GCHD_BE_R(d, 0xfc, v);
 GCHD_BE_R(d, 0xf3, v);
 GCHD_BE_R(d, GCHD_BE_REG_STATUS, v);
 GCHD_BE_W(d, GCHD_BE_REG_RETRIGGER, GCHD_BE_RETRIGGER_VALUE);
 GCHD_BE_R(d, GCHD_BE_REG_STATUS, v);
 /* Bit 4 of the pulse follows bit 4 of the status read just before it. */
 pulse = GCHD_BE_PULSE_BASE | (v & GCHD_BE_STATUS_PULSE_BIT);
 GCHD_BE_W(d, GCHD_BE_REG_PULSE, pulse);
 GCHD_BE_W(d, GCHD_BE_REG_PULSE, pulse & ~0x01);
 return 0;
}
/*
 * Poll the back-end status about every 4 ms until it reads
 * GCHD_BE_STATUS_SETTLED or has GCHD_BE_STATUS_FLAG set; *status gets the
 * last value. A timeout is reported but not treated as an error.
 */
int gchd_be_wait_status(struct gchd *d, unsigned int timeout_ms, u8 *status)
{
 unsigned long deadline = jiffies + msecs_to_jiffies(timeout_ms);
 unsigned int polls = 0;
 u8 v;

 for (;;) {
  GCHD_BE_R(d, GCHD_BE_REG_STATUS, v);
  polls++;
  if (v == GCHD_BE_STATUS_SETTLED || (v & GCHD_BE_STATUS_FLAG))
   break;
  if (time_after(jiffies, deadline)) {
   gchd_dbg(&d->intf->dev,
            "back-end status 0x%02x after %u polls: timeout\n", v, polls);
   break;
  }
  usleep_range(3000, 4000);
 }
 dev_dbg(&d->intf->dev, "back-end status 0x%02x after %u polls\n", v, polls);
 *status = v;
 return 0;
}

/*
 * Retrigger the back end; when the status then shows the flag instead of
 * the settled value, retrigger once more and wait again.
 */
int gchd_be_retrigger_settle(struct gchd *d)
{
 u8 v;
 int r;

 r = gchd_be_retrigger(d);
 if (r)
  return r;
 r = gchd_be_wait_status(d, 1500, &v);
 if (r || v == GCHD_BE_STATUS_SETTLED)
  return r;
 r = gchd_be_retrigger(d);
 if (r)
  return r;
 r = gchd_be_wait_status(d, 1000, &v);
 if (!r && v != GCHD_BE_STATUS_SETTLED)
  gchd_dbg(&d->intf->dev, "back-end not settled: status 0x%02x\n", v);
 return r;
}

/*
 * Back-end per-mode table and the following block, then retrigger and
 * settle.
 */
int gchd_analog_backend_table(struct gchd *d, bool pal)
{
 /* 0x98 per-mode table: NTSC writes all of 90-A3, PAL a sparse set. */
 static const struct gchd_mail_cmd table_ntsc[] = {
  GCHD_SEQ_BE(0x70, 0xd0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0x01), GCHD_SEQ_BE(0x91, 0xbd), GCHD_SEQ_BE(0x92, 0x9a),
  GCHD_SEQ_BE(0x93, 0x3a), GCHD_SEQ_BE(0x94, 0xe9), GCHD_SEQ_BE(0x95, 0xab),
  GCHD_SEQ_BE(0x96, 0x17), GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0x98, 0x84),
  GCHD_SEQ_BE(0x99, 0x8a), GCHD_SEQ_BE(0x9a, 0x9c), GCHD_SEQ_BE(0x9b, 0x8c),
  GCHD_SEQ_BE(0x9c, 0x98), GCHD_SEQ_BE(0x9d, 0x93), GCHD_SEQ_BE(0x9e, 0x83),
  GCHD_SEQ_BE(0x9f, 0xa9), GCHD_SEQ_BE(0xa0, 0x8b), GCHD_SEQ_BE(0xa1, 0xe8),
  GCHD_SEQ_BE(0xa2, 0x81), GCHD_SEQ_BE(0xa3, 0x49),
 };
 static const struct gchd_mail_cmd table_pal[] = {
  GCHD_SEQ_BE(0x70, 0xd0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0xd8), GCHD_SEQ_BE(0x91, 0xbf), GCHD_SEQ_BE(0x95, 0x9d),
  GCHD_SEQ_BE(0x96, 0x1b), GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x8a),
  GCHD_SEQ_BE(0xa1, 0xd8), GCHD_SEQ_BE(0xa2, 0xb2), GCHD_SEQ_BE(0xa3, 0x59),
 };
 u8 v;
 int r;

 GCHD_BE_W(d, 0x04, 0x95);
 GCHD_BE_R(d, 0x8b, v);
 r = pal ? gchd_mail_seq(d, table_pal, ARRAY_SIZE(table_pal)) :
           gchd_mail_seq(d, table_ntsc, ARRAY_SIZE(table_ntsc));
 if (r)
  return r;
 GCHD_BE_R(d, 0x89, v);
 GCHD_BE_W(d, 0x72, 0x88);
 GCHD_BE_W(d, 0xc0, 0x88);
 GCHD_BE_W(d, 0x61, 0x98);
 GCHD_BE_W(d, 0x63, 0x89);
 GCHD_BE_W(d, 0x64, 0x96);
 GCHD_BE_W(d, 0x65, 0x88);
 GCHD_BE_R(d, 0xff, v);
 GCHD_BE_W(d, 0x04, 0x8d);
 GCHD_BE_W(d, 0x62, 0x91);

 return gchd_be_retrigger_settle(d);
}

static int gchd_analog_backend(struct gchd *d, bool pal, bool status_reads)
{
 u8 v;
 int r;

 if (status_reads) {
  GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v);
  GCHD_DEC_R(d, 0xe7, v);
  GCHD_DEC_R(d, 0xf1, v);
  GCHD_DEC_R(d, 0xcb, v);
  GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v);
 }

 r = gchd_analog_backend_table(d, pal);
 if (r)
  return r;

 GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);
 GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v);
 GCHD_DEC_R(d, 0xe7, v);
 GCHD_DEC_R(d, 0xf1, v);
 return 0;
}

/*
 * Remember the analog standard of the selected input: PAL for the 50 Hz
 * family, NTSC for the 60 Hz family (also when 0x88:E7 reports 59).
 */
void gchd_analog_note_std(struct gchd *d, u8 family)
{
 if (d->input < 2)
  return;
 d->analog_std[d->input - 2] = family == 7 ? V4L2_STD_PAL : V4L2_STD_NTSC_M;
 /* Remembered across module loads (module parameters, udev rule). */
 gchd_remember_std(d);
 gchd_hue_active(d);
}

/* 0x88:0A for the decoder standard reported in 0x88:E7; 0 if unknown. */
static u8 gchd_dec_0a_value(u8 e7)
{
 switch (e7) {
 case 0x59: return 0x8f;
 case 0x69: return 0x98;
 case 0x79: return 0x85;
 }
 return 0;
}

/*
 * Wait until 0x88:E7 reports a known standard (at most about 1.6 s), read
 * 0x88:F1 and write the matching 0x88:0A.
 */
static int gchd_dec_write_standard(struct gchd *d)
{
 u8 v, val = 0;
 int i;

 for (i = 0; i < 40; ++i) {
  GCHD_DEC_R(d, 0xe7, v);
  val = gchd_dec_0a_value(v);
  if (val)
   break;
  msleep(40);
 }
 GCHD_DEC_R(d, 0xf1, v);
 if (!val) {
  gchd_dbg(&d->intf->dev, "decoder standard not reported; 0x88:0A kept\n");
  return 0;
 }
 GCHD_DEC_W(d, 0x0a, val);
 return 0;
}

/*
 * Decoder apply block for a family (6 = 60 Hz, 7 = 50 Hz); 0x28 follows bit 3
 * of 0x88:CA (set: 88, clear: 8A).
 */
static u16 gchd_dec_apply_key(u8 family, u8 lock)
{
 return family << 8 | ((lock & 0x08) ? 0x88 : 0x8a);
}

static int gchd_dec_apply_family(struct gchd *d, u8 family, u8 lock)
{
 u8 v;

 d->dec_applied = gchd_dec_apply_key(family, lock);

 if (family == 7) {
  GCHD_DEC_W(d, 0x07, 0x9a); GCHD_DEC_W(d, 0x08, 0x90); GCHD_DEC_W(d, 0x09, 0xa8);
 } else {
  GCHD_DEC_W(d, 0x07, 0x8a); GCHD_DEC_W(d, 0x08, 0x9b); GCHD_DEC_W(d, 0x09, 0x7a);
 }
 GCHD_DEC_W(d, 0x28, (lock & 0x08) ? 0x88 : 0x8a);
 GCHD_DEC_R(d, 0xfd, v); GCHD_DEC_W(d, 0x06, 0x08);
 return 0;
}

/* Decoder apply block for a 50 Hz source: 576i (0x28 = 88) or 288p (8A). */
static int gchd_pal_apply(struct gchd *d, bool interlaced)
{
 u8 v;

 GCHD_DEC_W(d, 0x07, 0x9a); GCHD_DEC_W(d, 0x08, 0x90); GCHD_DEC_W(d, 0x09, 0xa8);
 GCHD_DEC_W(d, 0x28, interlaced ? 0x88 : 0x8a);
 GCHD_DEC_R(d, 0xfd, v); GCHD_DEC_W(d, 0x06, 0x08);
 return 0;
}

/*
 * 576i <-> 288p while capturing: decoder apply block, then one back-end
 * retrigger. The encoder keeps running.
 */
int gchd_analog_poll_backend(struct gchd *d)
{
 u8 v;

 GCHD_BE_R(d, GCHD_BE_REG_STATUS, v);
 if (!(v & GCHD_BE_STATUS_FLAG))
  return 0;
 return gchd_be_retrigger(d);
}

int gchd_analog_pal_mode_change(struct gchd *d, bool interlaced)
{
 u8 v;
 int r;

 r = gchd_pal_apply(d, interlaced);
 if (r)
  return r;
 msleep(430);
 GCHD_DEC_R(d, 0xe7, v);
 GCHD_DEC_R(d, 0xf1, v);
 return gchd_be_retrigger(d);
}

int gchd_configure_composite(struct gchd *d)
{
 u8 v;
 int r;

 /* Tuning is performed before source detection so 240p/288p can lock. */

 /* Composite and S-Video share the assumed 0x4E:0x51=0xEC route.
  * Select the decoder's distinct luma/chroma input mode separately. */
 GCHD_DEC_W(d, 0x02, d->input == 3 ? 0xdc : 0xc9);
 d->dec_svideo = d->input == 3;
 GCHD_DEC_W(d, 0x3c, 0x6b);

 r = gchd_audio_put(d); if (r) return r;
 GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);
 v &= 0x0f;
 d->signal_present = (v == 6 || v == 7);
 if (v == 6) {
  d->input_width=720; d->input_height=480;
  /* Preserve the 240p/480i decision made by gchd_probe_video_source(). */
  d->input_fps_num=60; d->input_fps_den=1;
 }
 else if (v == 7) {
  d->input_width=720; d->input_height=576;
  /* Preserve the 288p/576i decision made by gchd_probe_video_source(). */
  d->input_fps_num=50; d->input_fps_den=1;
 }
 else if (!d->input_height) {
  u8 x;
  gchd_mail_write(d,GCHD_PORT_BRIDGE,(u8[]){GCHD_RD_FE_0,GCHD_RD_FE_1,0x3f},3);
  gchd_mail_read(d,GCHD_PORT_BRIDGE,&x,1);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0x00,0xcc},2);
  gchd_mail_write(d,GCHD_PORT_BRIDGE,(u8[]){GCHD_RD_FE_0,GCHD_RD_FE_1,0x94},3);
  gchd_mail_read(d,GCHD_PORT_BRIDGE,&x,1);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0xab,0x4c},2);
  gchd_mail_write(d,GCHD_PORT_BRIDGE,(u8[]){GCHD_RD_FE_0,GCHD_RD_FE_1,0x3f},3);
  gchd_mail_read(d,GCHD_PORT_BRIDGE,&x,1);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0x00,0xce},2);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0x1b,0x33},2);
  gchd_mail_write(d,GCHD_PORT_BRIDGE,(u8[]){GCHD_RD_FE_0,GCHD_RD_FE_1,0x3f},3);
  gchd_mail_read(d,GCHD_PORT_BRIDGE,&x,1);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0x00,0xcc},2);
  gchd_mail_write(d,GCHD_PORT_BRIDGE,(u8[]){GCHD_RD_FE_0,GCHD_RD_FE_1,0x88},3);
  gchd_mail_read(d,GCHD_PORT_BRIDGE,&x,1);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0xb7,0xce},2);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0xb8,0xdc},2);
  gchd_mail_write(d,GCHD_PORT_FRONTEND,(u8[]){0xb8,0xcc},2);
  gchd_mail_write(d,GCHD_PORT_BRIDGE,(u8[]){GCHD_RD_FE_0,GCHD_RD_FE_1,0x3f},3);
  gchd_mail_read(d,GCHD_PORT_BRIDGE,&x,1);
  /*
   * Keep the receiver configured while no composite source is present.
   * The caller tracks signal_present separately and the detection worker
   * will repeat this measurement when the source may have appeared.
   */
  d->input_width = 720;
  d->input_height = 480;
  d->input_interlaced = true;
  d->input_fps_num = 60;
  d->input_fps_den = 1;
 }

 if (!d->signal_present)
  return -ENOLINK;

 if (d->input_height == 480) {
  GCHD_DEC_W(d, 0x07, 0x8a); GCHD_DEC_W(d, 0x08, 0x9b); GCHD_DEC_W(d, 0x09, 0x7a);
  GCHD_DEC_W(d, 0x28, d->input_interlaced ? 0x88 : 0x8a);
  GCHD_DEC_R(d, 0xfd, v); GCHD_DEC_W(d, 0x06, 0x08);
 } else if (d->input_height == 576 && !d->input_interlaced) {
  /*
   * 288p: apply block with 0x28 = 8A, about 0.4 s, then 0x88:E7 and F1
   * before the back-end table. A 576i source needs no apply block.
   */
  r = gchd_pal_apply(d, false);
  if (r)
   return r;
  msleep(400);
  GCHD_DEC_R(d, 0xe7, v);
  GCHD_DEC_R(d, 0xf1, v);
 }
 if (!d->input_interlaced && d->input_height == 480) {
  /* 240p: retrigger, wait for the decoder standard, then 0x88:0A. */
  int i;

  GCHD_DEC_R(d, 0xe7, v);
  r = gchd_be_retrigger(d);
  if (r)
   return r;
  for (i = 0; i < 40; ++i) {
   GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);
   GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v);
   GCHD_DEC_R(d, 0xe7, v);
   if (gchd_dec_0a_value(v))
    break;
   msleep(40);
  }
  r = gchd_dec_write_standard(d);
  if (r)
   return r;
 }
 /* Back-end programming after analog lock (composite and S-video). */
 r = gchd_analog_backend(d, d->input_height == 576, d->input_interlaced);
 if (r)
  return r;
 return 0;

}


int gchd_input_read_analog_mode(struct gchd *d, bool *interlaced)
{
 u8 status;

 if (d->input < 2 || (d->input_height != 480 && d->input_height != 576))
  return -EOPNOTSUPP;
 GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, status);

 switch (status) {
 case GCHD_DEC_LOCK_240P:
  *interlaced = false;
  break;
 case GCHD_DEC_LOCK_480I:
 case GCHD_DEC_LOCK_TO_480I:
  *interlaced = true;
  break;
 case GCHD_DEC_LOCK_TO_240P:
  /* Leaving 480i: pulse the back end once and wait for 240p lock. */
  if (d->input_interlaced && !d->mode_retriggered) {
   int r = gchd_be_retrigger(d);

   if (r)
    return r;
   d->mode_retriggered = true;
  }
  return -EAGAIN;
 default:
  /* FE is unlocked; EE/E6 are transitional. */
  return -EAGAIN;
 }
 d->mode_retriggered = false;
 return 0;
}

/*
 * Mode change while capturing, first part (encoder still in START): apply
 * the decoder setting for the new mode and load the neutral back-end table.
 */
/* Neutral back-end table, the common block, then one retrigger. */
static int gchd_be_neutral(struct gchd *d)
{
 static const struct gchd_mail_cmd table_neutral[] = {
  GCHD_SEQ_BE(0x70, 0xc8),
  GCHD_SEQ_BE(0x90, 0x88), GCHD_SEQ_BE(0x91, 0x77), GCHD_SEQ_BE(0x92, 0x77),
  GCHD_SEQ_BE(0x93, 0x77), GCHD_SEQ_BE(0x94, 0x77), GCHD_SEQ_BE(0x95, 0x77),
  GCHD_SEQ_BE(0x96, 0x77), GCHD_SEQ_BE(0x97, 0x77), GCHD_SEQ_BE(0x98, 0x77),
  GCHD_SEQ_BE(0x99, 0x77), GCHD_SEQ_BE(0x9a, 0x77), GCHD_SEQ_BE(0x9b, 0x77),
  GCHD_SEQ_BE(0x9c, 0x77), GCHD_SEQ_BE(0x9d, 0x77), GCHD_SEQ_BE(0x9e, 0x77),
  GCHD_SEQ_BE(0x9f, 0x77), GCHD_SEQ_BE(0xa0, 0x77), GCHD_SEQ_BE(0xa1, 0x77),
  GCHD_SEQ_BE(0xa2, 0x77), GCHD_SEQ_BE(0xa3, 0x77),
 };
 u8 v;
 int r;

 GCHD_BE_W(d, 0x04, 0x95);
 GCHD_BE_R(d, 0x8b, v);
 r = gchd_mail_seq(d, table_neutral, ARRAY_SIZE(table_neutral));
 if (r)
  return r;
 GCHD_BE_R(d, 0x6b, v);
 GCHD_BE_W(d, 0xc0, 0x80);
 GCHD_BE_W(d, 0xa2, 0x77);
 GCHD_BE_R(d, 0x58, v);
 GCHD_BE_W(d, 0xc0, 0x77);
 GCHD_BE_R(d, 0x89, v);
 GCHD_BE_W(d, 0x72, 0x88);
 GCHD_BE_W(d, 0xc0, 0x88);
 GCHD_BE_W(d, 0x61, 0x98);
 GCHD_BE_W(d, 0x63, 0x89);
 GCHD_BE_W(d, 0x64, 0x96);
 GCHD_BE_W(d, 0x65, 0x88);
 GCHD_BE_R(d, 0xff, v);
 GCHD_BE_W(d, 0x04, 0x8d);
 GCHD_BE_W(d, 0x62, 0x91);
 return gchd_be_retrigger(d);
}

int gchd_analog_mode_pre_stop(struct gchd *d, bool interlaced)
{
 u8 v;

 GCHD_DEC_W(d, 0x07, 0x8a); GCHD_DEC_W(d, 0x08, 0x9b); GCHD_DEC_W(d, 0x09, 0x7a);
 GCHD_DEC_W(d, 0x28, interlaced ? 0x88 : 0x8a);
 GCHD_DEC_R(d, 0xfd, v); GCHD_DEC_W(d, 0x06, 0x08);
 msleep(400);
 GCHD_DEC_R(d, 0xe7, v);
 return gchd_be_neutral(d);
}

/*
 * With a 50 Hz source the decoder can report the 60 Hz family with
 * 0x88:E7 = 59, or a standard still being evaluated (bit 7), for a few
 * seconds after the signal appears, before it reports 50 Hz. Returns true
 * while such a state should be waited out: at most GCHD_PAL60_HOLD_MS after
 * since; a source that stays at 60 Hz is used after that.
 */
bool gchd_analog_pal60_hold(struct gchd *d, u8 e7, unsigned long since,
                            bool *logged)
{
 if (e7 != 0x59 && !(e7 & 0x80))
  return false;
 if (time_after(jiffies, since + msecs_to_jiffies(GCHD_PAL60_HOLD_MS)))
  return false;
 if (!*logged)
  gchd_dbg(&d->intf->dev,
           "%s (0x88:E7=%02x); waiting up to %u ms\n",
           e7 == 0x59 ? "decoder reports 60 Hz, standard 59" :
                        "decoder standard not settled",
           e7, GCHD_PAL60_HOLD_MS);
 *logged = true;
 return true;
}

/*
 * Family change while capturing, first part (encoder still in START).
 * family/lock are the 0x88:FA low nibble and 0x88:CA just read. When the
 * decoder reports the other family, load its apply block and retrigger the
 * back end; otherwise (0x88:E7 re-evaluating) load the neutral back-end
 * table.
 */
int gchd_analog_family_pre_stop(struct gchd *d, u8 family, u8 lock)
{
 u8 v;
 int r;

 if ((family == 7 && d->input_height == 480) ||
     (family == 6 && d->input_height == 576)) {
  r = gchd_dec_apply_family(d, family, lock);
  if (r)
   return r;
  msleep(430);
  GCHD_DEC_R(d, 0xe7, v);
  GCHD_DEC_R(d, 0xf1, v);
  return gchd_be_retrigger(d);
 }
 d->dec_applied = 0;
 return gchd_be_neutral(d);
}

/*
 * Family change, second part (encoder in STOP): wait for the decoder to
 * lock, loading the apply block of the family it reports every 0.5 s while
 * it does not; with hold (the signal had dropped), wait out the 60 Hz
 * state with 0x88:E7 = 59 (gchd_analog_pal60_hold()). Then set the mode, load the apply block of the locked
 * family if needed, write 0x88:0A, load the back-end table and program the
 * encoder. START follows. -ENOLINK when no lock within about 4 s.
 */
int gchd_analog_family_reconfigure(struct gchd *d, bool hold)
{
 unsigned long start = jiffies;
 bool held = false;
 u8 fa, ca, family = 0, v;
 int r;

 for (;;) {
  GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, fa);
  GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, ca);
  family = fa & 0x0f;
  if ((family == 6 || family == 7) && (ca == 0x7e || ca == 0x66)) {
   if (family != 6 || !hold)
    break;
   GCHD_DEC_R(d, 0xe7, v);
   if (!gchd_analog_pal60_hold(d, v, start, &held))
    break;
   msleep(250);
   continue;
  }
  if (time_after(jiffies, start + msecs_to_jiffies(4000))) {
   gchd_dbg(&d->intf->dev,
            "family change: decoder not locked (FA=%02x CA=%02x)\n", fa, ca);
   return -ENOLINK;
  }
  if (family == 6 || family == 7) {
   r = gchd_dec_apply_family(d, family, ca);
   if (r)
    return r;
   msleep(430);
   GCHD_DEC_R(d, 0xe7, v);
   r = gchd_be_retrigger(d);
   if (r)
    return r;
  } else {
   msleep(500);
  }
 }

 d->input_width = 720;
 d->input_height = family == 7 ? 576 : 480;
 d->input_fps_num = family == 7 ? 50 : 60;
 d->input_fps_den = 1;
 d->input_interlaced = ca == 0x7e;
 gchd_analog_note_std(d, family);

 /* Apply block of the locked family unless it is already loaded. */
 if (d->dec_applied != gchd_dec_apply_key(family, ca)) {
  r = gchd_dec_apply_family(d, family, ca);
  if (r)
   return r;
  msleep(430);
 }
 r = gchd_dec_write_standard(d);
 if (r)
  return r;
 r = gchd_analog_backend_table(d, family == 7);
 if (r) {
  gchd_dbg(&d->intf->dev, "family change: back-end setup failed: %d\n", r);
  return r;
 }
 r = gchd_encoder_program(d);
 if (r)
  return r;
 d->input_prepared = false;
 d->input_configured = true;
 return 0;
}

