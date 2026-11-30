/* Range-checked guest memory reads shared by the level-switcher hooks.
 *
 * Guest VA 0x00010000..0x7FFE0000 is addressable. Below 0x04000000 is the
 * XBE image, which is always mapped; at or above it the heap is only readable
 * where guest_vmem_committed() says the pages exist. A read that crosses out
 * of a mapped region fails instead of returning whatever is next to it.
 *
 * The guest memory base is passed in rather than read from a global so this
 * header stays free of the runtime's globals and can be unit tested. */
#ifndef EFBB_WARP_GUEST_MEM_H
#define EFBB_WARP_GUEST_MEM_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern int guest_vmem_committed(uint32_t address, uint32_t bytes);

static inline int efbb_warp_guest_read(const void *base, uint32_t address,
                                       void *out, size_t size)
{
    uint64_t end = (uint64_t)address + (uint64_t)size;

    if (!base || !out || !size || size > UINT32_MAX || address < 0x10000u ||
        end > 0x7FFE0000ull)
        return 0;
    if (address < 0x04000000u) {
        if (end > 0x04000000ull)
            return 0;
    } else if (!guest_vmem_committed(address, (uint32_t)size)) {
        return 0;
    }
    memcpy(out, (const void *)((const uintptr_t)base + address), size);
    return 1;
}

#endif /* EFBB_WARP_GUEST_MEM_H */
