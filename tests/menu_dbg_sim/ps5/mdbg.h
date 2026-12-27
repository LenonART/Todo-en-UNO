#pragma once
#include <stddef.h>
#include <sys/types.h>
int mdbg_copyin(pid_t, const void *, intptr_t, size_t);
int mdbg_copyout(pid_t, intptr_t, void *, size_t);
