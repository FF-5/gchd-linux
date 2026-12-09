// SPDX-License-Identifier: GPL-2.0
/* Data path: bulk-IN receive thread, transport stream, ring of encoded frames. */
#include "gchd_core.h"

/*
 * Size of the receive transfers. The device always fills them (no short
 * transfers), so data waits in a transfer until it is full: 16 KiB is
 * 5 ms at 27 Mbit/s, 11 ms at 12 Mbit/s, 24 ms at 5.5 Mbit/s (64 KiB:
 * four times as long). Changeable for benchmarks; read at each capture
 * start.
 */
static unsigned int urb_kb = GCHD_RX_URB_KB;
module_param(urb_kb, uint, 0644);
MODULE_PARM_DESC(urb_kb, "Bulk-IN transfer size in KiB (4-64, default 16; smaller transfers deliver frames sooner)");

static unsigned long ring_bytes = GCHD_RING_BYTES;
module_param(ring_bytes, ulong, 0644);
MODULE_PARM_DESC(ring_bytes, "Maximum encoded video bytes retained in RAM");

int gchd_ring_push(struct gchd_ring *r, const u8 *data, size_t len, u64 ts90,
                   ktime_t t_first)
{
 unsigned long flags; u8 *copy; struct gchd_frame *f; unsigned int tail;
 if (!len || len > GCHD_MAX_FRAME) return -EMSGSIZE;
 copy = kvmemdup(data, len, GFP_KERNEL); if (!copy) return -ENOMEM;
 spin_lock_irqsave(&r->lock, flags);
 while (r->count && (r->count >= GCHD_RING_FRAMES || r->bytes + len > ring_bytes)) {
  tail=(r->head+GCHD_RING_FRAMES-r->count)%GCHD_RING_FRAMES;
  kvfree(r->frames[tail].data); r->bytes-=r->frames[tail].len; r->dropped++;
  r->frames[tail].data=NULL; r->frames[tail].len=0; r->count--;
 }
 f=&r->frames[r->head]; f->data=copy; f->len=len; f->ts90=ts90; f->sequence=++r->sequence;
 f->t_first=t_first; f->t_push=ktime_get();
 r->bytes+=len; r->head=(r->head+1)%GCHD_RING_FRAMES; r->count++;
 spin_unlock_irqrestore(&r->lock, flags); return 0;
}

struct gchd_frame *gchd_ring_pop(struct gchd_ring *r)
{
 unsigned long flags; struct gchd_frame *f=NULL; unsigned int tail;
 spin_lock_irqsave(&r->lock, flags);
 if (r->count) {
  tail=(r->head+GCHD_RING_FRAMES-r->count)%GCHD_RING_FRAMES;
  f=kmemdup(&r->frames[tail],sizeof(*f),GFP_ATOMIC);
  if (f) { r->frames[tail].data=NULL; r->bytes-=r->frames[tail].len;
   r->frames[tail].len=0; r->count--; }
 }
 spin_unlock_irqrestore(&r->lock, flags); return f;
}
void gchd_ring_free(struct gchd_ring *r)
{
 unsigned long flags; unsigned int i;
 spin_lock_irqsave(&r->lock,flags);
 for(i=0;i<GCHD_RING_FRAMES;i++){ kvfree(r->frames[i].data); r->frames[i].data=NULL; r->frames[i].len=0; }
 r->count=0; r->bytes=0; spin_unlock_irqrestore(&r->lock,flags);
}

/*
 * Decoding timestamp of a PES packet in 90 kHz units: DTS when present,
 * otherwise PTS; GCHD_TS_NONE if the header carries neither.
 */
static u64 gchd_pes_timestamp(const u8 *h, unsigned int header_len)
{
 unsigned int flags = h[7] >> 6;
 const u8 *t;

 if (flags == 3 && header_len >= 19)
  t = h + 14;
 else if (flags == 2 && header_len >= 14)
  t = h + 9;
 else
  return GCHD_TS_NONE;
 return ((u64)(t[0] & 0x0e) << 29) | ((u64)t[1] << 22) |
        ((u64)(t[2] & 0xfe) << 14) | ((u64)t[3] << 7) | (t[4] >> 1);
}

/*
 * Buffer timestamp: the stream's 90 kHz timestamp converted to nanoseconds
 * and anchored to the monotonic clock at the first delivered frame of a
 * stream. Frames without a timestamp get the delivery time.
 */
static u64 gchd_buffer_timestamp(struct gchd *d, u64 ts90)
{
 u64 delta;

 if (ts90 == GCHD_TS_NONE)
  return ktime_get_ns();
 if (!d->ts_base_valid) {
  d->ts_base_ns = ktime_get_ns();
  d->ts_base90 = ts90;
  d->ts_base_valid = true;
 }
 delta = (ts90 - d->ts_base90) & ((1ULL << 33) - 1);
 return d->ts_base_ns + div_u64(delta * 100000ULL, 9);
}

