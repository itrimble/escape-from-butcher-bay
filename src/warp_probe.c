/* Guest level-state probe for the native level switcher. See warp_probe.h. */
#include "warp_probe.h"
#include "warp_hotkeys.h"
#include "warp_guest_mem.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern ptrdiff_t g_xbox_mem_offset;

typedef enum {
    PROBE_WORD,        /* a plain dword                                  */
    PROBE_CSTR,        /* a CStr at the address (data pointer at +4)      */
    PROBE_CSTR_FOLLOW  /* a CStr at (pointer at the address) + 0x22C      */
} ProbeKind;

typedef struct {
    const char *name;
    uint32_t    offset;
    int         absolute;   /* 1: offset is an absolute guest VA */
    ProbeKind   kind;
} ProbeField;

/* Offsets inside CGameContext, read from Command_ChangeMap (0x000258B0) and
 * ChangeMap (0x000216E0). `req_name` is the CStr whose data pointer the
 * engine passes to ChangeMap as the map to load; `cur_name` is the CStr the
 * engine copies out as the level it is in. `level_obj` is the level object the
 * engine keeps the requested map name on (+0x22C). */
static const ProbeField kFields[] = {
    { "flags84",     0x0084u, 0, PROBE_WORD },
    { "level_mgr",   0x00E4u, 0, PROBE_WORD },
    { "req_name",    0x00F8u, 0, PROBE_CSTR },
    { "cur_name",    0x0100u, 0, PROBE_CSTR },
    { "level_obj",   0x0128u, 0, PROBE_WORD },
    { "level_list",  0x0130u, 0, PROBE_WORD },
    { "level_obj2",  0x0138u, 0, PROBE_WORD },
    { "level_name",  0x0128u, 0, PROBE_CSTR_FOLLOW },
    { "defer_flags", 0x1214u, 0, PROBE_WORD },
    { "g557AA4",     0x557AA4u, 1, PROBE_WORD },
    { "g557AA8",     0x557AA8u, 1, PROBE_WORD },
};

#define PROBE_FIELD_COUNT (sizeof kFields / sizeof kFields[0])
#define PROBE_TEXT_MAX 64

/* Offset of the level's own map-name CStr inside the level object that
 * CGameContext+0x128 points at. Found by scanning the level object for the
 * Starbreeze CStr vtable (0x511238): +0x21C holds the map name, +0x224 the
 * client mod name and +0x22C the zone ("campaign"). */
#define LEVEL_NAME_OFFSET 0x21Cu

typedef struct {
    uint32_t word;
    char     text[PROBE_TEXT_MAX];
    int      have_text;
    int      valid;
} ProbeValue;

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t        s_context;
static ProbeValue      s_values[PROBE_FIELD_COUNT];
static int             s_have_context;
static uint64_t        s_tick;
static uint64_t        s_last_beat;
static uint64_t        s_beat_ticks = 300;
static struct timespec s_origin;

static int probe_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *v = getenv("RECOMP_WARP_PROBE");
        enabled = (v && *v && strcmp(v, "0") != 0) ? 1 : 0;
    }
    return enabled;
}

int efbb_warp_probe_enabled(void)
{
    return probe_enabled();
}

void efbb_warp_probe_set_context(uint32_t context_va)
{
    if (!context_va)
        return;
    /* Fast path: the context does not change for the life of the process. */
    if (s_context == context_va)
        return;
    pthread_mutex_lock(&s_lock);
    if (s_context != context_va) {
        s_context = context_va;
        s_have_context = 1;
        memset(s_values, 0, sizeof s_values);
        if (probe_enabled()) {
            const char *beat = getenv("RECOMP_WARP_PROBE_BEAT");
            if (beat && *beat) {
                long v = strtol(beat, NULL, 10);
                if (v > 0)
                    s_beat_ticks = (uint64_t)v;
            }
            clock_gettime(CLOCK_MONOTONIC, &s_origin);
            fprintf(stderr, "  [WARP-PROBE] ctx=%08X\n", s_context);
            fflush(stderr);
        }
    }
    pthread_mutex_unlock(&s_lock);
}

