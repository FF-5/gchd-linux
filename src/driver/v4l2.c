// SPDX-License-Identifier: GPL-2.0
/* V4L2 interface: modes and formats, buffers, ioctls, file operations, registration. */
#include "gchd_core.h"

/* The vb2 file operations; gchd_fops adds the lifecycle hooks to them. */
static const struct v4l2_file_operations gchd_vb2_fops = {
 .owner = THIS_MODULE,
 .open = v4l2_fh_open,
 .release = vb2_fop_release,
 .read = vb2_fop_read,
 .poll = vb2_fop_poll,
 .mmap = vb2_fop_mmap,
 .unlocked_ioctl = video_ioctl2,
};
static struct v4l2_file_operations gchd_fops;

/* Modes supported by the capture encoder and exposed through V4L2. */
static const struct gchd_mode gchd_modes[] = {
 {1920, 1080, 60, 1, false},
 {1920, 1080, 60, 1, true},
 {1280, 720, 60, 1, false},
 {720, 576, 50, 1, false},
 {720, 576, 50, 1, true},
 {720, 480, 60, 1, false},
 {720, 480, 60, 1, true},
 {1280, 720, 50, 1, false},
 {1920, 1080, 50, 1, false},
 {1920, 1080, 30, 1, false},
 {1920, 1080, 25, 1, false},
};

/*
 * Negotiated format seen by applications (G_FMT). It changes only while no
 * buffers are allocated; a source change during capture is reported with
 * V4L2_EVENT_SOURCE_CHANGE and takes effect at the next negotiation.
 */
void gchd_set_negotiated(struct gchd *d, u32 width, u32 height)
{
 if (!width || !height || vb2_is_busy(&d->vbq))
  return;
 d->width = width;
 d->height = height;
}

/* Analog standards reported for composite and S-video. */
#define GCHD_ANALOG_STDS (V4L2_STD_NTSC_M | V4L2_STD_PAL)

bool gchd_std_is_50hz(v4l2_std_id std)
{
 return !!(std & V4L2_STD_PAL);
}

/*
 * Standard of the selected analog input: the one detected last on it while
 * the module is loaded, NTSC before the first detection.
 */
v4l2_std_id gchd_analog_std(const struct gchd *d)
{
 v4l2_std_id std = d->input >= 2 ? d->analog_std[d->input - 2] : 0;

 return std ? std : V4L2_STD_NTSC_M;
}

/*
 * Standards can be enumerated only on composite and S-video. tvnorms is set
 * at registration so that the standard ioctls exist, and follows the input.
 */
void gchd_update_tvnorms(struct gchd *d)
{
 d->vdev.tvnorms = d->input >= 2 ? GCHD_ANALOG_STDS : 0;
}

/* Output size of composite and S-video for a preset. */
static void gchd_analog_out_size(const struct gchd *d, u8 out,
                                 u32 *width, u32 *height);

/* Output preset for a requested size: 640x480, 480x360, else standard. */
static u8 gchd_analog_out_for(u32 width, u32 height)
{
 if (width == 640 && height == 480)
  return GCHD_OUT_640X480;
 if (width == 480 && height == 360)
  return GCHD_OUT_480X360;
 return GCHD_OUT_STANDARD;
}

/* Component: output size of a preset; the source size before detection. */
static void gchd_hd_out_size(const struct gchd *d, u8 out, u32 *width,
                               u32 *height)
{
 if (out == GCHD_OUT_640X480) {
  *width = 640; *height = 480;
 } else if (out == GCHD_OUT_480X360) {
  *width = 480; *height = 360;
 } else if (out == GCHD_OUT_1280X720) {
  *width = 1280; *height = 720;
 } else if (d->input_height) {
  *width = d->input_width; *height = d->input_height;
 } else if (gchd_seen(d)->height) {
  *width = gchd_seen(d)->width; *height = gchd_seen(d)->height;
 } else {
  *width = d->width; *height = d->height;
 }
}

/* Component: preset for a requested size; any other size is the source size. */
static u8 gchd_hd_out_for(u32 width, u32 height)
{
 if (width == 1280 && height == 720)
  return GCHD_OUT_1280X720;
 return gchd_analog_out_for(width, height);
}

/*
 * HDMI/component: encoded frame rate of an output: the source rate;
 * progressive 1080 at 50/60 at half of it; scaled outputs 30 (25 from
 * 50 Hz sources). 720p with "H.264 Level 3.1": HDMI at half the source
 * rate (the encoder's timing 60/1 or 50/1 on both streams, as for the
 * scaled outputs); component at the source rate (only its second stream
 * signals 60000/1001; the stream carries every picture).
 */
static void gchd_hd_fps(const struct gchd *d, u8 out, u32 *num, u32 *den)
{
 u32 sf = d->input_fps_num ? d->input_fps_num :
          gchd_seen(d)->fps ? gchd_seen(d)->fps : 60;
 u32 h = gchd_hd_src_height(d);

 *den = 1;
 if (out == GCHD_OUT_STANDARD) {
  *num = sf;
  if (!gchd_hd_src_interlaced(d) && sf >= 50 &&
      (h == 1080 || (h == 720 && d->level31 && d->input == 0)))
   *num = sf / 2;
 } else {
  *num = sf == 50 || sf == 25 ? 25 : 30;
 }
}

/* Field order of the encoded analog stream: top field first (both families). */
enum v4l2_field gchd_field(const struct gchd *d)
{
 if (d->input >= 2)
  return d->analog_out == GCHD_OUT_STANDARD ?
         V4L2_FIELD_INTERLACED_TB : V4L2_FIELD_NONE;
 if (gchd_hd(d))
  return gchd_hd_out(d) != GCHD_OUT_STANDARD || !gchd_hd_src_interlaced(d) ?
         V4L2_FIELD_NONE : V4L2_FIELD_INTERLACED;
 return d->input_interlaced ? V4L2_FIELD_INTERLACED : V4L2_FIELD_NONE;
}

/* Nominal format of an input before a signal has been measured. */
static void gchd_nominal_format(const struct gchd *d, u32 *width, u32 *height)
{
 if (d->input >= 2) {
  *width = 720;
  *height = gchd_std_is_50hz(gchd_analog_std(d)) ? 576 : 480;
 } else {
  *width = 1280;
  *height = 720;
 }
}

static void gchd_analog_out_size(const struct gchd *d, u8 out,
                                 u32 *width, u32 *height)
{
 if (out == GCHD_OUT_640X480) {
  *width = 640;
  *height = 480;
 } else if (out == GCHD_OUT_480X360) {
  *width = 480;
  *height = 360;
 } else {
  *width = 720;
  if (d->input_height == 480 || d->input_height == 576)
   *height = d->input_height;
  else
   *height = gchd_std_is_50hz(gchd_analog_std(d)) ? 576 : 480;
 }
}

/* A mode of that size and scan; FPS 0: the first, else of that rate. */
static const struct gchd_mode *gchd_find_mode(u32 width, u32 height,
                                                bool interlaced, u32 fps)
{
 unsigned int i;

 for (i = 0; i < ARRAY_SIZE(gchd_modes); ++i)
  if (gchd_modes[i].width == width &&
      gchd_modes[i].height == height &&
      gchd_modes[i].interlaced == interlaced &&
      (!fps || gchd_modes[i].fps_num == fps))
   return &gchd_modes[i];

 return NULL;
}

