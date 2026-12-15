#pragma once

/* Host-only shim for compiling the real gfx_token.c registry into the
   Sprite2D caller regression. The host proof is single-threaded. */
typedef struct {
    int locked;
} Mutex;

static inline void mutexInit(Mutex* mutex) {
    mutex->locked = 0;
}

static inline void mutexLock(Mutex* mutex) {
    ++mutex->locked;
}

static inline void mutexUnlock(Mutex* mutex) {
    --mutex->locked;
}

static inline void appletExit(void) {
}
