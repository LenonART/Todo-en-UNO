/* The SDK reaches the kernel through one shared pipe and socket pair per process, set up in two steps and with no lock;
 * mdbg_copyin/out also swap this process's credentials through it. Two threads at once (the watcher, the menu's sender
 * and its server) send each other's reads and writes to the wrong address. Every call goes through here, one at a time.
 * Linked with -Wl,--wrap=<name> for each. */
#include <pthread.h>
#include <stdint.h>
#include <sys/types.h>

static pthread_mutex_t g_k;
/* Off until main(): the SDK's own start code calls some of these before libpthread's functions are resolved (v17 died
 * there, on injection). */
static volatile int g_on;
void vr_klock_start(void) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);   /* mdbg calls kernel_* itself */
    pthread_mutex_init(&g_k, &a);
    pthread_mutexattr_destroy(&a);
    g_on = 1;
}
/* For a job that also uses kernel calls without a wrapper of their own (own_loader.c). */
void vr_klock_hold(void) { if (g_on) pthread_mutex_lock(&g_k); }
void vr_klock_release(void) { if (g_on) pthread_mutex_unlock(&g_k); }
#define LOCKED(type, name, params, args)                 \
    type __real_##name params;                           \
    type __wrap_##name params {                          \
        const int on = g_on;                             \
        if (on) pthread_mutex_lock(&g_k);                \
        const type r = __real_##name args;               \
        if (on) pthread_mutex_unlock(&g_k);              \
        return r;                                        \
    }
LOCKED(int32_t, kernel_copyin, (const void *u, intptr_t k, size_t n), (u, k, n))
LOCKED(int32_t, kernel_copyout, (intptr_t k, void *u, size_t n), (k, u, n))
LOCKED(intptr_t, kernel_dynlib_dlsym, (pid_t p, uint32_t h, const char *s), (p, h, s))
LOCKED(intptr_t, kernel_get_proc, (pid_t p), (p))
LOCKED(uint64_t, kernel_getlong, (intptr_t a), (a))
LOCKED(int, kernel_mprotect, (pid_t p, intptr_t a, size_t n, int prot), (p, a, n, prot))
LOCKED(int, kernel_proc_copyin, (pid_t p, const void *b, intptr_t a, size_t n), (p, b, a, n))
LOCKED(int, kernel_proc_copyout, (pid_t p, intptr_t a, void *b, size_t n), (p, a, b, n))
LOCKED(int32_t, kernel_set_ucred_authid, (pid_t p, uint64_t a), (p, a))
LOCKED(int32_t, kernel_set_ucred_caps, (pid_t p, const uint8_t c[16]), (p, c))
LOCKED(int, mdbg_copyin, (pid_t p, const void *b, intptr_t a, size_t n), (p, b, a, n))
LOCKED(int, mdbg_copyout, (pid_t p, intptr_t a, void *b, size_t n), (p, a, b, n))
