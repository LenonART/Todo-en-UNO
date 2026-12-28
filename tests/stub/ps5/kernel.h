#include <sys/types.h>
#include <stdint.h>
int kernel_proc_copyin(pid_t pid, const void *buf, intptr_t addr, size_t len);
intptr_t kernel_get_proc(pid_t pid);
uint64_t kernel_get_ucred_authid(pid_t pid);
intptr_t kernel_dynlib_mapbase_addr(pid_t pid, uint32_t handle);
intptr_t kernel_dynlib_entry_addr(pid_t pid, uint32_t handle);
int kernel_get_vmem_protection(pid_t pid, intptr_t addr, size_t len);
uint32_t kernel_get_fw_version(void);
int kernel_get_targetid(uint8_t *o);
int kernel_set_targetid(uint8_t v);
int kernel_get_secflags(uint32_t *o);
int kernel_set_secflags(uint32_t v);
int kernel_get_utokflags(uint8_t *o);
int kernel_set_utokflags(uint8_t v);
int kernel_get_qaflags(uint8_t q[16]);
int kernel_set_qaflags(const uint8_t *q);
intptr_t kernel_get_proc_rootdir(pid_t pid);
intptr_t kernel_get_proc_jaildir(pid_t pid);
int kernel_set_proc_rootdir(pid_t pid, intptr_t v);
int kernel_set_proc_jaildir(pid_t pid, intptr_t v);
int kernel_set_ucred_authid(pid_t pid, uint64_t a);
int kernel_get_ucred_caps(pid_t pid, uint8_t c[16]);
int kernel_set_ucred_caps(pid_t pid, const uint8_t c[16]);