uint32_t efbb_warp_probe_context(void)
{
    uint32_t va;
    pthread_mutex_lock(&s_lock);
    va = s_context;
    pthread_mutex_unlock(&s_lock);
    return va;
}

uint64_t efbb_warp_probe_current_frame(void)
{
    uint64_t frame;
    pthread_mutex_lock(&s_lock);
    frame = s_tick;
    pthread_mutex_unlock(&s_lock);
    return frame;
}

int efbb_warp_probe_read_cstr_data(uint32_t data_va, char *out, size_t cap)
{
    uint8_t header[2], bytes[2];
    uint16_t flags;
    size_t width, i;

    if (!out || cap < 2 || data_va < 0x10000u)
        return 0;
    if (!efbb_warp_guest_read((const void *)g_xbox_mem_offset, data_va,
                              header, sizeof header))
        return 0;
    flags = (uint16_t)(header[0] | ((uint16_t)header[1] << 8));
    if ((flags & 0xA000u) == 0u)
        width = 1;
    else if ((flags & 0x8000u) != 0u && (flags & 0x2000u) == 0u)
        width = 2;
    else
        return 0;

    for (i = 0; i < cap; i++) {
        uint64_t at = (uint64_t)data_va + 2u + (uint64_t)i * width;
        uint16_t ch;
        if (at + width > (uint64_t)UINT32_MAX + 1u)
            return 0;
        if (!efbb_warp_guest_read((const void *)g_xbox_mem_offset,
                                  (uint32_t)at, bytes, width))
            return 0;
        ch = bytes[0];
        if (width == 2)
            ch |= (uint16_t)bytes[1] << 8;
        if (!ch) {
            out[i] = '\0';
            return i != 0;
        }
        if (i + 1u >= cap)
            return 0;
        out[i] = (width == 1 || ch < 128u) ? (char)ch : '?';
    }
    return 0;
}

int efbb_warp_probe_read_cstr(uint32_t cstr_va, char *out, size_t cap)
{
    uint32_t data_va;

    if (!out || cap < 2 || cstr_va < 0x10000u)
        return 0;
    if (!efbb_warp_guest_read((const void *)g_xbox_mem_offset, cstr_va + 4u,
                              &data_va, sizeof data_va))
        return 0;
    return efbb_warp_probe_read_cstr_data(data_va, out, cap);
}

int efbb_warp_probe_read_level_name(char *out, size_t cap)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t context, level_va;

    if (!out || cap < 2 || !s_context)
        return 0;
    context = s_context;
    if (!efbb_warp_guest_read(mem, context + 0x128u, &level_va, sizeof level_va))
        return 0;
    if (!level_va)
        return 0;
    return efbb_warp_probe_read_cstr(level_va + LEVEL_NAME_OFFSET, out, cap);
}

int efbb_warp_probe_read_load_refcount(uint32_t *out)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t count;

    if (!out)
        return 0;
    *out = 0;
    if (!s_context)
        return 0;
    if (!efbb_warp_guest_read(mem, s_context + 0x14Cu, &count, sizeof count))
        return 0;
    *out = count;
    return 1;
}

int efbb_warp_probe_load_in_progress(void)
{
    uint32_t count;

    if (!efbb_warp_probe_read_load_refcount(&count))
        return 0;
    return count != 0u;
}

/* Dump every embedded CStr in a guest object window.
 *
 * Starbreeze CStr values carry a fixed vtable (0x511238), so a scan for that
 * word finds every string field the object owns, and the field offset makes
 * the level-name field identifiable without guessing at layout. */