/* True if the H.264 byte stream contains a sequence parameter set. */
static bool gchd_has_sps(const u8 *p, size_t n)
{
 size_t i;

 for (i = 0; i + 3 < n; ++i)
  if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 && (p[i + 3] & 0x1f) == 7)
   return true;
 return false;
}

/*
 * Queue one video PES payload. After a stream (re)start, payloads are held
 * back until the first one carrying an SPS, so that consumers start at a
 * decodable picture.
 */
static int gchd_queue_pes(struct gchd *d, const u8 *pes, size_t n)
{
 if (READ_ONCE(d->pixfmt) == V4L2_PIX_FMT_MPEG)
  return 0;
 if (READ_ONCE(d->wait_sps)) {
  if (!gchd_has_sps(pes, n))
   return 0;
  WRITE_ONCE(d->wait_sps, false);
 }
 return gchd_ring_push(&d->ring, pes, n, d->pes_ts90, d->pes_t0);
}

/* The collected packets as one buffer into the ring. */
static void gchd_ts_flush(struct gchd *d)
{
 int r = gchd_ring_push(&d->ring, d->ts_out, d->ts_out_len, GCHD_TS_NONE,
                        d->ts_t0);

 if (r)
  gchd_dbg_ratelimited(&d->intf->dev, "dropping TS buffer: %d\n", r);
 d->ts_out_len = 0;
}

/*
 * Parse the video PID from the device's MPEG-TS stream.
 *
 * USB transfers do not preserve TS/PES boundaries. Keep the PES assembly
 * state across calls, but abandon the current PES after transport errors or
 * continuity-counter gaps and wait for the next payload-unit start. That
 * prevents corrupted bytes from being delivered as valid H.264 data.
 */
/*
 * Transport-stream delivery: whole packets except null packets, starting at
 * a PAT packet after each stream (re)start, collected into buffers that end
 * before each video frame's first packet (at most GCHD_TS_BUF_PACKETS
 * packets). Video and audio start with a complete PES packet.
 */
static void gchd_ts_out(struct gchd *d, const u8 *p)
{
 u16 pid;

 if (p[0] != GCHD_TS_SYNC)
  return;
 pid = ((p[1] & 0x1f) << 8) | p[2];
 if (pid == GCHD_TS_PID_NULL)
  return;
 if (READ_ONCE(d->wait_pat)) {
  if (pid != GCHD_TS_PID_PAT)
   return;
  WRITE_ONCE(d->wait_pat, false);
  d->ts_v_started = false;
  d->ts_a_started = false;
 }
 /* Drop the tail of a PES packet that started before the PAT. */
 if (pid == GCHD_TS_PID_VIDEO || pid == GCHD_TS_PID_AUDIO) {
  bool *started = pid == GCHD_TS_PID_VIDEO ? &d->ts_v_started :
                                             &d->ts_a_started;

  if (!*started) {
   if (!(p[1] & 0x40))
    return;
   *started = true;
  }
 }
 /*
  * A buffer ends before each video frame's first packet (the previous
  * frame is complete), else when full: a frame does not wait for the
  * buffer to fill.
  */
 if (pid == GCHD_TS_PID_VIDEO && (p[1] & 0x40) && d->ts_out_len)
  gchd_ts_flush(d);
 if (!d->ts_out_len)
  d->ts_t0 = d->rx_cur;
 memcpy(d->ts_out + d->ts_out_len, p, GCHD_TS_PACKET);
 d->ts_out_len += GCHD_TS_PACKET;
 if (d->ts_out_len >= GCHD_TS_BUF_SIZE)
  gchd_ts_flush(d);
}

