// SPDX-License-Identifier: GPL-2.0
/*
 * OBS source "Elgato Game Capture HD".
 *
 * Reads the MPEG transport stream of the elgato_gchd driver's video device,
 * decodes video and audio with FFmpeg and passes them to OBS. The device is
 * found by its driver in sysfs; the input, output size and encoder settings are
 * driver's settings, shared with every other program: the properties show
 * the device's current values; a change is applied to the device 0.5 s
 * after the last change (also while capturing) and remembered by the
 * driver; changes made elsewhere are taken over every 1.5 s. All device
 * settings calls run in a worker thread, never in OBS's user interface.
 * The capture device runs while the source is shown. Deinterlacing is OBS's
 * own (Yadif 2x, top field first, set once when the source is created).
 * Profiles (named sets of all settings) are saved, loaded, renamed and
 * deleted with the gchd-profile command, shared with the settings window
 * and text menu.
 */

#define _GNU_SOURCE /* pipe2() */
#include <obs-module.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/bmem.h>

#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linux/videodev2.h>

OBS_DECLARE_MODULE()

/* Private control of the driver: "Stretch SD Input". */
#define GCHD_CID_STRETCH (V4L2_CID_USER_BASE + 0x10f1)
#define GCHD_CID_LEVEL31 (V4L2_CID_USER_BASE + 0x10f5)
#define GCHD_CID_HDMI_RANGE (V4L2_CID_USER_BASE + 0x10f3)
#define GCHD_CID_AUDIO_GAIN (V4L2_CID_USER_BASE + 0x10f4)

/* Picture settings and the analog audio gain: settings key and control. */
static const struct {
	const char *key, *name;
	unsigned int id;
	int lo, hi;
} gchd_pic[5] = {
	{ "brightness", "Brightness", V4L2_CID_BRIGHTNESS, -100, 100 },
	{ "contrast", "Contrast", V4L2_CID_CONTRAST, -100, 100 },
	{ "saturation", "Saturation", V4L2_CID_SATURATION, -100, 100 },
	{ "hue", "Hue (degrees)", V4L2_CID_HUE, -180, 180 },
	{ "audio_gain", "Audio gain (dB)", GCHD_CID_AUDIO_GAIN, -12, 12 },
};
#define GCHD_IO_SIZE 65424 /* 348 transport-stream packets */

/*
 * Bitrate as one slider in Mbit/s, as the driver's: below GCHD_SWITCH
 * variable (VBR, shown as the average, half the bitrate), from GCHD_SWITCH
 * constant (CBR, the bitrate) up to the output mode's highest bitrate; the
 * lowest is 8/15 of the highest (as the average); 480x360 VBR only, 2.00 to
 * 7.50. Highest bitrate per output mode (gchd_out_slot()).
 */
#define GCHD_SWITCH 10.0
static const double gchd_top[6] = { 15.0, 11.25, 15.0, 26.25, 15.0, 30.0 };

static void gchd_rate_limits(int oslot, double *lo, double *hi)
{
	if (oslot == 0) {
		*lo = 2.0;
		*hi = 7.5;
		return;
	}
	*hi = gchd_top[oslot];
	*lo = (int)(*hi * 400 / 15 + 0.5) / 100.0;
}

/* Bitrate mode of a slider value. */
static int gchd_rate_mode(int oslot, double r)
{
	return oslot == 0 || r < GCHD_SWITCH - 0.005 ?
		       V4L2_MPEG_VIDEO_BITRATE_MODE_VBR :
		       V4L2_MPEG_VIDEO_BITRATE_MODE_CBR;
}

/* Device settings as the properties show them. */
struct gchd_vals {
	int input;		/* 0 HDMI, 1 component, 2 composite, 3 S-video */
	int output;		/* 0 source size, 1 640x480, 2 480x360,
				   3 1280x720 (component) */
	int mode;		/* V4L2_MPEG_VIDEO_BITRATE_MODE_* */
	double rate;		/* Mbit/s as shown (VBR: average) */
	bool stretch;
	bool level31;		/* HDMI/component: "H.264 Level 3.1" */
	bool level31_off;	/* inactive (a source it does not change) */
	int range;		/* HDMI color range: 0 standard, 1 expanded */
	int pic[5];		/* gchd_pic[] values */
	int src_h;		/* HDMI/component source: height, 0 unknown */
	bool src_i;		/* interlaced */
	bool hue_off;		/* hue inactive (composite/S-video, PAL) */
};

/* The bitrate settings the driver keeps for an output size (its module
 * parameters). */
struct gchd_mem {
	int mode;
	double rate[2];		/* kept bitrates as shown: [0] VBR, [1] CBR;
				   negative: the output's default */
};

#define GCHD_APPLY_DELAY_NS 500000000ULL /* after the last change */
#define GCHD_SYNC_NS 1500000000ULL	 /* device read interval */

struct gchd_src {
	obs_source_t *source;

	/* settings */
	char *device;		/* /dev/videoN, empty: first found */
	struct gchd_vals cur;	/* the source's settings */
	struct gchd_vals base;	/* the device's values at the last sync or apply */
	struct gchd_vals dlg;	/* mode and rate the properties set
				   themselves (not the user's changes) */
	bool have_base;
	pthread_mutex_t lock;	/* device, cur, base, dlg, apply_pending */
	pthread_t worker;	/* applies and synchronizes the settings */
	bool worker_running;
	volatile bool worker_stop;
	bool apply_pending;
	uint64_t apply_at;	/* os_gettime_ns() of the delayed apply */

	/* capture */
	pthread_t thread;
	bool thread_running;
	volatile bool stop;
	bool shown;
	bool warned_format;
	int pic_w, pic_h, sar_num, sar_den; /* last logged picture */
	int show_w;		/* width shown (widened when stretched) */
	uint8_t *wide;		/* widened picture */
	size_t wide_size;
	uint64_t last_video;	/* os_gettime_ns() of the last picture */
	uint64_t last_check;	/* last signal check without pictures */
	bool blanked;		/* black picture shown (no signal) */
	bool created;
	int fd;
};

/* ------------------------------------------------------------ device */

/* First video device of the elgato_gchd driver, as /dev/videoN; false if none. */
static bool gchd_find(char *path, size_t size)
{
	DIR *dir = opendir("/sys/class/video4linux");
	struct dirent *e;
	bool found = false;
	int best = -1;

	if (!dir)
		return false;
	while ((e = readdir(dir))) {
		char p[512], target[512];
		const char *drv;
		ssize_t len;
		int n;

		if (strncmp(e->d_name, "video", 5))
			continue;
		snprintf(p, sizeof(p), "/sys/class/video4linux/%s/device/driver",
			 e->d_name);
		len = readlink(p, target, sizeof(target) - 1);
		if (len <= 0)
			continue;
		target[len] = 0;
		drv = strrchr(target, '/');
		drv = drv ? drv + 1 : target;
		if (strcmp(drv, "elgato_gchd"))
			continue;
		n = atoi(e->d_name + 5);
		if (best < 0 || n < best) {
			best = n;
			snprintf(path, size, "/dev/%s", e->d_name);
			found = true;
		}
	}
	closedir(dir);
	return found;
}

static void gchd_ctrl(int fd, unsigned int id, int value)
{
	struct v4l2_control c = { .id = id, .value = value };

	if (ioctl(fd, VIDIOC_S_CTRL, &c) < 0)
		blog(LOG_WARNING, "[gchd] control 0x%x = %d: %s", id, value,
		     strerror(errno));
}

/* kbit/s of a shown bitrate: hundredths of Mbit/s, rounded half up. */
static int gchd_kbps(double shown, bool vbr)
{
	return (int)(shown * 100.0 + 0.5) * (vbr ? 20 : 10);
}

/*
 * Output mode whose bitrate settings the driver uses (the picture encoded),
 * in the order of its out_bitrate_* parameters: 0 480x360, 1 640x480 and
 * 720x480i/576i, 2 720x480p/576p, 3 1280x720 at 60 fps, 4 1280x720 at 30
 * fps and scaled from 1080, 5 1920x1080 (also an unknown source).
 */