void efbb_warp_probe_scan_cstrs(const char *label, uint32_t base_va,
                                 uint32_t bytes)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t off;

    if (!mem || base_va < 0x10000u)
        return;
    for (off = 0; off + 8u <= bytes; off += 4u) {
        uint32_t vtable, data_va;
        char text[PROBE_TEXT_MAX];

        if (!efbb_warp_guest_read(mem, base_va + off, &vtable, sizeof vtable))
            return;
        if (vtable != 0x511238u)
            continue;
        if (!efbb_warp_guest_read(mem, base_va + off + 4u, &data_va,
                                  sizeof data_va))
            continue;
        if (!efbb_warp_probe_read_cstr_data(data_va, text, sizeof text))
            continue;
        fprintf(stderr, "  [WARP-PROBE] scan %s +0x%03X -> \"%s\"\n",
                label, off, text);
    }
    fflush(stderr);
}

static uint64_t probe_elapsed_ms(void)
{
    struct timespec now;
    if (s_origin.tv_sec == 0)
        return 0;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)(now.tv_sec - s_origin.tv_sec) * 1000u +
           (uint64_t)((now.tv_nsec - s_origin.tv_nsec) / 1000000);
}

static void probe_log_text(const char *field, const char *text)
{
    fprintf(stderr, "  [WARP-PROBE] t=%llums tick=%llu %s=\"%s\"\n",
            (unsigned long long)probe_elapsed_ms(), (unsigned long long)s_tick,
            field, text);
}

static void probe_log_word(const char *field, uint32_t value)
{
    fprintf(stderr, "  [WARP-PROBE] t=%llums tick=%llu %s=%08X\n",
            (unsigned long long)probe_elapsed_ms(), (unsigned long long)s_tick,
            field, value);
}

/* Read one field into `out`. Returns 1 when the field was readable. */
static int probe_read_field(const ProbeField *field, uint32_t context,
                            ProbeValue *out)
{
    const void *base = (const void *)g_xbox_mem_offset;
    uint32_t addr;

    memset(out, 0, sizeof *out);
    if (!context)
        return 0;
    addr = field->absolute ? field->offset : (context + field->offset);
    if (addr < 0x10000u)
        return 0;

    if (field->kind == PROBE_WORD) {
        if (!efbb_warp_guest_read(base, addr, &out->word, sizeof out->word))
            return 0;
        out->valid = 1;
        return 1;
    }
    if (field->kind == PROBE_CSTR) {
        if (!efbb_warp_guest_read(base, addr + 4u, &out->word, sizeof out->word))
            return 0;
        out->valid = 1;
        out->have_text = efbb_warp_probe_read_cstr_data(out->word, out->text,
                                                         sizeof out->text);
        return 1;
    }
    /* PROBE_CSTR_FOLLOW: the field holds a pointer to the level object; the
     * level's own map name CStr sits at +0x21C inside it. */
    if (!efbb_warp_guest_read(base, addr, &out->word, sizeof out->word))
        return 0;
    out->valid = 1;
    out->have_text = efbb_warp_probe_read_cstr(out->word + LEVEL_NAME_OFFSET,
                                                out->text, sizeof out->text);
    return 1;
}

/* Cache of the last text seen at each CStr field of the game context, so the
 * scan can report only the fields that actually changed. */
#define CONTEXT_CSTR_SLOTS 256
typedef struct {
    uint32_t offset;
    char     text[PROBE_TEXT_MAX];
    int      used;
} ContextCStrSlot;

static ContextCStrSlot s_context_slots[CONTEXT_CSTR_SLOTS];

