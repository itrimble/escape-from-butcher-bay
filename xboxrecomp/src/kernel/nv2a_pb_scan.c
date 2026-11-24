/*
 * Read-only survey of the pushbuffer a title submits.
 *
 * The title builds NV2A commands in guest RAM and advances DMA_PUT; nothing
 * here executes them, so the framebuffer stays black however far the game
 * gets. Before any of that can be made to draw, the question is what it
 * actually asks for -- which methods, on which object classes, how many of
 * them -- because that is the difference between "the existing PGRAPH
 * translator nearly covers this" and "this needs a real one".
 *
 * Purely a reader: it walks the buffer and counts, and never writes to guest
 * memory or to the GPU state. Enabled with RECOMP_PB_SCAN.
 *
 * Pushbuffer encoding (NV20/NV2A), one dword per command header:
 *   (w & 0xE0030003) == 0x00000000  increasing methods
 *   (w & 0xE0030003) == 0x40000000  non-increasing (same method, count params)
 *   (w & 0x00000003) == 0x00000001  jump
 *   (w & 0x00000003) == 0x00000002  call
 *   (w & 0xFFFF0003) == 0x00020000  return
 * For a method header: count = (w >> 18) & 0x7FF, subchannel = (w >> 13) & 7,
 * method = w & 0x1FFC.
 */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>   /* ptrdiff_t */
#include <stdlib.h>
#include <string.h>

extern ptrdiff_t xbox_GetMemoryOffset(void);

#define PB_MAX_METHODS 4096

static struct { uint32_t method, subch, count; } s_seen[PB_MAX_METHODS];
static int s_seen_count;

/* Parse health. An inventory is only worth reading if the walk stayed in step
 * with the command stream: a decoder that desynchronises produces plausible
 * looking method numbers out of parameter data, and the counts then describe
 * nothing. Unrecognised words are the tell. */
static uint32_t s_tot_words, s_tot_unknown, s_tot_jumps, s_tot_segments;
static uint32_t s_tot_calls;

/* Executing is opt-in separately from surveying: a survey is read-only, while
 * the executor writes to guest memory. */
extern void nv2a_pb_exec_method(uint32_t subch, uint32_t method, uint32_t param);
extern int nv2a_pb_exec_constant_word(uint32_t method, uint32_t param);
extern int nv2a_pb_exec_constants_bulk(uint32_t method, int noninc,
                                       const uint32_t *words, uint32_t count);
extern int nv2a_pb_exec_array_elem16_bulk(const uint32_t *words, uint32_t count);
extern int nv2a_pb_exec_array_elem32_bulk(const uint32_t *words, uint32_t count);
extern int nv2a_pb_exec_inline_bulk(const uint32_t *words, uint32_t count);
extern void nv2a_pb_exec_report(void);

/* One word to the executor. SET_TRANSFORM_CONSTANT words, the bulk of a
 * skinning title's stream, take the executor's short path (see
 * nv2a_pb_exec_constant_word). */
extern uint32_t g_nv2a_pb_method_cb;
extern void nv2a_pb_method_callback_step(uint32_t subch, uint32_t method,
                                         uint32_t param);

static void exec_word(uint32_t subch, uint32_t method, uint32_t param)
{
    /* Runs for the constant fast path too, so a callback armed by the
     * previous word cannot survive a word that never enters the dispatcher. */
    if (__builtin_expect(g_nv2a_pb_method_cb != 0, 0))
        nv2a_pb_method_callback_step(subch, method, param);
    if (subch == 0 && method >= 0x0B80u && method < 0x0C00u
            && nv2a_pb_exec_constant_word(method, param))
        return;
    nv2a_pb_exec_method(subch, method, param);
}
static int s_exec_enabled = -1;
static int s_scan_enabled = -1;

/* Clears the NV2A request bits (xbox_memory_layout.c); called every 256
 * words while executing, so kickoffs are answered mid-walk. */
extern void xbox_Nv2aAckBusyBits(void);
static uint32_t s_ack_tick;

/* Either switch, read once. The answer "not set" has to be cached as well as
 * "set": this runs on every pass of the NV2A poll loop, and on the default
 * path -- neither switch set -- a cache that only remembered "set" called
 * getenv on every pass, which walks the whole environment. */
static int pb_walk_enabled(void)
{
    if (s_exec_enabled < 0)
        s_exec_enabled = getenv("RECOMP_PB_EXEC") != NULL;
    if (s_scan_enabled < 0)
        s_scan_enabled = getenv("RECOMP_PB_SCAN") != NULL;
    return s_exec_enabled || s_scan_enabled;
}

/* Slot + 1 of each (subchannel, method) in s_seen. note() runs for every
 * pushbuffer word, so a linear search here was the executor's largest cost
 * (about 40% of its thread in X-Men Legends' levels). */
static uint16_t s_seen_slot[8][0x2000 / 4];

static void note(uint32_t subch, uint32_t method)
{
    uint16_t *slot = &s_seen_slot[subch & 7][(method & 0x1FFC) / 4];

    if (*slot) {
        s_seen[*slot - 1].count++;
        return;
    }
    if (s_seen_count >= PB_MAX_METHODS) {
        /* Silently dropping past the cap is how a truncated inventory reads as
         * "the title never does that" -- exactly the wrong conclusion when the
         * inventory is being used to decide what to implement. */
        static int warned;
        if (!warned) {
            warned = 1;
            fprintf(stderr, "[PB] method table full at %d -- inventory is"
                            " truncated\n", PB_MAX_METHODS);
        }
    }
    if (s_seen_count < PB_MAX_METHODS) {
        s_seen[s_seen_count].method = method;
        s_seen[s_seen_count].subch  = subch;
        s_seen[s_seen_count].count  = 1;
        s_seen_count++;
        *slot = (uint16_t)s_seen_count;
    }
}