static void gchd_ts(struct gchd *d, const u8 *p, u8 *pes, size_t *n,
                    bool *pes_active, bool *cc_valid, u8 *last_cc)
{
 u16 pid;
 unsigned int off = 4, afc;
 bool start, discontinuity = false, has_payload;
 u8 cc;

 if (p[0] != GCHD_TS_SYNC)
  return;

 pid = ((p[1] & 0x1f) << 8) | p[2];
 if (pid != GCHD_TS_PID_VIDEO)
  return;

 /* A transport error or scrambled video payload invalidates this PES. */
 if ((p[1] & 0x80) || (p[3] & 0xc0)) {
  *n = 0;
  *pes_active = false;
  *cc_valid = false;
  return;
 }

 afc = (p[3] >> 4) & 3;
 if (!afc)
  goto reset_pes;

 if (afc == 2 || afc == 3) {
  unsigned int adaptation_len = p[4];

  if (adaptation_len > 183 || 5 + adaptation_len > GCHD_TS_PACKET)
   goto reset_pes;
  if (adaptation_len)
   discontinuity = !!(p[5] & 0x80);
  off = 5 + adaptation_len;
 }

 has_payload = (afc == 1 || afc == 3) && off < GCHD_TS_PACKET;
 start = !!(p[1] & 0x40);
 cc = p[3] & 0x0f;

 if (discontinuity) {
  *n = 0;
  *pes_active = false;
  *cc_valid = false;
 }

 /* Continuity counters advance only for packets carrying payload. */
 if (has_payload) {
  if (*cc_valid && !discontinuity &&
      cc != ((*last_cc + 1) & 0x0f)) {
   d->rx_cc_gaps++;
   gchd_dbg_ratelimited(&d->intf->dev,
                        "video TS continuity gap: expected=%u got=%u; dropping partial PES\n",
                        (*last_cc + 1) & 0x0f, cc);
   *n = 0;
   *pes_active = false;
   /* Only a fresh PES start is safe to resume from after a gap. */
   if (!start) {
    *last_cc = cc;
    *cc_valid = true;
    return;
   }
  }
  *last_cc = cc;
  *cc_valid = true;
 }

 if (!has_payload)
  return;

 d->last_video_jiffies = jiffies;
 if (!READ_ONCE(d->signal_present)) {
  struct v4l2_event ev = { .type = V4L2_EVENT_SOURCE_CHANGE };

  ev.id = d->input;
  ev.u.src_change.changes = V4L2_EVENT_SRC_CH_RESOLUTION;
  v4l2_event_queue(&d->vdev, &ev);
  WRITE_ONCE(d->signal_present, true);
  gchd_dbg(&d->intf->dev,
           "signal present: input=%u; first video TS packet on PID 0x1011\n",
           READ_ONCE(d->input));
 }

 if (start) {
  if (*pes_active && *n) {
   int r = gchd_queue_pes(d, pes, *n);

   if (r)
    gchd_dbg_ratelimited(&d->intf->dev,
                         "dropping PES payload: bytes=%zu queue_error=%d\n",
                         *n, r);
   else
    dev_dbg(&d->intf->dev, "queued PES payload: bytes=%zu\n", *n);
  }
  *n = 0;
  *pes_active = false;

  /* A new PES must begin with a complete MPEG-2 PES header here. */
  if (GCHD_TS_PACKET - off < 9 ||
      p[off] != 0 || p[off + 1] != 0 || p[off + 2] != 1 ||
      (p[off + 6] & 0xc0) != 0x80)
   return;

  {
   unsigned int header_len = 9 + p[off + 8];

   if (header_len > GCHD_TS_PACKET - off)
    return;
   d->pes_ts90 = gchd_pes_timestamp(p + off, header_len);
   d->pes_t0 = d->rx_cur;
   off += header_len;
  }
  *pes_active = true;
 } else if (!*pes_active) {
  /* Ignore continuation payload until the next complete PES start. */
  return;
 }

 if (off < GCHD_TS_PACKET) {
  size_t remaining = GCHD_MAX_FRAME - *n;
  size_t payload = GCHD_TS_PACKET - off;

  if (payload > remaining) {
   gchd_dbg_ratelimited(&d->intf->dev,
                        "video PES exceeds %u bytes; dropping until next PES\n",
                        GCHD_MAX_FRAME);
   *n = 0;
   *pes_active = false;
   return;
  }
  memcpy(pes + *n, p + off, payload);
  *n += payload;
 }
 return;

reset_pes:
 *n = 0;
 *pes_active = false;
 *cc_valid = false;
}

static void gchd_signal_check(struct gchd *d)
{
 /* START and STOP can take longer than the signal-loss debounce. */
 if (READ_ONCE(d->start_pending) || READ_ONCE(d->stop_pending))
  return;
 /*
  * After START the first video can take longer than the debounce (0.6 s
  * with 480x360 at 4000 kbit/s): no signal loss before GCHD_START_GRACE_MS.
  */
 if (time_before(jiffies, READ_ONCE(d->start_jiffies) +
                 msecs_to_jiffies(GCHD_START_GRACE_MS)))
  return;

 if (!READ_ONCE(d->signal_present) &&
     time_after(jiffies, READ_ONCE(d->last_video_jiffies) +
                msecs_to_jiffies(500)))
  return;

 if (READ_ONCE(d->signal_present) &&
     time_after(jiffies, READ_ONCE(d->last_video_jiffies) +
                msecs_to_jiffies(500))) {
  struct v4l2_event ev = { .type = V4L2_EVENT_SOURCE_CHANGE };

  ev.id = d->input;
  ev.u.src_change.changes = V4L2_EVENT_SRC_CH_RESOLUTION;
  v4l2_event_queue(&d->vdev, &ev);
  WRITE_ONCE(d->signal_present, false);
  /* RX must not issue control transfers or attempt to stop itself here. */
  if (READ_ONCE(d->capture_active) && READ_ONCE(d->detect_requested))
   schedule_delayed_work(&d->detect_work, 0);
  gchd_dbg(&d->intf->dev, "input %u: signal lost; detecting again\n",
           d->input);
 }
}

