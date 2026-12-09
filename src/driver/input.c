// SPDX-License-Identifier: GPL-2.0
/* Inputs: encoder start, source detection, configuration and start of every input. */
#include "gchd_input.h"

int gchd_mail_seq(struct gchd *d, const struct gchd_mail_cmd *s, size_t n)
{
 size_t i;
 int r;
 for (i = 0; i < n; ++i) {
  r = gchd_mail_write(d, s[i].port, s[i].data, s[i].len);
  if (r)
   return r;
 }
 return 0;
}

int gchd_setup_subblock(struct gchd *d)
{
 static const struct gchd_mail_cmd common[] = {
  GCHD_SEQ_BRIDGE3(0x99, 0x89, 0x8b),
 };
 static const struct gchd_mail_cmd hdmi[] = {
  GCHD_SEQ_BE(0x70, 0xc8),
  GCHD_SEQ_BE(0x90, 0x88), GCHD_SEQ_BE(0x91, 0x77),
  GCHD_SEQ_BE(0x92, 0x77), GCHD_SEQ_BE(0x93, 0x77),
  GCHD_SEQ_BE(0x94, 0x77), GCHD_SEQ_BE(0x95, 0x77),
  GCHD_SEQ_BE(0x96, 0x77), GCHD_SEQ_BE(0x97, 0x77),
  GCHD_SEQ_BE(0x98, 0x77), GCHD_SEQ_BE(0x99, 0x77),
  GCHD_SEQ_BE(0x9a, 0x77), GCHD_SEQ_BE(0x9b, 0x77),
  GCHD_SEQ_BE(0x9c, 0x77), GCHD_SEQ_BE(0x9d, 0x77),
  GCHD_SEQ_BE(0x9e, 0x77), GCHD_SEQ_BE(0x9f, 0x77),
  GCHD_SEQ_BE(0xa0, 0x77), GCHD_SEQ_BE(0xa1, 0x77),
  GCHD_SEQ_BE(0xa2, 0x77), GCHD_SEQ_BE(0xa3, 0x77),
 };
 static const struct gchd_mail_cmd hd1080i[] = {
  GCHD_SEQ_BE(0x70, 0xc0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0xae), GCHD_SEQ_BE(0x91, 0xc2),
  GCHD_SEQ_BE(0x95, 0xde), GCHD_SEQ_BE(0x96, 0x0a),
  GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x8a),
  GCHD_SEQ_BE(0xa1, 0xf8), GCHD_SEQ_BE(0xa2, 0xbc),
  GCHD_SEQ_BE(0xa3, 0x1a),
 };
 static const struct gchd_mail_cmd hd1080p[] = {
  GCHD_SEQ_BE(0x70, 0xc0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0x7e), GCHD_SEQ_BE(0x91, 0x77),
  GCHD_SEQ_BE(0x95, 0xde), GCHD_SEQ_BE(0x96, 0x0a),
  GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x8c),
  GCHD_SEQ_BE(0xa1, 0x18), GCHD_SEQ_BE(0xa2, 0x77),
  GCHD_SEQ_BE(0xa3, 0x77),
 };
 static const struct gchd_mail_cmd hd720[] = {
  GCHD_SEQ_BE(0x70, 0xc0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0xfe), GCHD_SEQ_BE(0x91, 0xbb),
  GCHD_SEQ_BE(0x95, 0xe4), GCHD_SEQ_BE(0x96, 0x1c),
  GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x8d),
  GCHD_SEQ_BE(0xa1, 0x28), GCHD_SEQ_BE(0xa2, 0x77),
  GCHD_SEQ_BE(0xa3, 0x77),
 };
 static const struct gchd_mail_cmd pal_i[] = {
  GCHD_SEQ_BE(0x70, 0xd0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0xd8), GCHD_SEQ_BE(0x91, 0xbf),
  GCHD_SEQ_BE(0x95, 0x9d), GCHD_SEQ_BE(0x96, 0x1b),
  GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x8a),
  GCHD_SEQ_BE(0xa1, 0xd8), GCHD_SEQ_BE(0xa2, 0xb2),
  GCHD_SEQ_BE(0xa3, 0x59),
 };
 static const struct gchd_mail_cmd pal_p[] = {
  GCHD_SEQ_BE(0x70, 0xc0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0x28), GCHD_SEQ_BE(0x91, 0x93),
  GCHD_SEQ_BE(0x95, 0x82), GCHD_SEQ_BE(0x96, 0xc2),
  GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x8d),
  GCHD_SEQ_BE(0xa1, 0x28), GCHD_SEQ_BE(0xa2, 0x77),
  GCHD_SEQ_BE(0xa3, 0x77),
 };
 static const struct gchd_mail_cmd ntsc_i[] = {
  GCHD_SEQ_BE(0x70, 0xd0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0x68), GCHD_SEQ_BE(0x91, 0xbf),
  GCHD_SEQ_BE(0x95, 0xab), GCHD_SEQ_BE(0x96, 0x17),
  GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x8c),
  GCHD_SEQ_BE(0xa1, 0xf8), GCHD_SEQ_BE(0xa2, 0x82),
  GCHD_SEQ_BE(0xa3, 0x59),
 };
 static const struct gchd_mail_cmd ntsc_p[] = {
  GCHD_SEQ_BE(0x70, 0xc0), GCHD_SEQ_BE(0x0f, 0x88),
  GCHD_SEQ_BE(0x90, 0x78), GCHD_SEQ_BE(0x91, 0xb9),
  GCHD_SEQ_BE(0x95, 0x86), GCHD_SEQ_BE(0x96, 0xc4),
  GCHD_SEQ_BE(0x97, 0x88), GCHD_SEQ_BE(0xa0, 0x81),
  GCHD_SEQ_BE(0xa1, 0x78), GCHD_SEQ_BE(0xa2, 0x77),
  GCHD_SEQ_BE(0xa3, 0x77),
 };
 int r = gchd_mail_seq(d, common, ARRAY_SIZE(common));
 u8 status;
 if (r) return r;
 GCHD_BRIDGE_R(d, &status, 1);
 if (d->input == 0)
  return gchd_mail_seq(d, hdmi, ARRAY_SIZE(hdmi));
 if (d->input_width == 1920 && d->input_interlaced)
  return gchd_mail_seq(d, hd1080i, ARRAY_SIZE(hd1080i));
 if (d->input_width == 1920)
  return gchd_mail_seq(d, hd1080p, ARRAY_SIZE(hd1080p));
 if (d->input_width == 1280)
  return gchd_mail_seq(d, hd720, ARRAY_SIZE(hd720));
 if (d->input_height == 576 && d->input_interlaced)
  return gchd_mail_seq(d, pal_i, ARRAY_SIZE(pal_i));
 if (d->input_height == 576)
  return gchd_mail_seq(d, pal_p, ARRAY_SIZE(pal_p));
 if (d->input_interlaced)
  return gchd_mail_seq(d, ntsc_i, ARRAY_SIZE(ntsc_i));
 return gchd_mail_seq(d, ntsc_p, ARRAY_SIZE(ntsc_p));
}