static bool gchd_mode_allowed(const struct gchd *d,
                              const struct gchd_mode *m)
{
 switch (d->input) {
 case 0:
  return (m->width == 1920 && m->height == 1080) ||
         (m->width == 1280 && m->height == 720) ||
         (m->width == 720 && !m->interlaced &&
          (m->height == 480 || m->height == 576));
 case 1:
  return true;
 case 2:
 case 3:
  /*
   * Composite and S-video also carry 240p/288p. These are represented as
   * progressive 720x480/576 modes by the capture encoder, so do not reject
   * them merely because the analog input is selected.
   */
  return m->width == 720 &&
         (m->height == 480 || m->height == 576);
 default:
  return false;
 }
}

static int gchd_queue_setup(struct vb2_queue *q, unsigned int *nb,
                            unsigned int *np, unsigned int sizes[],
                            struct device *alloc[])
{
 struct gchd *d = vb2_get_drv_priv(q);

 if (*np)
  return sizes[0] >= d->sizeimage ? 0 : -EINVAL;
 *np = 1;
 sizes[0] = d->sizeimage;
 return 0;
}

static void gchd_buf_queue(struct vb2_buffer *vb)
{
 struct gchd *d = vb2_get_drv_priv(vb->vb2_queue);
 struct gchd_buffer *b = container_of(to_vb2_v4l2_buffer(vb),
                                      struct gchd_buffer, vb);
 unsigned long flags;

 spin_lock_irqsave(&d->qlock, flags);
 list_add_tail(&b->list, &d->queued);
 spin_unlock_irqrestore(&d->qlock, flags);
 gchd_deliver(d);
}

static void gchd_return_queued(struct gchd *d, enum vb2_buffer_state state)
{
 struct gchd_buffer *b, *tmp;
 unsigned long flags;

 spin_lock_irqsave(&d->qlock, flags);
 list_for_each_entry_safe(b, tmp, &d->queued, list) {
  list_del(&b->list);
  vb2_buffer_done(&b->vb.vb2_buf, state);
 }
 spin_unlock_irqrestore(&d->qlock, flags);
}

static int gchd_start(struct vb2_queue *q, unsigned int count)
{
 struct gchd *d = vb2_get_drv_priv(q);
 int r = 0;

 gchd_mark(d, "request capture-start");
 mutex_lock(&d->lifecycle_lock);
 if (d->disconnected) {
  r = -ENODEV;
  goto err;
 }
 /* Deliver only from the first SPS of this stream onwards. */
 WRITE_ONCE(d->wait_sps, true); d->ts_base_valid = false;
 d->ts_out_len = 0; WRITE_ONCE(d->wait_pat, true);

 /*
  * A file open is not proof that an application intends to capture:
  * udev's v4l_id and desktop media services open nodes to inspect them.
  * Defer all device boot/init and state-machine activity until STREAMON,
  * when a client has actually requested capture buffers to be streamed.
  */
 if (!READ_ONCE(d->hw_initialized)) {
  gchd_set_lifecycle(d, GCHD_INITIALIZATION);
  WRITE_ONCE(d->capture_active, false);
  d->input_configured = false;
  d->input_routed = false;
  d->hdmi_rx_ready = false;
  d->input_detect_prepared = false;
  d->input_prepared = false;
  d->encoder_started = false;
  d->signal_present = false;
  d->input_width = 0;
  d->input_height = 0;
  d->input_fps_num = 0;
  d->input_fps_den = 0;

  gchd_dbg(&d->intf->dev,
           "GCHD lifecycle: starting hardware boot/init from V4L2 STREAMON\n");
  /*
   * A boot directly after the shutdown (0.1 s) left the decoder without a
   * signal for the whole session; 1.6 s later it worked.
   */
  if (d->shutdown_done &&
      time_before(jiffies, d->shutdown_done + msecs_to_jiffies(GCHD_REBOOT_GAP_MS))) {
   unsigned int ms = jiffies_to_msecs(d->shutdown_done +
                                      msecs_to_jiffies(GCHD_REBOOT_GAP_MS) - jiffies);

   gchd_dbg(&d->intf->dev, "waiting %u ms after the previous shutdown\n", ms);
   msleep(ms);
  }
  r = gchd_hw_init(d);
  if (r) {
   d->hw_initialized = false;
   d->hw_init_failed = true;
   gchd_set_lifecycle(d, GCHD_ERROR);
   dev_err(&d->intf->dev,
           "the device could not be started (%d); unplug it and plug it in again\n", r);
   goto err;
  }

  d->hw_initialized = true;
  d->hw_init_failed = false;
 }

 /* First actual capture request begins input selection and source detection. */
 if (!READ_ONCE(d->capture_active) &&
     !READ_ONCE(d->detect_requested)) {
  gchd_input_selection_enter(d);
 }
 WRITE_ONCE(d->streaming, true);
 if (!READ_ONCE(d->capture_active)) {
  WRITE_ONCE(d->detect_requested, true);
  gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
  schedule_delayed_work(&d->detect_work, 0);
 }
 mutex_unlock(&d->lifecycle_lock);
 return 0;

err:
 mutex_unlock(&d->lifecycle_lock);
 gchd_return_queued(d, VB2_BUF_STATE_QUEUED);
 return r;
}

static void gchd_stop(struct vb2_queue *q)
{
 struct gchd *d = vb2_get_drv_priv(q);

 gchd_mark(d, "request capture-stop");
 /* STREAMOFF stops buffer delivery, not hardware capture or source monitoring. */
 WRITE_ONCE(d->streaming, false);
 gchd_return_queued(d, VB2_BUF_STATE_ERROR);
}

static const struct vb2_ops gchd_vb2_ops={
 .queue_setup=gchd_queue_setup,.buf_queue=gchd_buf_queue,.start_streaming=gchd_start,
 .stop_streaming=gchd_stop,.wait_prepare=vb2_ops_wait_prepare,.wait_finish=vb2_ops_wait_finish
};