/* Number of encoded frames waiting in the ring. */
static unsigned int gchd_ring_count(struct gchd_ring *r)
{
 unsigned long flags;
 unsigned int n;

 spin_lock_irqsave(&r->lock, flags);
 n = r->count;
 spin_unlock_irqrestore(&r->lock, flags);
 return n;
}

/*
 * Move encoded frames from the ring into queued V4L2 buffers, in order.
 * A frame is taken from the ring only when a buffer is available, so frames
 * wait in the ring instead of being dropped. Serialized by deliver_lock
 * because both the receive thread and buf_queue call it.
 */
void gchd_deliver(struct gchd *d)
{
 struct gchd_frame *f; struct gchd_buffer *b; unsigned long flags; void *dst;

 mutex_lock(&d->deliver_lock);
 while (READ_ONCE(d->streaming) && gchd_ring_count(&d->ring)) {
  spin_lock_irqsave(&d->qlock,flags);
  if (list_empty(&d->queued)) {
   spin_unlock_irqrestore(&d->qlock,flags);
   break;
  }
  b=list_first_entry(&d->queued,struct gchd_buffer,list);list_del(&b->list);
  spin_unlock_irqrestore(&d->qlock,flags);

  f=gchd_ring_pop(&d->ring);
  if (!f) {
   spin_lock_irqsave(&d->qlock,flags);
   list_add(&b->list,&d->queued);
   spin_unlock_irqrestore(&d->qlock,flags);
   break;
  }
  dst=vb2_plane_vaddr(&b->vb.vb2_buf,0);
  if(!dst || f->len>d->sizeimage) {
   dev_warn_ratelimited(&d->intf->dev,
                        "V4L2 buffer error: dst=%p payload=%zu sizeimage=%u\n",
                        dst, f->len, d->sizeimage);
   vb2_buffer_done(&b->vb.vb2_buf,VB2_BUF_STATE_ERROR);
  } else {
   memcpy(dst,f->data,f->len);vb2_set_plane_payload(&b->vb.vb2_buf,0,f->len);
   b->vb.sequence=f->sequence;b->vb.vb2_buf.timestamp=gchd_buffer_timestamp(d, f->ts90);
   b->vb.field=gchd_field(d);
   dev_dbg(&d->intf->dev, "delivered V4L2 buffer: sequence=%llu bytes=%zu sizeimage=%u\n",
           (unsigned long long)f->sequence, f->len, d->sizeimage);
   if (READ_ONCE(d->mark_user)) {
    WRITE_ONCE(d->mark_user, false);
    gchd_mark(d, "stream first-buffer");
   }
   if (READ_ONCE(gchd_timing)) {
    ktime_t now = ktime_get();
    s64 q = ktime_to_ns(ktime_sub(now, f->t_push));
    s64 a = ktime_to_ns(ktime_sub(now, f->t_first));
    s64 fl = ktime_to_ns(ktime_sub(f->t_push, f->t_first));

    d->dl_fill_sum += fl; d->dl_fill_max = max(d->dl_fill_max, fl);

    d->dl_queue_sum += q; d->dl_queue_max = max(d->dl_queue_max, q);
    d->dl_age_sum += a; d->dl_age_max = max(d->dl_age_max, a);
    d->dl_n++;
    if (f->ts90 != GCHD_TS_NONE) {
     s64 lag = ktime_to_ns(now) - (s64)div_u64(f->ts90 * 100000ULL, 9);

     if (!d->dl_lag_valid) {
      d->dl_lag_base = lag;
      d->dl_lag_min = 0;
      d->dl_lag_valid = true;
     }
     lag -= d->dl_lag_base;
     if (lag < d->dl_lag_min)
      d->dl_lag_min = lag;
     d->dl_lag_sum += lag; d->dl_lag_n++;
     if (d->dl_lag_n == 1 || lag > d->dl_lag_max)
      d->dl_lag_max = lag;
    }
   }
   vb2_buffer_done(&b->vb.vb2_buf,VB2_BUF_STATE_DONE);
  }
  kvfree(f->data);kfree(f);
 }
 mutex_unlock(&d->deliver_lock);
}

#define GCHD_RX_URB_COUNT (GCHD_RX_URBS_EP_IN + GCHD_RX_URBS_AUX_IN)


struct gchd_rx_urb {
 struct urb *urb;
 struct gchd *dev;
 struct list_head done;
 u8 *buf;
 u8 endpoint;
 ktime_t t_done; /* completion (timing) */
};