static int gchd_out_slot(const struct gchd_vals *v)
{
	int o = v->output;
	bool hd1080 = !v->src_h || v->src_h == 1080;

	if (v->input >= 2)
		return o == 2 ? 0 : 1;
	if (o == 1 || o == 2)
		return o == 2 ? 0 : 1;
	if (o == 3 && hd1080)
		return 4;
	if (hd1080)
		return 5;
	if (v->src_h == 720)
		return v->level31 ? 4 : 3;
	return v->src_i ? 1 : 2;
}

static bool gchd_rate_equal(double a, double b)
{
	return (int)(a * 100.0 + 0.5) == (int)(b * 100.0 + 0.5);
}

/* Same settings. */
static bool gchd_vals_equal(const struct gchd_vals *a, const struct gchd_vals *b)
{
	return a->input == b->input && a->output == b->output &&
	       a->mode == b->mode &&
	       a->stretch == b->stretch && a->level31 == b->level31 &&
	       a->src_h == b->src_h && a->src_i == b->src_i &&
	       a->hue_off == b->hue_off && a->level31_off == b->level31_off &&
	       a->range == b->range && !memcmp(a->pic, b->pic, sizeof(a->pic)) &&
	       (int)(a->rate * 100.0 + 0.5) == (int)(b->rate * 100.0 + 0.5);
}

/*
 * Apply the settings V that differ from the device's values B (all with
 * ALL), so that a stale value of the source never overwrites a setting
 * changed elsewhere. The bitrate that the properties filled in
 * themselves (SH: the driver's kept values after a change of output mode or
 * input) are not sent: the driver loads them itself. The bitrate mode
 * follows the slider value (sent with the bitrate).
 */
static void gchd_apply_changes(int fd, const struct gchd_vals *v,
			       const struct gchd_vals *b,
			       const struct gchd_vals *sh, bool all)
{
	bool analog = v->input >= 2;
	int o = v->output >= 0 && v->output <= (analog ? 2 : 3) ? v->output : 0;
	/* After a change of output mode (output size, input, option) the
	 * device loads that mode's kept bitrate; the source is the device's. */
	struct gchd_vals vs = *v;
	int oslot;
	bool size, rate_changed;

	vs.output = o;
	vs.src_h = b->src_h;
	vs.src_i = b->src_i;
	oslot = gchd_out_slot(&vs);
	size = oslot != gchd_out_slot(b);
	rate_changed = all || !gchd_rate_equal(v->rate, size ? sh->rate : b->rate);

	if (all || v->input != b->input) {
		unsigned int input = (unsigned int)v->input, now = 99;

		/* Only a different input: selecting the same one re-detects it. */
		if (ioctl(fd, VIDIOC_G_INPUT, &now) < 0 || now != input) {
			if (ioctl(fd, VIDIOC_S_INPUT, &input) < 0)
				blog(LOG_WARNING, "[gchd] input %u: %s", input,
				     strerror(errno));
		}
	}
	if (all || v->output != b->output) {
		/* HDMI/component: 1920x1080 is never a scaled size: the source
		 * size. */
		static const unsigned int w[] = { 720, 640, 480, 1280 };
		static const unsigned int h[] = { 480, 480, 360, 720 };
		struct v4l2_format fmt = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
		bool hd = v->input <= 1;

		if (ioctl(fd, VIDIOC_G_FMT, &fmt) == 0) {
			fmt.fmt.pix.width = hd && !o ? 1920 : w[o];
			fmt.fmt.pix.height = hd && !o ? 1080 : h[o];
			if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0)
				blog(LOG_WARNING, "[gchd] output size: %s",
				     strerror(errno));
		}
	}
	/* Mode and bitrate of the slider value. */
	if (rate_changed && v->rate > 0) {
		int m = gchd_rate_mode(oslot, v->rate);

		gchd_ctrl(fd, V4L2_CID_MPEG_VIDEO_BITRATE_MODE, m);
		gchd_ctrl(fd, V4L2_CID_MPEG_VIDEO_BITRATE,
			  gchd_kbps(v->rate, m == V4L2_MPEG_VIDEO_BITRATE_MODE_VBR) * 1000);
	}
	if (analog && (all || v->stretch != b->stretch))
		gchd_ctrl(fd, GCHD_CID_STRETCH, v->stretch);
	if (!analog && (all || v->level31 != b->level31))
		gchd_ctrl(fd, GCHD_CID_LEVEL31, v->level31);
	if (v->input == 0 && (all || v->range != b->range))
		gchd_ctrl(fd, GCHD_CID_HDMI_RANGE, v->range);
	for (int i = 0; i < 5; i++)
		if ((all || v->pic[i] != b->pic[i]) && (i < 4 || v->input >= 1))
			gchd_ctrl(fd, gchd_pic[i].id, v->pic[i]);
}

/* The transport stream format, keeping the device's output size. */
static void gchd_set_mpeg(int fd)
{
	struct v4l2_format fmt = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };

	if (ioctl(fd, VIDIOC_G_FMT, &fmt) < 0)
		return;
	if (fmt.fmt.pix.pixelformat == V4L2_PIX_FMT_MPEG)
		return;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_MPEG;
	if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0)
		blog(LOG_WARNING, "[gchd] format: %s", strerror(errno));
}

/*
 * Read the device's settings (composite/S-video bitrate as shown: VBR the
 * average). False when the device cannot be opened.
 */
static bool gchd_read_device(const char *path, struct gchd_vals *v)
{
	struct v4l2_format fmt = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
	struct v4l2_control c;
	unsigned int input = 0;
	int fd, kb = 11250;

	fd = open(path, O_RDWR | O_NONBLOCK);
	if (fd < 0)
		return false;
	v->mode = V4L2_MPEG_VIDEO_BITRATE_MODE_CBR;
	v->output = 0;
	if (ioctl(fd, VIDIOC_G_INPUT, &input) == 0)
		v->input = (int)input;
	if (ioctl(fd, VIDIOC_G_FMT, &fmt) == 0) {
		struct v4l2_frmsizeenum fs = { .index = 0,
					       .pixel_format = fmt.fmt.pix.pixelformat };
		bool source = v->input <= 1 &&
			      ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &fs) == 0 &&
			      fs.discrete.width == fmt.fmt.pix.width &&
			      fs.discrete.height == fmt.fmt.pix.height;

		if (source)
			v->output = 0;
		else if (fmt.fmt.pix.width == 640 && fmt.fmt.pix.height == 480)
			v->output = 1;
		else if (fmt.fmt.pix.width == 480 && fmt.fmt.pix.height == 360)
			v->output = 2;
		else if (fmt.fmt.pix.width == 1280 && fmt.fmt.pix.height == 720)
			v->output = 3;
	}
	c.id = GCHD_CID_LEVEL31;
	v->level31 = ioctl(fd, VIDIOC_G_CTRL, &c) == 0 && c.value != 0;
	c.id = GCHD_CID_HDMI_RANGE;
	v->range = ioctl(fd, VIDIOC_G_CTRL, &c) == 0 && c.value != 0;
	for (int i = 0; i < 5; i++) {
		c.id = gchd_pic[i].id;
		v->pic[i] = ioctl(fd, VIDIOC_G_CTRL, &c) == 0 ? c.value : 0;
	}
	{
		/* The hue has no effect with a PAL source on composite/S-video:
		 * the driver marks it inactive; the properties hide it. */
		struct v4l2_queryctrl q = { .id = V4L2_CID_HUE };

		v->hue_off = ioctl(fd, VIDIOC_QUERYCTRL, &q) == 0 &&
			     (q.flags & V4L2_CTRL_FLAG_INACTIVE);
		/* "H.264 Level 3.1" changes only 480p/576p/720p sources. */
		q.id = GCHD_CID_LEVEL31;
		v->level31_off = ioctl(fd, VIDIOC_QUERYCTRL, &q) == 0 &&
				 (q.flags & V4L2_CTRL_FLAG_INACTIVE);
	}
	{
		struct v4l2_dv_timings t = { 0 };

		v->src_h = 0;
		v->src_i = false;
		if (v->input < 2 && ioctl(fd, VIDIOC_G_DV_TIMINGS, &t) == 0) {
			v->src_h = (int)t.bt.height;
			v->src_i = t.bt.interlaced != 0;
		}
	}
	c.id = V4L2_CID_MPEG_VIDEO_BITRATE_MODE;
	if (ioctl(fd, VIDIOC_G_CTRL, &c) == 0)
		v->mode = c.value;
	c.id = V4L2_CID_MPEG_VIDEO_BITRATE;
	if (ioctl(fd, VIDIOC_G_CTRL, &c) == 0)
		kb = c.value / 1000;
	if (v->output == 2)
		v->mode = V4L2_MPEG_VIDEO_BITRATE_MODE_VBR;
	v->rate = v->mode == V4L2_MPEG_VIDEO_BITRATE_MODE_VBR ? kb / 2000.0 :
								kb / 1000.0;
	c.id = GCHD_CID_STRETCH;
	if (ioctl(fd, VIDIOC_G_CTRL, &c) == 0)
		v->stretch = c.value != 0;
	close(fd);
	return true;
}