static int gchd_enuminput(struct file *f, void *p, struct v4l2_input *in)
{
 struct gchd *d = video_drvdata(f);
 unsigned int index = in->index;

 if (index > 3) return -EINVAL;
 memset(in, 0, sizeof(*in));
 in->index = index;
 if (index == 0) {
  strscpy(in->name, "HDMI", sizeof(in->name));
 } else if (index == 1) {
  strscpy(in->name, "Component", sizeof(in->name));
 } else if (index == 2) {
  strscpy(in->name, "Composite", sizeof(in->name));
 } else {
  strscpy(in->name, "S-Video", sizeof(in->name));
 }
 in->type = V4L2_INPUT_TYPE_CAMERA;

 if (index == d->input) {
  /*
   * Analog capture without a TV system on two polls: the encoder goes
   * on sending pictures, so the stream alone does not show the loss.
   */
  bool signal = READ_ONCE(d->signal_present);

  if (!signal || (index >= 2 && READ_ONCE(d->capture_active) &&
                  READ_ONCE(d->nosignal_polls) >= 2))
   in->status = V4L2_IN_ST_NO_SIGNAL;
  /*
   * Enumeration is often only GUI discovery; don't initialize hardware.
   * An initialized device checks the source once (also when it reported
   * one: it may be gone); the status is that of the last check. Not while
   * capturing with a signal: the capture watches the source itself.
   */
  if (READ_ONCE(d->hw_initialized) &&
      (!signal || (!READ_ONCE(d->capture_active) && !READ_ONCE(d->streaming)))) {
   WRITE_ONCE(d->detect_requested, true);
   schedule_delayed_work(&d->detect_work, 0);
  }
 }
 if (index < 2) {
  in->capabilities = V4L2_IN_CAP_DV_TIMINGS;
 } else {
  in->capabilities = V4L2_IN_CAP_STD;
  in->std = GCHD_ANALOG_STDS;
 }
 return 0;
}

/*
 * Analog standard. The source decides it; S_STD accepts any supported
 * standard and changes nothing. Digital inputs have no standard.
 */
static int gchd_g_std(struct file *f, void *p, v4l2_std_id *std)
{
 struct gchd *d = video_drvdata(f);

 if (d->input < 2)
  return -ENODATA;
 *std = gchd_analog_std(d);
 return 0;
}

static int gchd_s_std(struct file *f, void *p, v4l2_std_id std)
{
 struct gchd *d = video_drvdata(f);

 if (d->input < 2)
  return -ENODATA;
 return (std & GCHD_ANALOG_STDS) ? 0 : -EINVAL;
}

static int gchd_querystd(struct file *f, void *p, v4l2_std_id *std)
{
 struct gchd *d = video_drvdata(f);

 if (d->input < 2)
  return -ENODATA;
 *std = READ_ONCE(d->signal_present) ? gchd_analog_std(d) : V4L2_STD_UNKNOWN;
 return 0;
}

static int gchd_ginput(struct file *f, void *p, unsigned int *i)
{
 *i = ((struct gchd *)video_drvdata(f))->input;
 return 0;
}

static int gchd_set_input(struct gchd *d, unsigned int i)
{
 int r;

 if (i > 3)
  return -EINVAL;
 gchd_dbg(&d->intf->dev,
          "input switch requested: old=%u new=%u hw_initialized=%u streaming=%u\n",
          READ_ONCE(d->input), i, READ_ONCE(d->hw_initialized),
          READ_ONCE(d->streaming));
 if (i == d->input) {
  dev_dbg(&d->intf->dev, "input switch ignored: input %u already selected\n", i);
  return 0;
 }

 /*
  * Input selection is safe while buffers are allocated but the queue is not
  * streaming: sizeimage is a fixed maximum-frame allocation. Rejecting every
  * busy VB2 queue here prevents GUI applications from switching inputs after
  * they have prepared their capture buffers.
  */
 WRITE_ONCE(d->detect_requested, false);
 cancel_delayed_work_sync(&d->detect_work);
 cancel_delayed_work_sync(&d->mode_work);
 mutex_lock(&d->lifecycle_lock);
 if (d->disconnected) {
  mutex_unlock(&d->lifecycle_lock);
  return -ENODEV;
 }
 gchd_retry_reset(d);

 /*
  * Stop/join RX before taking over bulk-IN. Stop the transport even if the
  * V4L2 streaming flag is already clear: the device may still be in START
  * after a signal-loss or STREAMOFF race. The stop helper is a no-op in STOP
  * or IDLE and performs the NULL/STOP drain sequence otherwise.
  */
 if (!READ_ONCE(d->hw_initialized) && d->rx_thread) {
  kthread_stop(d->rx_thread);
  d->rx_thread = NULL;
 }
 if (READ_ONCE(d->hw_initialized)) {
  r = gchd_capture_stop(d);
  if (r) {
   gchd_dbg(&d->intf->dev, "input switch: hardware stop failed: %d\n", r);
   WRITE_ONCE(d->streaming, false);
   WRITE_ONCE(d->detect_requested, true);
   gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
   schedule_delayed_work(&d->detect_work, msecs_to_jiffies(250));
   mutex_unlock(&d->lifecycle_lock);
   return r;
  }
  WRITE_ONCE(d->capture_active, false);

  /*
   * Keep encoder firmware initialized; do not run full hardware shutdown or
   * input-specific teardown; a running stream is stopped (NULL -> STOP).
   */
  r = gchd_return_to_stop(d);
  if (r) {
   gchd_dbg(&d->intf->dev,
           "input switch: stop failed: %d\n", r);
   WRITE_ONCE(d->signal_present, false);
   WRITE_ONCE(d->streaming, false);
   WRITE_ONCE(d->detect_requested, true);
   gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
   schedule_delayed_work(&d->detect_work, msecs_to_jiffies(250));
   mutex_unlock(&d->lifecycle_lock);
   return r;
  }
 } else {
  WRITE_ONCE(d->capture_active, false);
 }

 /* Clear connector-specific cached state only after the stream is stopped. */
 d->input_configured = false;
 d->input_routed = false;
 d->hdmi_rx_ready = false;
 d->input_detect_prepared = false;
 d->input_prepared = false;
 WRITE_ONCE(d->signal_present, false);
 gchd_ring_free(&d->ring); WRITE_ONCE(d->wait_sps, true); d->ts_out_len = 0; WRITE_ONCE(d->wait_pat, true); d->ts_base_valid = false;
 d->ts_partial_len = 0;
 /* The bitrate settings of the new input's output mode follow below
  * (gchd_bitrate_range()). */
 d->previous_input = d->input;
 d->input = i;
 gchd_update_tvnorms(d);
 gchd_hue_active(d);
 gchd_set_lifecycle(d, GCHD_INPUT_SELECTION);
 mutex_lock(&gchd_last_input_lock);
 gchd_last_input = i;
 mutex_unlock(&gchd_last_input_lock);
 gchd_settings_save(d);
 d->mode_forced = false;
 /* encoder_started is deliberately preserved across connector changes. */
 d->last_video_jiffies = jiffies;
 d->input_width = 0;
 d->input_height = 0;
 d->input_fps_num = 0;
 d->input_fps_den = 0;
 d->input_interlaced = false;
 {
  u32 w, h;

  gchd_nominal_format(d, &w, &h);
  gchd_set_negotiated(d, w, h);
 }

 /*
  * Before first open, only remember the selection; hardware remains
  * untouched until the V4L2 client opens the device.
  */
 if (!READ_ONCE(d->hw_initialized)) {
  gchd_dbg(&d->intf->dev,
           "input selected: input=%u; detection deferred until device open\n", i);
  mutex_unlock(&d->lifecycle_lock);
  gchd_ctrls_show(d);
  gchd_bitrate_range(d);
  return 0;
 }

 /* Detect/configure asynchronously so VIDIOC_S_INPUT stays non-blocking. */
 WRITE_ONCE(d->detect_requested, true);
 gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
 schedule_delayed_work(&d->detect_work, 0);
 gchd_dbg(&d->intf->dev,
          "input selected: input=%u; detection scheduled\n", i);
 mutex_unlock(&d->lifecycle_lock);
 gchd_ctrls_show(d);
 gchd_bitrate_range(d);
 return 0;
}

