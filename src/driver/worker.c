// SPDX-License-Identifier: GPL-2.0
/* Workers: capture stop, source detection, mode and settings changes while capturing. */
#include "gchd_core.h"

/*
 * Leave START with the bulk-IN receive queue still running, so the device can
 * flush its output during NULL and STOP, then join the RX thread.
 */
int gchd_capture_stop(struct gchd *d)
{
 int r;

 WRITE_ONCE(d->stop_pending, true);
 r = gchd_stream_stop(d);
 if (d->rx_thread) {
  kthread_stop(d->rx_thread);
  d->rx_thread = NULL;
 }
 WRITE_ONCE(d->stop_pending, false);
 return r;
}

/*
 * A failed step of a capture setup that the workers retry (detection,
 * configuration, START, a mode change): normal while a source locks or
 * changes, so only with debug. A capture that still fails after 10 s of
 * retries is warned about once; its recovery is normal operation again
 * (debug only).
 */
#define GCHD_RETRY_WARN_MS 10000

void gchd_retry_failed(struct gchd *d, const char *what, int r)
{
 if (!d->retry_failures++)
  d->retry_since = jiffies;
 if (!d->retry_warned &&
     time_after(jiffies, d->retry_since + msecs_to_jiffies(GCHD_RETRY_WARN_MS))) {
  d->retry_warned = true;
  dev_warn(&d->intf->dev,
           "capture keeps failing (%s: %d, %u attempts); still retrying\n",
           what, r, d->retry_failures);
 } else {
  gchd_dbg(&d->intf->dev, "%s failed: %d; retrying\n", what, r);
 }
}

void gchd_retry_reset(struct gchd *d)
{
 if (d->retry_warned)
  gchd_dbg(&d->intf->dev, "capture running again after %u attempts\n",
           d->retry_failures);
 d->retry_failures = 0;
 d->retry_warned = false;
}

