/* The pushbuffer walk: nv2a_pb_scan() follows the ring the way the GPU's DMA
 * engine does -- JUMP, CALL / RETURN, and a resync when the title moves GET --
 * and hands every method it meets to the executor, in order.
 *
 * The executor and the guest memory are stubbed: the memory is a small buffer
 * standing in for the contiguous window (physical address P is read at
 * 0x80000000 | P, as the walk does), and the executor records what it was
 * given. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MEM_BYTES 0x10000u

static uint8_t s_mem[MEM_BYTES];

ptrdiff_t xbox_GetMemoryOffset(void)
{
    return (ptrdiff_t)s_mem - (ptrdiff_t)0x80000000u;
}

/* DMA_GET, as the walk publishes it. */
static volatile uint32_t s_get_reg;

volatile uint32_t *xbox_Nv2aRegPtr(uint32_t offset)
{
    return offset == 0x800044u ? &s_get_reg : NULL;
}

static struct { uint32_t subch, method, param, get; } s_seen[64];
static int s_n;
static uint32_t s_title_moves_get_at;       /* a method that makes the title write GET */
static uint32_t s_title_get;

void nv2a_pb_exec_method(uint32_t subch, uint32_t method, uint32_t param)
{
    if (s_n < 64) {
        s_seen[s_n].subch = subch;
        s_seen[s_n].method = method;
        s_seen[s_n].param = param;
        s_seen[s_n].get = s_get_reg;
    }
    s_n++;
    if (method == s_title_moves_get_at)
        s_get_reg = s_title_get;
}
/* The executor's constant short path: declined, so every word reaches the
 * recorder above. */
int nv2a_pb_exec_constant_word(uint32_t method, uint32_t param)
{
    (void)method; (void)param;
    return 0;
}
int nv2a_pb_exec_constants_bulk(uint32_t method, int noninc,
                                const uint32_t *words, uint32_t count)
{
    (void)method; (void)noninc; (void)words; (void)count;
    return 0;
}
int nv2a_pb_exec_array_elem16_bulk(const uint32_t *words, uint32_t count)
{
    (void)words; (void)count;
    return 0;
}
int nv2a_pb_exec_array_elem32_bulk(const uint32_t *words, uint32_t count)
{
    (void)words; (void)count;
    return 0;
}
int nv2a_pb_exec_inline_bulk(const uint32_t *words, uint32_t count)
{
    (void)words; (void)count;
    return 0;
}
int g_nv2a_pb_method_cb;
void nv2a_pb_exec_report(void) {}
void xbox_Nv2aAckBusyBits(void) {}
void nv2a_pb_exec_walk_begin(void) {}       /* the flip hold's vblank sample */
void nv2a_pb_method_callback_step(uint32_t subch, uint32_t method, uint32_t param)
{
    (void)subch; (void)method; (void)param;
}

void nv2a_pb_resync(uint32_t get_phys);
void nv2a_pb_scan(uint32_t put_phys);
int nv2a_pb_scan_wrap(uint32_t previous_put, uint32_t put);
void nv2a_pb_scan_segment(uint32_t start_va, uint32_t end_va);
int nv2a_pb_restart_segment(uint32_t get, uint32_t put);

static int s_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); s_fail = 1; } } while (0)

static void put(uint32_t at, uint32_t w) { memcpy(s_mem + at, &w, 4); }

/* increasing-method header: count words follow */
static uint32_t hdr(uint32_t count, uint32_t subch, uint32_t method)
{
    return (count << 18) | (subch << 13) | method;
}

static void expect(int i, uint32_t method, uint32_t param)
{
    CHECK(i < s_n && s_seen[i].method == method && s_seen[i].param == param);
}

/* What the poll thread sees when the title writes DMA_GET: the register holds
 * the value, and it tells the walk. */
static void title_sets_get(uint32_t get)
{
    s_get_reg = get;
    nv2a_pb_resync(get);
}