static int gchd_post_encoder_prefix(struct gchd *d);
static int gchd_post_encoder_sweep(struct gchd *d);
static int gchd_post_encoder_state(struct gchd *d);
static int gchd_input_finalize(struct gchd *d);

static int gchd_encoder_start(struct gchd *d)
{
 u8 reply[3];
 int r, i;
 u32 state;

 /*
  * gchd_hw_init() has already completed the processor-state machine
  * through the second 0x27f97b. The encoder bring-up starts here, with the
  * 0x5b polling phase.
  */
 for (i = 0; i < 5; ++i) {
  GCHD_BRIDGE_W(d, 0xab, 0xa9, 0x0f, 0xa4, 0x5b);
  GCHD_BRIDGE_R(d, reply, 3);
  r = gchd_enable_analog(d);
  if (r) return r;
  state = ((u32)reply[0] << 16) | ((u32)reply[1] << 8) | reply[2];
  if ((state & GCHD_ENC_READY_MASK) == GCHD_ENC_READY)
   break;
 }

 r = gchd_do_enable(d, GCHD_EB_ENCODER_ENABLE, GCHD_EB_ENCODER_ENABLE);
 if (r) return r;

 /*
  * Turning on the encoder can temporarily return to 0x334455. Keep polling
  * until the processor is back at 0x27f97b.
  */
 for (i = 0; i < 1000; ++i) {
  GCHD_BRIDGE_W(d, 0xab, 0xa9, 0x0f, 0xa4, 0x55);
  GCHD_BRIDGE_R(d, reply, 3);
  state = ((u32)reply[0] << 16) | ((u32)reply[1] << 8) | reply[2];
  if (state == GCHD_PROC_RUNNING)
   break;
 }
 if (i == 1000)
  return -ETIMEDOUT;

 GCHD_BRIDGE_W(d, 0x28, 0x28);
 GCHD_BRIDGE_W(d, 0x29, 0x89, 0x5b);
 GCHD_BRIDGE_R(d, reply, 1);

 GCHD_BRIDGE_W(d, 0xdd, 0xce, 0x3f, 0xb2);
 GCHD_BRIDGE_R(d, reply, 2);

 r = gchd_do_enable(d, GCHD_EB_ENCODER_TRIGGER, GCHD_EB_ENCODER_TRIGGER);
 if (r) return r;

 for (i = 0; i < 1000; ++i) {
  GCHD_BRIDGE_W(d, 0x43, 0x23, 0x84);
  GCHD_BRIDGE_R(d, reply, 1);
  if (reply[0] == GCHD_TRIGGER_DONE)
   break;
 }
 if (i == 1000)
  return -ETIMEDOUT;

 r = gchd_do_enable(d, GCHD_EB_ENCODER_TRIGGER, 0);
 if (r) return r;

 GCHD_DEC_R(d, 0xfb, reply[0]);

 r = gchd_post_encoder_prefix(d);
 if (r) return r;

 r = gchd_post_encoder_sweep(d);
 if (r) return r;

 r = gchd_post_encoder_state(d);
 if (r) return r;

 r = gchd_transcoder_setup(d);
 if (r) return r;
 r = gchd_transcoder_output_enable(d, true);
 if (r) return r;

 return 0;
}

static int gchd_fe_read(struct gchd *d, u8 index, u8 *value)
{
 u8 cmd[3] = {GCHD_RD_FE_0, GCHD_RD_FE_1, index};
 int r = gchd_mail_write(d, GCHD_PORT_BRIDGE, cmd, sizeof(cmd));
 if (r)
  return r;
 return gchd_mail_read(d, GCHD_PORT_BRIDGE, value, 1);
}