/* NV097 (Kelvin 3D class) methods worth naming. The point of the survey is to
 * decide what a translator has to implement, and a bare method number does not
 * answer that -- "0x1818 x412" only means something once it reads
 * INLINE_ARRAY. Unnamed ones still get counted. */
static const struct { uint32_t m; const char *name; } NV097_NAMES[] = {
    { 0x0000, "SET_OBJECT" },
    { 0x0100, "NO_OPERATION" },
    { 0x0104, "SET_WARNING_ENABLE" },
    { 0x0130, "SET_FLIP_READ" },
    { 0x0200, "SET_SURFACE_CLIP_HORIZONTAL" },
    { 0x0204, "SET_SURFACE_CLIP_VERTICAL" },
    { 0x0208, "SET_SURFACE_FORMAT" },
    { 0x020C, "SET_SURFACE_PITCH" },
    { 0x0210, "SET_SURFACE_COLOR_OFFSET" },
    { 0x0214, "SET_SURFACE_ZETA_OFFSET" },
    { 0x0300, "SET_ALPHA_TEST_ENABLE" },
    { 0x0304, "SET_BLEND_ENABLE" },
    { 0x030C, "SET_DEPTH_TEST_ENABLE" },
    { 0x0310, "SET_DITHER_ENABLE" },
    { 0x0314, "SET_LIGHTING_ENABLE" },
    { 0x033C, "SET_CULL_FACE_ENABLE" },
    { 0x0340, "SET_DEPTH_MASK" },
    { 0x0350, "SET_CLEAR_DEPTH_VALUE" },
    { 0x1D8C, "SET_CLEAR_DEPTH" },
    { 0x1D90, "SET_COLOR_CLEAR_VALUE" },
    { 0x1D94, "CLEAR_SURFACE" },
    { 0x1D6C, "SET_ZSTENCIL_CLEAR" },
    { 0x0B80, "SET_TRANSFORM_PROGRAM" },
    { 0x0B00, "SET_TRANSFORM_CONSTANT" },
    { 0x1720, "SET_VERTEX_DATA_ARRAY_OFFSET" },
    { 0x1760, "SET_VERTEX_DATA_ARRAY_FORMAT" },
    { 0x17FC, "SET_BEGIN_END" },
    { 0x1800, "ARRAY_ELEMENT16" },
    { 0x1808, "ARRAY_ELEMENT32" },
    { 0x1810, "DRAW_ARRAYS" },
    { 0x1818, "INLINE_ARRAY" },
    { 0x1B00, "SET_TEXTURE_OFFSET" },
    { 0x1B04, "SET_TEXTURE_FORMAT" },
    { 0x1B08, "SET_TEXTURE_ADDRESS" },
    { 0x1B0C, "SET_TEXTURE_CONTROL0" },
    { 0x1B14, "SET_TEXTURE_IMAGE_RECT" },
    { 0x0FD8, "SET_COMBINER_*" },
    { 0x0000, NULL },
};

static const char *nv097_name(uint32_t m)
{
    int i;
    for (i = 0; NV097_NAMES[i].name; i++)
        if (NV097_NAMES[i].m == m)
            return NV097_NAMES[i].name;
    return "";
}

static void nv2a_pb_scan_dump_tail(void);

void nv2a_pb_scan_report(void)
{
    int i;

    if (s_exec_enabled > 0) {
        nv2a_pb_exec_report();
        nv2a_pb_scan_dump_tail();
        fprintf(stderr, "[PB] %u pushbuffer calls followed\n", s_tot_calls);
    }
    if (!s_seen_count || !getenv("RECOMP_PB_SCAN"))
        return;
    fprintf(stderr, "[PB] %u segments, %u words, %u jumps, %u calls,"
                    " %u unrecognised -- %d distinct (subchannel, method)"
                    " pairs\n",
            s_tot_segments, s_tot_words, s_tot_jumps, s_tot_calls,
            s_tot_unknown, s_seen_count);
    for (i = 0; i < s_seen_count; i++)
        fprintf(stderr, "  [PB]   subch %u  method 0x%04X  x%-6u %s\n",
                s_seen[i].subch, s_seen[i].method, s_seen[i].count,
                nv097_name(s_seen[i].method));
    fflush(stderr);
}

/* Walk the pushbuffer the way the GPU's DMA engine does, from our own read
 * position up to the title's DMA_PUT.
 *
 * This used to scan only the bytes between the previous PUT and this one,
 * stop at the first jump, skip subroutine calls, and skip the whole segment
 * whenever PUT wrapped back to the start of the ring. Each of those drops
 * commands: XDK D3D sends state and vertex-program uploads through CALLs into
 * pre-built pushbuffers, and every wrap lost a segment. What survived drew
 * with stale state -- untransformed meshes run through the pre-transformed
 * pass-through program, garbled text.
 *
 * So: keep a GET of our own (physical, like the register), follow JUMP and
 * CALL/RETURN (NV2A has one level of subroutine), and stop when GET reaches
 * PUT. Addresses are physical; the contiguous window at XBOX_CONTIG_BASE is
 * the physical view.
 *
 * ponytail: if the walk desynchronises (a run of words that decode as
 * nothing), GET snaps to PUT rather than wandering through guest RAM. */
#define PB_PHYS_MASK 0x0FFFFFFCu
#define PB_RAM_BYTES (64u * 1024u * 1024u)   /* XBOX_CONTIG_SIZE */

/* A jump or call outside RAM means the walk is reading data as commands. */
/* The last command headers decoded, so a desync can be traced back to the
 * command that caused it. */
