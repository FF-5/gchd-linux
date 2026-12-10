/* User-space versions of the kernel functions the parser calls. */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdio.h>

void *__kmalloc(size_t n, unsigned int f) { return malloc(n); }
void *kmalloc_large(size_t n, unsigned int f) { return malloc(n); }
void *__kvmalloc_node(size_t n, unsigned int f, int node) { return malloc(n); }
void *kvmalloc_node(size_t n, unsigned int f, int node) { return malloc(n); }
void *kmemdup(const void *p, size_t n, unsigned int f)
{
	void *q = malloc(n);
	if (q)
		memcpy(q, p, n);
	return q;
}
void *kvmemdup(const void *p, size_t n, unsigned int f) { return kmemdup(p, n, f); }
void kfree(const void *p) { free((void *)p); }
void kvfree(const void *p) { free((void *)p); }
unsigned long _raw_spin_lock_irqsave(void *l) { return 0; }
void _raw_spin_unlock_irqrestore(void *l, unsigned long f) { }
void _raw_spin_lock(void *l) { }
void _raw_spin_unlock(void *l) { }
static long long mono_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000000LL + t.tv_nsec;
}
long long ktime_get(void) { return mono_ns(); }
unsigned long long ktime_get_ns(void) { return mono_ns(); }
unsigned long long ktime_get_mono_fast_ns(void) { return mono_ns(); }
_Bool gchd_debug;
_Bool gchd_timing;
unsigned long jiffies;
void fortify_panic(const char *name) { fprintf(stderr, "fortify_panic %s\n", name); abort(); }
void __fortify_panic(unsigned char reason, size_t avail, size_t size) { abort(); }
void v4l2_event_queue(void *vdev, const void *ev) { }
void gchd_mark(void *d, const char *fmt, ...) { }
/* Logging: dynamic debug and rate limiting are compiled in, the output is not needed. */
int ___ratelimit(void *rs, const char *func) { return 0; }
void __dynamic_dev_dbg(void *desc, const void *dev, const char *fmt, ...) { }
void _dev_info(const void *dev, const char *fmt, ...) { }
void _dev_warn(const void *dev, const char *fmt, ...) { }
