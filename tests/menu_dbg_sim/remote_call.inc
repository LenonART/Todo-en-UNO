/* a PC stand-in for ptrace: the stepped system call is carried out here; the pages it writes are noted as touched */
#include <sys/wait.h>
#include <time.h>
struct reg { int64_t r_rip, r_rax, r_rdi, r_rsi, r_rdx, r_r10, r_r8, r_r9, r_rflags; };
#define PT_ATTACH 10
#define PT_DETACH 11
#define PT_STEP 9
#define PT_GETREGS 33
#define PT_SETREGS 34
#define PT_GETLWPLIST 28
static struct reg fr;
static void touched_add(uint64_t at) { (void)at; }
static pid_t fake_wait(pid_t p, int *st, int o) { (void)o; *st = 0x137f; return p; }
#define waitpid fake_wait
static int rc_ptrace(int q, pid_t p, void *a, int d) {
    (void)p;
    if (q == PT_GETLWPLIST) { *(pid_t *)a = 5; return 1; }
    if (q == PT_GETREGS) *(struct reg *)a = fr;
    if (q == PT_SETREGS) fr = *(struct reg *)a;
    if (q == PT_STEP) {
        if (fr.r_rax == 477) {
            char *m = mmap((void *)fr.r_rdi, fr.r_rsi + (fr.r_rdi ? 0 : 0x4000), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (m != MAP_FAILED) m = (char *)(((uintptr_t)m + 0x3fff) & ~(uintptr_t)0x3fff);   /* 16 KiB pages, as on the console */
            fr.r_rax = (int64_t)m, fr.r_rflags = m == MAP_FAILED;
        } else if (fr.r_rax == 232) {
            clock_gettime(CLOCK_REALTIME, (struct timespec *)fr.r_rsi);
            touched_add((uint64_t)fr.r_rsi);
            fr.r_rax = 0, fr.r_rflags = 0;
        }
        fr.r_rip += 2;
    }
    return 0;
}