static int gchd_post_encoder_prefix(struct gchd *d)
{
 u8 v;


 /* Continuation after the 0x88:FB read. */
 /* Keep the decoder mode of the selected analog input (S-video: DC). */
 GCHD_DEC_W(d, 0x02, d->input == 3 ? 0xdc : 0xc9);
 d->dec_svideo = d->input == 3;
 GCHD_DEC_W(d, 0x14, 0xd2);
 GCHD_DEC_W(d, 0x3c, 0x6b);
 GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);

 GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v);
 GCHD_DEC_R(d, 0xe7, v);
 GCHD_DEC_W(d, 0x03, 0x2a);
 GCHD_DEC_W(d, 0x05, 0x89);

 if (d->input == 0) {
  GCHD_DEC_W(d, 0x08, 0x9b);
  GCHD_DEC_W(d, 0x09, 0x7a);
 } else {
  GCHD_DEC_W(d, 0x08, 0x91);
  GCHD_DEC_W(d, 0x09, 0xa8);
 }
 GCHD_DEC_W(d, 0x19, 0xde);
 GCHD_DEC_W(d, 0x1a, 0x87);
 GCHD_DEC_W(d, 0x1b, 0x88);
 GCHD_DEC_W(d, 0x29, 0x8b);
 GCHD_DEC_W(d, 0x2d, 0x8f);
 GCHD_DEC_W(d, 0x4c, 0x89);
 GCHD_DEC_W(d, 0x55, 0x88);
 GCHD_DEC_W(d, 0x6b, 0xae);
 GCHD_DEC_W(d, 0x6c, 0xbe);
 GCHD_DEC_W(d, 0x6d, 0x78);
 GCHD_DEC_W(d, 0x6e, 0xa0);
 GCHD_DEC_W(d, 0x06, 0x08);

 /* Keep the decoder mode of the selected analog input (S-video: DC). */
 GCHD_DEC_W(d, 0x02, d->input == 3 ? 0xdc : 0xc9);
 d->dec_svideo = d->input == 3;
 GCHD_DEC_W(d, 0x14, 0xd2);
 GCHD_DEC_W(d, 0x3c, 0x6b);
 GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);

 GCHD_DEC_W(d, 0x28, 0x88);
 if (d->input >= 2) {
  /* Composite, S-video: the picture settings. */
  GCHD_TRY(gchd_dec_picture(d));
 } else {
  GCHD_DEC_W(d, 0x10, 0x88);
  GCHD_DEC_W(d, 0x11, 0xd4);
  GCHD_DEC_W(d, 0x12, 0xd0);
  GCHD_DEC_W(d, 0x13, 0x08);
  GCHD_DEC_W(d, 0x14, 0x08);
  GCHD_DEC_W(d, 0x15, 0x88);
 }

 GCHD_AUX_W(d, 0x47, 0xf9);
 GCHD_AUX_W(d, 0x40, 0xf3);
 GCHD_AUX_W(d, 0x43, 0xb7);
 GCHD_AUX_W(d, 0x4e, 0xb7);
 GCHD_AUX_W(d, 0x4f, 0xb7);
 GCHD_AUX_W(d, 0x48, 0xb7);
 GCHD_AUX_W(d, 0x49, 0xb7);
 GCHD_AUX_W(d, 0x58, 0x77);
 GCHD_AUX_W(d, 0x40, 0xf1);
 GCHD_AUX_W(d, 0x4d, 0xf5);
 GCHD_AUX_W(d, 0x4a, 0xaf);
 GCHD_AUX_W(d, 0x4b, 0xaf);
 GCHD_AUX_W(d, 0x5c, 0xb7);
 GCHD_AUX_W(d, 0x46, 0xd7);

 GCHD_FE_R(d, 0x88, v);
 GCHD_FE_W(d, 0xb7, 0xce);
 GCHD_FE_W(d, 0x41, 0xa3);
 GCHD_FE_W(d, 0xb8, 0xcc);
 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcd);
 GCHD_FE_W(d, 0x0f, 0xce);
 GCHD_FE_W(d, 0x16, 0xfc);
 GCHD_FE_W(d, 0x17, 0xcc);
 GCHD_FE_W(d, 0x18, 0xcc);
 GCHD_FE_W(d, 0x19, 0xcc);
 GCHD_FE_W(d, 0x1a, 0x9c);
 GCHD_FE_R(d, 0x15, v);
 GCHD_FE_W(d, 0x2a, 0xcb);
 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 GCHD_FE_W(d, 0x08, 0xcf);
 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcd);
 GCHD_FE_W(d, 0x24, d->family == GCHD_FAMILY_HDNEW ? 0x8c : 0x8d);
 GCHD_FE_W(d, 0x25, 0xcc);
 GCHD_FE_W(d, 0x30, 0x4c);
 GCHD_FE_W(d, 0x31, 0xcc);
 GCHD_FE_W(d, 0x32, 0xcc);
 GCHD_FE_W(d, 0x25, 0xcc);
 GCHD_FE_W(d, 0x26, 0xcc);
 GCHD_FE_W(d, 0x27, 0xcc);
 GCHD_FE_W(d, 0x27, 0xcc);
 GCHD_FE_W(d, 0x27, 0xcc);
 GCHD_FE_W(d, 0x27, 0xcc);
 GCHD_FE_W(d, 0x27, 0xcc);
 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 GCHD_FE_W(d, 0xb0, 0xe8);
 GCHD_FE_R(d, 0x91, v);
 GCHD_FE_W(d, 0xae, 0xc8);
 GCHD_FE_W(d, 0xb1, 0x0c);
 GCHD_FE_W(d, 0xb2, 0xcc);
 GCHD_FE_W(d, 0xb3, 0xcc);
 GCHD_FE_W(d, 0xb4, 0x99);
 GCHD_FE_R(d, 0x8b, v);
 GCHD_FE_W(d, 0xb4, 0x98);
 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 GCHD_FE_W(d, 0x01, 0xad);
 GCHD_FE_W(d, 0x02, 0x39);
 GCHD_FE_R(d, 0x3c, v);
 GCHD_FE_W(d, 0x03, 0xce);
 GCHD_FE_W(d, 0x04, 0xcd);
 GCHD_FE_W(d, 0x05, 0xcc);
 GCHD_FE_W(d, 0x06, 0xc4);
 GCHD_FE_W(d, 0x1c, 0xd6);
 GCHD_FE_W(d, 0x1d, 0xcc);
 GCHD_FE_W(d, 0x1e, 0xcc);
 GCHD_FE_W(d, 0x1f, 0xcc);
 GCHD_FE_R(d, 0x1a, v);
 GCHD_FE_W(d, 0x25, 0x6e);
 GCHD_FE_R(d, 0x3d, v);
 GCHD_FE_W(d, 0x02, 0x39);
 GCHD_FE_R(d, 0x38, v);
 GCHD_FE_W(d, 0x07, 0xc8);
 GCHD_FE_W(d, 0x17, 0x0c);
 GCHD_FE_W(d, 0x19, 0x33);
 GCHD_FE_W(d, 0x1a, 0x33);
 GCHD_FE_W(d, 0x1b, 0x30);
 GCHD_FE_W(d, 0x20, 0xcc);
 GCHD_FE_R(d, 0x1e, v);
 GCHD_FE_W(d, 0x21, 0xcc);
 GCHD_FE_W(d, 0x22, 0xea);
 GCHD_FE_W(d, 0x27, 0xcc);
 GCHD_FE_R(d, 0x11, v);
 GCHD_FE_W(d, 0x2e, 0x6d);


 /* Four back-end reads, then the fixed 0x4c tail and the HD-New-only
  * 0x20 block. */
 GCHD_BE_R(d, 0xfa, v);
 GCHD_BE_R(d, 0xf9, v);
 GCHD_BE_R(d, 0xf8, v);
 GCHD_BE_R(d, 0xfe, v);

 GCHD_BE_W(d, 0x05, 0x88);
 GCHD_BE_W(d, 0x04, 0xb5);
 GCHD_BE_W(d, 0x04, 0x95);
 GCHD_BE_W(d, 0x61, 0xb8);
 GCHD_BE_W(d, 0x09, 0x3a);
 GCHD_BE_W(d, 0x0a, 0x70);
 GCHD_BE_W(d, 0x0b, 0xbf);
 GCHD_BE_W(d, 0xc9, 0x88);
 GCHD_BE_W(d, 0xca, 0x88);
 GCHD_BE_W(d, 0xcb, 0x88);
 GCHD_BE_W(d, 0xcc, 0x88);
 GCHD_BE_W(d, 0xcd, 0x88);
 GCHD_BE_W(d, 0xce, 0x88);
 GCHD_BE_W(d, 0xcf, 0x88);
 GCHD_BE_W(d, 0xd0, 0x88);

 if (d->family == GCHD_FAMILY_HDNEW) {
  GCHD_BRIDGE_W(d, 0x21, 0x01, 0x72); GCHD_BRIDGE_R(d, &v, 1);
  GCHD_BRIDGE_W(d, 0x20, 0x02, 0x63);
  GCHD_BRIDGE_W(d, 0x20, 0x03, 0x63);
  GCHD_BRIDGE_W(d, 0x20, 0x04, 0x77);
  GCHD_BRIDGE_W(d, 0x20, 0x05, 0x73);
  GCHD_BRIDGE_W(d, 0x20, 0x06, 0x73);
  GCHD_BRIDGE_W(d, 0x20, 0x07, 0x33);
  GCHD_BRIDGE_W(d, 0x20, 0x08, 0x31);
  GCHD_BRIDGE_W(d, 0x20, 0x09, 0x33);
  GCHD_BRIDGE_W(d, 0x20, 0x0a, 0x57);
  GCHD_BRIDGE_W(d, 0x20, 0x0b, 0x7b);
  GCHD_BRIDGE_W(d, 0x20, 0x0c, 0xf7);
  GCHD_BRIDGE_W(d, 0x20, 0x0d, 0xf7);
  GCHD_BRIDGE_W(d, 0x20, 0x0e, 0x73);
  GCHD_BRIDGE_W(d, 0x20, 0x0f, 0x73);
 }
 GCHD_BRIDGE_W(d, 0xaa, 0x8f, 0x3b);


 return 0;
}