void gchd_detection_worker(struct work_struct *work)
{
 struct gchd *d = container_of(to_delayed_work(work), struct gchd,
                               detect_work);
 int r = 0;

 mutex_lock(&d->lifecycle_lock);
 if (d->disconnected || !READ_ONCE(d->hw_initialized) ||
     !READ_ONCE(d->detect_requested))
  goto out;

 gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
 dev_dbg(&d->intf->dev, "source detection started: input=%u streaming=%u\n",
          READ_ONCE(d->input), READ_ONCE(d->streaming));

 /* Only the RX thread may own bulk-IN while START is active. */
 if (d->rx_thread || READ_ONCE(d->capture_active)) {
  /*
   * When the analog source changed mode, the encoder gets no pictures and
   * NULL does not complete; prepare the new mode first, as on a mode change.
   */
  if (READ_ONCE(d->capture_active) && d->input >= 2 &&
      d->input_height == 480 && d->input_configured) {
   bool interlaced;

   if (!gchd_input_read_analog_mode(d, &interlaced) &&
       interlaced != d->input_interlaced) {
    gchd_dbg(&d->intf->dev,
             "redetection: source is now %s; preparing before stop\n",
             interlaced ? "480i" : "240p");
    gchd_analog_mode_pre_stop(d, interlaced);
   }
  }
  r = gchd_capture_stop(d);
  if (r) {
   /*
    * Keep capture_active set so the next pass retries the stop even though
    * the RX thread has already been joined. Do not probe/configure while the
    * device may still be in START.
    */
   gchd_retry_failed(d, "redetection: stream stop", r);
   goto retry;
  }
  WRITE_ONCE(d->capture_active, false);

  /*
   * Stop transport and return to the stopped state without re-running
   * hardware init.
   * Keep the encoder firmware running: restarting it after an input change
   * fails with -EINVAL.
   */
  gchd_ring_free(&d->ring); WRITE_ONCE(d->wait_sps, true); d->ts_out_len = 0; WRITE_ONCE(d->wait_pat, true); d->ts_base_valid = false;
  d->ts_partial_len = 0;
  r = gchd_return_to_stop(d);
  if (r) {
   WRITE_ONCE(d->signal_present, false);
   gchd_retry_failed(d, "redetection: stop", r);
   goto retry;
  }
  d->input_configured = false;
  d->input_prepared = false;
 }

 if (d->input_configured && !READ_ONCE(d->signal_present)) {
  /*
   * Signal-loss notification can race with detector work. Invalidate the old
   * timing and return to the stopped state without resetting/reloading the device. Keep
   * the configured marker until the stop succeeds so a failed transition is
   * retried before any new source probe.
   */
  r = gchd_return_to_stop(d);
  if (r) {
   gchd_retry_failed(d, "redetection: stop after signal loss", r);
   goto retry;
  }
  d->input_configured = false;
  d->input_prepared = false;
 }
 if (!d->input_configured) {
  /*
   * Run connector preparation only after any previous capture has been
   * stopped and the device is back in the stopped state. The setup helper is idempotent
   * for the current input and stays complete across no-source retries.
   */
  if (!d->input_detect_prepared) {
   gchd_set_lifecycle(d, GCHD_GENERAL_INPUT_SETUP);
   r = gchd_prepare_input_detection(d);
   if (r) {
    gchd_retry_failed(d, "general input setup", r);
    goto retry;
   }
  }
  gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
  /*
   * Detection must precede configuration. Do not run the encoder-start
   * handshake against a no-signal input: on HDNew this repeatedly fails
   * with -EINVAL and leaves retries in a bad lifecycle state.
   */
  r = gchd_probe_video_source(d);
  if (r == -ENOLINK) {
   gchd_dbg_ratelimited(&d->intf->dev, "no signal on input=%u; retrying detection\n",
            READ_ONCE(d->input));
   /* No source is a state, not a failure. */
   gchd_retry_reset(d);
   d->input_prepared = false;
   goto retry;
  }
  if (r) {
   gchd_retry_failed(d, "signal probe", r);
   d->input_prepared = false;
   goto retry;
  }

  d->input_prepared = true;
  gchd_mark(d, "source detected");
  gchd_dbg(&d->intf->dev,
           "signal detected: input=%u mode=%ux%u fps=%u/%u interlaced=%u\n",
           d->input, d->input_width, d->input_height, d->input_fps_num,
           d->input_fps_den, d->input_interlaced);
  /*
   * The detected mode is another output mode (HDMI/component: its own
   * bitrate range), also without a capture (e.g. after VIDIOC_S_INPUT).
   */
  gchd_bitrate_range(d);

  /*
   * No capture wanted (a program only asked for the inputs or selected
   * one, e.g. a settings window): the source is known (the input reports
   * it), nothing is configured or started. The first capture detects
   * and configures it.
   */
  if (!READ_ONCE(d->streaming)) {
   WRITE_ONCE(d->detect_requested, false);
   d->input_prepared = false;
   gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
   goto out;
  }

  gchd_set_lifecycle(d, GCHD_SOURCE_FORMAT_CONFIGURATION);
  r = gchd_input_configure_idle(d);
  if (r) {
   if (r != -ENOLINK) {
    gchd_retry_failed(d, "input configuration", r);
    /*
     * Configuration began from the stopped state and has not issued START.
     * Re-probe and retry setup.
     */
    d->input_configured = false;
    d->input_prepared = false;
    WRITE_ONCE(d->signal_present, false);
   }
   goto retry;
  }
 }

 if (READ_ONCE(d->signal_present)) {
  struct v4l2_event ev = { .type = V4L2_EVENT_SOURCE_CHANGE };

  gchd_set_negotiated(d, d->input_width, d->input_height);
  ev.id = d->input;
  ev.u.src_change.changes = V4L2_EVENT_SRC_CH_RESOLUTION;
  v4l2_event_queue(&d->vdev, &ev);

  if (!READ_ONCE(d->capture_active)) {
   /*
    * Capture starts automatically once a source is configured. V4L2
    * STREAMON only controls delivery into queued buffers.
    */
   r = gchd_input_check_mode(d);
   if (r) {
    d->input_configured = false;
    d->input_prepared = false;
    WRITE_ONCE(d->signal_present, false);
    gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
    schedule_delayed_work(&d->detect_work, msecs_to_jiffies(50));
    goto out;
   }
   gchd_set_lifecycle(d, GCHD_CAPTURE_START);
   d->last_video_jiffies = jiffies;
   WRITE_ONCE(d->start_pending, true);
   reinit_completion(&d->rx_ready);
   WRITE_ONCE(d->rx_setup_status, -EINPROGRESS);
   d->rx_thread = kthread_run(gchd_rx, d, "gchd-rx");
   if (IS_ERR(d->rx_thread)) {
    r = PTR_ERR(d->rx_thread);
    d->rx_thread = NULL;
    WRITE_ONCE(d->start_pending, false);
    goto retry;
   }
   if (!wait_for_completion_timeout(&d->rx_ready, msecs_to_jiffies(2000))) {
    r = -ETIMEDOUT;
    kthread_stop(d->rx_thread);
    d->rx_thread = NULL;
    WRITE_ONCE(d->start_pending, false);
    gchd_retry_failed(d, "bulk-IN queue setup", r);
    goto retry;
   }
   r = READ_ONCE(d->rx_setup_status);
   if (r) {
    kthread_stop(d->rx_thread);
    d->rx_thread = NULL;
    WRITE_ONCE(d->start_pending, false);
    gchd_retry_failed(d, "bulk-IN queue setup", r);
    goto retry;
   }

   r = gchd_input_start(d);
   d->last_video_jiffies = jiffies;
   WRITE_ONCE(d->start_pending, false);
   if (r) {
    int start_error = r;
    int idle_error;

    kthread_stop(d->rx_thread);
    d->rx_thread = NULL;

    /*
     * A failed START must not leave the cached "configured + signal present"
     * flags set: that would make the next detection pass skip configuration
     * and never attempt capture again. Return to the stopped state before allowing the
     * detector to probe or configure the input again.
     */
    idle_error = gchd_return_to_stop(d);
    WRITE_ONCE(d->capture_active, false);
    if (idle_error) {
     gchd_set_lifecycle(d, GCHD_ERROR);
     dev_err(&d->intf->dev,
             "capture start failed: %d; recovery to stopped state failed: %d\n",
             start_error, idle_error);
     goto out;
    }

    d->input_configured = false;
    d->input_prepared = false;
    WRITE_ONCE(d->signal_present, false);
    gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
    gchd_retry_failed(d, "capture start", start_error);
    /* Avoid hammering START if the state transition timed out. */
    schedule_delayed_work(&d->detect_work, msecs_to_jiffies(1000));
    goto out;
   }
   WRITE_ONCE(d->capture_active, true);
   gchd_set_lifecycle(d, GCHD_STREAMING);
   gchd_retry_reset(d);
   if ((d->input >= 2 &&
        (d->input_height == 480 || d->input_height == 576)) ||
       gchd_hd(d)) {
    d->comp_mode_mismatch = 0;
    WRITE_ONCE(d->nosignal_polls, 0);
    schedule_delayed_work(&d->mode_work, msecs_to_jiffies(250));
   }
  }
 }

retry:
 /* Without a capture one pass is enough (the input's status). */
 if (!READ_ONCE(d->streaming) && !READ_ONCE(d->capture_active))
  WRITE_ONCE(d->detect_requested, false);
 if ((r || !READ_ONCE(d->signal_present)) &&
     !d->disconnected && READ_ONCE(d->detect_requested))
  /*
   * The documented composite/S-video FA/F5 idle cycle is approximately
   * 50 ms. Keep analog source detection responsive without changing the
   * HDMI/component retry cadence.
   */
  schedule_delayed_work(&d->detect_work,
                        msecs_to_jiffies(d->input >= 2 ? 50 : 250));

out:
 mutex_unlock(&d->lifecycle_lock);
}

