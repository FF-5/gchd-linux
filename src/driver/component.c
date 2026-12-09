// SPDX-License-Identifier: GPL-2.0
/* Component input: signal flags and timing, mode configuration. */
#include "gchd_input.h"

/* 0x9C:66/65, the field rate: 60, 50, 30 or 25 Hz. */
bool gchd_component_rate_valid(u32 value)
{
 return abs((int)value - 0xba95) < 10 || abs((int)value - 0xbb75) < 10 ||
        abs((int)value - 0xa2f9) < 10 || abs((int)value - 0xa13c) < 10;
}

bool gchd_component_timing_valid(u32 value)
{
 return abs((int)value - 0xbbf4) < 10 ||
        abs((int)value - 0xa03d) < 10 ||
        abs((int)value - 0xbf59) < 10 ||
        abs((int)value - 0xa6b7) < 10 ||
        abs((int)value - 0x9ab9) < 10 ||
        abs((int)value - 0xa150) < 10 ||
        abs((int)value - 0x9576) < 10;
}


/*
 * Component while capturing: read the timing measurement once (the mode
 * worker calls this every 0.75 s). Returns 2 when it shows no signal, 1
 * for another source mode than the configured one, 0 when it matches, a
 * negative error code when the read fails.
 */
int gchd_component_mode_changed(struct gchd *d)
{
 static const struct { u16 value; u16 height; bool interlaced; } modes[] = {
  { 0xbbf4, 1080, false }, { 0xa03d, 1080, true }, { 0xbf59, 720, false },
  { 0xa6b7, 576, false }, { 0x9ab9, 576, true }, { 0xa150, 480, false },
  { 0x9576, 480, true },
 };
 u8 hi, lo, s2b, s2a;
 u32 v6665, v6867;
 unsigned int i;

 /*
  * Signal flags 0x9C:2B/2A
  * read F8/FA with a source in every mode, B2/B2 with the cable out (and
  * briefly at a source mode change).
  */
 GCHD_FE_R(d, 0x2b, s2b);
 GCHD_FE_R(d, 0x2a, s2a);
 GCHD_FE_R(d, 0x66, hi);
 GCHD_FE_R(d, 0x65, lo);
 v6665 = (u32)hi << 8 | lo;
 GCHD_FE_R(d, 0x68, hi);
 GCHD_FE_R(d, 0x67, lo);
 v6867 = (u32)hi << 8 | lo;
 if (abs((int)v6665 - (int)d->poll_last[0]) >= 10 ||
     abs((int)v6867 - (int)d->poll_last[1]) >= 10 ||
     ((u32)s2b << 8 | s2a) != d->poll_last[2]) {
  gchd_dbg(&d->intf->dev, "component poll: 2B=%02x 2A=%02x raw6665=0x%04x raw6867=0x%04x\n",
           s2b, s2a, v6665, v6867);
  d->poll_last[0] = v6665;
  d->poll_last[1] = v6867;
  d->poll_last[2] = (u32)s2b << 8 | s2a;
 }
 /*
  * 0x9C:66/65 is the field rate (BA95 60 Hz, BB75 50 Hz, as on HDMI);
  * with the cable out while capturing it reads about B4xx (AD4D during
  * the detection) while 68/67 keeps the last mode.
  */
 if (s2b != 0xf8 || s2a != 0xfa || !gchd_component_rate_valid(v6665) ||
     !gchd_component_timing_valid(v6867))
  return 2;
 for (i = 0; i < ARRAY_SIZE(modes); ++i)
  if (abs((int)v6867 - modes[i].value) < 10)
   return modes[i].height != d->input_height ||
          modes[i].interlaced != d->input_interlaced;
 return 2;
}

/* Component: the front-end prefix, then the color conversion. */
static int gchd_component_color_space(struct gchd *d)
{
 static const struct gchd_mail_cmd prefix[] = {
  GCHD_SEQ_FE(0x0b, 0x4c), GCHD_SEQ_FE(0x0c, 0x4c),
  GCHD_SEQ_FE(0x0d, 0x4c), GCHD_SEQ_FE(0x08, 0x4c),
  GCHD_SEQ_FE(0x09, 0x4c), GCHD_SEQ_FE(0x0a, 0x4c),
  GCHD_SEQ_FE(0x1e, 0x98), GCHD_SEQ_FE(0x1f, 0xc9),
 };
 int r;

 if (d->input == 1) {
  r = gchd_mail_seq(d, prefix, ARRAY_SIZE(prefix));
  if (r)
   return r;
 }
 return gchd_csc_apply(d);
}