/*
 * Any file handle may switch the input, also while another one captures:
 * the capture continues with the new input (settings tools next to a
 * capturing application).
 */
static int gchd_sinput(struct file *f, void *p, unsigned int i)
{
 struct gchd *d = video_drvdata(f);

 gchd_mark(d, "request input %u", i);
 return gchd_set_input(d, i);
}

/*
 * Standard timings of the HDMI/component modes, in the order of
 * gchd_modes[] (same index).
 */
static const struct v4l2_dv_timings gchd_dv_presets[] = {
 V4L2_DV_BT_CEA_1920X1080P60,
 V4L2_DV_BT_CEA_1920X1080I60,
 V4L2_DV_BT_CEA_1280X720P60,
 V4L2_DV_BT_CEA_720X576P50,
 V4L2_DV_BT_CEA_720X576I50,
 V4L2_DV_BT_CEA_720X480P59_94,
 V4L2_DV_BT_CEA_720X480I59_94,
 V4L2_DV_BT_CEA_1280X720P50,
 V4L2_DV_BT_CEA_1920X1080P50,
 V4L2_DV_BT_CEA_1920X1080P30,
 V4L2_DV_BT_CEA_1920X1080P25,
};

/* Index of a mode in gchd_modes[] / gchd_dv_presets[], or -1. */
static int gchd_dv_index(u32 width, u32 height, bool interlaced, u32 fps)
{
 const struct gchd_mode *m = gchd_find_mode(width, height, interlaced, fps);

 return m ? (int)(m - gchd_modes) : -1;
}

/*
 * Current timings of HDMI/component: the configured mode; component the
 * mode detected last while none is detected; else the last set.
 */
static int gchd_dv_current(const struct gchd *d)
{
 int i = gchd_dv_index(d->input_width, d->input_height, d->input_interlaced,
                   d->input_fps_num);

 if (i < 0 && gchd_hd(d) && !d->input_height)
  i = gchd_dv_index(gchd_seen(d)->width, gchd_seen(d)->height,
                    gchd_seen(d)->interlaced, gchd_seen(d)->fps);
 return i >= 0 ? i : d->dv_index;
}

static int gchd_g_dv_timings(struct file *f, void *p, struct v4l2_dv_timings *t)
{
 struct gchd *d = video_drvdata(f);

 if (d->input >= 2)
  return -ENODATA;
 *t = gchd_dv_presets[gchd_dv_current(d)];
 return 0;
}

static void gchd_set_out(struct gchd *d, u8 out);

static int gchd_s_dv_timings(struct file *f, void *p, struct v4l2_dv_timings *t)
{
 struct gchd *d = video_drvdata(f);
 const struct gchd_mode *m;
 int i;

 if (d->input >= 2)
  return -ENODATA;
 if (t->type != V4L2_DV_BT_656_1120)
  return -EINVAL;
 {
  /* Frames (interlaced: fields) per second of the timings. */
  u64 total = (u64)V4L2_DV_BT_FRAME_WIDTH(&t->bt) *
              V4L2_DV_BT_FRAME_HEIGHT(&t->bt);
  u32 fps = total ? (u32)div64_u64(t->bt.pixelclock + total / 2, total) : 0;

  i = gchd_dv_index(t->bt.width, t->bt.height, t->bt.interlaced,
                    t->bt.interlaced ? fps * 2 : fps);
 }
 if (i < 0 || !gchd_mode_allowed(d, &gchd_modes[i]))
  return -EINVAL;
 /*
  * The timings in use: nothing changes (the output size stays). Programs
  * set the queried timings before every capture (v4l2-ctl).
  */
 if (i == gchd_dv_current(d)) {
  *t = gchd_dv_presets[i];
  return 0;
 }
 if (vb2_is_busy(&d->vbq))
  return -EBUSY;
 m = &gchd_modes[i];
 /* New timings: encoded at the source size (no scaled output). */
 gchd_set_out(d, GCHD_OUT_STANDARD);
 d->dv_index = i;
 d->input_width = m->width;
 d->input_height = m->height;
 d->input_fps_num = m->fps_num;
 d->input_fps_den = m->fps_den;
 d->input_interlaced = m->interlaced;
 d->mode_forced = true;
 d->input_configured = false;
 d->width = m->width;
 d->height = m->height;
 /* The bitrate control's range and value of the new output mode. */
 gchd_bitrate_range(d);
 *t = gchd_dv_presets[i];
 return 0;
}

static int gchd_query_dv_timings(struct file *f, void *p,
				     struct v4l2_dv_timings *t)
{
 struct gchd *d = video_drvdata(f);
 int i;

 if (d->input >= 2)
  return -ENODATA;
 if (!READ_ONCE(d->signal_present)) {
  if (READ_ONCE(d->hw_initialized)) {
   WRITE_ONCE(d->detect_requested, true);
   schedule_delayed_work(&d->detect_work, 0);
  }
  return -ENOLINK;
 }
 i = gchd_dv_index(d->input_width, d->input_height, d->input_interlaced,
                   d->input_fps_num);
 if (i < 0)
  return -ERANGE;
 *t = gchd_dv_presets[i];
 return 0;
}

static int gchd_enum_dv_timings(struct file *f, void *p,
				 struct v4l2_enum_dv_timings *e)
{
 struct gchd *d = video_drvdata(f);
 unsigned int n = 0, i;

 if (d->input >= 2)
  return -ENODATA;
 if (e->pad)
  return -EINVAL;
 for (i = 0; i < ARRAY_SIZE(gchd_modes); ++i) {
  if (!gchd_mode_allowed(d, &gchd_modes[i]))
   continue;
  if (n++ != e->index)
   continue;
  e->timings = gchd_dv_presets[i];
  return 0;
 }
 return -EINVAL;
}

static int gchd_dv_timings_cap(struct file *f, void *p,
			       struct v4l2_dv_timings_cap *cap)
{
 struct gchd *d = video_drvdata(f);

 if (d->input >= 2)
  return -ENODATA;
 if (cap->pad)
  return -EINVAL;
 memset(cap, 0, sizeof(*cap));
 cap->type = V4L2_DV_BT_656_1120;
 cap->bt.min_width = 720;
 cap->bt.max_width = 1920;
 cap->bt.min_height = 480;
 cap->bt.max_height = 1080;
 cap->bt.min_pixelclock = 13500000;
 cap->bt.max_pixelclock = 148500000;
 cap->bt.standards = V4L2_DV_BT_STD_CEA861;
 cap->bt.capabilities = V4L2_DV_BT_CAP_INTERLACED | V4L2_DV_BT_CAP_PROGRESSIVE;
 return 0;
}

