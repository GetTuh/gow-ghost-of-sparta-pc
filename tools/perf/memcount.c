/* LD_PRELOAD shim: bytes and calls of memcpy/memmove/memset by caller, between
 * MEMCOUNT_START and MEMCOUNT_START+MEMCOUNT_SECONDS (wall seconds from start).
 * Writes MEMCOUNT_OUT: "file offset kind calls bytes" per caller; the offset
 * goes to llvm-symbolizer --obj=BINARY --inlines. Build:
 *     clang -O2 -shared -fPIC -fno-builtin -o libmemcount.so memcount.c -ldl -lpthread
 * Compile the files of interest with -gline-tables-only for exact lines. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SLOTS 65536
struct slot { _Atomic uintptr_t key; _Atomic uint64_t calls, bytes; };
static struct slot table[3][SLOTS];
static _Atomic int active;
static void *(*real_memcpy)(void *, const void *, size_t);
static void *(*real_memmove)(void *, const void *, size_t);
static void *(*real_memset)(void *, int, size_t);

static void note(int kind, uintptr_t caller, size_t n) {
    if (!atomic_load_explicit(&active, memory_order_relaxed)) return;
    uintptr_t h = (caller >> 2) * 0x9E3779B97F4A7C15ull;
    for (unsigned i = 0; i < 64; ++i) {
        struct slot *s = &table[kind][(h + i) & (SLOTS - 1)];
        uintptr_t k = atomic_load_explicit(&s->key, memory_order_relaxed);
        if (k == 0) {
            uintptr_t zero = 0;
            if (!atomic_compare_exchange_strong(&s->key, &zero, caller) && zero != caller) continue;
        } else if (k != caller) continue;
        atomic_fetch_add_explicit(&s->calls, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&s->bytes, n, memory_order_relaxed);
        return;
    }
}

/* Byte loops for use before dlsym resolves (and inside it). */
static void *slow_copy(void *d, const void *s, size_t n) {
    unsigned char *dd = d; const unsigned char *ss = s;
    if (dd < ss) for (size_t i = 0; i < n; ++i) dd[i] = ss[i];
    else for (size_t i = n; i-- > 0;) dd[i] = ss[i];
    return d;
}
void *memcpy(void *d, const void *s, size_t n) {
    note(0, (uintptr_t)__builtin_return_address(0), n);
    return real_memcpy ? real_memcpy(d, s, n) : slow_copy(d, s, n);
}
void *memmove(void *d, const void *s, size_t n) {
    note(1, (uintptr_t)__builtin_return_address(0), n);
    return real_memmove ? real_memmove(d, s, n) : slow_copy(d, s, n);
}
void *memset(void *d, int c, size_t n) {
    note(2, (uintptr_t)__builtin_return_address(0), n);
    if (real_memset) return real_memset(d, c, n);
    unsigned char *dd = d; for (size_t i = 0; i < n; ++i) dd[i] = (unsigned char)c;
    return d;
}

static void *window(void *arg) {
    (void)arg;
    const char *a = getenv("MEMCOUNT_START"), *b = getenv("MEMCOUNT_SECONDS"), *out = getenv("MEMCOUNT_OUT");
    double start = a ? atof(a) : 0, secs = b ? atof(b) : 10;
    struct timespec t = {(time_t)start, (long)((start - (time_t)start) * 1e9)};
    nanosleep(&t, NULL);
    atomic_store(&active, 1);
    t.tv_sec = (time_t)secs; t.tv_nsec = (long)((secs - (time_t)secs) * 1e9);
    nanosleep(&t, NULL);
    atomic_store(&active, 0);
    FILE *f = fopen(out ? out : "/tmp/memcount.txt", "w");
    if (!f) return NULL;
    static const char *names[3] = {"memcpy", "memmove", "memset"};
    for (int k = 0; k < 3; ++k)
        for (unsigned i = 0; i < SLOTS; ++i) {
            struct slot *s = &table[k][i];
            uintptr_t key = atomic_load(&s->key);
            if (!key) continue;
            Dl_info info; const char *file = "?"; uintptr_t off = key;
            if (dladdr((void *)key, &info) && info.dli_fname) { file = info.dli_fname; off = key - (uintptr_t)info.dli_fbase; }
            fprintf(f, "%s %lx %s %llu %llu\n", file, (unsigned long)off, names[k],
                    (unsigned long long)atomic_load(&s->calls), (unsigned long long)atomic_load(&s->bytes));
        }
    fclose(f);
    return NULL;
}

__attribute__((constructor)) static void init(void) {
    real_memcpy = dlsym(RTLD_NEXT, "memcpy");
    real_memmove = dlsym(RTLD_NEXT, "memmove");
    real_memset = dlsym(RTLD_NEXT, "memset");
    pthread_t th; pthread_create(&th, NULL, window, NULL); pthread_detach(th);
}
