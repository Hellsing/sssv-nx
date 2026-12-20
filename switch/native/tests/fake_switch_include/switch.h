/* Minimal host-only fake of the libnx surface used by the snapshot adapter.
   Compiled only by the host adapter test with this directory ahead of any
   SDK include path; never part of a Switch build. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint64_t u64;
typedef int64_t s64;
typedef int32_t s32;
typedef uint32_t u32;
typedef uint32_t Result;

typedef struct { int dummy; } FsFileSystem;
typedef struct { int dummy; } FsFile;
typedef struct { int handle; } Thread;

enum {
    FsOpenMode_Read = 1,
    FsOpenMode_Write = 2,
    FsOpenMode_Append = 4,
    FsWriteOption_Flush = 1,
    FsReadOption_None = 0
};

#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)

Result threadCreate(Thread* thread, void (*entry)(void*), void* arg,
                    void* stack, size_t stack_size, int priority, int core);
Result threadStart(Thread* thread);
Result threadClose(Thread* thread);
Result svcWaitSynchronization(s32* index, const int* handles, s32 count,
                              u64 timeout);
u64 armGetSystemTick(void);
u64 armTicksToNs(u64 ticks);
void svcSleepThread(u64 ns);

Result fsOpenSdCardFileSystem(FsFileSystem* fs);
void fsFsClose(FsFileSystem* fs);
Result fsFsDeleteFile(FsFileSystem* fs, const char* path);
Result fsFsCreateFile(FsFileSystem* fs, const char* path, s64 size,
                      uint32_t option);
Result fsFsOpenFile(FsFileSystem* fs, const char* path, uint32_t mode,
                    FsFile* out);
Result fsFileWrite(FsFile* file, s64 offset, const void* bytes, u64 length,
                   uint32_t option);
Result fsFileRead(FsFile* file, s64 offset, void* out, u64 length,
                  uint32_t option, u64* out_read);
Result fsFileFlush(FsFile* file);
Result fsFileGetSize(FsFile* file, s64* out);
void fsFileClose(FsFile* file);

#ifdef __cplusplus
}
#endif
