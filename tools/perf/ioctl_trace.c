/* Which code makes the system's ioctl calls, how often and for how long: a
 * GPU driver's user-mode half (PowerVR's libsrv_um, for one) reaches its
 * kernel half only through ioctl, so this shows which renderer calls cost a
 * trip into the kernel. Loaded into the game with LD_PRELOAD:
 *
 *   IOCTL_OUT=/path/trace IOCTL_START=30 IOCTL_SECONDS=10 \
 *       LD_PRELOAD=./libioctl_trace.so ./Sparta ...
 *
 * Counts calls from IOCTL_START to IOCTL_START + IOCTL_SECONDS (wall-clock
 * seconds from start-up) by call stack, then writes /path/trace.stacks, one
 * line per stack: calls, total microseconds, the request, the first two
 * 32-bit words of its argument (a PowerVR bridge call's group and function)
 * and the return addresses, innermost first; and /path/trace.maps.
 * tools/perf/sampler_report.py --stacks names the addresses.
 * Only the program named IOCTL_PROGRAM (default Sparta) is traced. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

enum { kDepth = 10, kSlots = 4096 };

struct entry {
    uint64_t calls;
    uint64_t ns;
    unsigned long request;
    uint32_t word0, word1;
    int depth;
    void *frames[kDepth];
};

static struct entry *table;
static int active, done;
static double start_s, stop_s;
static struct timespec begin;
static char out_base[512];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static __thread int inside;

static double seconds_since(const struct timespec *from) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - from->tv_sec) + (double)(now.tv_nsec - from->tv_nsec) / 1e9;
}

static void dump(void) {
    char path[600];
    snprintf(path, sizeof path, "%s.stacks", out_base);
    FILE *f = fopen(path, "w");
    if (f != NULL) {
        for (int i = 0; i < kSlots; i++) {
            const struct entry *e = &table[i];
            if (e->calls == 0) continue;
            fprintf(f, "%llu %llu 0x%lx %u %u", (unsigned long long)e->calls, (unsigned long long)(e->ns / 1000u),
                    e->request, e->word0, e->word1);
            for (int d = 0; d < e->depth; d++) fprintf(f, " %p", e->frames[d]);
            fputc('\n', f);
        }
        fclose(f);
    }
    snprintf(path, sizeof path, "%s.maps", out_base);
    FILE *to = fopen(path, "w");
    FILE *from = fopen("/proc/self/maps", "r");
    if (to != NULL && from != NULL) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, from)) > 0) fwrite(buf, 1, n, to);
    }
    if (from != NULL) fclose(from);
    if (to != NULL) fclose(to);
}

static void record(unsigned long request, void *arg, uint64_t ns) {
    void *frames[kDepth + 1];
    /* frames[0] is this function. */
    int depth = backtrace(frames, kDepth + 1) - 1;
    if (depth < 0) depth = 0;
    uint32_t w0 = 0, w1 = 0;
    if (_IOC_SIZE(request) >= 8u && arg != NULL) {
        memcpy(&w0, arg, 4);
        memcpy(&w1, (char *)arg + 4, 4);
    }
    uint64_t h = request * 0x9E3779B97F4A7C15ull ^ ((uint64_t)w0 << 32 | w1);
    for (int d = 0; d < depth; d++) h = (h ^ (uint64_t)(uintptr_t)frames[d + 1]) * 0x100000001B3ull;
    pthread_mutex_lock(&lock);
    for (int probe = 0; probe < kSlots; probe++) {
        struct entry *e = &table[(h + (uint64_t)probe) % kSlots];
        if (e->calls == 0) {
            e->request = request;
            e->word0 = w0;
            e->word1 = w1;
            e->depth = depth;
            memcpy(e->frames, frames + 1, (size_t)depth * sizeof(void *));
        } else if (e->request != request || e->word0 != w0 || e->word1 != w1 || e->depth != depth ||
                   memcmp(e->frames, frames + 1, (size_t)depth * sizeof(void *)) != 0) {
            continue;
        }
        e->calls++;
        e->ns += ns;
        break;
    }
    pthread_mutex_unlock(&lock);
}

int ioctl(int fd, unsigned long request, ...) {
    static int (*real)(int, unsigned long, ...);
    if (real == NULL) real = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    if (!active || done || inside) return real(fd, request, arg);
    const double t = seconds_since(&begin);
    if (t < start_s) return real(fd, request, arg);
    if (t >= stop_s) {
        pthread_mutex_lock(&lock);
        if (!done) {
            done = 1;
            dump();
        }
        pthread_mutex_unlock(&lock);
        return real(fd, request, arg);
    }
    struct timespec before;
    clock_gettime(CLOCK_MONOTONIC, &before);
    const int result = real(fd, request, arg);
    const double took = seconds_since(&before);
    inside = 1;
    record(request, arg, (uint64_t)(took * 1e9));
    inside = 0;
    return result;
}

__attribute__((constructor)) static void ioctl_trace_start(void) {
    extern char *program_invocation_short_name;
    const char *program = getenv("IOCTL_PROGRAM");
    if (strcmp(program_invocation_short_name, program ? program : "Sparta") != 0) return;
    const char *out = getenv("IOCTL_OUT");
    if (out == NULL || *out == '\0' || strlen(out) >= sizeof out_base) return;
    strcpy(out_base, out);
    const char *start_text = getenv("IOCTL_START");
    const char *seconds_text = getenv("IOCTL_SECONDS");
    start_s = start_text ? atof(start_text) : 0.0;
    stop_s = start_s + (seconds_text ? atof(seconds_text) : 10.0);
    table = calloc(kSlots, sizeof *table);
    if (table == NULL) return;
    clock_gettime(CLOCK_MONOTONIC, &begin);
    /* backtrace loads libgcc_s on first use: do that now, not inside a call. */
    void *warm[2];
    backtrace(warm, 2);
    active = 1;
}