/*
 * Device values into the settings, all of them or (with OLD) those that
 * differ from OLD. The "shown_" keys record what the properties show
 * without a change by the user: mode and bitrate are applied only
 * when they differ from them.
 */
static void gchd_vals_to_settings(const struct gchd_vals *v,
				  const struct gchd_vals *old, obs_data_t *st)
{
	if (!old || v->input != old->input)
		obs_data_set_int(st, "input", v->input);
	if (!old || v->output != old->output)
		obs_data_set_int(st, "output", v->output);
	if (!old || v->mode != old->mode) {
		obs_data_set_int(st, "bitrate_mode", v->mode);
		obs_data_set_int(st, "shown_mode", v->mode);
	}
	if (!old || !gchd_rate_equal(v->rate, old->rate)) {
		obs_data_set_double(st, "rate", v->rate);
		obs_data_set_double(st, "shown_rate", v->rate);
	}
	if (!old || v->stretch != old->stretch)
		obs_data_set_bool(st, "stretch", v->stretch);
	if (!old || v->level31 != old->level31)
		obs_data_set_bool(st, "level31", v->level31);
	/* Not a setting: where "H.264 Level 3.1" is shown (driver's state). */
	if (!old || v->level31_off != old->level31_off)
		obs_data_set_bool(st, "level31_off", v->level31_off);
	if (!old || v->range != old->range)
		obs_data_set_int(st, "hdmi_range", v->range);
	for (int i = 0; i < 5; i++)
		if (!old || v->pic[i] != old->pic[i])
			obs_data_set_int(st, gchd_pic[i].key, v->pic[i]);
	if (!old || v->input != old->input)
		obs_data_set_int(st, "shown_input", v->input);
	if (!old || v->src_h != old->src_h || v->src_i != old->src_i) {
		obs_data_set_int(st, "src_h", v->src_h);
		obs_data_set_bool(st, "src_i", v->src_i);
	}
	if (!old || gchd_out_slot(v) != gchd_out_slot(old))
		obs_data_set_int(st, "shown_out", gchd_out_slot(v));

}

/* ------------------------------------------------------------ host */

extern char **environ;

/* OBS runs as a Flatpak (sandbox: no /sys/module, the host's programs
 * through flatpak-spawn). */
static bool gchd_in_flatpak(void)
{
	static int in = -1;

	if (in < 0)
		in = access("/.flatpak-info", F_OK) == 0;
	return in;
}

/*
 * Run ARGV (argv[0] from PATH; in a Flatpak on the host, through
 * flatpak-spawn --host); its output (stdout and stderr, up to SIZE - 1
 * bytes, last newline removed) in OUT. Returns the exit status, -1 when
 * it cannot be run.
 */