static int gchd_querycap(struct file*f,void*p,struct v4l2_capability*c)
{struct gchd *d = video_drvdata(f);
 strscpy(c->driver,"elgato-gchd",sizeof(c->driver));strscpy(c->card,"Elgato Game Capture HD",sizeof(c->card));
 usb_make_path(d->udev,c->bus_info,sizeof(c->bus_info));c->device_caps=V4L2_CAP_VIDEO_CAPTURE|V4L2_CAP_STREAMING|V4L2_CAP_READWRITE;c->capabilities=c->device_caps|V4L2_CAP_DEVICE_CAPS;return 0;}

static int gchd_enum(struct file*f,void*p,struct v4l2_fmtdesc*x)
{
 switch (x->index) {
 case 0:
  x->pixelformat = V4L2_PIX_FMT_H264;
  x->flags = V4L2_FMT_FLAG_COMPRESSED | V4L2_FMT_FLAG_CONTINUOUS_BYTESTREAM;
  strscpy(x->description, "H.264", sizeof(x->description));
  return 0;
 case 1:
  x->pixelformat = V4L2_PIX_FMT_MPEG;
  x->flags = V4L2_FMT_FLAG_COMPRESSED;
  strscpy(x->description, "MPEG-2 TS (H.264, MP2 audio)",
          sizeof(x->description));
  return 0;
 default:
  return -EINVAL;
 }
}

static bool gchd_pixfmt_ok(u32 f)
{
 return f == V4L2_PIX_FMT_H264 || f == V4L2_PIX_FMT_MPEG;
}

u32 gchd_fmt_sizeimage(u32 pixfmt)
{
 return pixfmt == V4L2_PIX_FMT_MPEG ? GCHD_TS_BUF_SIZE : GCHD_MAX_FRAME;
}

static int gchd_enum_framesizes(struct file *f, void *p,
                                struct v4l2_frmsizeenum *s)
{
 struct gchd *d = video_drvdata(f);
 unsigned int i, n = 0;

 if (!gchd_pixfmt_ok(s->pixel_format))
  return -EINVAL;

 if (d->input >= 2) {
  /* Source size, 640x480, 480x360 (GCHD_OUT_* order). */
  if (s->index > GCHD_OUT_480X360)
   return -EINVAL;
  s->type = V4L2_FRMSIZE_TYPE_DISCRETE;
  gchd_analog_out_size(d, s->index, &s->discrete.width,
                       &s->discrete.height);
  return 0;
 }

 if (gchd_hd(d)) {
  /* Source size, then the scaled sizes the source allows. */
  static const u8 order[] = { GCHD_OUT_STANDARD, GCHD_OUT_1280X720,
                              GCHD_OUT_640X480, GCHD_OUT_480X360 };

  u32 sw, sh;

  /* Before detection the source size is the nominal one: not twice. */
  gchd_hd_out_size(d, GCHD_OUT_STANDARD, &sw, &sh);
  for (i = 0; i < ARRAY_SIZE(order); ++i) {
   u32 w, h;

   if (i && gchd_hd_out_of(d, order[i]) != order[i])
    continue;
   gchd_hd_out_size(d, order[i], &w, &h);
   if (i && w == sw && h == sh)
    continue;
   if (n++ == s->index) {
    s->type = V4L2_FRMSIZE_TYPE_DISCRETE;
    s->discrete.width = w;
    s->discrete.height = h;
    return 0;
   }
  }
  return -EINVAL;
 }

 for (i = 0; i < ARRAY_SIZE(gchd_modes); ++i) {
  if (!gchd_mode_allowed(d, &gchd_modes[i]))
   continue;
  if (n++ == s->index) {
   s->type = V4L2_FRMSIZE_TYPE_DISCRETE;
   s->discrete.width = gchd_modes[i].width;
   s->discrete.height = gchd_modes[i].height;
   return 0;
  }
 }
 return -EINVAL;
}

static int gchd_enum_frameintervals(struct file *f, void *p,
                                    struct v4l2_frmivalenum *v)
{
 struct gchd *d = video_drvdata(f);
 const struct gchd_mode *m;
 unsigned int i;

 if (!gchd_pixfmt_ok(v->pixel_format))
  return -EINVAL;

 if (d->input >= 2) {
  /* Encoded frame rate: 30000/1001 (60 Hz family) or 25 (50 Hz). */
  bool pal = gchd_std_is_50hz(gchd_analog_std(d));

  if (v->index != 0 ||
      !((v->width == 720 && (v->height == 480 || v->height == 576)) ||
        (v->width == 640 && v->height == 480) ||
        (v->width == 480 && v->height == 360)))
   return -EINVAL;
  if (v->width == 720)
   pal = v->height == 576;
  v->type = V4L2_FRMIVAL_TYPE_DISCRETE;
  v->discrete.numerator = pal ? 1 : 1001;
  v->discrete.denominator = pal ? 25 : 30000;
  return 0;
 }

 if (gchd_hd(d)) {
  u8 out = gchd_hd_out_of(d, gchd_hd_out_for(v->width, v->height));
  u32 w, h;

  gchd_hd_out_size(d, out, &w, &h);
  if (v->index != 0 || w != v->width || h != v->height)
   return -EINVAL;
  v->type = V4L2_FRMIVAL_TYPE_DISCRETE;
  gchd_hd_fps(d, out, &v->discrete.denominator, &v->discrete.numerator);
  return 0;
 }

 m = NULL;
 for (i = 0; i < ARRAY_SIZE(gchd_modes); ++i) {
  if (gchd_modes[i].width == v->width &&
      gchd_modes[i].height == v->height &&
      gchd_mode_allowed(d, &gchd_modes[i])) {
   m = &gchd_modes[i];
   break;
  }
 }
 if (!m || v->index != 0)
  return -EINVAL;

 v->type = V4L2_FRMIVAL_TYPE_DISCRETE;
 v->discrete.numerator = m->fps_den;
 v->discrete.denominator = m->fps_num;
 return 0;
}

static int gchd_gfmt(struct file*f,void*p,struct v4l2_format*x)
{
 struct gchd*d=video_drvdata(f);

 /*
  * Composite and S-video: the size follows the source (buffers have a fixed
  * size for both): the configured mode, else the standard detected last. A
  * capture allocates its buffers before detection, so the negotiated size
  * alone stays at the nominal one.
  */
 if (d->input >= 2)
  gchd_analog_out_size(d, d->analog_out, &d->width, &d->height);
 else if (gchd_hd(d))
  gchd_hd_out_size(d, gchd_hd_out(d), &d->width, &d->height);
 x->fmt.pix.width=d->width;x->fmt.pix.height=d->height;
 x->fmt.pix.pixelformat=d->pixfmt;
 /* Analog inputs are always encoded interlaced (also 240p/288p). */
 x->fmt.pix.field=gchd_field(d);
 x->fmt.pix.sizeimage=d->sizeimage;
 x->fmt.pix.colorspace=V4L2_COLORSPACE_REC709;
 return 0;
}

/*
 * Adjust a requested format to one the current input can deliver.
 * Composite and S-video always deliver interlaced 720x480 or 720x576.
 * For HDMI and component the closest allowed mode is chosen; an unknown
 * size falls back to the negotiated one. Returns the mode for digital
 * inputs, or NULL for analog inputs.
 */