/*
 * timing: data-path statistics of the receive thread, logged every 5 s
 * ("gchd-perf"): the thread's CPU time, the transfers with data (rate,
 * bytes, the longest gap between two, the delay from completion to
 * parsing), and per delivered buffer the time from the arrival of its
 * first data until it was complete (fill), from then until a V4L2 buffer
 * took it (queue), and in all (age); the most frames waiting.
 */
struct gchd_perf {
 ktime_t t0, last_done;
 u64 cpu0, dropped0;
 u32 urbs, ring_max;
 u64 bytes;
 s64 gap_max, wait_sum, wait_max;
 unsigned int urb_size;
};

static void gchd_perf_reset(struct gchd *d, struct gchd_perf *p)
{
 unsigned int urb_size = p->urb_size;

 memset(p, 0, sizeof(*p));
 p->urb_size = urb_size;
 p->t0 = ktime_get();
 p->cpu0 = current->se.sum_exec_runtime;
 p->dropped0 = d->ring.dropped;
 mutex_lock(&d->deliver_lock);
 d->dl_fill_sum = d->dl_fill_max = 0;
 d->dl_queue_sum = d->dl_queue_max = 0;
 d->dl_age_sum = d->dl_age_max = 0;
 d->dl_n = 0;
 d->dl_lag_sum = d->dl_lag_max = 0;
 d->dl_lag_n = 0;
 mutex_unlock(&d->deliver_lock);
}

static void gchd_perf_urb(struct gchd_perf *p, const struct gchd_rx_urb *done)
{
 ktime_t now = ktime_get();
 s64 wait = ktime_to_ns(ktime_sub(now, done->t_done));

 if (p->urbs)
  p->gap_max = max(p->gap_max,
                   ktime_to_ns(ktime_sub(done->t_done, p->last_done)));
 p->last_done = done->t_done;
 p->urbs++;
 p->bytes += done->urb->actual_length;
 p->wait_sum += wait;
 p->wait_max = max(p->wait_max, wait);
}

#define GCHD_US(ns) ((unsigned long long)div_u64((ns), NSEC_PER_USEC))
#define GCHD_MS(ns) ((unsigned long long)div_u64((ns), NSEC_PER_MSEC))

static void gchd_perf_tick(struct gchd *d, struct gchd_perf *p)
{
 s64 el;
 u64 cpu;
 u32 n;

 if (!READ_ONCE(gchd_timing))
  return;
 /* Frames waiting for a reader (after STREAMOFF nobody reads). */
 if (READ_ONCE(d->streaming))
  p->ring_max = max(p->ring_max, gchd_ring_count(&d->ring));
 el = ktime_to_ns(ktime_sub(ktime_get(), p->t0));
 if (el < 5 * NSEC_PER_SEC)
  return;
 cpu = current->se.sum_exec_runtime - p->cpu0;
 mutex_lock(&d->deliver_lock);
 n = d->dl_n;
 dev_info(&d->intf->dev,
          "gchd-perf: s=%llu cpu_permille=%llu urbs_per_s=%llu kB_per_s=%llu urb_kB=%llu urb_gap_max_ms=%llu parse_wait_us=%llu/%llu buffers=%u fill_ms=%llu/%llu queue_ms=%llu/%llu age_ms=%llu/%llu ring_max=%u dropped=%llu lag_ms=%llu/%llu cc_gaps=%u urb_size_kB=%u\n",
          GCHD_MS(el) / 1000,
          div64_u64(cpu * 1000, el),
          div64_u64((u64)p->urbs * NSEC_PER_SEC, el),
          div64_u64(p->bytes * NSEC_PER_SEC, (u64)el * 1000),
          p->urbs ? div_u64(p->bytes, p->urbs * 1000U) : 0,
          GCHD_MS(p->gap_max),
          p->urbs ? GCHD_US(div_u64(p->wait_sum, p->urbs)) : 0, GCHD_US(p->wait_max),
          n,
          n ? GCHD_MS(div_u64(d->dl_fill_sum, n)) : 0, GCHD_MS(d->dl_fill_max),
          n ? GCHD_MS(div_u64(d->dl_queue_sum, n)) : 0, GCHD_MS(d->dl_queue_max),
          n ? GCHD_MS(div_u64(d->dl_age_sum, n)) : 0, GCHD_MS(d->dl_age_max),
          p->ring_max, d->ring.dropped - p->dropped0,
          d->dl_lag_n ? GCHD_MS(div64_s64(d->dl_lag_sum, d->dl_lag_n) - d->dl_lag_min) : 0,
          d->dl_lag_n ? GCHD_MS(d->dl_lag_max - d->dl_lag_min) : 0,
          d->rx_cc_gaps, p->urb_size / 1024);
 d->rx_cc_gaps = 0;
 mutex_unlock(&d->deliver_lock);
 gchd_perf_reset(d, p);
}