/*
 * Select the component front end: input selector 0x9C:51 = ED, routing
 * without the composite multiplexer (enable register 02 0E), then the
 * front-end setup. Needed before the signal flags are polled: after
 * composite, S-video or HDMI the front end reads nothing but B2 until it
 * is done.
 */
static int gchd_component_select(struct gchd *d)
{
 u8 v;
 int r;

 GCHD_FE_W(d, GCHD_FE_REG_INPUT_SEL, GCHD_FE_SEL_COMPONENT);
 r = gchd_do_enable(d, GCHD_EB_COMPOSITE_MUX | GCHD_EB_ANALOG_INPUT |
                    GCHD_EB_ANALOG_MUX,
                    GCHD_EB_ANALOG_INPUT | GCHD_EB_ANALOG_MUX);
 if (r)
  return r;
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0x4c); GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 GCHD_FE_W(d, 0x24, 0x0c); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc); GCHD_FE_R(d, 0x1e, v);
 GCHD_FE_W(d, 0x21, 0xc5); GCHD_FE_R(d, 0xae, v); GCHD_FE_W(d, 0x91, 0xc8); GCHD_FE_W(d, 0x0e, 0x8c);
 GCHD_FE_W(d, 0x11, 0xec); GCHD_FE_R(d, 0x6b, v); GCHD_FE_W(d, 0x54, 0xfc); GCHD_FE_R(d, 0x4e, v);
 GCHD_FE_W(d, 0x71, 0x4c); GCHD_FE_W(d, 0x04, 0xcc);
 return 0;
}

/*
 * Component before the source detection (after gchd_route_hd()): the
 * common front-end setup, then the component selection.
 */
int gchd_prepare_component_detection(struct gchd *d)
{
 int r = gchd_fe_hd_common(d);

 if (r)
  return r;
 r = gchd_component_select(d);
 if (r)
  return r;
 d->input_detect_prepared = true;
 return 0;
}