static int gchd_post_encoder_sweep(struct gchd *d)
{
 static const u8 addr[][2] = {
  {0x03,0x76},{0x3b,0x76},{0x73,0x76},{0xab,0x76},{0xe3,0x76},
  {0x1b,0x77},{0x53,0x77},{0x8b,0x77},{0xc3,0x77},{0xfb,0x77},
  {0x33,0x74},{0x6b,0x74},{0xa3,0x74},{0xdb,0x74},{0x13,0x75},
  {0x4b,0x75},{0x83,0x75},{0xbb,0x75},{0xf3,0x75},{0x2b,0x72},
  {0x63,0x72},{0x9b,0x72},{0xd3,0x72},{0x0b,0x73},{0x43,0x73},
  {0x7b,0x73},{0xb3,0x73},{0xeb,0x73},{0x23,0x70},{0x5b,0x70},
  {0x93,0x70},{0xcb,0x70},{0x03,0x71},{0x3b,0x71},{0x73,0x71},
  {0xab,0x71},{0xe3,0x71},{0x1b,0x7e},{0x53,0x7e},{0x8b,0x7e},
  {0xc3,0x7e},{0xfb,0x7e},{0x33,0x7f},{0x6b,0x7f},{0xa3,0x7f},
  {0xdb,0x7f},{0x13,0x7c},{0x4b,0x7c},{0x83,0x7c},{0xbb,0x7c},
  {0xf3,0x7c},{0x2b,0x7d},{0x63,0x7d},{0x9b,0x7d},{0xd3,0x7d},
  {0x0b,0x7a},{0x43,0x7a},{0x7b,0x7a},{0xb3,0x7a},{0xeb,0x7a},
  {0x23,0x7b},{0x5b,0x7b},{0x93,0x7b},{0xcb,0x7b},{0x03,0x78},
  {0x3b,0x78},{0x73,0x78},{0xab,0x78},{0xe3,0x78},{0x1b,0x79},
  {0x53,0x79},{0x8b,0x79},{0xc3,0x79},
 };
 u8 cmd[6] = {0xab,0x92,0x3e,0xb4,0,0};
 u8 reply[56];
 int r, i;

 for (i = 0; i < ARRAY_SIZE(addr); ++i) {
  cmd[4] = addr[i][0];
  cmd[5] = addr[i][1];
  r = gchd_mail_write(d, GCHD_PORT_BRIDGE, cmd, sizeof(cmd));
  if (r)
   return r;
  r = gchd_mail_read(d, GCHD_PORT_BRIDGE, reply, sizeof(reply));
  if (r)
   return r;
 }

 cmd[0] = 0xab;
 cmd[1] = 0xa2;
 cmd[2] = 0x3e;
 cmd[3] = 0xb4;
 cmd[4] = 0xfb;
 cmd[5] = 0x79;
 r = gchd_mail_write(d, GCHD_PORT_BRIDGE, cmd, sizeof(cmd));
 if (r)
  return r;

 GCHD_BRIDGE_R(d, reply, 8);

 return gchd_mail_write(d, GCHD_PORT_BRIDGE, (u8[]){0xaa,0x8d,0x35}, 3);
}