#define PB_HIST 8
static struct { uint32_t at, w; } s_hist[PB_HIST];
static unsigned s_hist_n;
/* The last jumps/calls/returns taken, and resyncs (w = 0xFFFFFFFF). */
static struct { uint32_t at, w, to; } s_flow[PB_HIST];
static unsigned s_flow_n;
static void pb_flow(uint32_t at, uint32_t w, uint32_t to)
{
    s_flow[s_flow_n % PB_HIST].at = at;
    s_flow[s_flow_n % PB_HIST].w = w;
    s_flow[s_flow_n % PB_HIST].to = to;
    s_flow_n++;
}

static int pb_bad_target(uint32_t w, uint32_t at, uint32_t target, uint32_t put)
{
    static unsigned total;
    unsigned k;
    if (target < PB_RAM_BYTES)
        return 0;
    if (++total <= 16 || total % 100 == 0) {
        fprintf(stderr, "  [PB] bad target #%u 0x%08X from word 0x%08X at 0x%08X"
                        " (PUT 0x%08X); resync\n", total, target, w, at, put);
        if (total <= 4)
            for (k = 0; k < PB_HIST && k < s_hist_n; k++) {
                unsigned i = (s_hist_n - 1 - k) % PB_HIST;
                fprintf(stderr, "  [PB]   earlier header 0x%08X at 0x%08X\n",
                        s_hist[i].w, s_hist[i].at);
            }
        if (total <= 4)
            for (k = 0; k < PB_HIST && k < s_flow_n; k++) {
                unsigned i = (s_flow_n - 1 - k) % PB_HIST;
                fprintf(stderr, "  [PB]   earlier flow 0x%08X at 0x%08X -> 0x%08X\n",
                        s_flow[i].w, s_flow[i].at, s_flow[i].to);
            }
    }
    return 1;
}
static uint32_t s_get = 0xFFFFFFFFu, s_ret;
static int      s_in_call;

/* A method whose parameters the walk has not all reached: the header said
 * `count` words and PUT came first. The DMA engine stalls at PUT and carries
 * on with the same method when PUT moves; reading the next word as a new
 * header instead would decode vertex data as commands. (D3D streams large
 * inline arrays across several kicks, so this is routine, not a desync.) */
static uint32_t s_pend_left, s_pend_i, s_pend_method, s_pend_subch;
static int      s_pend_noninc;

/* DMA_GET is the GPU's fetch pointer: nothing at or past it has been read, and
 * XDK D3D relies on exactly that. Its fence wait reads GET and, when the fence
 * is far enough on, patches a "wake me" software method into the pushbuffer at
 * the fence and sleeps on an event. If GET lagged the executor -- it used to
 * move only when the walk reached PUT -- D3D patched commands the executor had
 * already passed and slept for good. So under RECOMP_PB_EXEC the walk publishes
 * its position before every command (s_pub is the last value it wrote); a GET
 * that is not what it last wrote means the title moved it, and the walk
 * follows. */
extern volatile uint32_t *xbox_Nv2aRegPtr(uint32_t offset);
#define NV2A_USER_DMA_GET 0x800044u
static uint32_t s_pub = 0xFFFFFFFFu;

/* The title moved GET itself: XDK D3D resets the ring by writing DMA_PUT and
 * DMA_GET together (CDevice::KickOff's restart path). Walking on from the old
 * position would read whatever lies between as commands. */
void nv2a_pb_resync(uint32_t get_phys)
{
    if (!pb_walk_enabled())
        return;
    pb_flow(s_get, 0xFFFFFFFFu, get_phys & PB_PHYS_MASK);
    s_get = get_phys & PB_PHYS_MASK;
    s_in_call = 0;
    s_pend_left = 0;
    s_pub = s_get;
}

/* Feed the parameters of the method in progress to the survey and the
 * executor, up to PUT. */
static void pb_consume(const uint8_t *mem, uint32_t put, uint32_t *words)
{
    while (s_pend_left && s_get < PB_RAM_BYTES && s_get != put) {
        uint32_t m = s_pend_noninc ? s_pend_method : s_pend_method + s_pend_i * 4;
        uint32_t param = *(const uint32_t *)(mem + (0x80000000u | s_get));

        if (s_scan_enabled)
            note(s_pend_subch, m);
        /* Same walk, two consumers: the survey counts, the executor
         * acts. Keeping them on one decode means they can never
         * disagree about what the stream said. */
        if (s_exec_enabled)
            exec_word(s_pend_subch, m, param);
        s_get = (s_get + 4) & PB_PHYS_MASK;
        s_pend_i++;
        s_pend_left--;
        (*words)++;
    }
}