int gchd_configure_component(struct gchd *d)
{
 u8 v;
 u32 sum6867=0,sum6665=0,count6867=0,count6665=0;
 u32 value6867 = 0, value6665 = 0;
 int r,i,j;

 r = gchd_audio_put(d); if (r) return r;
 r = gchd_fe_hd_common(d); if (r) return r;
 r = gchd_component_select(d); if (r) return r;

 for (i=0; i<gchd_signal_retries(signal_active_retries); i++) {
  unsigned int retry_limit;

  sum6867=sum6665=count6867=count6665=0;
  for (j=0;j<10;j++) {
   u8 a,b;
   GCHD_FE_R(d, 0x66, v); a=v;
   GCHD_FE_R(d, 0x65, v); b=v;
   sum6665 += ((u32)a<<8)|b; count6665++;
   GCHD_FE_R(d, 0x68, v); a=v;
   GCHD_FE_R(d, 0x67, v); b=v;
   sum6867 += ((u32)a<<8)|b; count6867++;
  }
  value6665=sum6665/count6665;
  value6867=sum6867/count6867;
  retry_limit = gchd_component_timing_valid(value6867) ?
   gchd_signal_retries(signal_active_retries) :
   gchd_signal_retries(signal_inactive_retries);
  if(i>=2 && abs((int)value6665-0xad4d)>=10) break;
  if (i + 1 >= retry_limit) break;
  if (gchd_signal_delay_ms())
   msleep(gchd_signal_delay_ms());
 }

 value6867=sum6867/count6867;
 /*
  * A valid-looking timing value alone is insufficient: the receiver can
  * leave the last timing latched after the source disappears.
  */
 d->signal_present = gchd_component_timing_valid(value6867) &&
                     abs((int)value6665 - 0xad4d) >= 10;
 if(!d->input_height) {
  if(abs((int)value6867-0xbbf4)<10) {
   d->input_width=1920; d->input_height=1080; d->input_interlaced=false; d->input_fps_num=30;
  } else if(abs((int)value6867-0xa03d)<10) {
   d->input_width=1920; d->input_height=1080; d->input_interlaced=true; d->input_fps_num=60;
  } else if(abs((int)value6867-0xbf59)<10) {
   d->input_width=1280; d->input_height=720; d->input_interlaced=false; d->input_fps_num=60;
  } else if(abs((int)value6867-0xa6b7)<10) {
   d->input_width=720; d->input_height=576; d->input_interlaced=false; d->input_fps_num=50;
  } else if(abs((int)value6867-0x9ab9)<10) {
   d->input_width=720; d->input_height=576; d->input_interlaced=true; d->input_fps_num=50;
  } else if(abs((int)value6867-0xa150)<10) {
   d->input_width=720; d->input_height=480; d->input_interlaced=false; d->input_fps_num=60;
  } else if(abs((int)value6867-0x9576)<10) {
   d->input_width=720; d->input_height=480; d->input_interlaced=true; d->input_fps_num=60;
  } else {
   /* Keep the advertised fallback aligned with the driver's 720p default. */
   d->input_width=1280; d->input_height=720;
   d->input_interlaced=false; d->input_fps_num=60;
  }
  d->input_fps_den=1;
 }

 if (!d->signal_present)
  return -ENOLINK;

 if(d->input_height==480 || d->input_height==576) GCHD_FE_W(d, 0xb2, 0xcf); else GCHD_FE_W(d, 0xb2, 0xcc);
 GCHD_FE_W(d, 0xb5, 0xcc);

 if(d->input_height==1080) {
  if(d->input_interlaced) {
   GCHD_FE_W(d, 0x03, 0x94); GCHD_FE_W(d, 0x05, 0xf4); GCHD_FE_W(d, 0x06, 0xec); GCHD_FE_W(d, 0x07, 0xfc);
   GCHD_FE_W(d, 0x1e, 0xdd); GCHD_FE_W(d, 0x1f, 0xcd); GCHD_FE_W(d, 0x01, 0x45); GCHD_FE_W(d, 0x02, 0xbc);
  } else {
   GCHD_FE_W(d, 0x03, 0x24); GCHD_FE_W(d, 0x05, 0xf4); GCHD_FE_W(d, 0x06, 0xfc); GCHD_FE_W(d, 0x07, 0xac);
   GCHD_FE_W(d, 0x1e, 0xcc); GCHD_FE_W(d, 0x1f, 0xcc); GCHD_FE_W(d, 0x01, 0x45); GCHD_FE_W(d, 0x02, 0xbc);
  }
 } else if(d->input_height==720) {
  GCHD_FE_W(d, 0x03, 0x94); GCHD_FE_W(d, 0x05, 0xf4); GCHD_FE_W(d, 0x06, 0xec); GCHD_FE_W(d, 0x07, 0xfc);
  GCHD_FE_W(d, 0x1e, 0xdd); GCHD_FE_W(d, 0x1f, 0xcd); GCHD_FE_W(d, 0x01, 0xab); GCHD_FE_W(d, 0x02, 0xdc);
 } else if(d->input_height==576) {
  if(d->input_interlaced) {
   GCHD_FE_W(d, 0x03, 0xc4); GCHD_FE_W(d, 0x05, 0xc4); GCHD_FE_W(d, 0x06, 0xc4); GCHD_FE_W(d, 0x07, 0xd4);
   GCHD_FE_W(d, 0x1e, 0x88); GCHD_FE_W(d, 0x1f, 0xc8); GCHD_FE_W(d, 0x01, 0xf9); GCHD_FE_W(d, 0x02, 0x3c);
  } else {
   GCHD_FE_W(d, 0x03, 0xd4); GCHD_FE_W(d, 0x05, 0xc4); GCHD_FE_W(d, 0x06, 0xc4); GCHD_FE_W(d, 0x07, 0xd4);
   GCHD_FE_W(d, 0x1e, 0xff); GCHD_FE_W(d, 0x1f, 0xcf); GCHD_FE_W(d, 0x01, 0xf9); GCHD_FE_W(d, 0x02, 0x3c);
  }
 } else if(d->input_height==480) {
  if(d->input_interlaced) {
   GCHD_FE_W(d, 0x03, 0xc4); GCHD_FE_W(d, 0x05, 0xc4); GCHD_FE_W(d, 0x06, 0xc4); GCHD_FE_W(d, 0x07, 0xd4);
   GCHD_FE_W(d, 0x1e, 0x88); GCHD_FE_W(d, 0x1f, 0xc8); GCHD_FE_W(d, 0x01, 0xf9); GCHD_FE_W(d, 0x02, 0x5c);
  } else {
   GCHD_FE_W(d, 0x03, 0xec); GCHD_FE_W(d, 0x05, 0xc4); GCHD_FE_W(d, 0x06, 0xc4); GCHD_FE_W(d, 0x07, 0xd4);
   GCHD_FE_W(d, 0x1e, 0xff); GCHD_FE_W(d, 0x1f, 0xcf); GCHD_FE_W(d, 0x01, 0xf9); GCHD_FE_W(d, 0x02, 0x5c);
  }
 } else return -EINVAL;

 GCHD_FE_R(d, 0x2f, v); GCHD_FE_W(d, 0x10, 0x71); GCHD_FE_R(d, 0x30, v); GCHD_FE_W(d, 0x0f, 0xe4); GCHD_FE_W(d, 0x12, 0xc8); GCHD_FE_R(d, 0x28, v);
 GCHD_FE_W(d, 0x17, 0xc6);
 if(d->input_height==480||d->input_height==576) GCHD_FE_W(d, 0x12, 0xc8); else GCHD_FE_W(d, 0x12, 0xcc);
 GCHD_FE_W(d, 0x13, 0xd8); GCHD_FE_W(d, 0x0b, 0x4c); GCHD_FE_W(d, 0x0c, 0xac); GCHD_FE_W(d, 0x0d, 0x4c);
 GCHD_FE_W(d, 0x1b, 0xcc); GCHD_FE_W(d, 0x1c, 0xcc); GCHD_FE_W(d, 0x1d, 0xcc); GCHD_FE_W(d, 0x18, 0xdc); GCHD_FE_W(d, 0x19, 0xdc);
 GCHD_FE_W(d, 0x1a, 0xdc); GCHD_FE_W(d, 0x2d, 0xdd); GCHD_FE_W(d, 0x2e, 0xdd); GCHD_FE_W(d, 0x2f, 0xce); GCHD_FE_W(d, 0x3a, 0xc0); GCHD_FE_W(d, 0x3b, 0xc4);
 GCHD_FE_R(d, 0x39, v);

 if(d->input_height==1080) {
  if(d->input_interlaced) {
   GCHD_FE_W(d, 0x39, 0x2c); GCHD_FE_W(d, 0x2c, 0x51); GCHD_FE_W(d, 0x03, 0x8c); GCHD_FE_W(d, 0x12, 0xc8); GCHD_FE_W(d, 0x13, 0xd8); GCHD_FE_W(d, 0x17, 0xc7);
   GCHD_FE_W(d, 0x21, 0xc6); GCHD_FE_W(d, 0x20, 0xcc); GCHD_FE_W(d, 0x40, 0xcc); GCHD_FE_W(d, 0x80, 0xcc); GCHD_FE_W(d, 0x81, 0x73); GCHD_FE_W(d, 0x82, 0xcb);
   GCHD_FE_W(d, 0x83, 0x4c); GCHD_FE_W(d, 0x84, 0xdf); GCHD_FE_W(d, 0x85, 0xee); GCHD_FE_W(d, 0x86, 0xd0);
  } else {
   GCHD_FE_W(d, 0x39, 0x3c); GCHD_FE_W(d, 0x2c, 0x51); GCHD_FE_W(d, 0x03, 0x24); GCHD_FE_W(d, 0x12, 0xcc); GCHD_FE_W(d, 0x13, 0xc6); GCHD_FE_W(d, 0x17, 0xc7);
   GCHD_FE_W(d, 0x21, 0xcb); GCHD_FE_W(d, 0x20, 0xcc); GCHD_FE_W(d, 0x40, 0xcc); GCHD_FE_W(d, 0x80, 0xcc); GCHD_FE_W(d, 0x81, 0x73); GCHD_FE_W(d, 0x82, 0xcb);
   GCHD_FE_W(d, 0x83, 0x4c); GCHD_FE_W(d, 0x84, 0xe4); GCHD_FE_W(d, 0x85, 0xc8); GCHD_FE_W(d, 0x86, 0xf4);
  }
 } else if(d->input_height==720) {
  GCHD_FE_W(d, 0x39, 0x2c); GCHD_FE_W(d, 0x2c, 0x51); GCHD_FE_W(d, 0x03, 0x8c); GCHD_FE_W(d, 0x12, 0xc8); GCHD_FE_W(d, 0x13, 0xd8); GCHD_FE_W(d, 0x17, 0xc7);
  GCHD_FE_W(d, 0x21, 0xc6); GCHD_FE_W(d, 0x20, 0xcc); GCHD_FE_W(d, 0x40, 0xcc); GCHD_FE_W(d, 0x80, 0xcd); GCHD_FE_W(d, 0x81, 0xcf); GCHD_FE_W(d, 0x82, 0xc9);
  GCHD_FE_W(d, 0x83, 0xcc); GCHD_FE_W(d, 0x84, 0xd4); GCHD_FE_W(d, 0x85, 0xce); GCHD_FE_W(d, 0x86, 0x1c);
 } else if(d->input_height==576) {
  if(d->input_interlaced) {
   GCHD_FE_W(d, 0x39, 0x54); GCHD_FE_W(d, 0x2c, 0x51); GCHD_FE_W(d, 0x03, 0xcc); GCHD_FE_W(d, 0x12, 0xc8); GCHD_FE_W(d, 0x13, 0xc2); GCHD_FE_W(d, 0x17, 0xc6);
   GCHD_FE_W(d, 0x21, 0xc6); GCHD_FE_W(d, 0x20, 0xec); GCHD_FE_W(d, 0x40, 0xc4); GCHD_FE_W(d, 0x80, 0xcc); GCHD_FE_W(d, 0x81, 0x4f); GCHD_FE_W(d, 0x82, 0xce);
   GCHD_FE_W(d, 0x83, 0x1c); GCHD_FE_W(d, 0x84, 0xd9); GCHD_FE_W(d, 0x85, 0xed); GCHD_FE_W(d, 0x86, 0xec);
  } else {
   GCHD_FE_W(d, 0x39, 0x54); GCHD_FE_W(d, 0x2c, 0x51); GCHD_FE_W(d, 0x03, 0x8c); GCHD_FE_W(d, 0x12, 0xc8); GCHD_FE_W(d, 0x13, 0xe4); GCHD_FE_W(d, 0x17, 0xc7);
   GCHD_FE_W(d, 0x21, 0xc6); GCHD_FE_W(d, 0x20, 0xcc); GCHD_FE_W(d, 0x40, 0xcc); GCHD_FE_W(d, 0x80, 0xcc); GCHD_FE_W(d, 0x81, 0x8f); GCHD_FE_W(d, 0x82, 0xce);
   GCHD_FE_W(d, 0x83, 0x1c); GCHD_FE_W(d, 0x84, 0xe7); GCHD_FE_W(d, 0x85, 0xce); GCHD_FE_W(d, 0x86, 0x8c);
  }
 } else {
  if(d->input_interlaced) {
   GCHD_FE_W(d, 0x39, 0x54); GCHD_FE_W(d, 0x2c, 0x51); GCHD_FE_W(d, 0x03, 0xcc); GCHD_FE_W(d, 0x12, 0xc8); GCHD_FE_W(d, 0x13, 0xd8); GCHD_FE_W(d, 0x17, 0xc7);
   GCHD_FE_W(d, 0x21, 0xc6); GCHD_FE_W(d, 0x20, 0xec); GCHD_FE_W(d, 0x40, 0xc4); GCHD_FE_W(d, 0x80, 0xcc); GCHD_FE_W(d, 0x81, 0xf4); GCHD_FE_W(d, 0x82, 0xce);
   GCHD_FE_W(d, 0x83, 0x1c); GCHD_FE_W(d, 0x84, 0xdd); GCHD_FE_W(d, 0x85, 0xec); GCHD_FE_W(d, 0x86, 0x3c);
  } else {
   GCHD_FE_W(d, 0x39, 0x54); GCHD_FE_W(d, 0x2c, 0x51); GCHD_FE_W(d, 0x03, 0x8c); GCHD_FE_W(d, 0x12, 0xc8); GCHD_FE_W(d, 0x13, 0xec); GCHD_FE_W(d, 0x17, 0xc7);
   GCHD_FE_W(d, 0x21, 0xc6); GCHD_FE_W(d, 0x20, 0xcc); GCHD_FE_W(d, 0x40, 0xcc); GCHD_FE_W(d, 0x80, 0xcc); GCHD_FE_W(d, 0x81, 0xf7); GCHD_FE_W(d, 0x82, 0xce);
   GCHD_FE_W(d, 0x83, 0x1c); GCHD_FE_W(d, 0x84, 0xef); GCHD_FE_W(d, 0x85, 0xcd); GCHD_FE_W(d, 0x86, 0x2c);
  }
 }

 GCHD_FE_W(d, 0xb0, 0xe8); GCHD_FE_W(d, 0xb1, 0x0c);
 if(d->input_height==576 && d->input_interlaced) {
  GCHD_FE_W(d, 0xad, 0xcc); GCHD_FE_R(d, 0x8f, v); GCHD_FE_W(d, 0xb0, 0xf9); GCHD_FE_W(d, 0xb0, 0xf9); GCHD_FE_W(d, 0xb1, 0xcc);
 } else if(d->input_height==480 && d->input_interlaced) {
  GCHD_FE_W(d, 0xad, 0xcc); GCHD_FE_R(d, 0x8f, v); GCHD_FE_W(d, 0xb0, 0xf9); GCHD_FE_W(d, 0xb1, 0x4c);
 } else {
  GCHD_FE_W(d, 0xad, 0xc9); GCHD_FE_R(d, 0x8f, v); GCHD_FE_W(d, 0xb0, 0xe9);
 }

 /*
  * Back end for the mode (docs/component.md §5): mode table, the common
  * back-end values, then pulses until the status settles.
  */
 GCHD_FE_W(d, 0xab, 0xcc); GCHD_BE_W(d, 0x04, 0x95);
 r=gchd_setup_subblock(d); if(r)return r;
 GCHD_BE_RX(d, 0x89); GCHD_BE_W(d, 0x72, 0x88); GCHD_BE_W(d, 0xc0, 0x88);
 GCHD_BE_W(d, 0x61, 0x98); GCHD_BE_W(d, 0x63, 0x89); GCHD_BE_W(d, 0x64, 0x96);
 GCHD_BE_W(d, 0x65, 0x88); GCHD_BE_RX(d, 0xff); GCHD_BE_W(d, 0x04, 0x8d);
 GCHD_BE_W(d, 0x62, 0x91);
 r=gchd_be_retrigger_settle(d); if(r)return r;
 GCHD_FE_W(d, 0x0f, 0xe4);

 r=gchd_component_color_space(d); if(r)return r;
 if(d->input_height==480 && d->input_interlaced) { GCHD_FE_W(d, 0xb0, 0xf9); GCHD_FE_W(d, 0xb1, 0xcc); }

 /* Final front-end values per mode, then wait for the back end again. */
 GCHD_FE_R(d, 0x8d, v); GCHD_FE_R(d, 0x8a, v);
 {
  bool sd = d->input_height <= 576;
  u8 b5 = (d->input_height == 720 || (d->input_height == 1080 && d->input_interlaced)) ? 0xcc : 0xc4;
  u8 r03 = d->input_height == 1080 ? (d->input_interlaced ? 0x0c : 0x04) :
           d->input_height == 720 ? 0x8c : d->input_interlaced ? 0x8c : 0x84;
  u8 st;

  GCHD_FE_W(d, 0xb2, sd ? 0xcf : 0xcc); GCHD_FE_W(d, 0xb5, b5);
  GCHD_FE_W(d, 0x03, r03); GCHD_FE_W(d, 0x04, 0xcc); GCHD_FE_W(d, 0xe0, 0xcc);
  r = gchd_be_wait_status(d, 500, &st); if (r) return r;
  if (st != GCHD_BE_STATUS_SETTLED) {
   r = gchd_be_retrigger_settle(d); if (r) return r;
  }
 }
 GCHD_FE_W(d, 0x0f, 0xe4);

 return 0;

}

