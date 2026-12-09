// SPDX-License-Identifier: GPL-2.0
/* Picture settings and audio gain: color conversion, decoder picture, analog audio. */
#include "gchd_input.h"

/*
 * Color conversion of the front end (0x9C:92-AA): a header byte, a 3 x 3
 * matrix of 15-bit two's complement coefficients (4096 = 1.0; word
 * in * 3 + out, outputs Cr, Y, Cb) and three offsets (x 64: Cr, Y, Cb),
 * 16-bit big-endian. YCbCr sources get the identity; RGB sources (HDMI) the
 * BT.601 (standard definition) or BT.709 conversion, "Expanded" range
 * scaled by 255/219.
 */

static const struct gchd_csc gchd_csc_ycbcr = {
 0x66, { 4096, 0, 0, 0, 4096, 0, 0, 0, 4096 } };
const struct gchd_csc gchd_csc_rgb[2][2] = {
 { /* BT.601: standard, expanded */
  { 0x40, { 1798, 1053, -606, -1507, 2064, -1192, -291, 401, 1798 } },
  { 0x55, { 2093, 1225, -705, -1753, 2404, -1389, -340, 467, 2093 } } },
 { /* BT.709 */
  { 0x40, { 1798, 750, -414, -1634, 2515, -1384, -164, 254, 1798 } },
  { 0x55, { 2093, 872, -479, -1900, 2928, -1613, -192, 294, 2093 } } },
};

/* Write a conversion table; Y_OFFSET is the luma offset word. */
int gchd_csc_put(struct gchd *d, const struct gchd_csc *c, u16 y_offset)
{
 u8 b[25];
 u16 off[3] = { 0x2000, y_offset, 0x2000 };
 unsigned int i;

 b[0] = c->header;
 for (i = 0; i < 9; ++i) {
  b[1 + 2 * i] = ((u16)c->m[i] & 0x7fff) >> 8;
  b[2 + 2 * i] = (u16)c->m[i] & 0xff;
 }
 for (i = 0; i < 3; ++i) {
  b[19 + 2 * i] = off[i] >> 8;
  b[20 + 2 * i] = off[i] & 0xff;
 }
 for (i = 0; i < ARRAY_SIZE(b); ++i)
  GCHD_FE_W(d, 0x92 + i, b[i] ^ GCHD_FE_XOR);
 return 0;
}

/* The conversion of the selected input and source in use. */
static const struct gchd_csc *gchd_csc_of(const struct gchd *d)
{
 if (d->input != 0 || !d->rgb_input)
  return &gchd_csc_ycbcr;
 return &gchd_csc_rgb[d->input_height > 576][d->hdmi_range != 0];
}

/* sin(n / 2 degrees) x 4096, n = 0 ... 180. */
static const u16 gchd_sin_half[181] = {
 0, 36, 71, 107, 143, 179, 214, 250, 286, 321, 357, 393,
 428, 464, 499, 535, 570, 605, 641, 676, 711, 746, 782, 817,
 852, 887, 921, 956, 991, 1026, 1060, 1095, 1129, 1163, 1198, 1232,
 1266, 1300, 1334, 1367, 1401, 1434, 1468, 1501, 1534, 1567, 1600, 1633,
 1666, 1699, 1731, 1763, 1796, 1828, 1860, 1891, 1923, 1954, 1986, 2017,
 2048, 2079, 2110, 2140, 2171, 2201, 2231, 2261, 2290, 2320, 2349, 2379,
 2408, 2436, 2465, 2493, 2522, 2550, 2578, 2605, 2633, 2660, 2687, 2714,
 2741, 2767, 2793, 2820, 2845, 2871, 2896, 2921, 2946, 2971, 2996, 3020,
 3044, 3068, 3091, 3115, 3138, 3161, 3183, 3206, 3228, 3250, 3271, 3293,
 3314, 3335, 3355, 3376, 3396, 3416, 3435, 3455, 3474, 3492, 3511, 3529,
 3547, 3565, 3582, 3600, 3617, 3633, 3650, 3666, 3681, 3697, 3712, 3727,
 3742, 3756, 3770, 3784, 3798, 3811, 3824, 3837, 3849, 3861, 3873, 3884,
 3896, 3906, 3917, 3927, 3937, 3947, 3956, 3966, 3974, 3983, 3991, 3999,
 4006, 4014, 4021, 4027, 4034, 4040, 4046, 4051, 4056, 4061, 4065, 4070,
 4074, 4077, 4080, 4083, 4086, 4088, 4090, 4092, 4094, 4095, 4095, 4096,
 4096,
};

/* Picture setting -100 ... +100 as 0 ... 255 (128 neutral). */
static int gchd_pic_v(int setting)
{
 return ((setting + 100) * 255 + 100) / 200;
}

