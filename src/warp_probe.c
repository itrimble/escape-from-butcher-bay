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
extern uint32_t g_xbox_code_lo, g_xbox_code_hi;
#if defined(_MSC_VER)
extern __declspec(thread) uint32_t g_esp;
#else
extern __thread uint32_t g_esp;
#endif

/* Guest stack of the last 0x00241CD0 entry. The frame producer hangs after
 * writing slot 0xC; the main thread can still read that stack at the freeze. */
typedef struct {
    const char *tag;
    uint32_t    esp;
    uint32_t    slot;
    uint64_t    ms;
} efbb_mark_entry_t;

static int s_trace = -1;

int efbb_trace_enabled(void)
{
    if (s_trace < 0) {
        const char *v = getenv("RECOMP_EFBB_TRACE");
        s_trace = (v && *v && *v != '0');
    }
    return s_trace;
}

static uint64_t diag_now_ms(void);

static efbb_mark_entry_t s_marks[16];
static volatile uint32_t s_mark_idx;
static volatile int      s_mark_dumped;
static volatile int      s_scene_ready;

void efbb_warp_scene_ready(void)
{
    s_scene_ready = 1;
}

void efbb_frame_mark(const char *tag, uint32_t esp, uint32_t slot)
{
    uint32_t idx;

    if (!efbb_trace_enabled())
        return;
    idx = __atomic_fetch_add(&s_mark_idx, 1u, __ATOMIC_RELAXED) & 15u;

    s_marks[idx].tag = tag;
    s_marks[idx].esp = esp;
    s_marks[idx].slot = slot;
    s_marks[idx].ms = diag_now_ms();
}

void efbb_frame_mark_dump_once(void)
{
    uint32_t end, i;

    if (!efbb_trace_enabled() || !s_scene_ready)
        return;
    if (__atomic_exchange_n(&s_mark_dumped, 1, __ATOMIC_ACQ_REL) != 0)
        return;
    end = __atomic_load_n(&s_mark_idx, __ATOMIC_ACQUIRE);
    fprintf(stderr, "[CD0-MARKS] last %u checkpoints before spin-empty:\n",
            end < 16u ? end : 16u);
    for (i = (end > 16u ? end - 16u : 0u); i < end; i++) {
        const efbb_mark_entry_t *e = &s_marks[i & 15u];
        fprintf(stderr, "  #%u t=%llums tag=%s slot=0x%X esp=0x%08X\n",
                i, (unsigned long long)e->ms, e->tag ? e->tag : "?",
                e->slot, e->esp);
    }
    fflush(stderr);
}

static uint32_t s_last_frame_esp;
static int abbott_read_u32(uint32_t va, uint32_t *out);

void efbb_last_frame_stack(void)
{
    uint32_t sp = s_last_frame_esp, base, a, shown = 0;

    if (!efbb_trace_enabled())
        return;
    fprintf(stderr, "[FRAME-STACK] entry=0x%08X rets:", sp);
    base = sp > 0x800u ? sp - 0x600u : sp;
    for (a = base; sp && a <= sp && shown < 12u; a += 4u) {
        uint32_t v;
        if (!abbott_read_u32(a, &v))
            continue;
        if (v >= g_xbox_code_lo && v < g_xbox_code_hi) {
            fprintf(stderr, " %08X", v);
            shown++;
        }
    }
    fputc('\n', stderr);
    fflush(stderr);
}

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

#define ABBOTT_OBJECT_VA 0x8232E534u
#define ABBOTT_DUMP_DWORDS 32u

static int abbott_read_u32(uint32_t va, uint32_t *out)
{
    if (!out || va > 0xFFFFFFFCu)
        return 0;
    /* The RAM window includes page zero, so address 0xC is readable. The
     * contiguous window is mapped at its guest address. Anything else has to
     * be a committed heap page. */
    if (va < 0x04000000u || (va >= 0x80000000u && va <= 0x83FFFFFCu)) {
        memcpy(out, (const void *)((uintptr_t)g_xbox_mem_offset + va), 4);
        return 1;
    }
    return efbb_warp_guest_read((const void *)g_xbox_mem_offset, va, out, 4);
}