static int gchd_post_encoder_state(struct gchd *d)
{
 u8 reply[3];
 u8 magic[5] = {GCHD_BRIDGE_PROBE_0,GCHD_BRIDGE_PROBE_1,GCHD_BRIDGE_PROBE_2,GCHD_BRIDGE_PROBE_3,GCHD_BRIDGE_PROBE_ENCODER};
 int r, i;
 for (i = 0; i < 5; ++i) {
  r = gchd_mail_write(d, GCHD_PORT_BRIDGE, magic, sizeof(magic));
  if (r)
   return r;
  r = gchd_mail_read(d, GCHD_PORT_BRIDGE, reply, sizeof(reply));
  if (r)
   return r;
  r = gchd_do_enable(d, GCHD_EB_ANALOG_INPUT, GCHD_EB_ANALOG_INPUT);
  if (r)
   return r;
  /* byte-wise form of (reply & GCHD_ENC_READY_MASK) == GCHD_ENC_READY */
  if ((reply[0] & 0xf8) == 0x78 &&
      (reply[1] & 0xf0) == 0xe0 &&
      (reply[2] & 0xf0) == 0x40)
   break;
 }
 if (i == 5)
  return -ETIMEDOUT;
 return 0;
}

static int gchd_input_finalize(struct gchd *d)
{
 u8 reply[3];
 int r;

 /*
  * Final source-routing stage. The connector-specific setup above
  * establishes the input path; these writes complete the routing.
  */
 r = gchd_scmd(d, GCHD_SCMD_INIT, GCHD_SCMD_INIT_NO_RELOAD, 0);
 if (r)
  return r;
 /* HDMI: the receiver is set up again after this INIT, as before the
  * set-up before the detection (gchd_prepare_hdmi_detection()). */
 d->hdmi_rx_ready = false;

 if (d->input < 2) {
  GCHD_DEC_W(d, 0x06, 0x86);
 } else {
  GCHD_DEC_R(d, 0xfd, reply[0]);
 }

 /* Source-routing enable bits, in this order. */
 /*
  * Analog routing is already enabled by general input setup, before source
  * detection. HDMI and Component retain this configure-stage routing.
  */
 if (d->input < 2) {
  r = gchd_do_enable(d, GCHD_EB_COMPOSITE_MUX, 0);
  if (r)
   return r;
  r = gchd_do_enable(d, GCHD_EB_ANALOG_INPUT, d->input != 0 ? GCHD_EB_ANALOG_INPUT : 0);
  if (r)
   return r;
  r = gchd_do_enable(d, GCHD_EB_ANALOG_MUX, d->input != 0 ? GCHD_EB_ANALOG_MUX : 0);
  if (r)
   return r;
 }

 GCHD_DEC_R(d, 0xf8, reply[0]);

 if (d->input < 2) {
  GCHD_DEC_W(d, 0x03, 0x2f);
 }

 r = gchd_fe_read(d, 0x3f, reply);
 if (r)
  return r;

 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 if (d->input < 2) {
  GCHD_FE_W(d, 0xb3, 0xcc);
 }
 r = gchd_fe_read(d, 0x3f, reply);
 if (r)
  return r;

 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 if (d->input < 2) {
  GCHD_FE_W(d, 0x27, 0xcc);
 }

 if (d->input >= 2) {
  r = gchd_fe_read(d, 0x3f, reply);
  if (r)
   return r;
  GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
  r = gchd_fe_read(d, 0x6e, reply);
  if (r)
   return r;
 }

 return 0;
}

/*
 * One measurement batch for retries after connector preparation. This path
 * never repeats the long encoder-start sequence or timing-dependent setup.
 */

/*
 * Status poll of the back end while waiting for an analog source: the back
 * end is retriggered when GCHD_BE_STATUS_FLAG is set (composite and S-video).
 */
int gchd_be_poll_status(struct gchd *d, u8 *status)
{
 u8 v;

 GCHD_BE_R(d, GCHD_BE_REG_STATUS, v);
 if (status)
  *status = v;
 if (d->input < 2 || !(v & GCHD_BE_STATUS_FLAG))
  return 0;
 gchd_dbg_ratelimited(&d->intf->dev,
                      "back-end status 0x%02x while polling; retrigger\n", v);
 return gchd_be_retrigger(d);
}

/*
 * HDMI and component: the route from the HD front end (the analog
 * decoder's output off, the front end's outputs on, no composite
 * multiplexer), at every change to these inputs, before their own
 * setup. The enable bits are those of
 * gchd_input_finalize().
 */
static int gchd_route_hd(struct gchd *d)
{
 u8 v;
 int r;

 GCHD_DEC_W(d, 0x06, 0x86);
 GCHD_DEC_R(d, 0xf8, v);
 GCHD_DEC_W(d, 0x03, 0x2f);
 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 GCHD_FE_W(d, 0xb3, 0xcc);
 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce);
 GCHD_FE_W(d, 0x27, 0xcc);
 r = gchd_do_enable(d, GCHD_EB_COMPOSITE_MUX, 0);
 if (r)
  return r;
 r = gchd_do_enable(d, GCHD_EB_ANALOG_INPUT, d->input != 0 ? GCHD_EB_ANALOG_INPUT : 0);
 if (r)
  return r;
 return gchd_do_enable(d, GCHD_EB_ANALOG_MUX, d->input != 0 ? GCHD_EB_ANALOG_MUX : 0);
}

/* HDMI and component: the front-end setup both start with. */
int gchd_fe_hd_common(struct gchd *d)
{
 u8 v;

 GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc); GCHD_FE_R(d, 0x94, v); GCHD_FE_W(d, 0xab, 0x4c); GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce); GCHD_FE_W(d, 0x1b, 0x33); GCHD_FE_R(d, 0x3f, v); GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc); GCHD_FE_R(d, 0x88, v);
 GCHD_FE_W(d, 0xb7, 0xce); GCHD_FE_W(d, 0xb8, 0xdc); GCHD_FE_W(d, 0xb8, 0xcc); GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xce); GCHD_FE_W(d, 0x07, 0x38); GCHD_FE_W(d, 0x07, 0xc8); GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 return 0;
}

/*
 * General input setup runs after INPUT_SELECTION and before SOURCE_DETECTION.
 * Analog connectors need their decoder/front-end route established before the
 * FA/F5 idle polling loop; HDMI and component need the HD route, the
 * common front-end setup and their selection (receiver setup, input
 * selector) before the front end measures anything. Without them, after
 * another input the measurements are the previous input's or nothing.
 */