static void gchd_adjust_fmt(struct gchd *d, struct v4l2_pix_format *pix)
{
 if (!gchd_pixfmt_ok(pix->pixelformat))
  pix->pixelformat = V4L2_PIX_FMT_H264;
 if (d->input >= 2) {
  /* 640x480 and 480x360 are scaled outputs; any other size is the source size. */
  u8 out = gchd_analog_out_for(pix->width, pix->height);

  gchd_analog_out_size(d, out, &pix->width, &pix->height);
  pix->field = out == GCHD_OUT_STANDARD ? V4L2_FIELD_INTERLACED_TB :
                                          V4L2_FIELD_NONE;
 } else {
  /* HDMI/component: an output size the source allows; the mode is detected. */
  u8 out = gchd_hd_out_of(d, gchd_hd_out_for(pix->width, pix->height));
  u32 w, h;

  gchd_hd_out_size(d, out, &w, &h);
  pix->width = w;
  pix->height = h;
  pix->field = out != GCHD_OUT_STANDARD || !gchd_hd_src_interlaced(d) ?
               V4L2_FIELD_NONE : V4L2_FIELD_INTERLACED;
 }
 pix->bytesperline = 0;
 pix->sizeimage = gchd_fmt_sizeimage(pix->pixelformat);
 pix->colorspace = V4L2_COLORSPACE_REC709;
}


/*
 * Output size of the selected input (composite/S-video or component); the
 * bitrate settings of the new output mode are used (control handler lock:
 * they are control values).
 */
static void gchd_set_out(struct gchd *d, u8 out)
{
 u8 *cur = gchd_hd(d) ? &d->hd_out : &d->analog_out;

 if (out == *cur)
  return;
 mutex_lock(d->ctrls.lock);
 *cur = out;
 gchd_bitrate_range_locked(d);
 mutex_unlock(d->ctrls.lock);
}

/*
 * A device that no longer answers (its stop sequence failed, e.g. the
 * state reads 0xffff) is reset on the USB bus: as after unplugging it, the
 * driver is bound again and loads the firmware at the next capture; the
 * remembered settings stay. At most one reset a minute, so a device that
 * fails again right away is not reset in a loop.
 */
void gchd_reset_unresponsive(struct gchd *d)
{
 static unsigned long last;
 unsigned long now = jiffies;

 if (d->disconnected)
  return;
 if (last && time_before(now, last + 60 * HZ)) {
  dev_err(&d->intf->dev,
          "device not responding again; unplug it and plug it in again\n");
  return;
 }
 last = now;
 d->unresponsive = true;
 dev_warn(&d->intf->dev, "device not responding; resetting it\n");
 usb_queue_reset_device(d->intf);
}

static int gchd_sfmt(struct file*f,void*p,struct v4l2_format*x)
{
 struct gchd*d=video_drvdata(f);

 if (vb2_is_busy(&d->vbq)) {
  u8 out;

  /*
   * While buffers exist (any file handle): another output size is applied
   * to the running capture by an encoder restart (mode worker); the
   * negotiated format of the buffers stays.
   */
  if (x->fmt.pix.pixelformat != d->pixfmt)
   return -EBUSY;
  if (gchd_hd(d)) {
   /* HDMI/component: the new output size by an encoder restart. */
   out = gchd_hd_out_for(x->fmt.pix.width, x->fmt.pix.height);
   if (out != d->hd_out) {
    gchd_mark(d, "request output %ux%u", x->fmt.pix.width, x->fmt.pix.height);
    gchd_set_out(d, out);
    gchd_settings_save(d);
    if (d->streaming)
     mod_delayed_work(system_wq, &d->mode_work, 0);
   }
   return gchd_gfmt(f, p, x);
  }
  out = gchd_analog_out_for(x->fmt.pix.width, x->fmt.pix.height);
  if (out != d->analog_out) {
   gchd_mark(d, "request output %ux%u", x->fmt.pix.width, x->fmt.pix.height);
   gchd_set_out(d, out);
   gchd_settings_save(d);
   if (d->streaming)
    mod_delayed_work(system_wq, &d->mode_work, 0);
  }
  return gchd_gfmt(f, p, x);
 }

 if (gchd_hd(d))
  gchd_set_out(d, gchd_hd_out_for(x->fmt.pix.width, x->fmt.pix.height));
 gchd_adjust_fmt(d, &x->fmt.pix);
 if (d->input >= 2)
  gchd_set_out(d, gchd_analog_out_for(x->fmt.pix.width, x->fmt.pix.height));
 d->width = x->fmt.pix.width;
 d->height = x->fmt.pix.height;
 d->pixfmt = x->fmt.pix.pixelformat;
 d->sizeimage = gchd_fmt_sizeimage(d->pixfmt);
 gchd_settings_save(d);
 return gchd_gfmt(f,p,x);
}

static int gchd_tryfmt(struct file*f,void*p,struct v4l2_format*x)
{
 gchd_adjust_fmt(video_drvdata(f), &x->fmt.pix);
 return 0;
}

static int gchd_g_parm(struct file *f, void *p, struct v4l2_streamparm *a)
{
 struct gchd *d = video_drvdata(f);
 struct v4l2_fract *t = &a->parm.capture.timeperframe;

 if (a->type != V4L2_BUF_TYPE_VIDEO_CAPTURE)
  return -EINVAL;
 memset(&a->parm.capture, 0, sizeof(a->parm.capture));
 a->parm.capture.capability = V4L2_CAP_TIMEPERFRAME;
 /* Buffers used by read() (vb2 file I/O). */
 a->parm.capture.readbuffers = 2;
 if (d->input >= 2) {
  bool pal = d->input_height ? d->input_height == 576 :
                               gchd_std_is_50hz(gchd_analog_std(d));

  t->numerator = pal ? 1 : 1001;
  t->denominator = pal ? 25 : 30000;
 } else if (gchd_hd(d)) {
  gchd_hd_fps(d, gchd_hd_out(d), &t->denominator, &t->numerator);
 } else if (d->input_fps_num && d->input_fps_den) {
  t->numerator = d->input_fps_den;
  t->denominator = d->input_fps_num;
 } else {
  t->numerator = 1;
  t->denominator = d->height == 576 ? 50 : 60;
 }
 return 0;
}

/* The frame rate follows the source; S_PARM reports the current rate. */
static int gchd_s_parm(struct file *f, void *p, struct v4l2_streamparm *a)
{
 return gchd_g_parm(f, p, a);
}

static int gchd_subscribe_event(struct v4l2_fh *fh,
                                const struct v4l2_event_subscription *sub)
{
 if (sub->type != V4L2_EVENT_SOURCE_CHANGE &&
     sub->type != V4L2_EVENT_CTRL)
  return -EINVAL;
 if (sub->type == V4L2_EVENT_CTRL)
  return v4l2_ctrl_subscribe_event(fh, sub);
 return v4l2_event_subscribe(fh, sub, 8, NULL);
}