static int gchd_spawn(char *const argv[], char *out, size_t size)
{
	posix_spawn_file_actions_t fa;
	char *hargv[24];
	char *const *av = argv;
	size_t n = 0;
	int pfd[2], st = 0, r;
	pid_t pid;

	out[0] = '\0';
	if (gchd_in_flatpak()) {
		size_t i = 0;

		hargv[0] = "flatpak-spawn";
		hargv[1] = "--host";
		while (argv[i] && i + 3 < sizeof(hargv) / sizeof(hargv[0])) {
			hargv[i + 2] = argv[i];
			i++;
		}
		hargv[i + 2] = NULL;
		av = hargv;
	}
	if (pipe2(pfd, O_CLOEXEC) < 0)
		return -1;
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_adddup2(&fa, pfd[1], 1);
	posix_spawn_file_actions_adddup2(&fa, pfd[1], 2);
	r = posix_spawnp(&pid, av[0], &fa, NULL, av, environ);
	posix_spawn_file_actions_destroy(&fa);
	close(pfd[1]);
	if (r != 0) {
		close(pfd[0]);
		return -1;
	}
	for (;;) {
		char buf[512];
		ssize_t k = read(pfd[0], buf, sizeof(buf));

		if (k < 0 && errno == EINTR)
			continue;
		if (k <= 0)
			break;
		for (ssize_t i = 0; i < k && n + 1 < size; i++)
			out[n++] = buf[i];
	}
	close(pfd[0]);
	out[n] = '\0';
	while (n && out[n - 1] == '\n')
		out[--n] = '\0';
	while (waitpid(pid, &st, 0) < 0)
		if (errno != EINTR)
			return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

#define GCHD_PARAMS "/sys/module/elgato_gchd/parameters/"

/*
 * The line of the driver's module parameter NAME in BUF; false if not
 * readable. In a Flatpak the parameters are read on the host, all at
 * once, and kept for a second (the property callbacks run often).
 */
static bool gchd_param_line(const char *name, char *buf, size_t size)
{
	static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
	static char cache[1024];
	static uint64_t cache_time;
	char path[128];
	const char *l;
	bool ok = false;
	FILE *f;

	snprintf(path, sizeof(path), GCHD_PARAMS "%s", name);
	f = fopen(path, "r");
	if (f) {
		ok = fgets(buf, (int)size, f) != NULL;
		fclose(f);
		return ok;
	}
	if (!gchd_in_flatpak())
		return false;
	pthread_mutex_lock(&lock);
	if (!cache_time || os_gettime_ns() - cache_time > 1000000000ULL) {
		char *argv[] = { "grep", "-H", "",
				 GCHD_PARAMS "output", GCHD_PARAMS "hd_output",
				 GCHD_PARAMS "out_bitrate_mode",
				 GCHD_PARAMS "out_bitrate_vbr",
				 GCHD_PARAMS "out_bitrate_cbr", NULL };

		if (gchd_spawn(argv, cache, sizeof(cache)) < 0)
			cache[0] = '\0';
		cache_time = os_gettime_ns();
	}
	/* Lines "PATH:VALUE". */
	for (l = cache; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : NULL) {
		size_t pl = strlen(path);

		if (!strncmp(l, path, pl) && l[pl] == ':') {
			const char *v = l + pl + 1;
			size_t k = 0;

			while (v[k] && v[k] != '\n' && k + 1 < size) {
				buf[k] = v[k];
				k++;
			}
			buf[k] = '\0';
			ok = true;
			break;
		}
	}
	pthread_mutex_unlock(&lock);
	return ok;
}

static long gchd_param(const char *name)
{
	char buf[32];

	if (!gchd_param_line(name, buf, sizeof(buf)))
		return -1;
	return strtol(buf, NULL, 10);
}

/* Entry I of a list parameter of the driver ("a,b,c"); -1 if not readable. */
static long gchd_param_at(const char *name, int i)
{
	char buf[96];
	const char *p = buf;

	if (!gchd_param_line(name, buf, sizeof(buf)))
		return -1;
	while (i-- > 0 && p)
		if ((p = strchr(p, ',')))
			p++;
	if (p && *p >= '0' && *p <= '9')
		return strtol(p, NULL, 10);
	return -1;
}

/*
 * The bitrate settings the driver keeps for output mode O (gchd_out_slot())
 * from its module parameters, as shown (VBR: the average); false if not
 * readable. A bitrate of 0 is the driver's default: the top of the mode's
 * range (CBR the output's highest, VBR 9.99, 480x360 7.50).
 */
static bool gchd_kept(int input, int o, struct gchd_mem *m)
{
	long v = gchd_param_at("out_bitrate_mode", o);
	long vbr = gchd_param_at("out_bitrate_vbr", o);
	long cbr = gchd_param_at("out_bitrate_cbr", o);

	UNUSED_PARAMETER(input);
	if (v < 0 || o < 0 || o > 5)
		return false;
	m->mode = v && o != 0 ? V4L2_MPEG_VIDEO_BITRATE_MODE_CBR :
				V4L2_MPEG_VIDEO_BITRATE_MODE_VBR;
	m->rate[0] = vbr > 0 ? vbr / 2000.0 : o == 0 ? 7.5 : GCHD_SWITCH - 0.01;
	m->rate[1] = cbr > 0 ? cbr / 1000.0 : gchd_top[o];
	return true;
}

/* ------------------------------------------------------------ decoding */

/* The selected input has no signal (driver's input status). */
static bool gchd_no_signal(int fd)
{
	struct v4l2_input in = { 0 };
	unsigned int i;

	if (ioctl(fd, VIDIOC_G_INPUT, &i) < 0)
		return false;
	in.index = i;
	return ioctl(fd, VIDIOC_ENUMINPUT, &in) == 0 &&
	       (in.status & V4L2_IN_ST_NO_SIGNAL);
}

/*
 * No pictures for 0.5 s and no signal on the input (another input chosen,
 * source switched off): a black picture of the last size instead of the
 * last picture. Gaps of a setting change (encoder restart) keep the last
 * picture.
 */
static void gchd_check_blank(struct gchd_src *s)
{
	uint64_t now = os_gettime_ns();
	struct obs_source_frame2 frame = { 0 };
	uint8_t *buf;
	size_t y;

	if (s->blanked || !s->pic_w || !s->pic_h ||
	    now - s->last_video < 500000000ULL ||
	    now - s->last_check < 500000000ULL)
		return;
	s->last_check = now;
	if (!gchd_no_signal(s->fd))
		return;
	y = (size_t)s->show_w * (size_t)s->pic_h;
	buf = bmalloc(y + y / 2);
	memset(buf, 16, y);
	memset(buf + y, 128, y / 2);
	frame.data[0] = buf;
	frame.data[1] = buf + y;
	frame.data[2] = buf + y + y / 4;
	frame.linesize[0] = (uint32_t)s->show_w;
	frame.linesize[1] = frame.linesize[2] = (uint32_t)s->show_w / 2;
	frame.width = (uint32_t)s->show_w;
	frame.height = (uint32_t)s->pic_h;
	frame.format = VIDEO_FORMAT_I420;
	frame.range = VIDEO_RANGE_PARTIAL;
	frame.timestamp = now;
	video_format_get_parameters(VIDEO_CS_601, frame.range,
				    frame.color_matrix, frame.color_range_min,
				    frame.color_range_max);
	obs_source_output_video2(s->source, &frame);
	bfree(buf);
	s->blanked = true;
	blog(LOG_INFO, "[gchd] no signal: black picture");
}

/* Read from the device without blocking the stop request. */
static int gchd_read(void *opaque, uint8_t *buf, int size)
{
	struct gchd_src *s = opaque;

	while (!s->stop) {
		struct pollfd p = { .fd = s->fd, .events = POLLIN };
		ssize_t n;

		gchd_check_blank(s);
		if (poll(&p, 1, 100) <= 0)
			continue;
		n = read(s->fd, buf, (size_t)size);
		if (n > 0)
			return (int)n;
		if (n == 0)
			return AVERROR_EOF;
		if (errno != EAGAIN && errno != EINTR)
			return AVERROR(errno);
	}
	return AVERROR_EXIT;
}

static enum audio_format gchd_audio_format(enum AVSampleFormat f)
{
	switch (f) {
	case AV_SAMPLE_FMT_S16:
		return AUDIO_FORMAT_16BIT;
	case AV_SAMPLE_FMT_S16P:
		return AUDIO_FORMAT_16BIT_PLANAR;
	case AV_SAMPLE_FMT_FLT:
		return AUDIO_FORMAT_FLOAT;
	case AV_SAMPLE_FMT_FLTP:
		return AUDIO_FORMAT_FLOAT_PLANAR;
	case AV_SAMPLE_FMT_S32:
		return AUDIO_FORMAT_32BIT;
	case AV_SAMPLE_FMT_S32P:
		return AUDIO_FORMAT_32BIT_PLANAR;
	default:
		return AUDIO_FORMAT_UNKNOWN;
	}
}

struct gchd_clock {
	bool set;
	int64_t base_us;	/* stream time of the first frame */
	uint64_t base_ns;	/* system time of the first frame */
};

/* OBS timestamp of a stream time (both streams share the base). */
static uint64_t gchd_ts(struct gchd_clock *c, int64_t pts, AVRational tb)
{
	int64_t us;

	if (pts == AV_NOPTS_VALUE)
		return os_gettime_ns();
	us = av_rescale_q(pts, tb, AV_TIME_BASE_Q);
	if (!c->set) {
		c->set = true;
		c->base_us = us;
		c->base_ns = os_gettime_ns();
	}
	return c->base_ns + (uint64_t)((us - c->base_us) * 1000);
}

/* One plane widened from SW to DW pixels per row (linear). */
static void gchd_hscale(const uint8_t *src, int sw, int sls, uint8_t *dst,
			int dw, int rows)
{
	int step = (int)(((int64_t)sw << 16) / dw);

	for (int y = 0; y < rows; y++) {
		const uint8_t *in = src + (size_t)y * (size_t)sls;
		uint8_t *out = dst + (size_t)y * (size_t)dw;
		int pos = step / 2 - 32768;

		for (int x = 0; x < dw; x++, pos += step) {
			int i = pos < 0 ? 0 : pos >> 16;
			int fr = pos < 0 ? 0 : pos & 0xffff;
			int a = in[i], b = in[i + 1 < sw ? i + 1 : sw - 1];

			out[x] = (uint8_t)(a + (((b - a) * fr) >> 16));
		}
	}
}

/*
 * Width shown: a stretched picture (stretch SD input: the stream signals a
 * wide sample aspect ratio, display aspect above 1.6) is widened by it, as
 * players do (720x480 at 40:33 -> 872x480); other pictures as they are.
 */
static int gchd_show_width(const AVFrame *f)
{
	int64_t n = f->sample_aspect_ratio.num, d = f->sample_aspect_ratio.den;

	if (n <= 0 || d <= 0 || 10 * f->width * n <= 16 * f->height * d)
		return f->width;
	return (int)(((int64_t)f->width * n / d + 1) & ~1);
}

static void gchd_out_video(struct gchd_src *s, AVFrame *f, uint64_t ts)
{
	struct obs_source_frame2 frame = { 0 };
	enum video_colorspace cs = f->height > 576 ? VIDEO_CS_709 :
						     VIDEO_CS_601;

	if (f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P) {
		if (!s->warned_format)
			blog(LOG_WARNING, "[gchd] picture format %d not supported",
			     f->format);
		s->warned_format = true;
		return;
	}
	if (f->width != s->pic_w || f->height != s->pic_h ||
	    f->sample_aspect_ratio.num != s->sar_num ||
	    f->sample_aspect_ratio.den != s->sar_den) {
		s->pic_w = f->width;
		s->pic_h = f->height;
		s->sar_num = f->sample_aspect_ratio.num;
		s->sar_den = f->sample_aspect_ratio.den;
		s->show_w = gchd_show_width(f);
		blog(LOG_INFO,
		     "[gchd] picture %dx%d, sample aspect ratio %d:%d, shown %dx%d",
		     s->pic_w, s->pic_h, s->sar_num, s->sar_den, s->show_w,
		     s->pic_h);
	}
	s->last_video = os_gettime_ns();
	s->blanked = false;
	if (s->show_w != f->width) {
		size_t y = (size_t)s->show_w * (size_t)f->height;
		size_t need = y + y / 2;

		if (s->wide_size < need) {
			bfree(s->wide);
			s->wide = bmalloc(need);
			s->wide_size = need;
		}
		gchd_hscale(f->data[0], f->width, f->linesize[0], s->wide,
			    s->show_w, f->height);
		gchd_hscale(f->data[1], f->width / 2, f->linesize[1],
			    s->wide + y, s->show_w / 2, f->height / 2);
		gchd_hscale(f->data[2], f->width / 2, f->linesize[2],
			    s->wide + y + y / 4, s->show_w / 2, f->height / 2);
		frame.data[0] = s->wide;
		frame.data[1] = s->wide + y;
		frame.data[2] = s->wide + y + y / 4;
		frame.linesize[0] = (uint32_t)s->show_w;
		frame.linesize[1] = frame.linesize[2] = (uint32_t)s->show_w / 2;
	} else {
		for (int i = 0; i < 3; i++) {
			frame.data[i] = f->data[i];
			frame.linesize[i] = (uint32_t)f->linesize[i];
		}
	}
	frame.width = (uint32_t)s->show_w;
	frame.height = (uint32_t)f->height;
	frame.format = VIDEO_FORMAT_I420;
	frame.range = f->format == AV_PIX_FMT_YUVJ420P ? VIDEO_RANGE_FULL :
							   VIDEO_RANGE_PARTIAL;
	frame.timestamp = ts;
	video_format_get_parameters(cs, frame.range, frame.color_matrix,
				    frame.color_range_min,
				    frame.color_range_max);
	obs_source_output_video2(s->source, &frame);
}

static void gchd_out_audio(struct gchd_src *s, AVFrame *f, uint64_t ts)
{
	struct obs_source_audio a = { 0 };
	int ch = f->ch_layout.nb_channels;

	a.format = gchd_audio_format(f->format);
	if (a.format == AUDIO_FORMAT_UNKNOWN || ch < 1 || ch > 2)
		return;
	for (int i = 0; i < MAX_AV_PLANES && f->data[i]; i++)
		a.data[i] = f->data[i];
	a.frames = (uint32_t)f->nb_samples;
	a.speakers = ch == 1 ? SPEAKERS_MONO : SPEAKERS_STEREO;
	a.samples_per_sec = (uint32_t)f->sample_rate;
	a.timestamp = ts;
	obs_source_output_audio(s->source, &a);
}

static AVCodecContext *gchd_open_codec(AVStream *st)
{
	const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
	AVCodecContext *c;

	if (!codec)
		return NULL;
	c = avcodec_alloc_context3(codec);
	if (!c)
		return NULL;
	if (avcodec_parameters_to_context(c, st->codecpar) < 0 ||
	    avcodec_open2(c, codec, NULL) < 0) {
		avcodec_free_context(&c);
		return NULL;
	}
	return c;
}

/* One capture session: open, decode until stop or error. */
static void gchd_session(struct gchd_src *s, const char *path)
{
	AVFormatContext *fc = NULL;
	AVIOContext *io = NULL;
	AVCodecContext *vc = NULL, *ac = NULL;
	AVPacket *pkt = av_packet_alloc();
	AVFrame *frm = av_frame_alloc();
	AVDictionary *opt = NULL;
	struct gchd_clock clock = { 0 };
	unsigned char *buf;
	int vi = -1, ai = -1;

	s->last_video = os_gettime_ns();
	s->blanked = false;
	s->fd = open(path, O_RDWR | O_NONBLOCK);
	if (s->fd < 0) {
		blog(LOG_WARNING, "[gchd] %s: %s", path, strerror(errno));
		goto out;
	}
	gchd_set_mpeg(s->fd);

	buf = av_malloc(GCHD_IO_SIZE);
	io = buf ? avio_alloc_context(buf, GCHD_IO_SIZE, 0, s, gchd_read, NULL,
				      NULL)
		 : NULL;
	fc = avformat_alloc_context();
	if (!io || !fc)
		goto out;
	fc->pb = io;
	fc->flags |= AVFMT_FLAG_CUSTOM_IO;
	av_dict_set(&opt, "probesize", "1000000", 0);
	av_dict_set(&opt, "analyzeduration", "1000000", 0);
	if (avformat_open_input(&fc, NULL, av_find_input_format("mpegts"),
				&opt) < 0) {
		blog(LOG_WARNING, "[gchd] %s: no transport stream", path);
		fc = NULL;
		goto out;
	}
	if (avformat_find_stream_info(fc, NULL) < 0) {
		blog(LOG_WARNING, "[gchd] %s: stream not recognized", path);
		goto out;
	}
	vi = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	ai = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
	if (vi >= 0)
		vc = gchd_open_codec(fc->streams[vi]);
	if (ai >= 0)
		ac = gchd_open_codec(fc->streams[ai]);
	blog(LOG_INFO, "[gchd] capturing from %s (video %s, audio %s)", path,
	     vc ? "yes" : "no", ac ? "yes" : "no");

	while (!s->stop && av_read_frame(fc, pkt) >= 0) {
		AVCodecContext *c = pkt->stream_index == vi ? vc :
				    pkt->stream_index == ai ? ac : NULL;
		AVRational tb = fc->streams[pkt->stream_index]->time_base;

		if (c && avcodec_send_packet(c, pkt) >= 0) {
			while (avcodec_receive_frame(c, frm) >= 0) {
				uint64_t ts = gchd_ts(&clock,
						      frm->best_effort_timestamp,
						      tb);

				if (c == vc)
					gchd_out_video(s, frm, ts);
				else
					gchd_out_audio(s, frm, ts);
				av_frame_unref(frm);
			}
		}
		av_packet_unref(pkt);
	}

out:
	av_dict_free(&opt);
	avcodec_free_context(&vc);
	avcodec_free_context(&ac);
	if (fc)
		avformat_close_input(&fc);
	if (io) {
		av_freep(&io->buffer);
		avio_context_free(&io);
	}
	av_frame_free(&frm);
	av_packet_free(&pkt);
	if (s->fd >= 0)
		close(s->fd);
	s->fd = -1;
}

static bool gchd_path(struct gchd_src *s, char *path, size_t size);

static void *gchd_thread(void *data)
{
	struct gchd_src *s = data;
	char path[300];

	bool told = false;

	os_set_thread_name("gchd-capture");
	blog(LOG_INFO, "[gchd] capture started (source shown)");
	while (!s->stop) {
		if (!gchd_path(s, path, sizeof(path)))
			path[0] = 0;
		if (path[0]) {
			told = false;
			gchd_session(s, path);
			if (!s->stop)
				blog(LOG_INFO, "[gchd] capture from %s ended; retrying",
				     path);
		} else if (!told) {
			blog(LOG_INFO, "[gchd] no device of the elgato_gchd driver; waiting");
			told = true;
		}
		if (s->stop)
			break;
		/* No picture until the device is back. */
		obs_source_output_video2(s->source, NULL);
		for (int i = 0; i < 10 && !s->stop; i++)
			os_sleep_ms(100);
	}
	return NULL;
}

static void gchd_start(struct gchd_src *s)
{
	if (s->thread_running)
		return;
	s->stop = false;
	if (pthread_create(&s->thread, NULL, gchd_thread, s) == 0)
		s->thread_running = true;
}

static void gchd_stop(struct gchd_src *s)
{
	if (!s->thread_running)
		return;
	s->stop = true;
	pthread_join(s->thread, NULL);
	s->thread_running = false;
	obs_source_output_video2(s->source, NULL);
	blog(LOG_INFO, "[gchd] capture stopped (source hidden or settings changed)");
}

/* ------------------------------------------------------------ OBS source */

static const char *gchd_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "Elgato Game Capture HD";
}