int gchd_prepare_input_detection(struct gchd *d)
{
 if (d->input_detect_prepared)
  return 0;
 int r;

 if (d->input >= 2)
  return gchd_prepare_analog_detection(d);
 r = gchd_route_hd(d);
 if (r)
  return r;
 if (d->input == 1)
  return gchd_prepare_component_detection(d);
 return gchd_prepare_hdmi_detection(d);
}


static int gchd_probe_source(struct gchd *d)
{
 u32 sum6665 = 0, sum6463 = 0, count6665 = 0, count6463 = 0;
 u32 value6665, value6463;
 int r;

 if (d->input == 0) {
  u8 lock;

  /*
   * The receiver's lock first (bank CC 0x9C:6A: B1 until locked, then
   * CD/CE): the timing
   * registers keep the last HDMI source's values while unlocked (after
   * composite or S-video, which do not change them).
   */
  GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
  GCHD_FE_R(d, 0x6a, lock);
  if ((lock & 0xf0) != 0xc0) {
   gchd_dbg_ratelimited(&d->intf->dev,
                        "gchd-diag detect HDMI: receiver not locked (6A=%02x)\n",
                        lock);
   return -ENOLINK;
  }
  r = gchd_hdmi_read_signal(d, &sum6463, &count6463,
                            &sum6665, &count6665, &d->rgb_input);
  if (r) return r;
  value6665 = sum6665 / count6665;
  value6463 = sum6463 / count6463;
  gchd_dbg(&d->intf->dev,
           "gchd-diag detect HDMI: samples6665=%u avg6665=0x%04x samples6463=%u avg6463=0x%04x rgb=%u\n",
           count6665, value6665, count6463, value6463, d->rgb_input);
  if (!gchd_hdmi_mode(d, value6463, value6665))
   return -ENOLINK;
 } else if (d->input == 1) {
  u8 hi, lo, s2b, s2a;
  u32 value6867;
  /*
   * The signal flags first: the
   * timing measurement keeps the last mode's value with the cable out.
   */
  GCHD_FE_R(d, 0x2b, s2b);
  GCHD_FE_R(d, 0x2a, s2a);
  GCHD_FE_R(d, 0x66, hi);
  sum6665=(u32)hi<<8;
  GCHD_FE_R(d, 0x65, lo);
  sum6665|=lo;
  GCHD_FE_R(d, 0x68, hi);
  value6867=(u32)hi<<8;
  GCHD_FE_R(d, 0x67, lo);
  value6867|=lo;
  gchd_dbg(&d->intf->dev,
           "gchd-diag detect component: 2B=%02x 2A=%02x raw6665=0x%04x raw6867=0x%04x\n",
           s2b, s2a, (u16)sum6665, (u16)value6867);
  if (s2b != 0xf8 || s2a != 0xfa || !gchd_component_rate_valid(sum6665) ||
      !gchd_component_timing_valid(value6867))
   return -ENOLINK;
  if (abs((int)value6867-0xbbf4)<10) {
   d->input_width=1920; d->input_height=1080; d->input_interlaced=false; d->input_fps_num=30;
  } else if (abs((int)value6867-0xa03d)<10) {
   d->input_width=1920; d->input_height=1080; d->input_interlaced=true; d->input_fps_num=60;
  } else if (abs((int)value6867-0xbf59)<10) {
   d->input_width=1280; d->input_height=720; d->input_interlaced=false; d->input_fps_num=60;
  } else if (abs((int)value6867-0xa6b7)<10) {
   d->input_width=720; d->input_height=576; d->input_interlaced=false; d->input_fps_num=50;
  } else if (abs((int)value6867-0x9ab9)<10) {
   d->input_width=720; d->input_height=576; d->input_interlaced=true; d->input_fps_num=50;
  } else if (abs((int)value6867-0xa150)<10) {
   d->input_width=720; d->input_height=480; d->input_interlaced=false; d->input_fps_num=60;
  } else {
   d->input_width=720; d->input_height=480; d->input_interlaced=true; d->input_fps_num=60;
  }
  d->input_fps_den=1;
  d->seen[d->input == 1].width = d->input_width;
  d->seen[d->input == 1].height = d->input_height;
  d->seen[d->input == 1].fps = d->input_fps_num;
  d->seen[d->input == 1].interlaced = d->input_interlaced;
 } else {
  u8 v, std, be_status = 0;

  /*
   * After pre-detection tuning and the 0x94 prime, FA reports the analog
   * family in its low nibble (6=NTSC, 7=PAL). Waiting for literal CA here
   * deadlocks the 240p path; CA/E7 polling follows family detection.
   */
  GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);
  r = gchd_be_poll_status(d, &be_status);
  if (r)
   return r;
  gchd_dbg(&d->intf->dev,
           "gchd-diag detect %s: pre-config raw_status=0x%02x mode=0x%x\n",
           d->input == 2 ? "composite" : "s-video", v, v & 0x0f);
  v &= 0x0f;
  if (v != 6 && v != 7) {
   u8 lock;

   d->pal60_since = 0;
   d->pal60_logged = false;

   /* Diagnostic only: decoder lock status while no family is reported. */
   GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, lock);
   gchd_dbg_ratelimited(&d->intf->dev,
                        "gchd-diag no analog family: 0x88:FA=0x%02x 0x88:CA=0x%02x 0x98:F5=0x%02x\n",
                        v, lock, be_status);
   return -ENOLINK;
  }

  /*
   * Family recognized: query decoder status/ready/height in sequence.
   */
  GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v);
  GCHD_DEC_R(d, 0xe7, std);
  GCHD_DEC_R(d, 0xf1, v);

  /* The 0x94 prime already ran before SOURCE_DETECTION. */
  GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);
  gchd_dbg(&d->intf->dev,
           "gchd-diag detect %s: raw_status=0x%02x masked_mode=0x%01x\n",
           d->input == 2 ? "composite" : "s-video", v, v & 0x0f);
  v &= 0x0f;
  if (v == 6) {
   u8 mode;

   d->input_width=720; d->input_height=480;
   d->input_interlaced=true; d->input_fps_num=60;
   /* 0xCA is the decoder's authoritative 240p/480i lock indicator. */
   GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, mode);
   if (mode != GCHD_DEC_LOCK_480I && mode != GCHD_DEC_LOCK_240P) {
    /* Transitional value: detect again until the decoder has locked. */
    gchd_dbg(&d->intf->dev,
             "analog format status 0x%02x not locked yet\n", mode);
    return -ENOLINK;
   }
   if (!d->pal60_since)
    d->pal60_since = jiffies | 1;
   if (gchd_analog_pal60_hold(d, std, d->pal60_since, &d->pal60_logged))
    return -ENOLINK;
   gchd_analog_note_std(d, 6);
   d->input_interlaced = mode != GCHD_DEC_LOCK_240P;
   gchd_dbg(&d->intf->dev,
            "analog format initial status=0x%02x; configuring %s\n",
            mode, d->input_interlaced ? "480i" : "240p");
  } else if (v == 7) {
   u8 mode;

   d->pal60_since = 0;
   d->pal60_logged = false;
   d->input_width=720; d->input_height=576;
   d->input_interlaced=true; d->input_fps_num=50;
   GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, mode);
   if (mode != GCHD_DEC_LOCK_480I && mode != GCHD_DEC_LOCK_240P) {
    gchd_dbg(&d->intf->dev,
             "analog format status 0x%02x not locked yet\n", mode);
    return -ENOLINK;
   }
   d->input_interlaced = mode != GCHD_DEC_LOCK_240P;
   gchd_analog_note_std(d, 7);
   gchd_dbg(&d->intf->dev,
            "analog format initial status=0x%02x; configuring %s\n",
            mode, d->input_interlaced ? "576i" : "288p");
  } else return -ENOLINK;
  d->input_fps_den=1;
 }
 WRITE_ONCE(d->signal_present,true);
 gchd_dbg(&d->intf->dev,
          "gchd-diag detected input=%u mode=%ux%u fps=%u/%u interlaced=%u signal_present=%u\n",
          d->input, d->input_width, d->input_height, d->input_fps_num,
          d->input_fps_den, d->input_interlaced, d->signal_present);
 return 0;
}

