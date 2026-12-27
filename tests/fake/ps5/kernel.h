#pragma once
#include <stdint.h>
#include <sys/types.h>
intptr_t kernel_dynlib_dlsym(pid_t, uint32_t, const char *);
