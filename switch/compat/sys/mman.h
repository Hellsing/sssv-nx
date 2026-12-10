#ifndef SSSVNX_SYS_MMAN_SHIM_H
#define SSSVNX_SYS_MMAN_SHIM_H

// Compile-time shim for Horizon. libnx/newlib has no mmap.
//
// IMPORTANT: the runtime reserves `allocation_size` (4 GiB) of virtual address
// space in recomp.cpp so that N64 addresses can be mapped directly. That
// reservation is NOT implemented here; every mapping fails. M03 is a link-only
// milestone, and the real RDRAM reservation is an M04 port task, tracked in
// docs/m03/link-graph.md and the M03 milestone risks.

#include <stddef.h>
#include <sys/types.h>

#define PROT_NONE 0x0
#define PROT_READ 0x1
#define PROT_WRITE 0x2
#define PROT_EXEC 0x4

#define MAP_PRIVATE 0x02
#define MAP_ANON 0x20
#define MAP_ANONYMOUS MAP_ANON
#define MAP_FAILED ((void*)-1)

static inline void* mmap(void* addr, size_t length, int prot, int flags, int fd, off_t offset) {
    (void)addr;
    (void)length;
    (void)prot;
    (void)flags;
    (void)fd;
    (void)offset;
    return MAP_FAILED;
}

static inline int munmap(void* addr, size_t length) {
    (void)addr;
    (void)length;
    return 0;
}

static inline int mprotect(void* addr, size_t length, int prot) {
    (void)addr;
    (void)length;
    (void)prot;
    return -1;
}

#endif