/* Device path: the chosen one, else the first device of the driver. */
static bool gchd_path(struct gchd_src *s, char *path, size_t size)
{
	bool chosen;

	pthread_mutex_lock(&s->lock);
	chosen = s->device && *s->device;
	if (chosen)
		snprintf(path, size, "%s", s->device);
	pthread_mutex_unlock(&s->lock);
	return chosen || gchd_find(path, size);
}

/*
 * Device values that differ from OLD (changed elsewhere, or kept by the
 * driver) into the source's settings, without update(); an open
 * properties dialog shows them (reload queued to its thread).
 */
static void gchd_push_settings(struct gchd_src *s, const struct gchd_vals *old,
			       const struct gchd_vals *v)
{
	obs_data_t *st = obs_source_get_settings(s->source);

	gchd_vals_to_settings(v, old, st);
	obs_data_release(st);
	obs_source_update_properties(s->source);
}

/*
 * Worker: applies the settings 0.5 s after the last change and takes over
 * changes made elsewhere every 1.5 s. Device calls only here.
 */
static void *gchd_worker(void *data)
{
	struct gchd_src *s = data;
	uint64_t next_sync = 0;

	os_set_thread_name("gchd-settings");
	while (!s->worker_stop) {
		uint64_t now = os_gettime_ns();
		struct gchd_vals cur = { 0 }, base = { 0 }, shown = { 0 }, v;
		bool apply = false, all = false, sync = false;
		char path[300];

		pthread_mutex_lock(&s->lock);
		if (s->apply_pending && now >= s->apply_at) {
			apply = true;
			s->apply_pending = false;
			cur = s->cur;
			base = s->base;
			shown = s->dlg;
			all = !s->have_base;
		} else if (!s->apply_pending && now >= next_sync) {
			sync = true;
		}
		pthread_mutex_unlock(&s->lock);

		if ((apply || sync) && gchd_path(s, path, sizeof(path))) {
			if (apply) {
				int fd = open(path, O_RDWR | O_NONBLOCK);

				if (fd >= 0) {
					gchd_apply_changes(fd, &cur, &base, &shown,
							   all);
					close(fd);
					blog(LOG_INFO,
					     "[gchd] settings applied: input %d, output %d, mode %d, %.2f Mbit/s, stretch %d",
					     cur.input, cur.output, cur.mode, cur.rate, cur.stretch);
				}
			}
			v = apply ? cur : base;
			if (gchd_read_device(path, &v)) {
				struct gchd_vals old;
				bool push = false, had = false;

				pthread_mutex_lock(&s->lock);
				/* A newer change waits: leave it alone. */
				if (!s->apply_pending) {
					/* Only values the source does not have yet. */
					had = s->have_base;
					old = s->cur;
					push = !had || !gchd_vals_equal(&v, &old);
					s->base = v;
					s->cur = v;
					s->dlg = v;
					s->have_base = true;
				}
				pthread_mutex_unlock(&s->lock);
				if (push)
					gchd_push_settings(s, had ? &old : NULL, &v);
			}
			next_sync = os_gettime_ns() + GCHD_SYNC_NS;
		}
		os_sleep_ms(100);
	}
	return NULL;
}

