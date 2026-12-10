/* A sampling profiler for machines where perf is not available or not
 * allowed (a handheld's firmware, a rootless container): loaded into the
 * game with LD_PRELOAD, it takes a sample of the interrupted instruction
 * (and, on arm64, the return address) of whichever thread is using the CPU,
 * SAMPLER_HZ times per CPU-second, and writes them out once the window ends.
 *
 *   SAMPLER_OUT=/path/prof SAMPLER_START=30 SAMPLER_SECONDS=15 \
 *       LD_PRELOAD=./libsampler.so ./Sparta ...
 *
 * SAMPLER_START and SAMPLER_SECONDS are wall-clock seconds from start-up.
 * Only the program named SAMPLER_PROGRAM (default Sparta) is sampled. Each
 * thread has its own CPU-time timer (threads are caught at pthread_create),
 * so a sample is always of a thread that is using the CPU, and a thread's
 * sample count over SAMPLER_HZ is its CPU time. They are POSIX timers, which
 * exec deletes: an itimer would survive exec without its handler and kill the
 * new program with its first SIGPROF.
 *
 * Writes /path/prof.samples (binary, see tools/perf/sampler_report.py),
 * /path/prof.maps (/proc/self/maps) and /path/prof.threads (tid and name).
 * Everything the signal handler does is async-signal-safe: the buffer is
 * allocated up front and the files are written with open and write. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

struct sample {
    uint64_t pc;
    uint64_t lr;
    uint32_t tid;
    uint32_t ms; /* since start-up */
};

static struct sample *samples;
static uint32_t capacity;
static uint32_t count;
static int done;
static struct timespec begin;
static double start_s, stop_s;
static char out_base[512];
static long hz;
static int active;
static timer_t timers[256];
static volatile uint32_t timer_count;

static double since_begin(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - begin.tv_sec) + (double)(now.tv_nsec - begin.tv_nsec) / 1e9;
}

static int open_out(const char *suffix) {
    char path[600];
    size_t n = strlen(out_base), m = strlen(suffix);
    if (n + m + 1 > sizeof path) return -1;
    memcpy(path, out_base, n);
    memcpy(path + n, suffix, m + 1);
    return open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
}

static void copy_file(const char *from, int to) {
    char buf[4096];
    int fd = open(from, O_RDONLY);
    if (fd < 0) return;
    ssize_t r;
    while ((r = read(fd, buf, sizeof buf)) > 0) (void)!write(to, buf, (size_t)r);
    close(fd);
}

/* Unsigned decimal, without stdio. */
static size_t put_u32(char *p, uint32_t v) {
    char tmp[12];
    size_t n = 0, i;
    do { tmp[n++] = (char)('0' + v % 10u); v /= 10u; } while (v != 0u);
    for (i = 0; i < n; i++) p[i] = tmp[n - 1 - i];
    return n;
}

static void dump(void) {
    uint32_t n = timer_count;
    for (uint32_t i = 0; i < n && i < 256u; i++) timer_delete(timers[i]);
    int fd = open_out(".samples");
    if (fd >= 0) {
        const uint32_t header[2] = {0x31504d53u /* "SMP1" */, count};
        (void)!write(fd, header, sizeof header);
        (void)!write(fd, samples, (size_t)count * sizeof *samples);
        close(fd);
    }
    fd = open_out(".maps");
    if (fd >= 0) {
        copy_file("/proc/self/maps", fd);
        close(fd);
    }
    fd = open_out(".threads");
    if (fd >= 0) {
        /* Every distinct tid seen, with its name. */
        for (uint32_t i = 0; i < count; i++) {
            uint32_t tid = samples[i].tid, j;
            for (j = 0; j < i && samples[j].tid != tid; j++) {}
            if (j != i) continue;
            char path[64] = "/proc/self/task/";
            size_t n = 16;
            n += put_u32(path + n, tid);
            memcpy(path + n, "/comm", 6);
            char line[16];
            size_t k = put_u32(line, tid);
            line[k++] = ' ';
            (void)!write(fd, line, k);
            copy_file(path, fd);
        }
        close(fd);
    }
}

