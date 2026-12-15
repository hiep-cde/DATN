#ifndef TEST_STUB_CMSIS_OS_H
#define TEST_STUB_CMSIS_OS_H

#include <stdint.h>

typedef enum {
    osKernelInactive = 0,
    osKernelReady    = 1,
    osKernelRunning  = 2
} osKernelState_t;

typedef void *osMutexId_t;
typedef void *osThreadId_t;

static inline osKernelState_t osKernelGetState(void) {
    return osKernelInactive;
}

static inline void osDelay(uint32_t ticks) {
    (void)ticks;
}

#endif /* TEST_STUB_CMSIS_OS_H */