/*
 * Settings from the properties (OBS calls this for every change while the
 * dialog is open, for every step of a moved slider, and with the old
 * settings on Cancel): the worker applies the changes 0.5 s after the last
 * one, so the picture follows the dialog. Nothing is applied when the
 * source is created (OBS start): the device keeps its own (shared)
 * settings.
 */
static void gchd_update(void *data, obs_data_t *settings)
{
	struct gchd_src *s = data;

	pthread_mutex_lock(&s->lock);
	bfree(s->device);
	s->device = bstrdup(obs_data_get_string(settings, "device"));
	s->cur.input = (int)obs_data_get_int(settings, "input");
	s->cur.output = (int)obs_data_get_int(settings, "output");
	s->cur.rate = obs_data_get_double(settings, "rate");
	s->cur.mode = (int)obs_data_get_int(settings, "bitrate_mode");
	s->cur.stretch = obs_data_get_bool(settings, "stretch");
	s->cur.level31 = obs_data_get_bool(settings, "level31");
	s->cur.range = (int)obs_data_get_int(settings, "hdmi_range");
	for (int i = 0; i < 5; i++)
		s->cur.pic[i] = (int)obs_data_get_int(settings, gchd_pic[i].key);
	s->cur.src_h = (int)obs_data_get_int(settings, "src_h");
	s->cur.src_i = obs_data_get_bool(settings, "src_i");
	if (obs_data_has_user_value(settings, "shown_mode")) {
		s->dlg.mode = (int)obs_data_get_int(settings, "shown_mode");
		s->dlg.rate = obs_data_get_double(settings, "shown_rate");
	}
	if (s->created && s->have_base && !gchd_vals_equal(&s->cur, &s->base)) {
		s->apply_pending = true;
		s->apply_at = os_gettime_ns() + GCHD_APPLY_DELAY_NS;
	}
	pthread_mutex_unlock(&s->lock);
}

static void *gchd_create(obs_data_t *settings, obs_source_t *source)
{
	struct gchd_src *s = bzalloc(sizeof(*s));

	s->source = source;
	s->fd = -1;
	pthread_mutex_init(&s->lock, NULL);
	/* Scenes of 0.5: "Allow 50/60 fps" (allow), the inverse of
	 * "H.264 Level 3.1". */
	if (obs_data_has_user_value(settings, "allow")) {
		if (!obs_data_has_user_value(settings, "level31"))
			obs_data_set_bool(settings, "level31",
					  !obs_data_get_bool(settings, "allow"));
		obs_data_erase(settings, "allow");
	}
	/* OBS deinterlacing, once (the user can change it afterwards). */
	if (!obs_data_get_bool(settings, "deinterlace_set")) {
		obs_source_set_deinterlace_mode(source,
						OBS_DEINTERLACE_MODE_YADIF_2X);
		obs_source_set_deinterlace_field_order(
			source, OBS_DEINTERLACE_FIELD_ORDER_TOP);
		obs_data_set_bool(settings, "deinterlace_set", true);
	}
	gchd_update(s, settings);
	s->created = true;
	/* The worker reads the device's (shared) settings at once. */
	s->worker_stop = false;
	if (pthread_create(&s->worker, NULL, gchd_worker, s) == 0)
		s->worker_running = true;
	return s;
}

static void gchd_destroy(void *data)
{
	struct gchd_src *s = data;

	gchd_stop(s);
	if (s->worker_running) {
		s->worker_stop = true;
		pthread_join(s->worker, NULL);
	}
	pthread_mutex_destroy(&s->lock);
	bfree(s->wide);
	bfree(s->device);
	bfree(s);
}

/* Capture while the source is shown (program or preview). */
static void gchd_show(void *data)
{
	struct gchd_src *s = data;

	s->shown = true;
	gchd_start(s);
}

static void gchd_hide(void *data)
{
	struct gchd_src *s = data;

	s->shown = false;
	gchd_stop(s);
}

static void gchd_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "device", "");
	obs_data_set_default_int(settings, "input", 2);
	obs_data_set_default_int(settings, "output", 0);
	obs_data_set_default_double(settings, "rate", 11.25);
	obs_data_set_default_int(settings, "bitrate_mode",
				 V4L2_MPEG_VIDEO_BITRATE_MODE_CBR);
	obs_data_set_default_bool(settings, "stretch", false);
	obs_data_set_default_bool(settings, "level31", false);
	obs_data_set_default_string(settings, "comp_sizes", "");
	obs_data_set_default_int(settings, "shown_input", -1);
	obs_data_set_default_int(settings, "shown_out", -1);
	obs_data_set_default_int(settings, "hdmi_range", 0);
	for (int i = 0; i < 5; i++)
		obs_data_set_default_int(settings, gchd_pic[i].key, 0);
}

/*
 * Visible settings and slider limits: output size, stretch, bitrate mode and
 * bitrate for composite/S-video; 480x360 VBR only (mode hidden); the slider
 * range follows the mode and the output size; a value outside it is set to
 * the default of the mode.
 */
static void gchd_output_list(obs_property_t *p, obs_data_t *settings,
			     bool component);