static void probe_scan_context(void)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t off, slot;

    if (!mem || !s_context)
        return;
    for (off = 0; off + 8u <= 0x1400u; off += 4u) {
        uint32_t vtable, data_va;
        char text[PROBE_TEXT_MAX];
        int found = 0;

        if (!efbb_warp_guest_read(mem, s_context + off, &vtable, sizeof vtable))
            return;
        if (vtable != 0x511238u)
            continue;
        if (!efbb_warp_guest_read(mem, s_context + off + 4u, &data_va,
                                  sizeof data_va))
            continue;
        if (!efbb_warp_probe_read_cstr_data(data_va, text, sizeof text))
            continue;

        for (slot = 0; slot < CONTEXT_CSTR_SLOTS; slot++) {
            if (!s_context_slots[slot].used) {
                s_context_slots[slot].used = 1;
                s_context_slots[slot].offset = off;
                snprintf(s_context_slots[slot].text,
                         sizeof s_context_slots[slot].text, "%s", text);
                found = 1;
                break;
            }
            if (s_context_slots[slot].offset == off) {
                if (strcmp(s_context_slots[slot].text, text) != 0) {
                    snprintf(s_context_slots[slot].text,
                             sizeof s_context_slots[slot].text, "%s", text);
                    found = 1;
                }
                break;
            }
        }
        if (found)
            fprintf(stderr, "  [WARP-PROBE] t=%llums tick=%llu ctx_cstr +0x%03X=\"%s\"\n",
                    (unsigned long long)probe_elapsed_ms(),
                    (unsigned long long)s_tick, off, text);
    }
}

/* Diff the game context's own words. The level identity fields live here, but
 * so do the state words that flip when the engine swaps worlds. */
#define CONTEXT_WORD_COUNT 0x200u
static uint32_t s_context_words[CONTEXT_WORD_COUNT / 4u];
static int      s_context_words_valid;

static void probe_scan_context_words(void)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t off;

    if (!mem || !s_context)
        return;
    if (!s_context_words_valid) {
        s_context_words_valid = 1;
        memset(s_context_words, 0, sizeof s_context_words);
        for (off = 0; off + 4u <= CONTEXT_WORD_COUNT; off += 4u) {
            uint32_t value;
            if (!efbb_warp_guest_read(mem, s_context + off, &value, sizeof value))
                return;
            s_context_words[off / 4u] = value;
        }
        return;
    }
    for (off = 0; off + 4u <= CONTEXT_WORD_COUNT; off += 4u) {
        uint32_t value, previous;
        if (!efbb_warp_guest_read(mem, s_context + off, &value, sizeof value))
            return;
        previous = s_context_words[off / 4u];
        if (value == previous)
            continue;
        s_context_words[off / 4u] = value;
        fprintf(stderr,
                "  [WARP-PROBE] t=%llums tick=%llu ctx +0x%03X: %08X -> %08X\n",
                (unsigned long long)probe_elapsed_ms(),
                (unsigned long long)s_tick, off, previous, value);
    }
}

/* Diff the level object's own dwords. The map name lives in a CStr there, but
 * a load-complete flag would be a plain word next to it, and the level object
 * is reused across transitions, so the diff has to run on a timer rather than
 * when the pointer changes. */
#define LEVEL_WORD_COUNT 0x260u
static uint32_t s_level_words[LEVEL_WORD_COUNT / 4u];
static uint32_t s_level_obj_seen;
static int      s_level_words_valid;

static void probe_scan_level_words(void)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t level_obj, off;

    if (!mem || !s_context)
        return;
    if (!efbb_warp_guest_read(mem, s_context + 0x128u, &level_obj,
                              sizeof level_obj) || !level_obj)
        return;
    if (!s_level_words_valid || level_obj != s_level_obj_seen) {
        s_level_obj_seen = level_obj;
        s_level_words_valid = 1;
        memset(s_level_words, 0, sizeof s_level_words);
        for (off = 0; off + 4u <= LEVEL_WORD_COUNT; off += 4u) {
            uint32_t value;
            if (!efbb_warp_guest_read(mem, level_obj + off, &value, sizeof value))
                return;
            s_level_words[off / 4u] = value;
        }
        return;
    }
    for (off = 0; off + 4u <= LEVEL_WORD_COUNT; off += 4u) {
        uint32_t value, previous;
        if (!efbb_warp_guest_read(mem, level_obj + off, &value, sizeof value))
            return;
        previous = s_level_words[off / 4u];
        if (value == previous)
            continue;
        s_level_words[off / 4u] = value;
        fprintf(stderr,
                "  [WARP-PROBE] t=%llums tick=%llu level +0x%03X: %08X -> %08X\n",
                (unsigned long long)probe_elapsed_ms(),
                (unsigned long long)s_tick, off, previous, value);
    }
}