void nv2a_pb_scan(uint32_t put_phys)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t put = put_phys & PB_PHYS_MASK;
    volatile uint32_t *get_reg = NULL;
    uint32_t words = 0, jumps = 0, unknown = 0;

    if (!pb_walk_enabled())
        return;
    if (s_get == 0xFFFFFFFFu) {               /* never resynced: start at PUT */
        s_get = put, s_pend_left = 0;
        return;
    }
    if (s_exec_enabled)
        get_reg = xbox_Nv2aRegPtr(NV2A_USER_DMA_GET);

    pb_consume(mem, put, &words);             /* the method PUT stalled inside */

    while (s_get != put) {
        uint32_t at, target;
        uint32_t w;

        if (get_reg) {
            uint32_t g = *get_reg;

            if (g != s_pub) {                 /* the title moved GET mid-walk */
                pb_flow(s_get, 0xFFFFFFFFu, g & PB_PHYS_MASK);
                s_get = g & PB_PHYS_MASK;
                s_in_call = 0;
                s_pend_left = 0;
                s_pub = s_get;
                continue;
            }
            *get_reg = s_get;
            s_pub = s_get;
        }
        at = s_get;

        /* Keep answering kickoffs while executing; see xbox_Nv2aAckBusyBits. */
        if (s_exec_enabled && (++s_ack_tick & 0xFFu) == 0)
            xbox_Nv2aAckBusyBits();

        if (s_get >= PB_RAM_BYTES) {
            s_get = put, s_pend_left = 0;
            break;
        }
        w = *(const uint32_t *)(mem + (0x80000000u | s_get));
        s_hist[s_hist_n % PB_HIST].at = at;
        s_hist[s_hist_n % PB_HIST].w = w;
        s_hist_n++;

        if (++words > 0x400000u || unknown > 64) {
            s_get = put, s_pend_left = 0;                      /* lost sync, or runaway */
            break;
        }
        s_get = (s_get + 4) & PB_PHYS_MASK;

        if ((w & 0xE0000003u) == 0x20000000u) {         /* old-style jump */
            target = w & 0x1FFFFFFCu;
            if (pb_bad_target(w, at, target, put)) { s_get = put, s_pend_left = 0; break; }
            pb_flow(at, w, target);
            s_get = target;
            jumps++;
            continue;
        }
        if ((w & 3u) == 1u) {                            /* jump */
            target = w & 0xFFFFFFFCu;
            if (pb_bad_target(w, at, target, put)) { s_get = put, s_pend_left = 0; break; }
            pb_flow(at, w, target);
            s_get = target;
            jumps++;
            continue;
        }
        if ((w & 3u) == 2u) {                            /* call */
            target = w & 0xFFFFFFFCu;
            if (pb_bad_target(w, at, target, put)) { s_get = put, s_pend_left = 0; break; }
            if (s_in_call) {
                /* One level only: the hardware raises a CALL error and stops
                 * the pusher. Taking it would overwrite the return address
                 * and send the first RETURN to the wrong place. */
                s_in_call = 0;
                s_get = put, s_pend_left = 0;
                break;
            }
            s_ret = s_get;
            s_in_call = 1;
            s_tot_calls++;
            pb_flow(at, w, target);
            s_get = target;
            continue;
        }
        if ((w & 0xFFFF0003u) == 0x00020000u) {          /* return */
            if (s_in_call) {
                pb_flow(at, w, s_ret);
                s_get = s_ret;
                s_in_call = 0;
            }
            continue;
        }
        if ((w & 0x00030003u) == 0u) {
            uint32_t count  = (w >> 18) & 0x7FFu;
            uint32_t subch  = (w >> 13) & 7u;
            uint32_t method =  w & 0x1FFCu;
            int noninc = (w & 0xE0000000u) == 0x40000000u;

            /* PUT bounds the parameters too. A count that runs past it must
             * not carry s_get beyond PUT (the outer loop would then replay a
             * lap of stale ring contents), nor be forgotten (the leftover
             * parameters would be read as headers): the method stays pending
             * and the next walk finishes it. */
            s_pend_left = count;
            s_pend_i = 0;
            s_pend_method = method;
            s_pend_subch = subch;
            s_pend_noninc = noninc;
            pb_consume(mem, put, &words);
            unknown = 0;
            continue;
        }
        unknown++;
    }

    if (get_reg) {                            /* what the poll thread writes too */
        *get_reg = s_get;
        s_pub = s_get;
    }
    s_tot_words += words;
    s_tot_unknown += unknown;
    s_tot_jumps += jumps;
    s_tot_segments++;
}

/* RECOMP_PB_WALK=dma selects the DMA-engine walk above. The default is the
 * segment scan below, which is what the executor did before the walk existed.
 *
 * The walk is the more faithful of the two: it follows JUMPs and ring wraps,
 * keeps its own GET, publishes it before every command, and answers kickoffs
 * mid-walk. That fidelity changes what XDK D3D does. Told exactly how far the
 * GPU has got, D3D's fence code takes its "GPU far behind" path: it patches a
 * software method (NO_OPERATION with a value) into the pushbuffer and sleeps
 * on an event that the GPU's interrupt for that method signals. A runtime that
 * does not deliver that interrupt leaves the title asleep for good -- a title
 * that ran under the segment scan froze on the first screen whose pushbuffer
 * made the walk long enough. So the walk is opt-in, for projects that deliver
 * the GPU's software-method interrupt. */
int nv2a_pb_dma_walk(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_PB_WALK");
        on = e && !strcmp(e, "dma");
    }
    return on;
}

/* The segment scan: walk commands from va to end_va. Returns the words
 * consumed.
 *
 * A CALL runs a subroutine -- a pushbuffer somewhere else in memory -- up to
 * its RETURN, then carries on after the CALL. RenderWare on the Xbox compiles
 * static geometry into pushbuffers and draws it with a CALL, so skipping CALLs
 * loses whole meshes. The NV2A has one level of subroutine, so a CALL inside a
 * call is not followed. A forward JUMP inside the submitted segment skips
 * to its target. A backward JUMP that ends the segment belongs to the wrap
 * resolver. A jump to a lower address with more of this segment still open is
 * an indirect buffer, followed only when an explicit jump returns into the
 * open tail. Addresses are physical, like PUT's, and reach guest memory
 * through the contiguous window. */
/* Whether the walk is inside a pushbuffer CALL, for the executor: a flip
 * hold is only armed at the top level (nv2a_pb_exec.c). */
static int s_in_call;
int nv2a_pb_scan_in_call(void) { return s_in_call; }

static struct {
    uint32_t next_va, remaining, method, subch, step;
} s_segment_packet;