static void on_prof(int sig, siginfo_t *info, void *context) {
    (void)sig;
    (void)info;
    if (done) return;
    double t = since_begin();
    if (t < start_s) return;
    uint32_t slot = t < stop_s ? __atomic_fetch_add(&count, 1u, __ATOMIC_RELAXED) : capacity;
    if (slot >= capacity) {
        /* Whichever thread gets here first writes the profile. */
        if (__atomic_exchange_n(&done, 1, __ATOMIC_ACQ_REL) == 0) {
            if (count > capacity) count = capacity;
            dump();
        }
        return;
    }
    ucontext_t *uc = (ucontext_t *)context;
    struct sample *s = &samples[slot];
#if defined(__aarch64__)
    s->pc = uc->uc_mcontext.pc;
    s->lr = uc->uc_mcontext.regs[30];
#elif defined(__x86_64__)
    s->pc = (uint64_t)uc->uc_mcontext.gregs[REG_RIP];
    s->lr = 0;
#endif
    s->tid = (uint32_t)syscall(SYS_gettid);
    s->ms = (uint32_t)(t * 1000.0);
}

/* A CPU-time timer for the calling thread, signalling that thread. */
static void start_thread_timer(void) {
    uint32_t slot = __atomic_fetch_add(&timer_count, 1u, __ATOMIC_RELAXED);
    if (slot >= 256u) return;
    struct sigevent event;
    memset(&event, 0, sizeof event);
    event.sigev_notify = SIGEV_THREAD_ID;
    event.sigev_signo = SIGPROF;
    event._sigev_un._tid = (pid_t)syscall(SYS_gettid);
    if (timer_create(CLOCK_THREAD_CPUTIME_ID, &event, &timers[slot]) != 0) return;
    struct itimerspec every;
    every.it_interval.tv_sec = 0;
    every.it_interval.tv_nsec = 1000000000L / hz;
    every.it_value = every.it_interval;
    timer_settime(timers[slot], 0, &every, NULL);
}

struct start_args {
    void *(*routine)(void *);
    void *arg;
};

static void *thread_start(void *p) {
    struct start_args args = *(struct start_args *)p;
    free(p);
    if (!done) start_thread_timer();
    return args.routine(args.arg);
}

int pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*routine)(void *), void *arg) {
    static int (*real)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
    if (real == NULL) real = (int (*)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *))dlsym(RTLD_NEXT, "pthread_create");
    struct start_args *args = active ? malloc(sizeof *args) : NULL;
    if (args == NULL) return real(thread, attr, routine, arg);
    args->routine = routine;
    args->arg = arg;
    int result = real(thread, attr, thread_start, args);
    if (result != 0) free(args);
    return result;
}

__attribute__((constructor)) static void sampler_start(void) {
    extern char *program_invocation_short_name;
    const char *program = getenv("SAMPLER_PROGRAM");
    if (strcmp(program_invocation_short_name, program ? program : "Sparta") != 0) return;
    const char *out = getenv("SAMPLER_OUT");
    if (out == NULL || *out == '\0' || strlen(out) >= sizeof out_base) return;
    strcpy(out_base, out);
    const char *hz_text = getenv("SAMPLER_HZ");
    const char *start_text = getenv("SAMPLER_START");
    const char *seconds_text = getenv("SAMPLER_SECONDS");
    hz = hz_text ? atol(hz_text) : 1000;
    if (hz < 10) hz = 10;
    start_s = start_text ? atof(start_text) : 0.0;
    stop_s = start_s + (seconds_text ? atof(seconds_text) : 10.0);
    /* At most four busy threads for the whole window. */
    capacity = (uint32_t)((stop_s - start_s) * (double)hz * 4.0) + 1024u;
    samples = mmap(NULL, (size_t)capacity * sizeof *samples, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS,
                   -1, 0);
    if (samples == MAP_FAILED) return;
    clock_gettime(CLOCK_MONOTONIC, &begin);
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_sigaction = on_prof;
    action.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&action.sa_mask);
    sigaction(SIGPROF, &action, NULL);
    active = 1;
    start_thread_timer();
}
