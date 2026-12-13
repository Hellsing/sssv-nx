#include "dma_contract.h"

#include <string.h>

int sssv_dma_transfer(uint32_t dev_addr, void* destination, uint32_t bytes,
                      const uint8_t* rom, uint32_t rom_size,
                      SssvDmaPostCompletion post, void* post_context,
                      uint32_t* failures) {
    int status = 0;

    if (rom == NULL || rom_size == 0) {
        status = -1;
    } else if (destination == NULL && bytes != 0) {
        status = -1;
    } else if (dev_addr > rom_size || bytes > rom_size - dev_addr) {
        status = -1;
    }

    if (status != 0) {
        if (failures != NULL) {
            ++*failures;
        }
        if (destination != NULL && bytes != 0) {
            memset(destination, 0, bytes);
        }
    } else if (bytes != 0) {
        memcpy(destination, rom + dev_addr, bytes);
    }

    /* Exactly one completion per request, success or rejection. */
    if (post != NULL) {
        post(post_context, status);
    }
    return status;
}