/* Mirror of XDK's subchannel 2/3 NV09F 1x1 SRCCOPY state so nv2a_pb_scan_wrap
 * can predict pending indirect-pushbuffer return-jump patches without mutating
 * guest RAM or executing commands during its read-only probe. */
typedef struct {
    uint32_t image, surface, operation, format, pitch;
    uint32_t source, destination, point_in, point_out;
} PbBlitState;
static PbBlitState s_pb_blit;

enum { PB_WRAP_PATCH_SLOTS = 8192 }; /* power of 2; holds up to 4096 distinct dsts */
typedef struct {
    uint32_t dst, val, gen;
} PbPatchSlot;
static PbPatchSlot s_wrap_patches[PB_WRAP_PATCH_SLOTS];
static uint32_t s_wrap_patch_gen;

static uint32_t pb_patch_hash(uint32_t phys)
{
    return ((phys >> 2) * 2654435761u) & (PB_WRAP_PATCH_SLOTS - 1u);
}

static uint32_t pb_patch_read(const uint8_t *mem, uint32_t phys,
                              uint32_t gen, unsigned npatches)
{
    if (npatches) {
        uint32_t slot = pb_patch_hash(phys);
        for (unsigned probe = 0; probe < PB_WRAP_PATCH_SLOTS; probe++) {
            const PbPatchSlot *s = &s_wrap_patches[slot];
            if (s->gen != gen)
                break;
            if (s->dst == phys)
                return s->val;
            slot = (slot + 1u) & (PB_WRAP_PATCH_SLOTS - 1u);
        }
    }
    return *(const uint32_t *)(mem + (0x80000000u | phys));
}

static void pb_patch_write(uint32_t dst, uint32_t val,
                           uint32_t gen, unsigned *npatches)
{
    uint32_t slot = pb_patch_hash(dst);
    for (unsigned probe = 0; probe < PB_WRAP_PATCH_SLOTS; probe++) {
        PbPatchSlot *s = &s_wrap_patches[slot];
        if (s->gen != gen) {
            if (*npatches < PB_WRAP_PATCH_SLOTS / 2u) {
                s->dst = dst;
                s->val = val;
                s->gen = gen;
                (*npatches)++;
            }
            return;
        }
        if (s->dst == dst) {
            s->val = val;
            return;
        }
        slot = (slot + 1u) & (PB_WRAP_PATCH_SLOTS - 1u);
    }
}

static void pb_blit_track(PbBlitState *b, uint32_t subch, uint32_t method,
                          uint32_t param, const uint8_t *mem,
                          uint32_t patch_gen, unsigned *npatches)
{
    if (subch != 2 && subch != 3)
        return;
    if (method == 0) {
        if (subch == 2)
            b->image = param;
        else
            b->surface = param;
        return;
    }
    if (subch == 3 && b->surface == 0x11) {
        switch (method) {
        case 0x0300: b->format = param; break;
        case 0x0304: b->pitch = param; break;
        case 0x0308: b->source = param; break;
        case 0x030C: b->destination = param; break;
        default: break;
        }
        return;
    }
    if (subch != 2 || b->image != 0x10 || b->surface != 0x11)
        return;
    switch (method) {
    case 0x02FC: b->operation = param; return;
    case 0x0300: b->point_in = param; return;
    case 0x0304: b->point_out = param; return;
    case 0x0308:
        if (param != 0x00010001u || b->operation != 3 || b->format != 0xA || !b->pitch)
            return;
        break;
    default:
        return;
    }
    if (!mem || !npatches)
        return;
    uint64_t src = (uint64_t)b->source + (uint64_t)(b->point_in >> 16) * (b->pitch & 0xFFFFu)
                 + (uint64_t)(b->point_in & 0xFFFFu) * 4u;
    uint64_t dst = (uint64_t)b->destination + (uint64_t)(b->point_out >> 16) * (b->pitch >> 16)
                 + (uint64_t)(b->point_out & 0xFFFFu) * 4u;
    if (src > PB_RAM_BYTES - 4 || dst > PB_RAM_BYTES - 4 || ((src | dst) & 3u))
        return;
    uint32_t val = pb_patch_read(mem, (uint32_t)src, patch_gen, *npatches);
    pb_patch_write((uint32_t)dst, val, patch_gen, npatches);
}

static unsigned s_segment_trace_count;
static struct { uint32_t address, word, end; } s_segment_trace[16];

static void nv2a_pb_scan_dump_tail(void)
{
    unsigned count = s_segment_trace_count < 16 ? s_segment_trace_count : 16;
    for (unsigned i = s_segment_trace_count - count; i < s_segment_trace_count; i++) {
        unsigned slot = i % 16;
        fprintf(stderr, "  [PB] parsed header %08X %08X end=%08X\n",
                s_segment_trace[slot].address, s_segment_trace[slot].word,
                s_segment_trace[slot].end);
    }
}

/* A buffer placed below the open tail can fall through method-sized zeros
 * until it reaches that tail. That is not a return: executing it would replay
 * everything in between. Only an explicit jump back into the open interval
 * counts. */