static void abbott_dump_contig(uint32_t va)
{
    uint32_t words[ABBOTT_DUMP_DWORDS];
    unsigned i, k, zeros;

    if (va < 0x80000000u || (uint64_t)va + ABBOTT_DUMP_DWORDS * 4u > 0x84000000ull)
        return;
    for (i = 0; i < ABBOTT_DUMP_DWORDS; i++) {
        if (!abbott_read_u32(va + i * 4u, &words[i])) {
            fprintf(stderr, "[PROBE] contig 0x%08X unreadable at +0x%X\n",
                    va, i * 4u);
            fflush(stderr);
            return;
        }
    }
    zeros = 0;
    for (i = 0; i < ABBOTT_DUMP_DWORDS; i++) {
        if (words[i] == 0)
            zeros++;
    }
    fprintf(stderr, "[PROBE] contig 0x%08X 128 bytes, zero_dwords=%u/%u\n",
            va, zeros, ABBOTT_DUMP_DWORDS);
    for (i = 0; i < ABBOTT_DUMP_DWORDS; i += 8) {
        fprintf(stderr, "[PROBE]  +%02X", i * 4u);
        for (k = 0; k < 8; k++)
            fprintf(stderr, " %08X", words[i + k]);
        fputc('\n', stderr);
    }
    fflush(stderr);
}

/* Print a run of dwords at a guest address without assuming it is mapped. */
static void abbott_log_fields(const char *label, uint32_t base, uint32_t bytes)
{
    uint32_t off;

    if (!base) {
        fprintf(stderr, "[PROBE] %s 0x00000000 (null)\n", label);
        return;
    }
    fprintf(stderr, "[PROBE] %s 0x%08X:", label, base);
    for (off = 0; off < bytes; off += 4) {
        uint32_t v;
        if (abbott_read_u32(base + off, &v))
            fprintf(stderr, " +%02X=%08X", off, v);
        else
            fprintf(stderr, " +%02X=??", off);
    }
    fputc('\n', stderr);
}

void efbb_abbott_probe_icall(uint32_t pc, uint32_t ebx_val, uint32_t edx_val,
                             uint32_t edi_val, uint32_t ebp_val)
{
    static uint32_t seen_ebx[8];
    static int seen_n;
    static uint32_t last_ebx, last_edx, last_target;
    static int have_last;
    static int dumped_fixed;
    static uint64_t hits;
    static uint32_t prev_edi, prev_ebp, prev_vt;
    uint32_t target = 0;
    int have_target;
    int changed;
    uint64_t n;
    int i;

    if (!probe_enabled())
        return;

    have_target = abbott_read_u32(edx_val + 0xCu, &target);
    hits++;
    changed = !have_last || ebx_val != last_ebx || edx_val != last_edx
        || !have_target || target != last_target;
    n = hits;
    while (n >= 10 && (n % 10) == 0)
        n /= 10;
    if (!changed && n != 1)
        return;

    last_ebx = ebx_val;
    last_edx = edx_val;
    if (have_target)
        last_target = target;
    have_last = 1;

    if (have_target) {
        fprintf(stderr,
                "[PROBE] pc=0x%08X ebx=0x%08X edx=0x%08X edx_is_zero=%d "
                "[edx+0xC]=0x%08X hit=%llu\n",
                pc, ebx_val, edx_val, edx_val == 0u, target,
                (unsigned long long)hits);
    } else {
        fprintf(stderr,
                "[PROBE] pc=0x%08X ebx=0x%08X edx=0x%08X edx_is_zero=%d "
                "[edx+0xC] unreadable at 0x%08X hit=%llu\n",
                pc, ebx_val, edx_val, edx_val == 0u, edx_val + 0xCu,
                (unsigned long long)hits);
    }
    fflush(stderr);

    /* A zero vtable here is the I1_Abbott post-ready drain: name the
     * renderable node, its owner object and the container that linked it.
     * The normal hits all resolve; only this one needs the surrounding
     * fields, so dump them only for the null target. */
    if (edx_val != 0u) {
        prev_edi = edi_val;
        prev_ebp = ebp_val;
        prev_vt = edx_val;
    }
    if (edx_val == 0u) {
        static int null_logged;
        if (null_logged < 4) {
            null_logged++;
            fprintf(stderr, "[PROBE] null-node ebx=0x%08X edi=0x%08X"
                            " ebp=0x%08X hit=%llu\n",
                    ebx_val, edi_val, ebp_val, (unsigned long long)hits);
            fprintf(stderr, "[PROBE] prev-valid edi=0x%08X ebp=0x%08X"
                            " vtable=0x%08X\n", prev_edi, prev_ebp, prev_vt);
            abbott_log_fields("prev-owner", prev_edi, 0x20);
            abbott_log_fields("prev-container", prev_ebp, 0x20);
            abbott_log_fields("null-node", ebx_val, 0x14);
            abbott_log_fields("owner", edi_val, 0x20);
            abbott_log_fields("container", ebp_val, 0x20);
            if (edi_val >= 8u)
                abbott_log_fields("owner-head", edi_val - 8u, 8);
            abbott_dump_contig(edi_val & ~0xFu);
            abbott_dump_contig(ebp_val & ~0xFu);
        }
    }

    if (!dumped_fixed) {
        dumped_fixed = 1;
        abbott_dump_contig(ABBOTT_OBJECT_VA);
    }
    if (ebx_val >= 0x80000000u && ebx_val < 0x84000000u && ebx_val != ABBOTT_OBJECT_VA) {
        for (i = 0; i < seen_n; i++) {
            if (seen_ebx[i] == ebx_val)
                return;
        }
        if (seen_n < 8) {
            seen_ebx[seen_n++] = ebx_val;
            abbott_dump_contig(ebx_val);
        }
    }
}

