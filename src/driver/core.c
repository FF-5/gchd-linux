// SPDX-License-Identifier: GPL-2.0
/* Module and USB driver: probe, disconnect, shutdown, the device reference. */
#include "gchd_core.h"

MODULE_DESCRIPTION("Elgato Game Capture HD V4L2 driver");
MODULE_AUTHOR("FF-5 / elgato-gchd contributors");
MODULE_LICENSE("GPL");
MODULE_VERSION(GCHD_VERSION);

/* Preserve the VB2 read/poll/mmap/ioctl operations while adding lifecycle hooks. */
void gchd_release_ref(struct kref *ref)
{
 struct gchd *d = container_of(ref, struct gchd, refcount);

 /*
  * The last reference: no handle, no V4L2 node, no work queued from a
  * call that was still running when the device went away. The controls
  * go last (a handle closed after the unplug still unsubscribes its
  * control events).
  */
 cancel_delayed_work_sync(&d->detect_work);
 cancel_delayed_work_sync(&d->mode_work);
 v4l2_ctrl_handler_free(&d->ctrls);
 kfree(d->usb_buf);
 kfree(d->ts_out);
 usb_put_dev(d->udev);
 kfree(d);
}
static const struct usb_device_id gchd_ids[] = {
 { USB_DEVICE(GCHD_VID, GCHD_PID_HD_0044), .driver_info = GCHD_FAMILY_OLD },
 { USB_DEVICE(GCHD_VID, GCHD_PID_HD_004E), .driver_info = GCHD_FAMILY_OLD },
 { USB_DEVICE(GCHD_VID, GCHD_PID_HD_0051), .driver_info = GCHD_FAMILY_OLD },
 { USB_DEVICE(GCHD_VID, GCHD_PID_HDNEW), .driver_info = GCHD_FAMILY_HDNEW },
 { }
};
MODULE_DEVICE_TABLE(usb, gchd_ids);
static int gchd_probe(struct usb_interface *i,
                      const struct usb_device_id *id)
{
 struct gchd *d;
 int r;

 d = kzalloc(sizeof(*d), GFP_KERNEL);
 if (!d)
  return -ENOMEM;
 kref_init(&d->refcount);
 d->udev = usb_get_dev(interface_to_usbdev(i));
 d->intf = i;
 d->family = (enum gchd_family)id->driver_info;
 INIT_DELAYED_WORK(&d->detect_work, gchd_detection_worker);
 INIT_DELAYED_WORK(&d->mode_work, gchd_mode_workfn);

 gchd_dbg(&i->dev, "GCHD lifecycle: USB probe; registering V4L2 only\n");
 r = usb_reset_configuration(d->udev);
 if (r)
  goto err;
 mutex_init(&d->lock);
 mutex_init(&d->lifecycle_lock);
 d->lifecycle_state = GCHD_OFFLINE;
 mutex_init(&d->users_lock);
 spin_lock_init(&d->qlock);
 INIT_LIST_HEAD(&d->queued);
 spin_lock_init(&d->rx_lock);
 INIT_LIST_HEAD(&d->rx_done);
 init_waitqueue_head(&d->rx_wait);
 init_completion(&d->rx_ready);
 mutex_init(&d->deliver_lock);
 d->wait_sps = true;
 d->rx_setup_status = -EINPROGRESS;
 spin_lock_init(&d->ring.lock);
 d->width = 1280;
 d->height = 720;
 d->sizeimage = GCHD_MAX_FRAME;
 d->dv_index = 2; /* 1280x720p60 before the first detection or S_DV_TIMINGS */
 /*
  * The remembered input already at probe, so that G_INPUT and G_FMT report
  * it before the first capture; INPUT_SELECTION resolves it again after the
  * hardware initialization.
  */
 d->input = gchd_last_input <= 3 ? gchd_last_input : 0;
 /*
  * The decoder keeps its S-video setting while the device has power, also
  * across module reloads: the first composite start writes the S-video to
  * composite sequence.
  */
 d->dec_svideo = true;
 d->input_width = 0;
 d->input_height = 0;
 d->input_fps_num = 0;
 d->input_fps_den = 0;
 gchd_settings_load(d);
 d->usb_buf = kmalloc(GCHD_USB_BUFSIZE, GFP_KERNEL);
 d->ts_out = kmalloc(GCHD_TS_BUF_SIZE, GFP_KERNEL);
 if (!d->usb_buf || !d->ts_out) {
  r = -ENOMEM;
  goto err;
 }
 d->sizeimage = gchd_fmt_sizeimage(d->pixfmt);
 d->wait_pat = true;

 /*
  * A successful USB probe finds the device and registers its V4L2 node.
  * Mark it ONLINE only after registration succeeds. Hardware initialization
  * remains deferred until STREAMON; POWER_OFF is reserved for clean shutdown.
  */
 usb_set_intfdata(i, d);
 r = gchd_v4l2_register(d);
 if (r) {
  usb_set_intfdata(i, NULL);
  goto err;
 }
 gchd_set_lifecycle(d, GCHD_ONLINE);
 dev_info(&i->dev, "Elgato Game Capture HD ready as /dev/%s\n",
          video_device_node_name(&d->vdev));
 return 0;

err:
 kref_put(&d->refcount, gchd_release_ref);
 return r;
}