static int pb_jump_returns(uint32_t pos, uint32_t start, uint32_t end, int trace)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t entry = pos, header = 0;
    static unsigned rejected;

    if (start >= end)
        return 0;
    for (uint32_t examined = 0; examined < 0x10000u; examined++) {
        uint32_t target;

        if (pos >= PB_RAM_BYTES)
            break;
        header = *(const uint32_t *)(mem + (0x80000000u | pos));
        if ((header & 3u) == 1u || (header & 0xE0000003u) == 0x20000000u) {
            target = (header & 3u) == 1u ? (header & 0xFFFFFFFCu)
                                         : (header & 0x1FFFFFFCu);
            if (target >= start && target <= end)
                return 1;
            pos = target;
            continue;
        }
        if ((header & 3u) == 2u) {
            pos += 4;                  /* CALL returns to the following word */
            continue;
        }
        if ((header & 0xA0030003u) == 0) {
            pos += 4 + ((header >> 18) & 0x7FFu) * 4;
            continue;
        }
        break;
    }
    if (trace && rejected < 8) {
        rejected++;
        fprintf(stderr, "  [PB] low jump %08X did not return into %08X..%08X; probe ended at %08X word=%08X\n",
                entry, start, end, pos, header);
    }
    return 0;
}

/* A top-level indirect buffer can live outside the current PUT interval.
 * Verify that its header stream jumps back before allowing segment mode to
 * execute it. A bounded probe rejects malformed streams and cycles. */
static int pb_jump_rejoins(uint32_t pos, uint32_t start, uint32_t end, int trace)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t entry = pos, header = 0;
    static unsigned rejected;

    for (uint32_t examined = 0; examined < 0x10000u; examined++) {
        if (pos >= start && pos <= end)
            return 1;
        if (pos >= PB_RAM_BYTES)
            break;
        header = *(const uint32_t *)(mem + (0x80000000u | pos));
        if ((header & 3u) == 1u)
            pos = header & 0xFFFFFFFCu;
        else if ((header & 0xE0000003u) == 0x20000000u)
            pos = header & 0x1FFFFFFCu;
        else if ((header & 3u) == 2u)
            pos += 4;                  /* CALL returns to the following word */
        else if ((header & 0xA0030003u) == 0)
            pos += 4 + ((header >> 18) & 0x7FFu) * 4;
        else
            break;
    }
    if (trace && rejected < 8) {
        rejected++;
        fprintf(stderr, "  [PB] indirect jump %08X did not rejoin %08X..%08X; probe ended at %08X word=%08X\n",
                entry, start, end, pos, header);
        if (rejected == 1 && pos >= 64 && pos < PB_RAM_BYTES - 128)
            for (uint32_t at = pos - 64; at < pos + 128; at += 4)
                fprintf(stderr, "  [PB] indirect raw %08X %08X\n", at,
                        *(const uint32_t *)(mem + (0x80000000u | at)));
    }
    return 0;
}

static uint32_t pb_walk_segment(uint32_t va, uint32_t end_va, int in_call,
                                uint32_t *jumps, uint32_t *unknown)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t words = 0;
    static int trace = -1;
    uint32_t resume_va = 0;
    int external = 0;

    if (trace < 0)
        trace = getenv("RECOMP_WATCHDOG_PB_MATCH") != NULL;

    if (!in_call) {
        if (s_segment_packet.next_va != va)
            s_segment_packet.remaining = 0;
        while (s_segment_packet.remaining && va < end_va) {
            uint32_t param = *(const uint32_t *)(mem + va);
            if (s_segment_packet.subch == 2 || s_segment_packet.subch == 3)
                pb_blit_track(&s_pb_blit, s_segment_packet.subch, s_segment_packet.method,
                              param, NULL, 0, NULL);
            if (s_scan_enabled)
                note(s_segment_packet.subch, s_segment_packet.method);
            if (s_exec_enabled)
                exec_word(s_segment_packet.subch, s_segment_packet.method, param);
            s_segment_packet.method += s_segment_packet.step;
            s_segment_packet.remaining--;
            va += 4;
            words++;
        }
        s_segment_packet.next_va = va;
    }

    while ((va < end_va || external) && words < 0x100000u) {
        if (external && va >= resume_va && va <= end_va) {
            external = 0;
            if (va == end_va)
                break;
        }
        if (va < 0x80000000u || va >= 0x80000000u + PB_RAM_BYTES)
            break;
        uint32_t w = *(const uint32_t *)(mem + va);
        if (trace && !in_call) {
            unsigned slot = s_segment_trace_count++ % 16;
            s_segment_trace[slot].address = va & PB_PHYS_MASK;
            s_segment_trace[slot].word = w;
            s_segment_trace[slot].end = end_va & PB_PHYS_MASK;
        }
        va += 4;
        words++;

        if ((w & 3u) == 1u || (w & 0xE0000003u) == 0x20000000u) {
            uint32_t target = (w & 3u) == 1u ? (w & 0xFFFFFFFCu)
                                             : (w & 0x1FFFFFFCu);
            (*jumps)++;
            if (!in_call) {
                uint32_t target_va = 0x80000000u | target;
                if (target >= PB_RAM_BYTES)
                    break;
                if (!external && !(target_va >= va && target_va <= end_va)) {
                    uint32_t resume = va & PB_PHYS_MASK;
                    uint32_t end_phys = end_va & PB_PHYS_MASK;
                    int rejoins;

                    /* The wrap resolver scans through the backward jump and
                     * then scans its target. Following that jump here runs
                     * the wrapped commands twice. */
                    if (target < resume && va == end_va)
                        break;
                    rejoins = target < resume
                        ? pb_jump_returns(target, resume, end_phys, trace)
                        : pb_jump_rejoins(target, resume, end_phys, trace);
                    if (!rejoins)
                        break;
                    if (target < resume) {
                        static unsigned followed;
                        if (followed < 4) {
                            followed++;
                            fprintf(stderr,
                                    "[PB] low jump %08X -> %08X resumes %08X..%08X\n",
                                    (va - 4) & PB_PHYS_MASK, target, resume, end_phys);
                            fflush(stderr);
                        }
                    }
                    resume_va = va;
                    external = 1;
                }
                va = target_va;
            } else {
                va = 0x80000000u | (target & 0x0FFFFFFFu);
                end_va = va + 0x400000u;
            }
            continue;
        }
        if ((w & 0xFFFF0003u) == 0x00020000u) {  /* RETURN */
            if (in_call)
                break;
            continue;
        }
        if ((w & 3u) == 2u) {                    /* CALL */
            if (!in_call) {
                uint32_t sub = 0x80000000u | ((w & 0xFFFFFFFCu) & 0x0FFFFFFFu);
                s_tot_calls++;
                s_in_call = 1;
                words += pb_walk_segment(sub, sub + 0x400000u, 1, jumps, unknown);
                s_in_call = 0;
            }
            continue;
        }
        if ((w & 0x00030003u) == 0u) {
            uint32_t count  = (w >> 18) & 0x7FFu;
            uint32_t subch  = (w >> 13) & 7u;
            uint32_t method =  w & 0x1FFCu;
            int noninc = (w & 0xE0000000u) == 0x40000000u;

            uint32_t i = 0;
            uint32_t limit = external ? 0x80000000u + PB_RAM_BYTES : end_va;
            uint32_t avail = va < limit ? ((limit - va) >> 2) : 0u;
            uint32_t n = count < avail ? count : avail;
            int bulk_done = 0;
            if (!s_scan_enabled && s_exec_enabled && subch == 0 && n > 0 &&
                __builtin_expect(g_nv2a_pb_method_cb == 0, 1)) {
                const uint32_t *wptr = (const uint32_t *)(mem + va);
                if (noninc) {
                    if (method == 0x1800u)
                        bulk_done = nv2a_pb_exec_array_elem16_bulk(wptr, n);
                    else if (method == 0x1808u)
                        bulk_done = nv2a_pb_exec_array_elem32_bulk(wptr, n);
                    else if (method == 0x1818u)
                        bulk_done = nv2a_pb_exec_inline_bulk(wptr, n);
                    else if (method >= 0x0B80u && method < 0x0C00u)
                        bulk_done = nv2a_pb_exec_constants_bulk(method, 1, wptr, n);
                } else if (method >= 0x0B80u && method + n * 4u <= 0x0C00u) {
                    bulk_done = nv2a_pb_exec_constants_bulk(method, 0, wptr, n);
                }
            }
            if (bulk_done) {
                va += n * 4u;
                words += n;
                i = n;
            } else {
                for (i = 0; i < n; i++) {
                    uint32_t m = noninc ? method : method + i * 4;
                    uint32_t param = *(const uint32_t *)(mem + va);
                    if (subch == 2 || subch == 3)
                        pb_blit_track(&s_pb_blit, subch, m, param, NULL, 0, NULL);
                    if (s_scan_enabled)
                        note(subch, m);
                    if (s_exec_enabled)
                        exec_word(subch, m, param);
                    va += 4;
                    words++;
                }
            }
            if (!in_call && !external && i < count) {
                s_segment_packet.next_va = va;
                s_segment_packet.remaining = count - i;
                s_segment_packet.method = noninc ? method : method + i * 4;
                s_segment_packet.subch = subch;
                s_segment_packet.step = noninc ? 0 : 4;
            }
            continue;
        }
        (*unknown)++;
    }
    return words;
}