/*
 * Probe the selected input's source. The input's status (signal_present)
 * changes only with the result: a program reading it meanwhile gets the
 * last one.
 */
int gchd_probe_video_source(struct gchd *d)
{
 int r = gchd_probe_source(d);

 if (r)
  WRITE_ONCE(d->signal_present, false);
 return r;
}

/*
 * Encoder programming common to all inputs, ending with SCMD INIT (mode
 * 0xa0) and a state readback; START follows separately.
 */
int gchd_encoder_program(struct gchd *d)
{
 int r;

 /* Encoder programming issued before every capture start. */
 r = gchd_transcoder_start_block(d);
 if (r) {
  gchd_dbg(&d->intf->dev, "capture setup: encoder programming failed: %d\n", r);
  return r;
 }
 gchd_dbg(&d->intf->dev, "capture setup: encoder programming completed\n");

 /*
  * Every input finishes with: encoder programming,
  * SCMD INIT (mode 0xa0), state readback, then SCMD STATE_CHANGE (START).
  * The second INIT is issued here
  * (after the final transcoder programming); the earlier INIT in
  * gchd_input_finalize() is a separate stage before connector configuration.
  * Mode 0xa0 suppresses the INIT interrupt/readback handshake.
  */
 r = gchd_scmd(d, GCHD_SCMD_INIT, GCHD_SCMD_INIT_NO_RELOAD, 0);
 if (r) {
  gchd_dbg(&d->intf->dev, "capture setup: final SCMD_INIT failed: %d\n", r);
  return r;
 }

 /* Read the encoder state after the mode 0xa0 INIT. */
 {
  u16 state;

  r = gchd_raw_read16(d, GCHD_BANK_SYS, GCHD_REG_SCMD_STATE, &state);
  if (r) {
   gchd_dbg(&d->intf->dev,
           "capture setup: state readback after final SCMD_INIT failed: %d\n", r);
   return r;
  }
  gchd_dbg(&d->intf->dev,
           "capture setup: state after final SCMD_INIT=0x%04x\n", state);
 }
 return 0;
}

static int gchd_input_configure_mode(struct gchd *d)
{
 int r;

 if (d->input_configured)
  return 0;

 /*
  * A capture starts with the standard output; a scaled output is switched
  * to from the running capture by the mode worker.
  */
 d->out_active = GCHD_OUT_STANDARD;
 gchd_dbg(&d->intf->dev,
          "capture setup: input=%u mode=%ux%u fps=%u/%u interlaced=%u\n",
          d->input, d->input_width, d->input_height, d->input_fps_num,
          d->input_fps_den, d->input_interlaced);

 if (!d->encoder_started) {
  r = gchd_encoder_start(d);
  if (r) {
   gchd_dbg(&d->intf->dev, "capture setup: encoder start failed: %d\n", r);
   return r;
  }
  d->encoder_started = true;
  gchd_dbg(&d->intf->dev, "capture setup: encoder start completed\n");
 }

 /*
  * Connector routing is input-selection state, not encoder-firmware
  * initialization. Reapply it on every connector change; otherwise later
  * Composite/S-video selections skip selector 0x51 and retain the old route.
  */
 if (!d->input_routed) {
  r = gchd_input_finalize(d);
  if (r) {
   gchd_dbg(&d->intf->dev,
           "capture setup: connector routing failed: %d\n", r);
   return r;
  }
  d->input_routed = true;
 }

 if (d->input == 0)
  r = gchd_configure_hdmi(d);
 else if (d->input >= 2)
  r = gchd_configure_composite(d);
 else
  r = gchd_configure_component(d);
 if (r) {
  if (r == -ENOLINK) {
   /* Keep the prepared receiver stopped; the worker now polls timing only. */
   d->input_prepared = true;
   return r;
  }
  /*
   * Connector setup failed after the encoder firmware was already running.
   * Return to the stopped state, but do not tear down the encoder: input changes reuse the
   * initialized encoder and retry only the connector-specific configuration.
   */
  gchd_return_to_stop(d);
  d->input_prepared = false;
  gchd_dbg(&d->intf->dev, "capture setup: input configuration failed: %d\n", r);
  return r;
 }
 gchd_dbg(&d->intf->dev, "capture setup: input configuration completed\n");

 /* HDMI/component: the output size the detected source allows, from the start. */
 if (gchd_hd(d)) {
  d->out_active = gchd_out_target(d);
  d->enc_dirty = false;
 }
 /* The bitrate settings of the output mode of the detected source. */
 gchd_bitrate_range(d);
 r = gchd_encoder_program(d);
 if (r)
  return r;

 /* A successfully configured input stays configured while hardware is idle. */
 d->input_prepared = false;
 d->input_configured = true;
 return 0;
}