static void gchd_disconnect(struct usb_interface *i)
{
 struct gchd *d = usb_get_intfdata(i);
 bool attached;

 if (!d)
  return;
 /* Still attached: the driver lets go (module unload, unbind, reset);
  * unplugged: the device is gone. */
 attached = interface_to_usbdev(i)->state != USB_STATE_NOTATTACHED;
 usb_set_intfdata(i, NULL);
 cancel_delayed_work_sync(&d->detect_work);
 cancel_delayed_work_sync(&d->mode_work);
 mutex_lock(&d->lifecycle_lock);
 WRITE_ONCE(d->streaming, false);
 WRITE_ONCE(d->capture_active, false);
 if (attached && d->hw_initialized && !d->unresponsive) {
  /*
   * The device was kept initialized between captures: leave it in its
   * boot state (as after a power-up) for the next load of the driver.
   */
  int r;

  gchd_capture_stop(d);
  r = gchd_hw_shutdown(d);
  if (r)
   gchd_dbg(&i->dev, "shutdown on driver release failed: %d\n", r);
  d->hw_initialized = false;
 }
 dev_info(&i->dev, "Elgato Game Capture HD %s\n",
          attached ? "released by the driver" : "disconnected");
 WRITE_ONCE(d->disconnected, true);
 gchd_set_lifecycle(d, GCHD_OFFLINE);
 if (d->rx_thread) {
  kthread_stop(d->rx_thread);
  d->rx_thread = NULL;
 }
 mutex_unlock(&d->lifecycle_lock);

 /* From here on the device may be gone: no USB commands. */
 gchd_v4l2_unregister(d);
 gchd_ring_free(&d->ring); WRITE_ONCE(d->wait_sps, true); d->ts_out_len = 0; WRITE_ONCE(d->wait_pat, true); d->ts_base_valid = false;
 kref_put(&d->refcount, gchd_release_ref);
}

static void gchd_shutdown(struct device *dev)
{
 struct usb_interface *i = to_usb_interface(dev);
 struct gchd *d = usb_get_intfdata(i);
 int r;

 if (!d || d->disconnected || !d->hw_initialized)
  return;

 cancel_delayed_work_sync(&d->detect_work);
 cancel_delayed_work_sync(&d->mode_work);
 mutex_lock(&d->lifecycle_lock);
 WRITE_ONCE(d->streaming, false);
 WRITE_ONCE(d->capture_active, false);
 gchd_capture_stop(d);

 /*
  * Use the same ordered teardown as last-close rather than issuing RESET
  * from an arbitrary active state. System shutdown must continue even if
  * USB communication has already failed.
  */
 r = gchd_hw_shutdown(d);
 if (r) {
  gchd_dbg(dev, "best-effort hardware shutdown during system shutdown failed: %d\n",
           r);
 } else {
  gchd_set_lifecycle(d, GCHD_POWER_OFF);
  d->hw_initialized = false;
 }
 mutex_unlock(&d->lifecycle_lock);
}

static struct usb_driver gchd_usb = {
 .name = "elgato_gchd",
 .id_table = gchd_ids,
 .probe = gchd_probe,
 .disconnect = gchd_disconnect,
 /* The device stays usable in disconnect() while still attached: the
  * full shutdown on release needs it (the USB core otherwise cancels
  * every transfer first). */
 .soft_unbind = 1,
 .driver = {
  .shutdown = gchd_shutdown,
 },
};
module_usb_driver(gchd_usb);