void nv2a_pb_scan_segment(uint32_t start_va, uint32_t end_va)
{
    uint32_t words, jumps = 0, unknown = 0;

    if (!pb_walk_enabled() || end_va <= start_va)
        return;
    if (end_va - start_va > 0x400000u)        /* a sane single-frame bound */
        end_va = start_va + 0x400000u;

    if (s_exec_enabled) {
        extern void nv2a_pb_exec_walk_begin(void);
        nv2a_pb_exec_walk_begin();      /* the flip hold's vblank */
    }
    words = pb_walk_segment(start_va, end_va, 0, &jumps, &unknown);

    s_tot_words += words;
    s_tot_unknown += unknown;
    s_tot_jumps += jumps;
    s_tot_segments++;
}

/* D3D can reset DMA_GET while replacing the command ring. Its start can
 * coincide with an unfinished packet in the old ring. The new stream
 * starts at a header even when the address matches. */
int nv2a_pb_restart_segment(uint32_t get, uint32_t put)
{
    if (!pb_walk_enabled() || !get || get > put || put >= PB_RAM_BYTES ||
        ((get | put) & 3u) || put - get > 0x400000u)
        return 0;
    s_segment_packet.remaining = 0;
    s_segment_packet.next_va = 0;
    nv2a_pb_scan_segment(0x80000000u | get, 0x80000000u | put);
    return 1;
}

/* Probe an indirect pushbuffer jumped to from the ring; returns the exact
 * ring return address in [min_ret, max_ret] if the indirect stream jumps back,
 * or 0 otherwise. Reads through pending SRCCOPY patches without mutating RAM. */
static uint32_t pb_indirect_return_target(uint32_t pos, uint32_t min_ret,
                                          uint32_t max_ret, uint32_t stop_at,
                                          uint32_t patch_gen, unsigned npatches,
                                          int diag)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t entry = pos, header = 0;
    uint32_t examined, jumps_taken = 0;
    static unsigned diag_logs;

    for (examined = 0; examined < 0x10000u; examined++) {
        uint32_t target;

        if (pos >= PB_RAM_BYTES || pos == stop_at)
            break;
        header = pb_patch_read(mem, pos, patch_gen, npatches);
        if ((header & 3u) == 1u || (header & 0xE0000003u) == 0x20000000u) {
            target = (header & 3u) == 1u ? (header & 0xFFFFFFFCu)
                                         : (header & 0x1FFFFFFCu);
            if (target >= min_ret && target <= max_ret)
                return target;
            if (++jumps_taken > 32u)
                break;
            pos = target;
            continue;
        }
        if ((header & 3u) == 2u) {
            pos += 4;
            continue;
        }
        if ((header & 0xA0030003u) == 0) {
            pos += 4 + (((header >> 18) & 0x7FFu) * 4);
            continue;
        }
        break;
    }
    if (diag && diag_logs < 12) {
        diag_logs++;
        fprintf(stderr, "[PB-WRAP] ind_fail entry=%08X want=%08X..%08X stop=%08X hdr=%08X steps=%u patches=%u\n",
                entry, min_ret, max_ret, pos, header, examined, npatches);
    }
    return 0;
}

