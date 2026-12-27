#pragma once
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
intptr_t kernel_dynlib_dlsym(pid_t, uint32_t, const char *);
int kernel_mprotect(pid_t, intptr_t, size_t, int);
int kernel_set_ucred_authid(pid_t, uint64_t);
int kernel_set_ucred_caps(pid_t, const uint8_t *);
int kernel_proc_copyin(pid_t, const void *, intptr_t, size_t);