/* Submit errors of an unplugged device or a queue being stopped. */
static bool gchd_rx_gone(int r)
{
 return r == -ENODEV || r == -EPERM || r == -ESHUTDOWN;
}

static bool gchd_rx_urb_stopped(int status)
{
 return status == -ENOENT || status == -ECONNRESET ||
        status == -ESHUTDOWN;
}

/*
 * Endpoint 0x81 carries the MPEG-TS stream of transport output 1. Receive
 * transfers are also kept queued on endpoint 0x84; transfers that carry
 * data there are passed to the TS parser as well (transport output 2 is
 * expected on one of the two endpoints).
 */
static void gchd_rx_complete(struct urb *urb)
{
 struct gchd_rx_urb *rx = urb->context;
 struct gchd *d = rx->dev;
 unsigned long flags;
 int r;

 if (!READ_ONCE(d->rx_active) || gchd_rx_urb_stopped(urb->status))
  return;

 if (urb->status) {
  atomic_inc(&d->rx_urb_errors);
  WRITE_ONCE(d->rx_urb_last_status, urb->status);
  r = usb_submit_urb(urb, GFP_ATOMIC);
  if (r && READ_ONCE(d->rx_active) && !gchd_rx_gone(r))
   dev_err_ratelimited(&d->intf->dev,
                       "bulk-IN resubmit failed: ep=0x%02x error=%d\n",
                       rx->endpoint, r);
  return;
 }

 if (rx->endpoint == GCHD_EP_AUX_IN && !urb->actual_length) {
  /* Keep the 0x84 receive queue running. */
  r = usb_submit_urb(urb, GFP_ATOMIC);
  if (r && READ_ONCE(d->rx_active) && !gchd_rx_gone(r))
   dev_err_ratelimited(&d->intf->dev,
                       "auxiliary bulk-IN resubmit failed: error=%d\n", r);
  return;
 }

 rx->t_done = ktime_get();
 spin_lock_irqsave(&d->rx_lock, flags);
 if (READ_ONCE(d->rx_active))
  list_add_tail(&rx->done, &d->rx_done);
 spin_unlock_irqrestore(&d->rx_lock, flags);
 wake_up_interruptible(&d->rx_wait);
}