/* Resolve a backward PUT in segment mode from the jump the producer wrote.
 * Probe headers without executing anything, tracking pending 2D SRCCOPY
 * patches so indirect pushbuffer jumps return cleanly to the tail until the
 * ring-wrap jump back to <= put is found. The caller falls back to observed
 * bounds only for a ring reset or a stream whose jump cannot be confirmed. */
int nv2a_pb_scan_wrap(uint32_t previous_put, uint32_t put)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    const uint32_t probe_limit = 0x400000u;
    uint32_t pos = previous_put;
    PbBlitState probe_blit = s_pb_blit;
    unsigned npatches = 0;
    uint32_t patch_gen;
    static unsigned logged;
    static int diag = -1;
    if (diag < 0)
        diag = getenv("RECOMP_PB_WRAP_DIAG") != NULL;

    if (!pb_walk_enabled() || put >= previous_put || previous_put >= PB_RAM_BYTES ||
        ((previous_put | put) & 3u))
        return 0;
    patch_gen = ++s_wrap_patch_gen;
    if (!patch_gen) {
        memset(s_wrap_patches, 0, sizeof s_wrap_patches);
        patch_gen = ++s_wrap_patch_gen;
    }
    if (s_segment_packet.next_va == (0x80000000u | previous_put) &&
        s_segment_packet.remaining) {
        if (s_segment_packet.subch == 2 || s_segment_packet.subch == 3) {
            uint32_t m = s_segment_packet.method;
            for (uint32_t i = 0; i < s_segment_packet.remaining && pos + i * 4u < PB_RAM_BYTES; i++) {
                uint32_t p = pb_patch_read(mem, pos + i * 4u, patch_gen, npatches);
                pb_blit_track(&probe_blit, s_segment_packet.subch, m, p,
                              mem, patch_gen, &npatches);
                m += s_segment_packet.step;
            }
        }
        pos += s_segment_packet.remaining * 4;
    }

    while (pos < PB_RAM_BYTES && pos - previous_put < probe_limit) {
        uint32_t header = pb_patch_read(mem, pos, patch_gen, npatches);
        uint32_t target, ret;

        if ((header & 3u) == 1u || (header & 0xE0000003u) == 0x20000000u) {
            target = (header & 3u) == 1u ? header & 0xFFFFFFFCu
                                         : header & 0x1FFFFFFCu;
            if (target >= PB_RAM_BYTES)
                return 0;
            /* Indirect pushbuffer (e.g. Riddick pre-built mesh/state buffer):
             * if it returns to the open tail right after this jump, advance
             * past it and continue searching for the ring-wrap jump. */
            int is_wrap_candidate = (target <= put && put - target <= 0x400000u);
            ret = pb_indirect_return_target(target, pos + 4, pos + 64, put,
                                            patch_gen, npatches,
                                            diag && !is_wrap_candidate);
            if (ret) {
                pos = ret;
                continue;
            }
            if (is_wrap_candidate) {
                nv2a_pb_scan_segment(0x80000000u | previous_put, 0x80000000u | (pos + 4));
                nv2a_pb_scan_segment(0x80000000u | target, 0x80000000u | put);
                if (diag || logged < 4) {
                    logged++;
                    fprintf(stderr, "[PB] wrap PUT %08X -> %08X, jump at %08X to %08X\n",
                            previous_put, put, pos, target);
                }
                return 1;
            }
            if (target > pos && target - previous_put < probe_limit) {
                pos = target;
                continue;
            }
            if (diag)
                fprintf(stderr, "[PB-WRAP] FAIL jump_range prev=%08X put=%08X pos=%08X hdr=%08X target=%08X\n",
                        previous_put, put, pos, header, target);
            return 0;
        }
        if ((header & 3u) == 2u) {
            pos += 4;
            continue;
        }
        if ((header & 0xA0030003u) != 0) {
            if (diag)
                fprintf(stderr, "[PB-WRAP] FAIL bad_hdr prev=%08X put=%08X pos=%08X hdr=%08X\n",
                        previous_put, put, pos, header);
            return 0;
        }
        {
            uint32_t count = (header >> 18) & 0x7FFu;
            uint32_t subch = (header >> 13) & 7u;
            if ((subch == 2 || subch == 3) && count > 0) {
                uint32_t method = header & 0x1FFCu;
                int noninc = (header & 0xE0000000u) == 0x40000000u;
                for (uint32_t i = 0; i < count && pos + 4u + i * 4u < PB_RAM_BYTES; i++) {
                    uint32_t m = noninc ? method : method + i * 4u;
                    uint32_t p = pb_patch_read(mem, pos + 4u + i * 4u, patch_gen, npatches);
                    pb_blit_track(&probe_blit, subch, m, p, mem, patch_gen, &npatches);
                }
            }
            pos += 4u + count * 4u;
        }
    }
    if (diag)
        fprintf(stderr, "[PB-WRAP] FAIL limit prev=%08X put=%08X pos=%08X\n",
                previous_put, put, pos);
    return 0;
}