void gchd_mode_workfn(struct work_struct *work)
{
 struct gchd *d = container_of(to_delayed_work(work), struct gchd,
                               mode_work);
 struct v4l2_event ev = { .type = V4L2_EVENT_SOURCE_CHANGE };
 bool target_interlaced = false;
 bool family_change = false;
 bool output_change = false;
 bool family_hold = false;
 const char *stage = "family check";
 int r = 0;

 mutex_lock(&d->lifecycle_lock);
 /* Picture settings (color conversion on HDMI/component, decoder on
  * composite/S-video), HDMI color range, analog audio gain: no restart. */
 if (READ_ONCE(d->csc_dirty) && !d->disconnected &&
     READ_ONCE(d->capture_active) && d->input_configured) {
  WRITE_ONCE(d->csc_dirty, false);
  r = gchd_hd(d) ? gchd_csc_update(d) : gchd_dec_picture(d);
  if (r)
   dev_warn(&d->intf->dev, "color conversion update failed: %d\n", r);
 }
 if (READ_ONCE(d->audio_dirty) && !d->disconnected &&
     READ_ONCE(d->capture_active) && d->input_configured && d->input >= 1) {
  WRITE_ONCE(d->audio_dirty, false);
  r = gchd_audio_put(d);
  if (r)
   dev_warn(&d->intf->dev, "audio gain update failed: %d\n", r);
 }
 /*
  * HDMI/component: a new output size or changed encoder settings restart
  * the encoder; the source mode itself is followed by the detection.
  */
 if (gchd_hd(d)) {
  if (d->disconnected || !READ_ONCE(d->capture_active) ||
      !d->input_configured || !READ_ONCE(d->signal_present))
   goto out;
  if (d->out_active == gchd_out_target(d) && !READ_ONCE(d->enc_dirty)) {
   /*
    * Source mode: another timing on two polls in a row (or no signal)
    * stops the capture; the detection configures the new mode and starts
    * again.
    */
   r = d->input == 0 ? gchd_hdmi_mode_changed(d) :
                       gchd_component_mode_changed(d);
   /*
    * Another mode or no signal on two polls: stop, and the detection
    * configures the source again when there is one. The input reports no signal meanwhile (V4L2_IN_ST_NO_SIGNAL:
    * the OBS source shows a black picture).
    */
   if (r > 0 && ++d->comp_mode_mismatch >= 2) {
    d->comp_mode_mismatch = 0;
    gchd_mark(d, "source mode-change");
    if (r == 2)
     gchd_dbg(&d->intf->dev, "input %u: signal lost; detecting again\n",
              d->input);
    else
     gchd_dbg(&d->intf->dev,
              "%s source mode changed while capturing; detecting again\n",
              d->input == 0 ? "HDMI" : "component");
    WRITE_ONCE(d->signal_present, false);
    WRITE_ONCE(d->detect_requested, true);
    schedule_delayed_work(&d->detect_work, 0);
    goto out;
   }
   if (r <= 0)
    d->comp_mode_mismatch = 0;
   schedule_delayed_work(&d->mode_work, msecs_to_jiffies(750));
   goto out;
  }
  gchd_dbg(&d->intf->dev, "encoder restart: output %u -> %u%s\n",
           d->out_active, gchd_out_target(d),
           READ_ONCE(d->enc_dirty) ? ", settings changed" : "");
  gchd_mark(d, "restart encoder");
  output_change = true;
  goto stop_and_restart;
 }
 if (d->disconnected || !READ_ONCE(d->capture_active) ||
     d->input < 2 ||
     (d->input_height != 480 && d->input_height != 576) ||
     !d->input_configured || !READ_ONCE(d->signal_present))
  goto out;

 /*
  * Selected output size differs from the running one, or encoder settings
  * changed: restart with the new encoder block.
  */
 if (d->out_active != d->analog_out || READ_ONCE(d->enc_dirty)) {
  gchd_dbg(&d->intf->dev, "encoder restart: output %u -> %u%s\n",
           d->out_active, d->analog_out,
           READ_ONCE(d->enc_dirty) ? ", settings changed" : "");
  gchd_mark(d, "restart encoder");
  output_change = true;
  goto stop_and_restart;
 }

 /*
  * Family check. When 0x88:E7 has bit 7 set (decoder re-evaluating the
  * standard; ignored for 1 s after START and after a decoder-only mode
  * change) or 0x88:FA reports the other family on two consecutive polls,
  * stop and configure for the family the decoder reports.
  */
 {
  u8 family, lock, std;

  if (!gchd_input_read_family(d, &family) &&
      !gchd_input_read_lock(d, &lock, &std)) {
   bool other = (family == 6 && d->input_height == 576) ||
                (family == 7 && d->input_height == 480);

   /*
    * No TV system on two polls in a row: the signal is gone (logged
    * once with the debug parameter; the capture resumes when it is back).
    */
   if (family != 6 && family != 7) {
    if (d->nosignal_polls < 2) {
     WRITE_ONCE(d->nosignal_polls, d->nosignal_polls + 1);
     if (d->nosignal_polls == 2)
      gchd_dbg(&d->intf->dev, "input %u: signal lost; detecting again\n",
               d->input);
    }
   } else {
    WRITE_ONCE(d->nosignal_polls, 0);
   }
   if (other)
    ++d->family_mismatch;
   else
    d->family_mismatch = 0;
   if ((std & 0x80) && time_before(jiffies, d->std_hold_until))
    std = 0;
   if ((std & 0x80) || d->family_mismatch >= 2) {
    d->family_mismatch = 0;
    gchd_mark(d, "source family-change");
    gchd_dbg(&d->intf->dev,
             "decoder status changed while capturing (FA=%x CA=%02x E7=%02x); configuring again\n",
             family, lock, std);
    /* No TV system reported: the signal is gone (logged), unless
     * already logged by the polls above. */
    if (family != 6 && family != 7 && d->nosignal_polls < 2)
     gchd_dbg(&d->intf->dev, "input %u: signal lost; detecting again\n",
              d->input);
    family_change = true;
    /*
     * The signal had dropped (reset, power cycle) or the decoder is not
     * locked (console swapped without a detected drop): wait out a 60 Hz
     * start before configuring.
     */
    family_hold = (family != 6 && family != 7) ||
                  (lock != 0x7e && lock != 0x66);
    r = gchd_analog_family_pre_stop(d, family, lock);
    if (r)
     goto restart_failed;
    goto stop_and_restart;
   }
  }
 }

 /* 50 Hz sources: retrigger the back end when its status flag is set. */
 if (d->input_height == 576) {
  r = gchd_analog_poll_backend(d);
  if (r)
   dev_dbg(&d->intf->dev, "back-end poll failed: %d\n", r);
 }

 r = gchd_input_read_analog_mode(d, &target_interlaced);
 if (r == -EAGAIN)
  goto reschedule;
 if (r) {
  dev_dbg(&d->intf->dev, "analog mode poll failed: %d\n", r);
  goto reschedule;
 }
 if (target_interlaced == d->input_interlaced)
  goto reschedule;

 if (d->input_height == 576) {
  /* 576i <-> 288p: decoder only, the encoder keeps running. */
  gchd_mark(d, "source mode-change");
  gchd_dbg(&d->intf->dev, "analog mode change detected: %s -> %s\n",
           d->input_interlaced ? "576i" : "288p",
           target_interlaced ? "576i" : "288p");
  WRITE_ONCE(d->stop_pending, true);
  r = gchd_analog_pal_mode_change(d, target_interlaced);
  d->last_video_jiffies = jiffies;
  WRITE_ONCE(d->stop_pending, false);
  if (r) {
   gchd_retry_failed(d, "analog mode change", r);
   goto reschedule;
  }
  d->input_interlaced = target_interlaced;
  d->std_hold_until = jiffies + msecs_to_jiffies(1000);
  ev.id = d->input;
  ev.u.src_change.changes = V4L2_EVENT_SRC_CH_RESOLUTION;
  v4l2_event_queue(&d->vdev, &ev);
  gchd_dbg(&d->intf->dev, "analog mode now %s\n",
           d->input_interlaced ? "576i" : "288p");
  goto reschedule;
 }

 gchd_mark(d, "source mode-change");
  gchd_dbg(&d->intf->dev, "analog mode change detected: %s -> %s\n",
          d->input_interlaced ? "480i" : "240p",
          target_interlaced ? "480i" : "240p");

 /*
  * Either direction: decoder and neutral back-end setup while still in
  * START, then NULL/STOP, the new back-end table, encoder programming and
  * START. Input routing and decoder tuning are kept.
  */
 r = gchd_analog_mode_pre_stop(d, target_interlaced);
 if (r)
  goto restart_failed;
stop_and_restart:
 stage = "stream stop";
 r = gchd_capture_stop(d);
 if (r)
  goto restart_failed;

 gchd_ring_free(&d->ring); WRITE_ONCE(d->wait_sps, true); d->ts_out_len = 0; WRITE_ONCE(d->wait_pat, true); d->ts_base_valid = false;
 d->ts_partial_len = 0;
 d->input_configured = false;
 gchd_set_lifecycle(d, GCHD_SOURCE_FORMAT_CONFIGURATION);
 stage = "configuration";
 if (output_change) {
  r = gchd_analog_output_reconfigure(d);
 } else if (family_change) {
  r = gchd_analog_family_reconfigure(d, family_hold);
 } else {
  d->input_interlaced = target_interlaced;
  r = gchd_analog_mode_reconfigure(d);
 }
 if (r)
  goto restart_failed;
 /* The source can change again during the setup: detect again. */
 stage = "mode check";
 r = gchd_input_check_mode(d);
 if (r)
  goto restart_failed;

 gchd_set_lifecycle(d, GCHD_CAPTURE_START);
 stage = "start";
 d->last_video_jiffies = jiffies;
 WRITE_ONCE(d->start_pending, true);
 reinit_completion(&d->rx_ready);
 WRITE_ONCE(d->rx_setup_status, -EINPROGRESS);
 d->rx_thread = kthread_run(gchd_rx, d, "gchd-rx");
 if (IS_ERR(d->rx_thread)) {
  r = PTR_ERR(d->rx_thread);
  d->rx_thread = NULL;
  WRITE_ONCE(d->start_pending, false);
  goto restart_failed;
 }
 if (!wait_for_completion_timeout(&d->rx_ready, msecs_to_jiffies(2000))) {
  r = -ETIMEDOUT;
  kthread_stop(d->rx_thread);
  d->rx_thread = NULL;
  WRITE_ONCE(d->start_pending, false);
  gchd_dbg(&d->intf->dev, "timed out waiting for bulk-IN queue setup\n");
  goto restart_failed;
 }
 r = READ_ONCE(d->rx_setup_status);
 if (r) {
  kthread_stop(d->rx_thread);
  d->rx_thread = NULL;
  WRITE_ONCE(d->start_pending, false);
  gchd_dbg(&d->intf->dev, "bulk-IN queue setup failed: %d\n", r);
  goto restart_failed;
 }
 r = gchd_input_start(d);
 d->last_video_jiffies = jiffies;
 WRITE_ONCE(d->start_pending, false);
 if (r) {
  kthread_stop(d->rx_thread);
  d->rx_thread = NULL;
  goto restart_failed;
 }

 gchd_set_lifecycle(d, GCHD_STREAMING);
 gchd_retry_reset(d);
 gchd_set_negotiated(d, d->input_width, d->input_height);
 ev.id = d->input;
 ev.u.src_change.changes = V4L2_EVENT_SRC_CH_RESOLUTION;
 v4l2_event_queue(&d->vdev, &ev);
 if (gchd_hd(d)) {
  gchd_dbg(&d->intf->dev, "%s output now %u\n",
           d->input == 0 ? "HDMI" : "component", d->out_active);
  goto reschedule;
 }
 gchd_dbg(&d->intf->dev, "analog mode now %s, output %u\n",
          d->input_height == 576 ? (d->input_interlaced ? "576i" : "288p") :
          (d->input_interlaced ? "480i" : "240p"), d->out_active);
 goto reschedule;

restart_failed:
 WRITE_ONCE(d->capture_active, false);
 gchd_set_lifecycle(d, GCHD_ERROR);
 gchd_dbg(&d->intf->dev, "%s: %s failed; detecting again\n",
          output_change ? "encoder restart" : "analog mode change", stage);
 gchd_retry_failed(d, output_change ? "encoder restart" : "analog mode change", r);
 WRITE_ONCE(d->signal_present, false);
 WRITE_ONCE(d->detect_requested, true);
 gchd_set_lifecycle(d, GCHD_SOURCE_DETECTION);
 schedule_delayed_work(&d->detect_work, msecs_to_jiffies(250));

reschedule:
 if (!d->disconnected && READ_ONCE(d->capture_active))
  schedule_delayed_work(&d->mode_work, msecs_to_jiffies(250));
out:
 mutex_unlock(&d->lifecycle_lock);
}

