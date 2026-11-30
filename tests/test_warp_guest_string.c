#include "warp_hotkeys.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t base;
    size_t committed;
    unsigned rejected_reads;
    uint8_t bytes[128];
} GuestFixture;

static int fixture_read(void *context, uint32_t address, void *out, size_t size)
{
    GuestFixture *fixture = context;
    uint64_t end = (uint64_t)address + size;
    if (address < fixture->base || end > (uint64_t)fixture->base + fixture->committed) {
        fixture->rejected_reads++;
        return 0;
    }
    memcpy(out, fixture->bytes + (address - fixture->base), size);
    return 1;
}

static int require(int condition, const char *message)
{
    if (!condition)
        fprintf(stderr, "%s\n", message);
    return condition;
}

int main(void)
{
    GuestFixture f = {.base = 0x04000FFCu, .committed = 4};
    char name[16];
    f.bytes[2] = 'A';
    f.bytes[3] = 'B';
    if (!require(!efbb_warp_read_map_name(fixture_read, &f, f.base, name, sizeof name) &&
                 f.rejected_reads == 1, "unterminated narrow string crossed the committed boundary"))
        return 1;

    f.bytes[3] = 0;
    if (!require(efbb_warp_read_map_name(fixture_read, &f, f.base, name, sizeof name) &&
                 strcmp(name, "A") == 0, "narrow string terminating at the boundary was rejected"))
        return 1;

    memset(f.bytes, 0, sizeof f.bytes);
    f.bytes[1] = 0x80;
    f.bytes[2] = 'B';
    f.committed = 5;
    f.rejected_reads = 0;
    if (!require(!efbb_warp_read_map_name(fixture_read, &f, f.base, name, sizeof name) &&
                 f.rejected_reads == 1, "wide string read a partial character past the boundary"))
        return 1;
    f.committed = 6;
    if (!require(efbb_warp_read_map_name(fixture_read, &f, f.base, name, sizeof name) &&
                 strcmp(name, "B") == 0, "wide string terminating at the boundary was rejected"))
        return 1;

    memset(f.bytes, 'x', sizeof f.bytes);
    f.bytes[0] = f.bytes[1] = 0;
    f.committed = sizeof f.bytes;
    if (!require(!efbb_warp_read_map_name(fixture_read, &f, f.base, name, sizeof name),
                 "overlong map name was accepted after truncation"))
        return 1;
    f.bytes[1] = 0x20;
    if (!require(!efbb_warp_read_map_name(fixture_read, &f, f.base, name, sizeof name),
                 "unsupported CStr header was accepted"))
        return 1;

    f.base = 0xFFFFFFFEu;
    f.committed = 2;
    f.bytes[0] = f.bytes[1] = 0;
    f.rejected_reads = 0;
    if (!require(!efbb_warp_read_map_name(fixture_read, &f, f.base, name, sizeof name) &&
                 f.rejected_reads == 0, "guest address arithmetic wrapped"))
        return 1;
    return 0;
}