/* VIDIOC_LOG_STATUS: the input, the source, the output and the controls. */
static int gchd_log_status(struct file *f, void *p)
{
 static const char * const names[] = { "HDMI", "Component", "Composite", "S-Video" };
 struct gchd *d = video_drvdata(f);
 struct device *dev = &d->intf->dev;
 u32 in = READ_ONCE(d->input);

 if (in > 3)
  return -EINVAL;
 if (READ_ONCE(d->signal_present))
  dev_info(dev, "input %s: source %ux%u%s, %u/%u frames per second\n",
           names[in], d->input_width, d->input_height,
           d->input_interlaced ? "i" : "p", d->input_fps_num,
           d->input_fps_den);
 else
  dev_info(dev, "input %s: no signal\n", names[in]);
 dev_info(dev, "output %ux%u %s, %s\n", d->width, d->height,
          d->pixfmt == V4L2_PIX_FMT_MPEG ? "MPEG-TS" : "H.264",
          READ_ONCE(d->capture_active) ? "capturing" : "not capturing");
 v4l2_ctrl_handler_log_status(&d->ctrls, d->v4l2_dev.name);
 return 0;
}

static const struct v4l2_ioctl_ops gchd_ioctl={
 .vidioc_querycap=gchd_querycap,
 .vidioc_enum_fmt_vid_cap=gchd_enum,
 .vidioc_enum_framesizes=gchd_enum_framesizes,
 .vidioc_enum_frameintervals=gchd_enum_frameintervals,
 .vidioc_enum_input=gchd_enuminput,
 .vidioc_g_std=gchd_g_std,.vidioc_s_std=gchd_s_std,.vidioc_querystd=gchd_querystd,
 .vidioc_g_input=gchd_ginput,.vidioc_s_input=gchd_sinput,
 .vidioc_g_fmt_vid_cap=gchd_gfmt,.vidioc_s_fmt_vid_cap=gchd_sfmt,
.vidioc_try_fmt_vid_cap=gchd_tryfmt,
 .vidioc_g_parm=gchd_g_parm,.vidioc_s_parm=gchd_s_parm,
 .vidioc_query_dv_timings=gchd_query_dv_timings,
 .vidioc_g_dv_timings=gchd_g_dv_timings,.vidioc_s_dv_timings=gchd_s_dv_timings,
 .vidioc_dv_timings_cap=gchd_dv_timings_cap,
 .vidioc_enum_dv_timings=gchd_enum_dv_timings,
 .vidioc_reqbufs=vb2_ioctl_reqbufs,.vidioc_querybuf=vb2_ioctl_querybuf,
 .vidioc_qbuf=vb2_ioctl_qbuf,.vidioc_dqbuf=vb2_ioctl_dqbuf,
 .vidioc_streamon=vb2_ioctl_streamon,.vidioc_streamoff=vb2_ioctl_streamoff,
 .vidioc_subscribe_event=gchd_subscribe_event,
 .vidioc_log_status=gchd_log_status,
 .vidioc_unsubscribe_event=v4l2_event_unsubscribe
};

static int gchd_fop_open(struct file *file)
{
 struct gchd *d = video_drvdata(file);
 int r = 0;

 /* Protect the embedded video_device/driver state against unplug races. */
 kref_get(&d->refcount);
 if (gchd_vb2_fops.open) {
  r = gchd_vb2_fops.open(file);
  if (r) {
   kref_put(&d->refcount, gchd_release_ref);
   return r;
  }
 }

 gchd_dbg(&d->intf->dev,
          "GCHD lifecycle: V4L2 open requested by pid=%d comm=%s\n",
          task_pid_nr(current), current->comm);

 mutex_lock(&d->users_lock);
 if (d->disconnected) {
  r = -ENODEV;
 } else {
  /*
   * Opening the node only grants access to its V4L2 metadata and controls.
   * It must not boot hardware or start input detection: udev/v4l_id and
   * desktop media services routinely open nodes just to identify them.
   * The first STREAMON performs the ONLINE/POWER_OFF -> INITIALIZATION transition.
   */
  d->open_count++;
 }
 mutex_unlock(&d->users_lock);

 if (r && gchd_vb2_fops.release)
  gchd_vb2_fops.release(file);
 if (r)
  kref_put(&d->refcount, gchd_release_ref);
 return r;
}

static int gchd_fop_release(struct file *file)
{
 struct gchd *d = video_drvdata(file);
 int r = 0;

 /* VB2 releases userspace buffers; hardware remains initialized on close. */
 if (gchd_vb2_fops.release)
  r = gchd_vb2_fops.release(file);

 mutex_lock(&d->users_lock);
 if (d->open_count)
  d->open_count--;

 if (!d->open_count && !d->disconnected) {
  WRITE_ONCE(d->detect_requested, false);
  WRITE_ONCE(d->streaming, false);

  /* Never wait for work while holding lifecycle_lock: the worker takes it. */
  cancel_delayed_work_sync(&d->detect_work);
  cancel_delayed_work_sync(&d->mode_work);
  mutex_lock(&d->lifecycle_lock);
  gchd_retry_reset(d);

  /*
   * Closing the last V4L2 handle ends the capture session: the stream is
   * stopped (START -> NULL -> STOP, with the receive queue still running,
   * then RX joined). The device stays initialized with the encoder
   * loaded between captures; the full
   * shutdown (processor off, IDLE, RESET) runs only when the driver lets
   * go of the device (gchd_disconnect()). Closes without a capture (e.g.
   * v4l2-ctl) send nothing.
   */
  if (d->hw_initialized && (d->rx_thread || READ_ONCE(d->capture_active))) {
   int stop_r = gchd_capture_stop(d);

   if (stop_r) {
    gchd_dbg(&d->intf->dev, "capture stop on last close failed: %d\n",
             stop_r);
    gchd_set_lifecycle(d, GCHD_ERROR);
    gchd_reset_unresponsive(d);
   }
  } else if (d->rx_thread) {
   kthread_stop(d->rx_thread);
   d->rx_thread = NULL;
  }

  /*
   * The last detection stays valid (the input's status), and HDMI and
   * component stay set up: neither a close nor a stream stop changes
   * their front end. Composite and S-video prepare their decoder again,
   * as before (the next capture starts from the default route).
   */
  if (d->input >= 2)
   d->input_detect_prepared = false;
  WRITE_ONCE(d->capture_active, false);
  WRITE_ONCE(d->start_pending, false);
  d->input_configured = false;
  d->input_routed = false;
  d->hdmi_rx_ready = false;
  d->input_prepared = false;
  /* encoder_started is kept: the encoder stays loaded (STOP). */
  gchd_ring_free(&d->ring); WRITE_ONCE(d->wait_sps, true); d->ts_out_len = 0; WRITE_ONCE(d->wait_pat, true); d->ts_base_valid = false;
  d->ts_partial_len = 0;
  mutex_unlock(&d->lifecycle_lock);
 }
 mutex_unlock(&d->users_lock);
 kref_put(&d->refcount, gchd_release_ref);
 return r;
}

static void gchd_vdev_release(struct video_device *vdev)
{
 struct gchd *d = container_of(vdev, struct gchd, vdev);

 kref_put(&d->refcount, gchd_release_ref);
}