/* Diagnostic clock independent of RECOMP_WARP_PROBE: probe_elapsed_ms()
 * stays zero unless the warp probe enabled itself, which made both rate
 * counters silent. */
static uint64_t diag_now_ms(void)
{
    static struct timespec origin;
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    if (origin.tv_sec == 0) {
        origin = now;
        return 0;
    }
    return (uint64_t)(now.tv_sec - origin.tv_sec) * 1000u +
           (uint64_t)((now.tv_nsec - origin.tv_nsec) / 1000000);
}

/* One line per second from the guest present callback (0x00241C00): how many
 * frames it was asked to submit, and the level/context words the warp probe
 * watched around the transition. The callback runs on the render thread, so
 * a drop to zero here is the producer stopping, not the presenter. */
void efbb_present_submit_tick(void)
{
    if (!efbb_trace_enabled())
        return;
    static unsigned count, total;
    static uint64_t last_ms;
    static int have_last;
    uint64_t now = diag_now_ms();
    uint32_t ctx = 0, level = 0, ready = 0, vblank = 0;
    uint32_t c68 = 0, c6c = 0, c70 = 0, lD8 = 0, l1D4 = 0;

    count++;
    total++;
    if (total <= 16u) {
        fprintf(stderr, "[SUBMIT] call #%u at t=%llums\n", total,
                (unsigned long long)now);
        fflush(stderr);
    }
    if (!have_last) {
        have_last = 1;
        last_ms = now;
        return;
    }
    if (now - last_ms < 1000u)
        return;
    ctx = efbb_warp_probe_context();
    if (!ctx)
        (void)abbott_read_u32(0x557AA4u, &ctx);
    if (ctx) {
        (void)abbott_read_u32(ctx + 0x68u, &c68);
        (void)abbott_read_u32(ctx + 0x6Cu, &c6c);
        (void)abbott_read_u32(ctx + 0x70u, &c70);
        (void)abbott_read_u32(ctx + 0x128u, &level);
    }
    if (level) {
        (void)abbott_read_u32(level + 0x0D8u, &lD8);
        (void)abbott_read_u32(level + 0x1D4u, &l1D4);
    }
    (void)abbott_read_u32(0x55C450u, &ready);
    (void)abbott_read_u32(0x557A58u, &vblank);
    fprintf(stderr,
            "[SUBMIT] t=%llums n/s=%u ctx=0x%08X c68=%08X c6c=%08X c70=%08X "
            "level=0x%08X lD8=%08X l1D4=%08X ready=%08X vblank=%08X\n",
            (unsigned long long)now, count, ctx, c68, c6c, c70,
            level, lD8, l1D4, ready, vblank);
    fflush(stderr);
    count = 0;
    last_ms = now;
}

/* Trace a write to the 0x55D548 present-slot table. The table is only
 * written by the producer at 0x00241D16; the retire callback clears the
 * buffer the slot points at, not the entry. */
void efbb_probe_pb_slot(const char *tag, uint32_t caller, uint32_t slot,
                        uint32_t old_val, uint32_t new_val)
{
    uint32_t ctx = efbb_warp_probe_context();
    uint32_t level = 0, lD8 = 0;

    if (!efbb_trace_enabled())
        return;
    if ((slot != 0x9u && slot != 0xCu) || old_val == new_val)
        return;
    if (ctx)
        (void)abbott_read_u32(ctx + 0x128u, &level);
    if (level)
        (void)abbott_read_u32(level + 0x0D8u, &lD8);
    fprintf(stderr,
            "[PB-SLOT] %s t=%llums caller=0x%08X slot=0x%X %08X->%08X "
            "level=0x%08X lD8=0x%08X\n",
            tag, (unsigned long long)diag_now_ms(), caller, slot,
            old_val, new_val, level, lD8);
    fflush(stderr);
}