/* The zone list. CGameContext+0x130 points at a container whose +4 is the
 * entry count and +0x18 an array of zone objects; each zone owns the name of
 * one campaign map. The zone that becomes active is the engine's own answer to
 * "which level am I in", and a zone's own words tell us when it came up. */
#define ZONE_MAX 64u
#define ZONE_WORD_COUNT 0x100u

typedef struct {
    uint32_t object;
    char     name[PROBE_TEXT_MAX];
    uint32_t words[ZONE_WORD_COUNT / 4u];
    int      valid;
} ZoneSlot;

static ZoneSlot s_zones[ZONE_MAX];

static int probe_zone_name(uint32_t zone_va, char *out, size_t cap)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t off;

    for (off = 0; off + 8u <= 0x800u; off += 4u) {
        uint32_t vtable, data_va;
        char text[PROBE_TEXT_MAX];

        if (!efbb_warp_guest_read(mem, zone_va + off, &vtable, sizeof vtable))
            return 0;
        if (vtable != 0x511238u)
            continue;
        if (!efbb_warp_guest_read(mem, zone_va + off + 4u, &data_va,
                                  sizeof data_va))
            continue;
        if (!efbb_warp_probe_read_cstr_data(data_va, text, sizeof text))
            continue;
        /* A zone name is a map package name: no path, no separators. */
        if (strchr(text, '\\') || strchr(text, '/') || strchr(text, '.'))
            continue;
        snprintf(out, cap, "%s", text);
        return 1;
    }
    return 0;
}

static void probe_scan_zones(void)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    uint32_t container, count, array, i;

    if (!mem || !s_context)
        return;
    if (!efbb_warp_guest_read(mem, s_context + 0x130u, &container,
                              sizeof container) || !container)
        return;
    if (!efbb_warp_guest_read(mem, container + 4u, &count, sizeof count))
        return;
    if (!efbb_warp_guest_read(mem, container + 0x18u, &array, sizeof array))
        return;
    if (!array || count == 0u || count > ZONE_MAX)
        return;

    for (i = 0; i < count; i++) {
        uint32_t zone_va;
        ZoneSlot *slot = &s_zones[i];

        if (!efbb_warp_guest_read(mem, array + i * 4u, &zone_va, sizeof zone_va))
            return;
        if (!zone_va)
            continue;
        if (!slot->valid || slot->object != zone_va) {
            char name[PROBE_TEXT_MAX] = "";
            uint32_t off;
            slot->valid = 1;
            slot->object = zone_va;
            snprintf(slot->name, sizeof slot->name, "%s", "");
            probe_zone_name(zone_va, name, sizeof name);
            snprintf(slot->name, sizeof slot->name, "%s", name);
            for (off = 0; off + 4u <= ZONE_WORD_COUNT; off += 4u) {
                uint32_t value;
                if (!efbb_warp_guest_read(mem, zone_va + off, &value, sizeof value))
                    return;
                slot->words[off / 4u] = value;
            }
            fprintf(stderr,
                    "  [WARP-PROBE] t=%llums tick=%llu zone[%u]=%08X name=\"%s\"\n",
                    (unsigned long long)probe_elapsed_ms(),
                    (unsigned long long)s_tick, i, zone_va, slot->name);
            continue;
        }
        {
            uint32_t off;
            for (off = 0; off + 4u <= ZONE_WORD_COUNT; off += 4u) {
                uint32_t value, previous;
                if (!efbb_warp_guest_read(mem, zone_va + off, &value, sizeof value))
                    return;
                previous = slot->words[off / 4u];
                if (value == previous)
                    continue;
                slot->words[off / 4u] = value;
                fprintf(stderr,
                        "  [WARP-PROBE] t=%llums tick=%llu zone[%u] \"%s\" +0x%03X: %08X -> %08X\n",
                        (unsigned long long)probe_elapsed_ms(),
                        (unsigned long long)s_tick, i, slot->name, off, previous,
                        value);
            }
        }
    }
}