static bool gchd_settings_changed(obs_properties_t *props, obs_property_t *p,
				  obs_data_t *settings)
{
	int input = (int)obs_data_get_int(settings, "input");
	struct gchd_mem kept;
	bool have;
	bool analog = input >= 2;
	int o, oslot;
	double lo, hi, r;

	UNUSED_PARAMETER(p);

	/* Other input: the output size the driver keeps for it. */
	if (input != obs_data_get_int(settings, "shown_input")) {
		long ko = analog ? gchd_param("output") :
			  input == 1 ? gchd_param("hd_output") : 0;

		if (ko >= 0 && ko <= (analog ? 2 : 3))
			obs_data_set_int(settings, "output", ko);
		obs_data_set_int(settings, "shown_input", input);
	}
	o = (int)obs_data_get_int(settings, "output");
	if (o < 0 || o > (analog ? 2 : 3))
		o = 0;
	{
		struct gchd_vals sv = { .input = input, .output = o };

		sv.level31 = obs_data_get_bool(settings, "level31");
		sv.src_h = (int)obs_data_get_int(settings, "src_h");
		sv.src_i = obs_data_get_bool(settings, "src_i");
		oslot = gchd_out_slot(&sv);
	}
	gchd_rate_limits(oslot, &lo, &hi);
	have = gchd_kept(input, oslot, &kept);
	r = obs_data_get_double(settings, "rate");

	/* Other output mode (size, input, option): the bitrate last used
	 * there; out of range (none yet): the top of its mode's range. */
	if (oslot != obs_data_get_int(settings, "shown_out")) {
		bool kvbr = oslot == 0 ||
			    (have && kept.mode == V4L2_MPEG_VIDEO_BITRATE_MODE_VBR);

		if (have)
			r = kept.rate[kvbr ? 0 : 1];
		if (r < lo - 1e-6 || r > hi + 1e-6 ||
		    (oslot && kvbr != (r < GCHD_SWITCH - 0.005)))
			r = kvbr && oslot ? GCHD_SWITCH - 0.01 : hi;
		obs_data_set_double(settings, "rate", r);
		obs_data_set_double(settings, "shown_rate", r);
		obs_data_set_int(settings, "shown_out", oslot);
	} else if (r < lo - 1e-6 || r > hi + 1e-6) {
		r = r < lo ? lo : hi;
		obs_data_set_double(settings, "rate", r);
	}
	obs_data_set_int(settings, "bitrate_mode", gchd_rate_mode(oslot, r));

	{
		obs_property_t *out = obs_properties_get(props, "output");
		bool comp = input <= 1;

		/* The list matches the input (not rebuilt while unchanged). */
		const char *first = obs_property_list_item_count(out) ?
				    obs_property_list_item_name(out, 0) : "";
		bool analog_list = strcmp(first, "720x480 NTSC / 720x576 PAL") == 0;

		if (analog_list == comp ||
		    (comp && strcmp(first, "Source resolution") == 0 &&
		     *obs_data_get_string(settings, "comp_sizes")))
			gchd_output_list(out, settings, comp);
		obs_property_set_visible(obs_properties_get(props, "level31"),
					 comp && !obs_data_get_bool(settings, "level31_off"));
	}
	obs_property_set_visible(obs_properties_get(props, "stretch"), analog);
	obs_property_set_visible(obs_properties_get(props, "hdmi_range"), input == 0);
	obs_property_set_visible(obs_properties_get(props, "audio_gain"), input >= 1);
	/* A little above the highest: OBS's slider counts whole steps, and
	 * the last one is lost to rounding for some ranges (29.99 instead
	 * of 30.00); values are rounded to hundredths. */
	obs_property_float_set_limits(obs_properties_get(props, "rate"), lo,
				      hi + 0.004, 0.01);
	return true;
}

/*
 * Component output sizes the source allows, from the driver (source size
 * first), as "WxH:code,..." (code: the "output" value).
 */
static void gchd_comp_sizes(const char *path, char *buf, size_t size)
{
	struct v4l2_frmsizeenum fs = { .pixel_format = V4L2_PIX_FMT_MPEG };
	size_t n = 0;
	int fd = open(path, O_RDWR | O_NONBLOCK);

	buf[0] = 0;
	if (fd < 0)
		return;
	for (fs.index = 0; ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &fs) == 0 &&
			   fs.index < 8; fs.index++) {
		unsigned int w = fs.discrete.width, h = fs.discrete.height;
		int code = !fs.index ? 0 : w == 640 ? 1 : w == 480 ? 2 :
			   w == 1280 ? 3 : -1;

		if (code < 0)
			continue;
		n += (size_t)snprintf(buf + n, size - n, "%s%ux%u:%d",
				      n ? "," : "", w, h, code);
		if (n >= size)
			break;
	}
	close(fd);
}

/* Output size list for the input: composite/S-video or component. */
static void gchd_output_list(obs_property_t *p, obs_data_t *settings,
			     bool component)
{
	const char *sizes = obs_data_get_string(settings, "comp_sizes");

	obs_property_list_clear(p);
	if (!component) {
		obs_property_list_add_int(p, "720x480 NTSC / 720x576 PAL", 0);
		obs_property_list_add_int(p, "640x480", 1);
		obs_property_list_add_int(p, "480x360", 2);
		return;
	}
	if (!sizes || !*sizes)
		sizes = "Source resolution:0,1280x720:3,640x480:1,480x360:2";
	while (*sizes) {
		char name[32];
		const char *colon = strchr(sizes, ':');
		const char *end = strchr(sizes, ',');
		size_t len;

		if (!colon)
			break;
		len = (size_t)(colon - sizes) < sizeof(name) - 1 ?
			      (size_t)(colon - sizes) : sizeof(name) - 1;
		memcpy(name, sizes, len);
		name[len] = 0;
		obs_property_list_add_int(p, name, atoi(colon + 1));
		if (!end)
			break;
		sizes = end + 1;
	}
}

static void gchd_profile_props(obs_properties_t *props, void *data);

static obs_properties_t *gchd_properties(void *data)
{
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;
	char path[300];


	/* Show the device's current (shared) settings. */
	if (data) {
		struct gchd_src *s = data;
		obs_data_t *settings = obs_source_get_settings(s->source);
		struct gchd_vals v;
		bool pending;

		pthread_mutex_lock(&s->lock);
		v = s->cur;
		pthread_mutex_unlock(&s->lock);
		if (gchd_path(s, path, sizeof(path)) &&
		    gchd_read_device(path, &v)) {
			/* A change of the user still waits: keep it. */
			pthread_mutex_lock(&s->lock);
			pending = s->apply_pending;
			pthread_mutex_unlock(&s->lock);
			if (pending)
				goto read_done;
			gchd_vals_to_settings(&v, NULL, settings);
			if (v.input <= 1) {
				char sizes[160];

				gchd_comp_sizes(path, sizes, sizeof(sizes));
				obs_data_set_string(settings, "comp_sizes", sizes);
			}
			pthread_mutex_lock(&s->lock);
			s->cur = v;
			s->base = v;
			s->dlg = v;
			s->have_base = true;
			s->apply_pending = false;
			pthread_mutex_unlock(&s->lock);
			blog(LOG_INFO,
			     "[gchd] properties: device settings read: input %d, output %d, mode %d, %.2f Mbit/s",
			     v.input, v.output, v.mode, v.rate);
		}
read_done:
		obs_data_release(settings);
	}
	p = obs_properties_add_list(props, "device", "Device",
				    OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, gchd_find(path, sizeof(path)) ?
					   "Automatic (connected device)" :
					   "Automatic (no device connected)",
				     "");

	p = obs_properties_add_list(props, "input", "Input", OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_INT);
	obs_property_set_long_description(
		p, "The connector to capture from.");
	obs_property_list_add_int(p, "HDMI", 0);
	obs_property_list_add_int(p, "Component", 1);
	obs_property_list_add_int(p, "Composite", 2);
	obs_property_list_add_int(p, "S-Video", 3);
	obs_property_set_modified_callback(p, gchd_settings_changed);

	p = obs_properties_add_list(props, "output", "Output size",
				    OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_set_long_description(
		p, "The picture size of the video. Smaller sizes need less bitrate.");
	/* Filled for the input by gchd_settings_changed(). */
	obs_property_list_add_int(p, "720x480 NTSC / 720x576 PAL", 0);
	obs_property_list_add_int(p, "640x480", 1);
	obs_property_list_add_int(p, "480x360", 2);
	obs_property_set_modified_callback(p, gchd_settings_changed);

	p = obs_properties_add_float_slider(props, "rate", "Bitrate", 3.0,
					    11.25, 0.01);
	obs_property_float_set_suffix(p, " Mbit/s");
	obs_property_set_long_description(
		p, "Higher gives a better picture and larger files.");

	obs_property_set_long_description(
		obs_properties_add_bool(props, "stretch", "Stretch SD input"),
		"Widens the picture to 16:9.");
	obs_property_set_long_description(
		obs_properties_add_bool(props, "level31", "H.264 Level 3.1"),
		"Makes the video playable on older devices, at a lower bitrate (HDMI 720p: also half the frame rate).");
	p = obs_properties_add_list(props, "hdmi_range", "HDMI color range",
				    OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_set_long_description(
		p, "For computers: choose Expanded if blacks look gray.");
	obs_property_list_add_int(p, "Standard", 0);
	obs_property_list_add_int(p, "Expanded", 1);
	for (int i = 0; i < 5; i++)
		obs_properties_add_int_slider(props, gchd_pic[i].key, gchd_pic[i].name,
					      gchd_pic[i].lo, gchd_pic[i].hi, 1);
	{
		static const char *const help[5] = {
			"Makes the picture lighter or darker.",
			"The difference between dark and light parts.",
			"The strength of the colors.",
			"Shifts the colors.",
			"The volume of the analog audio input.",
		};

		for (int i = 0; i < 5; i++)
			obs_property_set_long_description(
				obs_properties_get(props, gchd_pic[i].key), help[i]);
	}
	/* Hidden while the driver marks the hue inactive (PAL source on
	 * composite/S-video); a change is pushed by the worker, which rebuilds
	 * the properties. */
	if (data) {
		struct gchd_src *s = data;
		bool off;

		pthread_mutex_lock(&s->lock);
		off = s->cur.hue_off;
		pthread_mutex_unlock(&s->lock);
		obs_property_set_visible(obs_properties_get(props, "hue"), !off);
	}
	gchd_profile_props(props, data);
	return props;
}

/* ------------------------------------------------------------ profiles */

/*
 * gchd-profile (from PATH) with ARGV; its output (stdout and stderr, up to
 * SIZE - 1 bytes, last newline removed) in OUT. Returns the exit status,
 * -1 when it cannot be run.
 */
static int gchd_profile_run(char *const argv[], char *out, size_t size)
{
	int r = gchd_spawn(argv, out, size);

	if (r == -1 && !out[0])
		snprintf(out, size, "gchd-profile not found (install the driver's core part)");
	return r;
}

/* A profile name gchd-profile accepts. */
static bool gchd_profile_name_ok(const char *name)
{
	size_t n = strlen(name);

	if (n == 0 || n > 64 || name[0] == ' ' || name[0] == '.' || name[0] == '-')
		return false;
	for (size_t i = 0; i < n; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '_' ||
		      c == '-'))
			return false;
	}
	return true;
}