/* Per-second frame submission from 0x00241CD0. That function is the real
 * producer: it increments the 0x55D588 ring index and stores the pending
 * buffer (0x55C46C) into the 0x55D548 slot table. sub_00241C00 is only the
 * retire/present callback that consumes a slot. */
void efbb_frame_submit_tick(void)
{
    if (!efbb_trace_enabled())
        return;
    static unsigned count;
    static uint64_t last_ms;
    static int have_last;
    uint64_t now = diag_now_ms();
    uint32_t pending = 0, slot = 0, level = 0, lD8 = 0;
    uint32_t table[16];
    char slots[128];
    int i, n = 0;

    s_last_frame_esp = g_esp;
    count++;
    if (!have_last) {
        have_last = 1;
        last_ms = now;
        return;
    }
    if (now - last_ms < 1000u)
        return;
    (void)abbott_read_u32(0x55C46Cu, &pending);
    (void)abbott_read_u32(0x55D588u, &slot);
    level = efbb_warp_probe_context();
    if (level) {
        (void)abbott_read_u32(level + 0x128u, &level);
        if (level)
            (void)abbott_read_u32(level + 0x0D8u, &lD8);
    }
    slots[0] = 0;
    for (i = 0; i < 16; i++) {
        table[i] = 0;
        (void)abbott_read_u32(0x55D548u + (uint32_t)i * 4u, &table[i]);
        if (table[i] && n < (int)sizeof slots - 12) {
            n += snprintf(slots + n, sizeof slots - (size_t)n,
                          " %X:%08X", i, table[i]);
        }
    }
    {
        static uint32_t last_lD8;
        static int have_lD8;
        if (have_lD8 && lD8 != last_lD8)
            fprintf(stderr, "[LD8] t=%llums %08X -> %08X\n",
                    (unsigned long long)now, last_lD8, lD8);
        if (!have_lD8 || lD8 != last_lD8) {
            have_lD8 = 1;
            last_lD8 = lD8;
        }
    }
    fprintf(stderr,
            "[FRAME] t=%llums n/s=%u pending=%08X slot=%08X lD8=%08X%s\n",
            (unsigned long long)now, count, pending, slot, lD8, slots);
    fflush(stderr);
    count = 0;
    last_ms = now;
}

/* The other half of the handshake: vblank retirement (0x00241B70) moves a
 * node from the vblank list to the ready list. If this keeps running while
 * submissions stop, the producer is the one that stopped. */
void efbb_vblank_retire_tick(void)
{
    if (!efbb_trace_enabled())
        return;
    static unsigned count;
    static uint64_t last_ms;
    static int have_last;
    uint64_t now = diag_now_ms();
    uint32_t ready = 0, vblank = 0;

    count++;
    if (!have_last) {
        have_last = 1;
        last_ms = now;
        return;
    }
    if (now - last_ms < 1000u)
        return;
    (void)abbott_read_u32(0x55C450u, &ready);
    (void)abbott_read_u32(0x557A58u, &vblank);
    fprintf(stderr, "[VBLANK] t=%llums n/s=%u ready=%08X vblank=%08X\n",
            (unsigned long long)now, count, ready, vblank);
    fflush(stderr);
    count = 0;
    last_ms = now;
}

void efbb_abbott_probe_esi(uint32_t pc, uint32_t esi_val, uint32_t ebp_plus_8,
                           uint32_t extra, const char *when)
{
    struct Sample {
        uint32_t pc;
        uint32_t esi;
        uint32_t ebp8;
        uint32_t extra;
        char when[16];
        int used;
    };
    static struct Sample last[12];
    static int lines;
    int i;

    if (!probe_enabled())
        return;
    if (!when)
        when = "";
    for (i = 0; i < 12; i++) {
        if (!last[i].used)
            break;
        if (last[i].pc == pc && strcmp(last[i].when, when) == 0)
            break;
    }
    if (i == 12)
        return;
    if (last[i].used && last[i].esi == esi_val && last[i].ebp8 == ebp_plus_8
        && last[i].extra == extra)
        return;
    if (lines >= 200 && esi_val != 0u && extra != 0xBEEF0001u)
        return;

    last[i].used = 1;
    last[i].pc = pc;
    last[i].esi = esi_val;
    last[i].ebp8 = ebp_plus_8;
    last[i].extra = extra;
    snprintf(last[i].when, sizeof last[i].when, "%s", when);
    lines++;
    fprintf(stderr,
            "[PROBE] pc=0x%08X %s esi=0x%08X [ebp+8]=0x%08X extra=0x%08X\n",
            pc, when, esi_val, ebp_plus_8, extra);
    fflush(stderr);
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