/*
 * Mode change while capturing, second part (encoder in STOP): load the
 * back-end table for the new mode and program the encoder. START follows.
 */
int gchd_analog_mode_reconfigure(struct gchd *d)
{
 int r;

 r = gchd_analog_backend_table(d, d->input_height == 576);
 if (r) {
  gchd_dbg(&d->intf->dev, "mode change: back-end setup failed: %d\n", r);
  return r;
 }
 r = gchd_encoder_program(d);
 if (r)
  return r;
 d->input_prepared = false;
 d->input_configured = true;
 return 0;
}

/*
 * Output size change or new encoder settings while capturing (encoder in
 * STOP), composite/S-video and component: program the encoder for the
 * output size in effect; no decoder, front-end or back-end writes. START
 * follows.
 */
int gchd_analog_output_reconfigure(struct gchd *d)
{
 int r;

 d->out_active = gchd_out_target(d);
 d->enc_dirty = false;
 r = gchd_encoder_program(d);
 if (r)
  return r;
 d->input_prepared = false;
 d->input_configured = true;
 return 0;
}

int gchd_input_configure(struct gchd *d)
{
 return gchd_input_configure_mode(d);
}

int gchd_input_configure_idle(struct gchd *d)
{
 return gchd_input_configure_mode(d);
}

/*
 * Analog sources can change between 480i and 240p while the input is being
 * configured. START does not complete while the back end is set up for the
 * other mode; returns -EAGAIN so that the caller configures again.
 */
/* Low nibble of 0x88:FA: 6 = 60 Hz, 7 = 50 Hz family; other values: none. */
int gchd_input_read_family(struct gchd *d, u8 *family)
{
 u8 v;

 GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v);
 *family = v & 0x0f;
 return 0;
}

/* Log the analog decoder status registers. */
static int gchd_input_read_status(struct gchd *d, u8 *v)
{
 GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, v[0]);
 GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v[1]);
 GCHD_DEC_R(d, 0xe7, v[2]);
 GCHD_DEC_R(d, 0xf1, v[3]);
 return 0;
}

void gchd_input_log_status(struct gchd *d, const char *why)
{
 u8 v[4];

 if (gchd_input_read_status(d, v))
  return;
 gchd_dbg(&d->intf->dev, "%s: 0x88:FA=%02x CA=%02x E7=%02x F1=%02x\n",
          why, v[0], v[1], v[2], v[3]);
}

/* 0x88:CA (lock) and 0x88:E7 (standard). */
int gchd_input_read_lock(struct gchd *d, u8 *lock, u8 *std)
{
 GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, *lock);
 GCHD_DEC_R(d, 0xe7, *std);
 return 0;
}

int gchd_input_check_mode(struct gchd *d)
{
 bool interlaced;
 u8 family;

 if (d->input < 2 || (d->input_height != 480 && d->input_height != 576))
  return 0;
 GCHD_DEC_R(d, GCHD_DEC_REG_FAMILY, family);
 family &= 0x0f;
 if ((family == 6 && d->input_height == 576) ||
     (family == 7 && d->input_height == 480)) {
  gchd_dbg(&d->intf->dev, "source changed to %s during setup; configuring again\n",
           family == 7 ? "50 Hz" : "60 Hz");
  return -EAGAIN;
 }
 if (gchd_input_read_analog_mode(d, &interlaced) ||
     interlaced == d->input_interlaced)
  return 0;
 gchd_dbg(&d->intf->dev,
          "source changed to %s during setup; configuring again\n",
          d->input_height == 576 ? (interlaced ? "576i" : "288p") :
          (interlaced ? "480i" : "240p"));
 return -EAGAIN;
}

int gchd_input_start(struct gchd *d)
{
 int r;

 if (!d->input_configured)
  return -EINVAL;

 /*
  * The timing-detection pass in input configuration is authoritative for
  * now. Do not put the device into START when it only has fallback mode
  * dimensions and no recognized signal. The open-driven detector retries
  * until a valid source is found, then starts capture automatically.
  */
 if (!d->signal_present) {
  gchd_dbg(&d->intf->dev,
           "gchd-diag refusing START: no signal; input=%u mode=%ux%u interlaced=%u\n",
           d->input, d->input_width, d->input_height, d->input_interlaced);
  return -ENOLINK;
 }

 gchd_dbg(&d->intf->dev,
          "gchd-diag issuing START: input=%u mode=%ux%u fps=%u/%u interlaced=%u\n",
          d->input, d->input_width, d->input_height, d->input_fps_num,
          d->input_fps_den, d->input_interlaced);
 r = gchd_state_cmd(d, GCHD_SCMD_STATE_CHANGE, 0, GCHD_STATE_START, GCHD_STATE_START);
 if (r) {
  gchd_dbg(&d->intf->dev, "capture start transition failed: %d\n", r);
  return r;
 }
 d->std_hold_until = jiffies + msecs_to_jiffies(1000);
 WRITE_ONCE(d->start_jiffies, jiffies);
 gchd_dbg(&d->intf->dev, "gchd-diag START transition completed\n");
 return 0;
}

void gchd_input_stop(struct gchd *d)
{
 if (d->input_configured || d->encoder_started)
  gchd_do_enable(d, GCHD_EB_ENCODER_TRIGGER | GCHD_EB_ENCODER_ENABLE, 0);
 d->input_configured = false;
 d->encoder_started = false;
 d->input_prepared = false;
 d->signal_present = false;
}

MODULE_DESCRIPTION("Elgato Game Capture HD input configuration");
MODULE_LICENSE("GPL");
