/*
 * libFuzzer entry for the driver's transport-stream parser: appended to
 * stream.c before it is preprocessed (the same translation unit, so the static
 * gchd_ts()/gchd_ts_out() are called as the receive thread calls them).
 *
 * Input: byte 0 selects the output format (bit 0: MPEG-TS, else H.264) and
 * whether delivery waits for an SPS (bit 1); byte 1 the USB transfer size
 * (1 + 7 * byte); byte 2 how often a program takes a frame (every n-th
 * transfer, 0: never); the rest is the device's byte stream. Each input
 * starts from a fresh device state; the frame buffer is emptied at the end
 * (a leak is reported by LeakSanitizer).
 */
static struct gchd fz_d;
static struct usb_interface fz_intf;
static u8 *fz_pes, *fz_ts_out;

static void fz_take(struct gchd *d)
{
 struct gchd_frame *f = gchd_ring_pop(&d->ring);

 if (f) {
  kvfree(f->data);
  kfree(f);
 }
}

int LLVMFuzzerTestOneInput(const u8 *data, size_t size);
int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
 struct gchd *d = &fz_d;
 size_t n = 0, chunk, pos = 0;
 bool pes_active = false, cc_valid = false;
 u8 last_cc = 0;
 unsigned int take_every, transfers = 0;

 if (size < 3)
  return 0;
 if (!fz_pes) {
  fz_pes = kvmalloc(GCHD_MAX_FRAME, GFP_KERNEL);
  fz_ts_out = kvmalloc(GCHD_TS_BUF_SIZE, GFP_KERNEL);
 }
 memset(d, 0, sizeof(*d));
 d->intf = &fz_intf;
 d->ts_out = fz_ts_out;
 d->pixfmt = (data[0] & 1) ? V4L2_PIX_FMT_MPEG : V4L2_PIX_FMT_H264;
 d->wait_sps = !!(data[0] & 2);
 d->wait_pat = true;
 chunk = 1 + 7 * (size_t)data[1];
 take_every = data[2];
 data += 3;
 size -= 3;

 /* The receive thread's loop over one transfer at a time. */
 while (pos < size) {
  size_t end = pos + chunk < size ? pos + chunk : size;
  size_t p = pos;

  while (p < end) {
   size_t take;

   if (!d->ts_partial_len) {
    while (p < end && data[p] != GCHD_TS_SYNC)
     p++;
    if (p == end)
     break;
   }
   take = min_t(size_t, GCHD_TS_PACKET - d->ts_partial_len, end - p);
   memcpy(d->ts_partial + d->ts_partial_len, data + p, take);
   d->ts_partial_len += take;
   p += take;
   if (d->ts_partial_len == GCHD_TS_PACKET) {
    gchd_ts(d, d->ts_partial, fz_pes, &n, &pes_active, &cc_valid, &last_cc);
    if (READ_ONCE(d->pixfmt) == V4L2_PIX_FMT_MPEG)
     gchd_ts_out(d, d->ts_partial);
    d->ts_partial_len = 0;
   }
  }
  pos = end;
  if (take_every && ++transfers % take_every == 0)
   fz_take(d);
 }
 if (pes_active && n)
  gchd_queue_pes(d, fz_pes, n);
 gchd_ring_free(&d->ring);
 return 0;
}