int gchd_v4l2_register(struct gchd*d)
{
 int r=v4l2_device_register(&d->intf->dev,&d->v4l2_dev);if(r)return r;
 v4l2_ctrl_handler_init(&d->ctrls,7);
 /* Control defaults are the remembered settings (gchd_settings_load()). */
 {
  d->ctrl_bitrate = v4l2_ctrl_new_std(&d->ctrls,&gchd_ctrl_ops,V4L2_CID_MPEG_VIDEO_BITRATE,32000,40000000,1000,
                    gchd_ctrl_bitrate_value(d));
  if (d->ctrl_bitrate)
   d->ctrl_bitrate->flags |= V4L2_CTRL_FLAG_VOLATILE |
                             V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;
  d->ctrl_mode = v4l2_ctrl_new_std_menu(&d->ctrls,&gchd_ctrl_ops,V4L2_CID_MPEG_VIDEO_BITRATE_MODE,
   V4L2_MPEG_VIDEO_BITRATE_MODE_CBR,0,d->bitrate_mode);
  {
   struct v4l2_ctrl *power = v4l2_ctrl_new_std(&d->ctrls, &gchd_ctrl_ops,
                                               V4L2_CID_DV_RX_POWER_PRESENT, 0, 1, 0, 0);

   if (power)
    power->flags |= V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_READ_ONLY;
  }
 }
 {
  static const struct v4l2_ctrl_config stretch_cfg = {
   .ops = &gchd_ctrl_ops,
   .id = V4L2_CID_GCHD_STRETCH,
   .name = "Stretch SD Input",
   .type = V4L2_CTRL_TYPE_BOOLEAN,
   .min = 0, .max = 1, .step = 1,
  };
  static const struct v4l2_ctrl_config level31_cfg = {
   .ops = &gchd_ctrl_ops,
   .id = V4L2_CID_GCHD_LEVEL31,
   .name = "H.264 Level 3.1",
   .type = V4L2_CTRL_TYPE_BOOLEAN,
   .min = 0, .max = 1, .step = 1,
  };
  static const char * const range_menu[] = { "Standard", "Expanded", NULL };
  static const struct v4l2_ctrl_config range_cfg = {
   .ops = &gchd_ctrl_ops,
   .id = V4L2_CID_GCHD_HDMI_RANGE,
   .name = "HDMI Color Range",
   .type = V4L2_CTRL_TYPE_MENU,
   .max = 1,
   .qmenu = range_menu,
  };
  struct v4l2_ctrl_config cfg = stretch_cfg;

  cfg.def = d->stretch;
  v4l2_ctrl_new_custom(&d->ctrls, &cfg, NULL);
  cfg = level31_cfg;
  cfg.def = d->level31;
  d->ctrl_level31 = v4l2_ctrl_new_custom(&d->ctrls, &cfg, NULL);
  static const struct v4l2_ctrl_config gain_cfg = {
   .ops = &gchd_ctrl_ops,
   .id = V4L2_CID_GCHD_AUDIO_GAIN,
   .name = "Analog Audio Gain (dB)",
   .type = V4L2_CTRL_TYPE_INTEGER,
   .min = -12, .max = 12, .step = 1,
  };

  cfg = range_cfg;
  cfg.def = d->hdmi_range;
  v4l2_ctrl_new_custom(&d->ctrls, &cfg, NULL);
  cfg = gain_cfg;
  cfg.def = d->audio_gain;
  v4l2_ctrl_new_custom(&d->ctrls, &cfg, NULL);
  v4l2_ctrl_new_std(&d->ctrls, &gchd_ctrl_ops, V4L2_CID_BRIGHTNESS,
                    -100, 100, 1, d->brightness);
  v4l2_ctrl_new_std(&d->ctrls, &gchd_ctrl_ops, V4L2_CID_CONTRAST,
                    -100, 100, 1, d->contrast);
  v4l2_ctrl_new_std(&d->ctrls, &gchd_ctrl_ops, V4L2_CID_SATURATION,
                    -100, 100, 1, d->saturation);
  d->ctrl_hue = v4l2_ctrl_new_std(&d->ctrls, &gchd_ctrl_ops, V4L2_CID_HUE,
                                  -180, 180, 1, d->hue);
 }
 if(d->ctrls.error){r=d->ctrls.error;goto err;}
 gchd_hue_active(d); /* the remembered standard of the input at load */
 gchd_level31_active(d);
 memset(&d->vbq,0,sizeof(d->vbq));d->vbq.type=V4L2_BUF_TYPE_VIDEO_CAPTURE;d->vbq.io_modes=VB2_MMAP|VB2_READ;d->vbq.timestamp_flags=V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;d->vbq.dev=&d->intf->dev;
 d->vbq.drv_priv=d;d->vbq.buf_struct_size=sizeof(struct gchd_buffer);d->vbq.ops=&gchd_vb2_ops;d->vbq.mem_ops=&vb2_vmalloc_memops;d->vbq.lock=&d->lock;
 r=vb2_queue_init(&d->vbq);if(r)goto err;
 strscpy(d->vdev.name,d->family == GCHD_FAMILY_HDNEW ? "Elgato Game Capture HD (HDNew)" : "Elgato Game Capture HD",sizeof(d->vdev.name));d->vdev.v4l2_dev=&d->v4l2_dev;d->vdev.release=video_device_release_empty;
 gchd_fops = gchd_vb2_fops;
 gchd_fops.open = gchd_fop_open;
 gchd_fops.release = gchd_fop_release;
 d->vdev.tvnorms=GCHD_ANALOG_STDS;d->vdev.fops=&gchd_fops;d->vdev.ioctl_ops=&gchd_ioctl;d->vdev.queue=&d->vbq;d->vdev.lock=&d->lock;
 d->vdev.ctrl_handler=&d->ctrls;d->vdev.device_caps=V4L2_CAP_VIDEO_CAPTURE|V4L2_CAP_STREAMING|V4L2_CAP_READWRITE;video_set_drvdata(&d->vdev,d);
 r=video_register_device(&d->vdev,VFL_TYPE_VIDEO,-1);if(r)goto err;
 /*
  * The node holds a reference until its last user is gone: an open that
  * passed the registration check while the device was unplugged still
  * finds the device.
  */
 kref_get(&d->refcount);
 d->vdev.release = gchd_vdev_release;
 gchd_update_tvnorms(d);
 return 0;
err:v4l2_ctrl_handler_free(&d->ctrls);v4l2_device_unregister(&d->v4l2_dev);return r;
}
/*
 * The controls are freed with the last reference (gchd_release_ref()).
 * Programs that wait for a buffer (read(), VIDIOC_DQBUF) or an event
 * (poll()) are woken: the node is gone, their next call fails.
 */
void gchd_v4l2_unregister(struct gchd *d)
{
 struct v4l2_fh *fh;
 unsigned long flags;

 video_unregister_device(&d->vdev);
 vb2_queue_error(&d->vbq);
 spin_lock_irqsave(&d->vdev.fh_lock, flags);
 list_for_each_entry(fh, &d->vdev.fh_list, list)
  wake_up_all(&fh->wait);
 spin_unlock_irqrestore(&d->vdev.fh_lock, flags);
 v4l2_device_unregister(&d->v4l2_dev);
}