/* Objects the map-change path touches, watched for their own state changes.
 * CGameContext+0x40 is the engine object the change path drives, +0x128 the
 * level object that owns the map name, +0x138 the object the change path
 * consults when it is present. */
typedef struct {
    const char *label;
    uint32_t    offset;
} WatchedObject;

static const WatchedObject kObjects[] = {
    { "obj40", 0x040u },
    { "level", 0x128u },
    { "obj138", 0x138u },
};

#define WATCHED_OBJECT_COUNT (sizeof kObjects / sizeof kObjects[0])

typedef struct {
    uint32_t object;
    uint32_t words[0x100u / 4u];
    int      valid;
} ObjectSlot;

static ObjectSlot s_objects[WATCHED_OBJECT_COUNT];

static void probe_scan_watched_objects(void)
{
    const void *mem = (const void *)g_xbox_mem_offset;
    size_t k;

    if (!mem || !s_context)
        return;
    for (k = 0; k < WATCHED_OBJECT_COUNT; k++) {
        uint32_t object, off;
        ObjectSlot *slot = &s_objects[k];

        if (!efbb_warp_guest_read(mem, s_context + kObjects[k].offset, &object,
                                  sizeof object) || !object)
            continue;
        if (!slot->valid || slot->object != object) {
            slot->valid = 1;
            slot->object = object;
            for (off = 0; off + 4u <= 0x100u; off += 4u) {
                uint32_t value;
                if (!efbb_warp_guest_read(mem, object + off, &value, sizeof value))
                    break;
                slot->words[off / 4u] = value;
            }
            fprintf(stderr,
                    "  [WARP-PROBE] t=%llums tick=%llu %s object=%08X (new)\n",
                    (unsigned long long)probe_elapsed_ms(),
                    (unsigned long long)s_tick, kObjects[k].label, object);
            continue;
        }
        for (off = 0; off + 4u <= 0x100u; off += 4u) {
            uint32_t value, previous;
            if (!efbb_warp_guest_read(mem, object + off, &value, sizeof value))
                break;
            previous = slot->words[off / 4u];
            if (value == previous)
                continue;
            slot->words[off / 4u] = value;
            fprintf(stderr,
                    "  [WARP-PROBE] t=%llums tick=%llu %s +0x%03X: %08X -> %08X\n",
                    (unsigned long long)probe_elapsed_ms(),
                    (unsigned long long)s_tick, kObjects[k].label, off, previous,
                    value);
        }
    }
}