/* Profile list, by name (cleared first). */
static void gchd_profile_list(obs_property_t *p)
{
	char *argv[] = { "gchd-profile", "list", NULL };
	char out[8192], *save = NULL;

	obs_property_list_clear(p);
	if (gchd_profile_run(argv, out, sizeof(out)) != 0)
		return;
	for (char *line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strrchr(line, '\t');

		if (!tab)
			continue;
		*tab = '\0';
		obs_property_list_add_string(p, line, line);
	}
}

/* Question and warning boxes (gchd-dialog.cpp). */
bool gchd_ask(const char *title, const char *text);
void gchd_warn(const char *title, const char *text);

/*
 * Profile button: ACTION ("load", "save", "delete") on the profile named
 * in the Profile field (chosen from the list or typed). The result shows
 * in the field and the list (PROPS, the shown properties); replacing and
 * deleting ask first; an error is shown in a box.
 */
static bool gchd_profile_action(obs_properties_t *props, void *data,
				 const char *action)
{
	struct gchd_src *s = data;
	obs_data_t *st;
	char path[300], out[160], name[80], text[300];
	char *a, *e;
	int r;

	if (!s)
		return false;
	st = obs_source_get_settings(s->source);
	snprintf(name, sizeof(name), "%s", obs_data_get_string(st, "profile"));
	obs_data_release(st);
	/* Leading and trailing spaces of a typed name are not part of it. */
	for (a = name; *a == ' '; a++)
		;
	memmove(name, a, strlen(a) + 1);
	for (e = name + strlen(name); e > name && e[-1] == ' ';)
		*--e = '\0';
	if (!gchd_profile_name_ok(name)) {
		gchd_warn("Profiles",
			  name[0] ? "Invalid profile name: use letters, digits, space, '.', '_' and '-' (not first), at most 64 characters."
				  : "Choose a profile, or type a name for a new one.");
		return false;
	}
	if (strcmp(action, "delete") && !gchd_path(s, path, sizeof(path))) {
		gchd_warn("Profiles", "No Elgato Game Capture HD connected.");
		return false;
	}

	if (!strcmp(action, "load")) {
		char *argv[] = { "gchd-profile", "-d", path, "load", name, NULL };

		/* A change of the user still waiting would undo the profile. */
		pthread_mutex_lock(&s->lock);
		s->apply_pending = false;
		pthread_mutex_unlock(&s->lock);
		r = gchd_profile_run(argv, out, sizeof(out));
		blog(LOG_INFO, "[gchd] profile '%s' loaded: %d", name, r);
		if (r != 0) {
			snprintf(text, sizeof(text), "Profile '%s' not loaded: %s", name, out);
			gchd_warn("Profiles", text);
		}
	} else if (!strcmp(action, "save")) {
		char *show[] = { "gchd-profile", "show", name, NULL };
		char *argv[] = { "gchd-profile", "-d", path, "save", name,
				 "--replace", NULL };

		if (gchd_profile_run(show, out, sizeof(out)) == 0) {
			snprintf(text, sizeof(text),
				 "Profile '%s' exists. Replace it with the current settings?",
				 name);
			if (!gchd_ask("Replace profile", text))
				return false;
		}
		r = gchd_profile_run(argv, out, sizeof(out));
		if (r != 0) {
			snprintf(text, sizeof(text), "Profile '%s' not saved: %s", name, out);
			gchd_warn("Profiles", text);
		}
	} else {
		char *argv[] = { "gchd-profile", "delete", name, NULL };

		snprintf(text, sizeof(text), "Delete profile '%s'?", name);
		if (!gchd_ask("Delete profile", text))
			return false;
		r = gchd_profile_run(argv, out, sizeof(out));
		if (r != 0) {
			snprintf(text, sizeof(text), "Profile '%s' not deleted: %s", name, out);
			gchd_warn("Profiles", text);
		} else {
			st = obs_source_get_settings(s->source);
			obs_data_set_string(st, "profile", "");
			obs_data_release(st);
		}
	}
	/* OBS redraws the shown properties after a button: the list in them. */
	if (props)
		gchd_profile_list(obs_properties_get(props, "profile"));
	return true;
}

static bool gchd_profile_load(obs_properties_t *props, obs_property_t *p, void *data)
{
	UNUSED_PARAMETER(p);
	return gchd_profile_action(props, data, "load");
}

static bool gchd_profile_save(obs_properties_t *props, obs_property_t *p, void *data)
{
	UNUSED_PARAMETER(p);
	return gchd_profile_action(props, data, "save");
}

static bool gchd_profile_delete(obs_properties_t *props, obs_property_t *p, void *data)
{
	UNUSED_PARAMETER(p);
	return gchd_profile_action(props, data, "delete");
}

/* The "Profiles" group of the properties: a name field with the saved
 * profiles (choose one, or type a new name) and Load, Save, Delete (DATA:
 * the source, passed to the buttons). */
static void gchd_profile_props(obs_properties_t *props, void *data)
{
	obs_properties_t *pp = obs_properties_create();
	obs_property_t *p;

	p = obs_properties_add_list(pp, "profile", "Profile",
				    OBS_COMBO_TYPE_EDITABLE,
				    OBS_COMBO_FORMAT_STRING);
	gchd_profile_list(p);
	obs_property_set_long_description(
		p, "Saves all settings under a name, to load them again later. Type a new name to save a new profile.");
	obs_properties_add_button2(pp, "profile_load", "Load", gchd_profile_load, data);
	obs_properties_add_button2(pp, "profile_save", "Save", gchd_profile_save, data);
	obs_properties_add_button2(pp, "profile_delete", "Delete",
				   gchd_profile_delete, data);
	obs_properties_add_group(props, "profiles", "Profiles", OBS_GROUP_NORMAL, pp);
}

static struct obs_source_info gchd_source_info = {
	.id = "elgato_gchd_source",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_AUDIO |
			OBS_SOURCE_DO_NOT_DUPLICATE,
	.get_name = gchd_get_name,
	.create = gchd_create,
	.destroy = gchd_destroy,
	.update = gchd_update,
	.get_defaults = gchd_defaults,
	.get_properties = gchd_properties,
	.show = gchd_show,
	.hide = gchd_hide,
	.icon_type = OBS_ICON_TYPE_CAMERA,
};

bool obs_module_load(void)
{
	obs_register_source(&gchd_source_info);
	return true;
}

const char *obs_module_description(void)
{
	return "Elgato Game Capture HD (elgato_gchd driver)";
}