/*
 * The conversion of the source with the picture settings: contrast scales
 * Y (v x 32), saturation Cr and Cb (v x 32), hue rotates Cr/Cb (0.5 degree
 * steps, +/-61.5 degrees at +/-180), all applied after the source's
 * conversion; brightness moves the Y offset (16 + (v - 128) x 1.25).
 */
static void gchd_csc_picture(const struct gchd *d, struct gchd_csc *c,
                             u16 *y_offset)
{
 const struct gchd_csc *m = gchd_csc_of(d);
 s32 con = gchd_pic_v(d->contrast) * 32, sat = gchd_pic_v(d->saturation) * 32;
 int n = DIV_ROUND_CLOSEST(d->hue * 123, 180);
 s32 sn = (n < 0 ? -1 : 1) * gchd_sin_half[abs(n)];
 s32 cs = gchd_sin_half[180 - abs(n)];
 s32 a[9] = { 0 };
 int in, out, k;

 /* Adjustment in YCbCr (word in * 3 + out; channels Cr, Y, Cb). */
 a[0] = DIV_ROUND_CLOSEST(sat * cs, 4096);
 a[2] = -DIV_ROUND_CLOSEST(sat * sn, 4096);
 a[6] = DIV_ROUND_CLOSEST(sat * sn, 4096);
 a[8] = a[0];
 a[4] = con;
 c->header = m->header;
 for (in = 0; in < 3; ++in)
  for (out = 0; out < 3; ++out) {
   s32 sum = 0;

   for (k = 0; k < 3; ++k)
    sum += a[k * 3 + out] * m->m[in * 3 + k];
   c->m[in * 3 + out] = clamp_t(s32, DIV_ROUND_CLOSEST(sum, 4096),
                                -16384, 16383);
  }
 *y_offset = (((16 + (gchd_pic_v(d->brightness) - 128) * 5 / 4) & 0x1ff) << 6) | 1;
}

/* Conversion of the source in use, with the picture settings. */
int gchd_csc_apply(struct gchd *d)
{
 struct gchd_csc c;
 u16 y_offset;

 gchd_csc_picture(d, &c, &y_offset);
 return gchd_csc_put(d, &c, y_offset);
}

/*
 * Picture settings of the analog decoder (composite, S-video), device 0x88,
 * values sent XOR 0x88: 10 brightness (signed, neutral -25), 11 contrast
 * (98), 13 and 14 saturation (147), 15 hue (signed, 0); 12 stays D0. Each
 * moves 1.28 per step from neutral (contrast 0.64; hue 128 per 180
 * degrees), limited to the register range.
 */
int gchd_dec_picture(struct gchd *d)
{
 int b = clamp_t(int, -25 + DIV_ROUND_CLOSEST(d->brightness * 128, 100),
                 -128, 127);
 int c = clamp_t(int, 98 + DIV_ROUND_CLOSEST(d->contrast * 64, 100), 0, 255);
 int s = clamp_t(int, 147 + DIV_ROUND_CLOSEST(d->saturation * 128, 100),
                 0, 255);
 int h = clamp_t(int, DIV_ROUND_CLOSEST(d->hue * 128, 180), -128, 127);

 GCHD_DEC_W(d, 0x10, (u8)b ^ 0x88);
 GCHD_DEC_W(d, 0x11, (u8)c ^ 0x88);
 GCHD_DEC_W(d, 0x12, 0xd0);
 GCHD_DEC_W(d, 0x13, (u8)s ^ 0x88);
 GCHD_DEC_W(d, 0x14, (u8)s ^ 0x88);
 GCHD_DEC_W(d, 0x15, (u8)h ^ 0x88);
 return 0;
}

/*
 * Analog audio gain (-12 ... +12 dB, device 0x94): 0x41 = 37, or 57 for a
 * 20 dB boost above 0 dB; 0x4A/0x4B (left, right) attenuation code A7 + 2
 * per dB, sent XOR 0x08.
 */
int gchd_audio_put(struct gchd *d)
{
 int g = clamp_t(int, d->audio_gain, -12, 12);
 u8 code = 0xa7 + 2 * (g > 0 ? 20 - g : -g);

 GCHD_AUX_W(d, 0x41, g > 0 ? 0x57 : 0x37);
 GCHD_AUX_W(d, 0x4a, code ^ 0x08);
 GCHD_AUX_W(d, 0x4b, code ^ 0x08);
 return 0;
}

/* While capturing: the same, in bank CC. */
int gchd_csc_update(struct gchd *d)
{
 u8 v;

 GCHD_FE_R(d, 0x3f, v);
 GCHD_FE_W(d, GCHD_FE_REG_BANK, 0xcc);
 return gchd_csc_apply(d);
}