int gchd_rx(void *arg)
{
 struct gchd *d = arg;
 struct gchd_rx_urb *rx;
 struct usb_host_endpoint *ep81, *ep84;
 u8 *pes;
 size_t n = 0;
 bool pes_active = false, cc_valid = false;
 u8 last_cc = 0;
 u64 rx_reads = 0, rx_bytes = 0, rx_empty = 0, rx_errors = 0, rx_aux_bytes = 0;
 struct gchd_perf perf;
 unsigned long report_jiffies = jiffies;
 unsigned int i, urb_size;
 int r = 0;

 rx = kcalloc(GCHD_RX_URB_COUNT, sizeof(*rx), GFP_KERNEL);
 if (!rx) {
  WRITE_ONCE(d->rx_setup_status, -ENOMEM);
  complete(&d->rx_ready);
  return -ENOMEM;
 }
 for (i = 0; i < GCHD_RX_URB_COUNT; ++i)
  INIT_LIST_HEAD(&rx[i].done);
 urb_size = clamp(READ_ONCE(urb_kb), 4U, (unsigned int)GCHD_RX_URB_KB_MAX) * 1024;
 pes = kvmalloc(GCHD_MAX_FRAME, GFP_KERNEL);
 if (!pes) {
  WRITE_ONCE(d->rx_setup_status, -ENOMEM);
  complete(&d->rx_ready);
  kfree(rx);
  return -ENOMEM;
 }

 ep81 = usb_pipe_endpoint(d->udev,
                          usb_rcvbulkpipe(d->udev, GCHD_EP_TS_IN));
 ep84 = usb_pipe_endpoint(d->udev,
                          usb_rcvbulkpipe(d->udev, GCHD_EP_AUX_IN));
 if (!ep81 || !usb_endpoint_is_bulk_in(&ep81->desc)) {
  dev_err(&d->intf->dev, "required bulk-IN endpoint 0x81 is missing\n");
  r = -ENODEV;
  goto out_free;
 }
 if (!ep84 || !usb_endpoint_is_bulk_in(&ep84->desc)) {
  dev_err(&d->intf->dev,
          "auxiliary bulk-IN endpoint 0x84 is missing; cannot set up the receive queue\n");
  r = -ENODEV;
  goto out_free;
 }

 /*
  * Allocate all buffers first, then submit in the exact order seen in the
  * capture: 32 receive URBs on 0x81 followed by 8 on 0x84.
  */
 for (i = 0; i < GCHD_RX_URB_COUNT; ++i) {
  rx[i].dev = d;
  rx[i].endpoint = i < GCHD_RX_URBS_EP_IN ?
                   GCHD_EP_TS_IN : GCHD_EP_AUX_IN;
  rx[i].buf = kmalloc(urb_size, GFP_KERNEL);
  rx[i].urb = usb_alloc_urb(0, GFP_KERNEL);
  if (!rx[i].buf || !rx[i].urb) {
   r = -ENOMEM;
   goto out_kill;
  }
  usb_fill_bulk_urb(rx[i].urb, d->udev,
                    usb_rcvbulkpipe(d->udev, rx[i].endpoint),
                    rx[i].buf, urb_size,
                    gchd_rx_complete, &rx[i]);
 }

 atomic_set(&d->rx_urb_errors, 0);
 WRITE_ONCE(d->rx_urb_last_status, 0);
 WRITE_ONCE(d->rx_active, true);
 gchd_dbg(&d->intf->dev,
          "async bulk-IN starting: ep=0x81 URBs=%u maxpacket=%u; ep=0x84 URBs=%u maxpacket=%u speed=%u alt=%u\n",
          GCHD_RX_URBS_EP_IN, usb_endpoint_maxp(&ep81->desc),
          GCHD_RX_URBS_AUX_IN, usb_endpoint_maxp(&ep84->desc),
          d->udev->speed,
          d->intf->cur_altsetting->desc.bAlternateSetting);

 for (i = 0; i < GCHD_RX_URB_COUNT; ++i) {
  r = usb_submit_urb(rx[i].urb, GFP_KERNEL);
  if (r) {
   gchd_dbg(&d->intf->dev,
           "initial bulk-IN submit failed: index=%u ep=0x%02x error=%d\n",
           i, rx[i].endpoint, r);
   goto out_kill;
  }
 }

 /* Do not issue START until all 40 receive URBs are queued. */
 WRITE_ONCE(d->rx_setup_status, 0);
 complete(&d->rx_ready);
 perf.urb_size = urb_size;
 mutex_lock(&d->deliver_lock);
 d->dl_lag_valid = false;
 mutex_unlock(&d->deliver_lock);
 d->rx_cc_gaps = 0;
 gchd_perf_reset(d, &perf);

 while (!kthread_should_stop() && !d->disconnected &&
        READ_ONCE(d->rx_active)) {
  struct gchd_rx_urb *done = NULL;
  unsigned long flags;
  int wait_r;

  gchd_perf_tick(d, &perf);

  wait_r = wait_event_interruptible_timeout(
      d->rx_wait,
      !list_empty_careful(&d->rx_done) ||
      kthread_should_stop() || !READ_ONCE(d->rx_active),
      msecs_to_jiffies(100));
  (void)wait_r;

  spin_lock_irqsave(&d->rx_lock, flags);
  if (!list_empty(&d->rx_done)) {
   done = list_first_entry(&d->rx_done, struct gchd_rx_urb, done);
   list_del_init(&done->done);
  }
  spin_unlock_irqrestore(&d->rx_lock, flags);

  if (!done) {
   gchd_signal_check(d);
   gchd_deliver(d);
   if (time_after_eq(jiffies, report_jiffies + 5 * HZ)) {
    gchd_dbg(&d->intf->dev,
             "async bulk-IN stats: reads=%llu bytes=%llu ep84_bytes=%llu empty=%llu errors=%llu urb_errors=%d last_status=%d queued=%u start_pending=%u ring_dropped=%llu frames_waiting=%u\n",
             (unsigned long long)rx_reads,
             (unsigned long long)rx_bytes,
             (unsigned long long)rx_aux_bytes,
             (unsigned long long)rx_empty,
             (unsigned long long)rx_errors,
             atomic_read(&d->rx_urb_errors),
             READ_ONCE(d->rx_urb_last_status),
             !list_empty_careful(&d->rx_done),
             READ_ONCE(d->start_pending),
             (unsigned long long)d->ring.dropped,
             gchd_ring_count(&d->ring));
    report_jiffies = jiffies;
   }
   continue;
  }

  rx_reads++;
  d->rx_cur = done->t_done;
  if (done->urb->actual_length > 0 && READ_ONCE(gchd_timing))
   gchd_perf_urb(&perf, done);
  if (done->endpoint == GCHD_EP_AUX_IN && done->urb->actual_length > 0) {
   if (!rx_aux_bytes)
    gchd_dbg(&d->intf->dev,
             "bulk-IN: first data on ep=0x84 (%d bytes)\n",
             done->urb->actual_length);
   rx_aux_bytes += done->urb->actual_length;
  }
  if (done->urb->actual_length > 0) {
   rx_bytes += done->urb->actual_length;
   if (READ_ONCE(d->mark_rx)) {
    WRITE_ONCE(d->mark_rx, false);
    gchd_mark(d, "stream first-data ep=0x%02x", done->endpoint);
   }
  }
  else
   rx_empty++;

  /*
   * Before a scaled output has been switched to, the stream of the
   * standard output is not delivered.
   */
  /*
   * Transport output 1 arrives on 0x81, output 2 (scaled outputs) on 0x84;
   * only the endpoint of the running output is parsed.
   */
  if (done->endpoint != (gchd_out_ts2(READ_ONCE(d->out_active)) ?
                         GCHD_EP_AUX_IN : GCHD_EP_TS_IN)) {
   /* Other endpoint: not parsed. */
  } else if (d->input >= 2 && READ_ONCE(d->out_active) != READ_ONCE(d->analog_out)) {
   /* Data flows: keep the signal-loss check satisfied. */
   if (done->urb->actual_length > 0)
    d->last_video_jiffies = jiffies;
  } else {
   int pos;

   for (pos = 0; pos < done->urb->actual_length;) {
    size_t take;

    /* USB transfers are arbitrary byte chunks; recover MPEG-TS alignment. */
    if (!d->ts_partial_len) {
     while (pos < done->urb->actual_length && done->buf[pos] != GCHD_TS_SYNC)
      pos++;
     if (pos == done->urb->actual_length)
      break;
    }

    take = min_t(size_t, GCHD_TS_PACKET - d->ts_partial_len,
                 done->urb->actual_length - pos);
    memcpy(d->ts_partial + d->ts_partial_len, done->buf + pos, take);
    d->ts_partial_len += take;
    pos += take;

    if (d->ts_partial_len == GCHD_TS_PACKET) {
     gchd_ts(d, d->ts_partial, pes, &n, &pes_active,
             &cc_valid, &last_cc);
     if (READ_ONCE(d->pixfmt) == V4L2_PIX_FMT_MPEG)
      gchd_ts_out(d, d->ts_partial);
     d->ts_partial_len = 0;
    }
   }
  }

  if (rx_reads <= 5)
   gchd_dbg(&d->intf->dev,
            "bulk-IN first reads: read=%llu ep=0x81 actual=%d total_bytes=%llu\n",
            (unsigned long long)rx_reads, done->urb->actual_length,
            (unsigned long long)rx_bytes);

  gchd_signal_check(d);
  gchd_deliver(d);

  if (READ_ONCE(d->rx_active) && !kthread_should_stop()) {
   r = usb_submit_urb(done->urb, GFP_KERNEL);
   if (r) {
    rx_errors++;
    if (!gchd_rx_gone(r))
     dev_err_ratelimited(&d->intf->dev,
                        "bulk-IN resubmit failed: ep=0x81 error=%d\n", r);
   }
  }

  if (time_after_eq(jiffies, report_jiffies + 5 * HZ)) {
   gchd_dbg(&d->intf->dev,
            "async bulk-IN stats: reads=%llu bytes=%llu ep84_bytes=%llu empty=%llu errors=%llu urb_errors=%d last_status=%d queued=%u start_pending=%u ring_dropped=%llu frames_waiting=%u\n",
            (unsigned long long)rx_reads,
            (unsigned long long)rx_bytes,
            (unsigned long long)rx_aux_bytes,
            (unsigned long long)rx_empty,
            (unsigned long long)rx_errors,
            atomic_read(&d->rx_urb_errors),
            READ_ONCE(d->rx_urb_last_status),
            !list_empty_careful(&d->rx_done),
            READ_ONCE(d->start_pending),
            (unsigned long long)d->ring.dropped,
            gchd_ring_count(&d->ring));
   report_jiffies = jiffies;
  }
 }

out_kill:
 WRITE_ONCE(d->rx_active, false);
 wake_up_interruptible(&d->rx_wait);
 for (i = 0; i < GCHD_RX_URB_COUNT; ++i)
  if (rx[i].urb)
   usb_kill_urb(rx[i].urb);

 /* No callback can touch the queue after all URBs have been killed. */
 {
  unsigned long flags;
  spin_lock_irqsave(&d->rx_lock, flags);
  for (i = 0; i < GCHD_RX_URB_COUNT; ++i)
   if (!list_empty(&rx[i].done))
    list_del_init(&rx[i].done);
  spin_unlock_irqrestore(&d->rx_lock, flags);
 }
 if (pes_active && n)
  gchd_queue_pes(d, pes, n);
out_free:
 if (READ_ONCE(d->rx_setup_status) == -EINPROGRESS) {
  WRITE_ONCE(d->rx_setup_status, r ? r : -EIO);
  complete(&d->rx_ready);
 }
 for (i = 0; i < GCHD_RX_URB_COUNT; ++i) {
  usb_free_urb(rx[i].urb);
  kfree(rx[i].buf);
 }
 kvfree(pes);
 kfree(rx);
 return r;
}