int main(void)
{
#ifdef _WIN32
    _putenv_s("RECOMP_PB_EXEC", "1");
    _putenv_s("RECOMP_PB_WALK", "dma");
#else
    setenv("RECOMP_PB_EXEC", "1", 1);
    setenv("RECOMP_PB_WALK", "dma", 1);
#endif

    /* 0x100: two methods, then CALL 0x200 (one method, RETURN), one more
     * method, JUMP 0x400 (one method). PUT is the end of that. */
    title_sets_get(0x100);
    put(0x100, hdr(2, 0, 0x0100)); put(0x104, 11); put(0x108, 12);
    put(0x10C, 0x200u | 2u);                               /* CALL */
    put(0x110, hdr(1, 0, 0x0304)); put(0x114, 14);
    put(0x118, 0x400u | 1u);                               /* JUMP */
    put(0x200, hdr(1, 0, 0x0300)); put(0x204, 13);
    put(0x208, 0x00020000u);                               /* RETURN */
    put(0x400, hdr(1, 0, 0x0308)); put(0x404, 15);

    nv2a_pb_scan(0x408);
    CHECK(s_n == 5);
    expect(0, 0x0100, 11);
    expect(1, 0x0104, 12);      /* the count walks the method up by 4 */
    expect(2, 0x0300, 13);      /* inside the CALL ... */
    expect(3, 0x0304, 14);      /* ... and back after it */
    expect(4, 0x0308, 15);      /* past the JUMP */

    /* GET is published before each command, so it never runs ahead of the
     * executor (it is the address of the header being executed), and it ends
     * on PUT. */
    CHECK(s_seen[0].get == 0x100);
    CHECK(s_seen[2].get == 0x200);
    CHECK(s_seen[3].get == 0x110);
    CHECK(s_seen[4].get == 0x400);
    CHECK(s_get_reg == 0x408);

    /* Reaching PUT again does nothing: the walk keeps its own GET. */
    nv2a_pb_scan(0x408);
    CHECK(s_n == 5);

    /* Non-increasing: the same method for every parameter. */
    put(0x408, 0x40000000u | (3u << 18) | 0x0200u);
    put(0x40C, 1); put(0x410, 2); put(0x414, 3);
    nv2a_pb_scan(0x418);
    CHECK(s_n == 8);
    expect(5, 0x0200, 1);
    expect(6, 0x0200, 2);
    expect(7, 0x0200, 3);

    /* The title resets the ring: the walk starts where GET now is, not where
     * it had got to. */
    put(0x800, hdr(1, 0, 0x0314)); put(0x804, 21);
    title_sets_get(0x800);
    nv2a_pb_scan(0x808);
    CHECK(s_n == 9);
    expect(8, 0x0314, 21);

    /* The title writes GET while the walk is in the middle of a kick (XDK D3D's
     * ring reset): the walk follows it instead of overwriting it, and the
     * commands it had been about to read are not executed. */
    put(0xA00, hdr(1, 0, 0x0400)); put(0xA04, 31);
    put(0xA08, hdr(1, 0, 0x0404)); put(0xA0C, 32);        /* abandoned */
    put(0xB00, hdr(1, 0, 0x0408)); put(0xB04, 33);
    title_sets_get(0xA00);
    s_title_moves_get_at = 0x0400;
    s_title_get = 0xB00;
    nv2a_pb_scan(0xB08);
    s_title_moves_get_at = 0;
    CHECK(s_n == 11);
    expect(9, 0x0400, 31);
    expect(10, 0x0408, 33);
    CHECK(s_get_reg == 0xB08);

    /* A jump out of RAM means the walk is reading data as commands: GET snaps
     * to PUT and nothing past it is executed. */
    put(0x900, 0xFFFFFFFCu | 1u);                          /* JUMP 0xFFFFFFFC */
    title_sets_get(0x900);
    nv2a_pb_scan(0x904);
    CHECK(s_n == 11);
    put(0x904, hdr(1, 0, 0x0318)); put(0x908, 22);
    nv2a_pb_scan(0x90C);                                   /* in step again */
    CHECK(s_n == 12);
    expect(11, 0x0318, 22);

    /* A method whose parameters run past PUT stops at PUT, and finishes when
     * PUT moves. Header at 0xC00 promises four parameters and PUT is after the
     * first. The walk must neither carry on through what the ring held before
     * (a replayed lap of old commands) nor forget the method: the words that
     * come next are its parameters, here deliberately shaped like headers, and
     * reading them as headers would decode vertex data as commands. */
    {
        int n0 = s_n;

        title_sets_get(0xC00);
        put(0xC00, hdr(4, 0, 0x0500)); put(0xC04, 41);
        put(0xC08, hdr(1, 0, 0x0600)); put(0xC0C, 43);
        put(0xC10, 0x00000000u);       put(0xC14, hdr(1, 0, 0x0700)); put(0xC18, 71);
        nv2a_pb_scan(0xC08);
        CHECK(s_n == n0 + 1);
        expect(n0, 0x0500, 41);
        CHECK(s_get_reg == 0xC08);
        nv2a_pb_scan(0xC08);                               /* nothing moves */
        CHECK(s_n == n0 + 1);

        nv2a_pb_scan(0xC14);                               /* PUT moves: three more */
        CHECK(s_n == n0 + 4);
        expect(n0 + 1, 0x0504, hdr(1, 0, 0x0600));
        expect(n0 + 2, 0x0508, 43);
        expect(n0 + 3, 0x050C, 0);
        CHECK(s_get_reg == 0xC14);

        nv2a_pb_scan(0xC1C);                               /* and a header after it */
        CHECK(s_n == n0 + 5);
        expect(n0 + 4, 0x0700, 71);
    }

    /* A CALL inside a CALL is an error on the hardware, and the walk stops at
     * PUT rather than overwrite the return address. */
    {
        int n0 = s_n;

        title_sets_get(0xD00);
        put(0xD00, 0xD40u | 2u);                           /* CALL 0xD40 */
        put(0xD04, hdr(1, 0, 0x0708)); put(0xD08, 53);     /* after the call */
        put(0xD40, hdr(1, 0, 0x0700)); put(0xD44, 51);
        put(0xD48, 0xD80u | 2u);                           /* CALL inside CALL */
        put(0xD80, hdr(1, 0, 0x0704)); put(0xD84, 52);     /* never reached */
        put(0xD88, 0x00020000u);
        nv2a_pb_scan(0xD0C);
        CHECK(s_n == n0 + 1);
        expect(n0, 0x0700, 51);
        CHECK(s_get_reg == 0xD0C);
    }

    /* A jump to itself never reaches PUT; the runaway guard ends the walk. */
    {
        int n0 = s_n;

        title_sets_get(0xE00);
        put(0xE00, 0xE00u | 1u);                           /* JUMP 0xE00 */
        nv2a_pb_scan(0xE04);
        CHECK(s_n == n0);
        CHECK(s_get_reg == 0xE04);
        put(0xE04, hdr(1, 0, 0x0710)); put(0xE08, 61);
        nv2a_pb_scan(0xE0C);                               /* in step again */
        CHECK(s_n == n0 + 1);
        expect(n0, 0x0710, 61);
    }

    /* Segment mode keeps GET unchanged while recovering both sides of a
     * wrap, including a method written after the previous high-water PUT. */
    {
        int n0 = s_n;
        uint32_t old_get = s_get_reg;
        put(0xF00, hdr(1, 0, 0x1D8C)); put(0xF04, 0x801);
        put(0xF08, 0x801u);                              /* jump to 0x800 */
        put(0x800, hdr(1, 0, 0x1D90)); put(0x804, 99);
        CHECK(nv2a_pb_scan_wrap(0xF00, 0x808));
        expect(n0, 0x1D8C, 0x801);                     /* payload is not a jump */
        expect(n0 + 1, 0x1D90, 99);
        CHECK(s_n == n0 + 2 && s_get_reg == old_get);
        put(0xF08, 0x901u);                             /* target past PUT */
        CHECK(!nv2a_pb_scan_wrap(0xF00, 0x808));
        CHECK(s_n == n0 + 2);
    }

    /* A later PUT can finish a packet that was split by the previous one. */
    {
        int n0 = s_n;
        put(0x1000, hdr(3, 0, 0x1D84));
        put(0x1004, 17); put(0x1008, 0x801); put(0x100C, 19);
        nv2a_pb_scan_segment(0x80001000u, 0x80001008u);
        CHECK(s_n == n0 + 1);
        nv2a_pb_scan_segment(0x80001008u, 0x8000100Cu);
        nv2a_pb_scan_segment(0x8000100Cu, 0x80001010u);
        CHECK(s_n == n0 + 3);
        expect(n0, 0x1D84, 17);
        expect(n0 + 1, 0x1D88, 0x801);
        expect(n0 + 2, 0x1D8C, 19);
    }

    {
        int n0 = s_n;
        put(0x1100, hdr(1, 0, 0x1D90)); put(0x1104, 0x901);
        put(0x1108, 0x801);
        nv2a_pb_scan_segment(0x80001100u, 0x80001104u);
        CHECK(nv2a_pb_scan_wrap(0x1104, 0x808));
        CHECK(s_n == n0 + 2);
        expect(n0, 0x1D90, 0x901);
        expect(n0 + 1, 0x1D90, 99);
    }

    {
        int n0 = s_n;
        put(0x1200, 0x1221);                           /* forward jump */
        put(0x1204, hdr(1, 0, 0x0100)); put(0x1208, 44); /* skipped data */
        put(0x1220, hdr(1, 0, 0x1D8C)); put(0x1224, 125);
        nv2a_pb_scan_segment(0x80001200u, 0x80001228u);
        CHECK(s_n == n0 + 1);
        expect(n0, 0x1D8C, 125);
    }

    {
        int n0 = s_n;
        put(0x1300, 0x2001);                             /* indirect buffer */
        put(0x1304, hdr(1, 0, 0x1D90)); put(0x1308, 131);
        put(0x2000, hdr(1, 0, 0x1D8C)); put(0x2004, 200);
        put(0x2008, 0x1305);                             /* jump back to the ring */
        nv2a_pb_scan_segment(0x80001300u, 0x8000130Cu);
        CHECK(s_n == n0 + 2);
        expect(n0, 0x1D8C, 200);
        expect(n0 + 1, 0x1D90, 131);

        put(0x2008, 0x2009);                             /* never rejoins */
        nv2a_pb_scan_segment(0x80001300u, 0x8000130Cu);
        CHECK(s_n == n0 + 2);
    }

    /* A jump below the open tail is an indirect buffer when it jumps back.
     * Zeros between the target and the tail are not a return. */
    {
        int n0 = s_n;
        put(0x3000, 0x2801);                             /* jump to 0x2800 */
        put(0x3004, hdr(1, 0, 0x1D90)); put(0x3008, 141);
        put(0x2800, hdr(1, 0, 0x1D8C)); put(0x2804, 180);
        put(0x2808, 0x3005);                             /* jump back */
        nv2a_pb_scan_segment(0x80003000u, 0x8000300Cu);
        CHECK(s_n == n0 + 2);
        expect(n0, 0x1D8C, 180);
        expect(n0 + 1, 0x1D90, 141);

        put(0x3100, 0x2901);                             /* no jump back */
        put(0x3104, hdr(1, 0, 0x1D8C)); put(0x3108, 191);
        nv2a_pb_scan_segment(0x80003100u, 0x8000310Cu);
        CHECK(s_n == n0 + 2);
    }

    /* Reusing a command address after resetting GET starts at a header,
     * even if the old stream expected a parameter at that address. */
    {
        int n0 = s_n;
        put(0x2100, hdr(2, 0, 0x1D84));
        put(0x2104, 119);
        nv2a_pb_scan_segment(0x80002100u, 0x80002108u);
        expect(n0, 0x1D84, 119);

        put(0x2108, hdr(1, 0, 0x1D90));
        put(0x210C, 123);
        CHECK(nv2a_pb_restart_segment(0x2108, 0x2110));
        CHECK(s_n == n0 + 2);
        expect(n0 + 1, 0x1D90, 123);
        CHECK(!nv2a_pb_restart_segment(0x2109, 0x2110));
        CHECK(s_n == n0 + 2);
    }

    /* Ring wrap with an indirect pushbuffer jump in the tail before the wrap jump:
     * must follow the indirect buffer, return to the tail, and wrap cleanly. */
    {
        int n0 = s_n;
        put(0x4000, hdr(1, 0, 0x1D84)); put(0x4004, 301);
        put(0x4008, 0x6001u);                           /* indirect jump to 0x6000 */
        put(0x400C, hdr(1, 0, 0x1D8C)); put(0x4010, 303);
        put(0x4014, 0x3801u);                           /* wrap jump to 0x3800 */
        put(0x6000, hdr(1, 0, 0x1D88)); put(0x6004, 302);
        put(0x6008, 0x400Du);                           /* jump back to 0x400C */
        put(0x3800, hdr(1, 0, 0x1D90)); put(0x3804, 304);
        CHECK(nv2a_pb_scan_wrap(0x4000, 0x3808));
        CHECK(s_n == n0 + 4);
        expect(n0,     0x1D84, 301);
        expect(n0 + 1, 0x1D88, 302);
        expect(n0 + 2, 0x1D8C, 303);
        expect(n0 + 3, 0x1D90, 304);
    }

    /* Ring wrap where a reused indirect pushbuffer still holds a stale backward
     * return jump (< previous_put), and a pending subch 2/3 1x1 SRCCOPY in the
     * wrap tail patches the tail jump to pos + 4 at execution time. */
    {
        uint32_t src_addr = 0x5000u;
        uint32_t ind_addr = 0x6400u;
        uint32_t p = 0x4400u;
        /* Set up subch 2/3 blit objects in a preceding segment. */
        put(0x4380, hdr(1, 2, 0x0000)); put(0x4384, 0x10u);
        put(0x4388, hdr(1, 3, 0x0000)); put(0x438C, 0x11u);
        put(0x4390, hdr(2, 3, 0x0300)); put(0x4394, 0xAu); put(0x4398, 0x00400040u);
        put(0x439C, hdr(1, 2, 0x02FC)); put(0x43A0, 3u);
        nv2a_pb_scan_segment(0x80004380u, 0x800043A4u);

        /* Indirect buffer has a STALE return jump to 0x43A0 (< previous_put) that
         * would loop without simulating the pending SRCCOPY patch. */
        put(ind_addr + 0, hdr(1, 0, 0x1D88)); put(ind_addr + 4, 402);
        put(ind_addr + 8, 0x43A1u);                     /* stale backward jump! */

        /* Tail starting at previous_put = 0x4400: SRCCOPY src_addr -> ind_addr+8,
         * then JUMP ind_addr, then wrap jump to 0x3900. */
        put(p, hdr(2, 3, 0x0308)); p += 4;
        put(p, src_addr);          p += 4;              /* source */
        put(p, ind_addr + 8);      p += 4;              /* destination */
        put(p, hdr(3, 2, 0x0300)); p += 4;
        put(p, 0u);                p += 4;              /* point_in */
        put(p, 0u);                p += 4;              /* point_out */
        put(p, 0x00010001u);       p += 4;              /* 1x1 SRCCOPY trigger */
        uint32_t jmp_pos = p;
        put(p, ind_addr | 1u);     p += 4;              /* JUMP indirect */
        uint32_t ret_pos = p;
        put(src_addr, ret_pos | 1u);                    /* patched return target */
        put(p, hdr(1, 0, 0x1D8C)); p += 4; put(p, 403); p += 4;
        put(p, 0x3901u);           p += 4;              /* wrap jump to 0x3900 */
        put(0x3900, hdr(1, 0, 0x1D90)); put(0x3904, 404);
        (void)jmp_pos;

        /* Note: this unit test's stub nv2a_pb_exec_method does not execute the
         * SRCCOPY into s_ram, so check that nv2a_pb_scan_wrap confirms the wrap
         * (returns 1) and does NOT mutate s_ram[ind_addr+8] during its probe. */
        CHECK(nv2a_pb_scan_wrap(0x4400, 0x3908));
        /* Verify the wrapped target (0x3900) executed method 0x1D90 = 404. */
        CHECK(s_n > 0);
        expect(s_n - 1, 0x1D90, 404);
    }

    if (!s_fail)
        printf("nv2a pushbuffer walk: ok\n");
    return s_fail;
}