void efbb_warp_probe_tick(uint64_t tick)
{
    size_t i;

    /* The frame counter is always kept up to date: the switcher logs it with
     * every map request so a request and the level state that answers it can
     * be lined up, and that has to work whether or not the probe is logging. */
    pthread_mutex_lock(&s_lock);
    s_tick = tick;
    if (!probe_enabled()) {
        pthread_mutex_unlock(&s_lock);
        return;
    }
    /* Heartbeat: proves the sample actually runs once per frame even when
     * none of the watched words moved. */
    if (tick - s_last_beat >= s_beat_ticks) {
        s_last_beat = tick;
        fprintf(stderr, "  [WARP-PROBE] t=%llums tick=%llu alive ctx=%08X\n",
                (unsigned long long)probe_elapsed_ms(), (unsigned long long)tick,
                s_context);
        probe_scan_context();
    }
    for (i = 0; i < PROBE_FIELD_COUNT; i++) {
        ProbeValue now;
        int changed = 0;
        if (!probe_read_field(&kFields[i], s_context, &now))
            continue;
        if (!s_values[i].valid) {
            changed = 1;   /* first sighting of the field */
        } else if (kFields[i].kind == PROBE_WORD) {
            changed = (now.word != s_values[i].word);
        } else {
            changed = (now.have_text != s_values[i].have_text) ||
                      (now.have_text && strcmp(now.text, s_values[i].text) != 0);
        }
        if (!changed)
            continue;
        s_values[i] = now;
        if (kFields[i].kind == PROBE_WORD)
            probe_log_word(kFields[i].name, now.word);
        else
            probe_log_text(kFields[i].name, now.have_text ? now.text : "<none>");

        /* A pointer field that moved may be a freshly built object. Scan it
         * for its own string fields so the level identity inside it can be
         * identified by offset instead of by guesswork. */
        if (kFields[i].kind == PROBE_WORD && now.word &&
            (strcmp(kFields[i].name, "level_obj") == 0 ||
             strcmp(kFields[i].name, "level_list") == 0)) {
            char label[64];
            snprintf(label, sizeof label, "%s@%08X", kFields[i].name, now.word);
            efbb_warp_probe_scan_cstrs(label, now.word, 0x800u);
        }
    }
    probe_scan_context_words();
    probe_scan_level_words();
    probe_scan_watched_objects();
    pthread_mutex_unlock(&s_lock);
    fflush(stderr);
}

_Static_assert(EFBB_SCENE_STAMP_NAME_CAP == EFBB_WARP_NAME_MAX,
               "scene stamp name field matches the warp name cap");

/* The presenter thread copies this. It is never read back from guest RAM. */
static pthread_mutex_t     s_stamp_lock = PTHREAD_MUTEX_INITIALIZER;
static EfbbSceneStampFields s_stamp;
static int                 s_stamp_have;

void efbb_scene_stamp_publish(void)
{
    EfbbSceneStampFields stamp;
    char level[EFBB_WARP_NAME_MAX];
    char ready_name[EFBB_WARP_NAME_MAX];
    uint32_t load = 0;
    uint32_t request_id = 0;
    int ready_valid = 0;
    int have_level;
    int have_load;
    size_t name_len;

    /* Guest reads happen before the stamp lock is taken, and the probe lock
     * is not held across them. The presenter only ever copies `s_stamp`. */
    memset(&stamp, 0, sizeof stamp);
    memset(level, 0, sizeof level);
    memset(ready_name, 0, sizeof ready_name);
    have_level = efbb_warp_probe_read_level_name(level, sizeof level);
    have_load = efbb_warp_probe_read_load_refcount(&load);
    efbb_warp_scene_observables(ready_name, sizeof ready_name,
                                &request_id, NULL, &ready_valid);

    if (have_level) {
        name_len = strlen(level);
        if (name_len >= EFBB_SCENE_STAMP_NAME_CAP)
            have_level = 0;
        else
            memcpy(stamp.level, level, name_len + 1u);
    }
    stamp.load_refcount = have_load ? load : 0xffffffffu;
    stamp.request_id = request_id;
    stamp.guest_frame = efbb_warp_probe_current_frame();
    stamp.post_ready_frames = 0;
    stamp.valid = (have_level && have_load) ? 1 : 0;
    stamp.ready = 0;
    if (stamp.valid && ready_valid && load == 0u &&
        efbb_warp_same_level(stamp.level, ready_name))
        stamp.ready = 1;

    pthread_mutex_lock(&s_stamp_lock);
    s_stamp = stamp;
    s_stamp_have = 1;
    pthread_mutex_unlock(&s_stamp_lock);
}

int efbb_scene_stamp_copy(EfbbSceneStampFields *out)
{
    if (!out)
        return 0;
    pthread_mutex_lock(&s_stamp_lock);
    if (!s_stamp_have) {
        pthread_mutex_unlock(&s_stamp_lock);
        memset(out, 0, sizeof *out);
        return 0;
    }
    *out = s_stamp;
    pthread_mutex_unlock(&s_stamp_lock);
    return 1;
}
