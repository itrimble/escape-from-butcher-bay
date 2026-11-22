/* Escape from Butcher Bay. POSIX host for the recompiled Xbox XBE.
 * The window is the toolkit's framebuffer window. Window mode lives in
 * settings.ini and is applied there. */
#define _GNU_SOURCE

#include <execinfo.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <xbox/xboxrecomp.h>
#include "video_player.h"

#ifdef HAVE_NV2A_GL
#include "nv2a_backend.h"
int nv2a_gl_draw_flat(const Nv2aSurface *surface, const Nv2aAccelVertex *vertices,
                     uint32_t count, const Nv2aAccelTexture *textures, unsigned texture_count,
                     const Nv2aRenderState *state,
                     float *depth, uint32_t depth_stride, uint32_t *passed_pixels);
int nv2a_gl_draw_vsh(const Nv2aSurface *surface, const Nv2aGpuVshBatch *batch,
                     const Nv2aAccelTexture *textures, unsigned texture_count,
                     const Nv2aRenderState *state,
                     float *depth, uint32_t depth_stride, uint32_t *passed_pixels);
uint32_t nv2a_gl_read_visibility(int discard);
int nv2a_gl_submit_visibility_report(uint32_t guest_va, uint64_t stamp, uint32_t cpu_count);
void nv2a_gl_poll_visibility(int wait_all);
void nv2a_gl_sync_surfaces(uint32_t address, uint64_t bytes, unsigned attachments);
int nv2a_gl_probe(void);
void nv2a_gl_guest_write(uint32_t address, uint64_t bytes);
unsigned nv2a_gl_clear(const Nv2aSurface *surface, unsigned flags, uint32_t argb,
                       float depth, unsigned stencil, unsigned left, unsigned bottom,
                       unsigned right, unsigned top, float *zbuf, uint8_t *stencil_buf);
#endif

#define GAME_ENTRY 0x0041FB8A
#define GAME_XBE   "game_files/default.xbe"
#define GAME_DIR   "game_files"

extern RECOMP_TLS uint32_t g_esp;
extern void xbe_entry_point(void);
extern int recomp_dispatch_init(void);
/* D3D's kick record ends with a semaphore release whose payload is the
 * pushbuffer index. The reserve loop spins until the word at [device+0x30]
 * catches that index. The device stores the word in a 0x60-byte contiguous
 * block; this boot's block is 0x8003F000, and nothing else writes it. */
extern void nv2a_pb_set_semaphore_target(uint32_t guest_va);
extern void nv2a_pb_set_present_callback(uint32_t address, uint32_t slots);

/* The trap and the model are useless apart. RECOMP_AC97_READY unmaps the
 * APU registers inside xbox_MemoryLayoutInit; nothing else assigns
 * g_apu_state, so the first DirectSound access is a SIGSEGV the fault
 * handler declines. Declared here so this file does not need src/apu on
 * its include path. */
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;
extern void xbox_OhciInit(void);

static void on_fault(int sig, siginfo_t *si, void *uc)
{
    uintptr_t addr = si != NULL && si->si_addr != NULL ? (uintptr_t)si->si_addr : 0;
    if (xbox_PosixMmioFault(uc, addr))
        return;
    fprintf(stderr, "[FAULT] sig %d addr 0x%lx\n", sig, (unsigned long)addr);
    {
        /* Where the host faulted, for a crash with no core. */
        void *frames[48];
        int n = backtrace(frames, 48);
        backtrace_symbols_fd(frames, n, 2);
    }
    fflush(stderr);
    signal(sig, SIG_DFL);
}

static int boot_and_run(void)
{
    void *xbe = NULL;
    size_t n = 0;
    FILE *f;

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    printf("=== Escape from Butcher Bay ===\n");

    f = fopen(GAME_XBE, "rb");
    if (!f) {
        fprintf(stderr, "Cannot open %s\n", GAME_XBE);
        return 1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 1;
    }
    n = (size_t)ftell(f);
    rewind(f);
    xbe = malloc(n);
    if (!xbe || fread(xbe, 1, n, f) != n) {
        fprintf(stderr, "Short read of %s\n", GAME_XBE);
        free(xbe);
        fclose(f);
        return 1;
    }
    fclose(f);
    printf("XBE loaded: %zu bytes\n", n);

    if (!xbox_MemoryLayoutInit(xbe, n)) {
        fprintf(stderr, "Xbox memory layout failed\n");
        free(xbe);
        return 1;
    }
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n",
                g_apu_state ? "up" : "FAILED to initialise");
    }
    xbox_kernel_init();
    xbox_path_init(GAME_DIR, NULL);
    xbox_kernel_bridge_init();
    xbox_OhciInit();
    g_esp = XBOX_STACK_TOP;
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable\n");
    xbox_WatchdogStart();

    nv2a_pb_set_semaphore_target(0x8003F000u);
    /* The title packs its present callback and a 16-slot table index into
     * the two clear-value methods. Ordinary clear values remain data. */
    nv2a_pb_set_present_callback(0x00241C00u, 16);
    printf("Entry point: 0x%08X\n", GAME_ENTRY);
    fflush(stdout);
    xbe_entry_point();

    printf("Game returned.\n");
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    free(xbe);
    return 0;
}

int main(int argc, char **argv)
{
    static const uint16_t title[] = {
        'E','s','c','a','p','e',' ','f','r','o','m',' ',
        'B','u','t','c','h','e','r',' ','B','a','y', 0
    };
    struct sigaction sa;

    if (argc == 2 && strcmp(argv[1], "--probe-gpu") == 0) {
#ifdef HAVE_NV2A_GL
        return nv2a_gl_probe();
#else
        fprintf(stderr, "[NV2A GL] this build has no GLES backend\n");
        return 1;
#endif
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);

    setenv("RECOMP_FB_WINDOW", "1", 0);
    setenv("RECOMP_PRESENT_VSYNC", "1", 0);
    /* Linux places the guest span wherever it likes. Without a held 4 GB
     * window the physical allocation at guest 0x80000000 lands on a library
     * and the first contiguous memset faults. */
    setenv("RECOMP_EXT_VMA", "1", 0);
    /* DirectSound polls the AC'97 codec, then touches the APU registers.
     * The ready bit and the register trap are this switch. The model that
     * services the trap is started in boot_and_run. Without both, the
     * title throws CCException out of sound init, or SIGSEGVs on the
     * first register (guest 0xFE801100) because the fault is declined. */
    setenv("RECOMP_AC97_READY", "1", 0);
    /* The pushbuffer executor and the paced vblank. The title's present is a
     * guest callback planted in method 0x1D8C, and the picture is the buffer
     * PCRTC_START names. Both stay dark without these. setenv(..., 0) so a
     * caller can still override. */
    setenv("RECOMP_PB_EXEC", "1", 0);
    setenv("RECOMP_STRIP_ALT_WINDING", "1", 0);
    setenv("RECOMP_TITLE_KEVENTS", "1", 0);
    setenv("RECOMP_VBLANK", "paced", 0);
    setenv("RECOMP_USB", "1", 0);
    /* Four workers were faster than two or six on the six-core host. */
    if (sysconf(_SC_NPROCESSORS_ONLN) == 6)
        setenv("RECOMP_RASTER_THREADS", "4", 0);
#ifdef HAVE_NV2A_GL
    /* The measured resident path. Overwrite 0 so a caller can still turn
     * any of them off. macOS has no EGL default, so a desktop launch has
     * to ask for the GPU path itself. */
#ifdef __APPLE__
    /* Apple's Metal HUD, the same overlay the Game Porting Toolkit shows.
     * The framebuffer window's SDL renderer creates a Metal device, so
     * MTL_HUD_ENABLED alone brings the overlay up; this switch means a Finder
     * launch can ask for it without a shell. An explicit MTL_HUD_ENABLED in
     * the environment always wins, so `MTL_HUD_ENABLED=1` keeps working. */
    {
        const char *hud = getenv("EFBB_METAL_HUD");
        if (hud && hud[0] != '0')
            setenv("MTL_HUD_ENABLED", "1", 0);
    }
    setenv("RECOMP_NV2A_GL", "1", 0);
    /* The video path leaves the guest CPU busy enough that a 43 ms audio
     * queue (512 x 4) runs dry: 377 underruns and audible static on the intro
     * in a windowed run. 1024 x 4 is 85 ms queued and measured 10 underruns
     * on the same scene. Overridable with RECOMP_AUDIO_BUF_SAMPLES. */
    setenv("RECOMP_AUDIO_BUF_SAMPLES", "1024", 0);
    setenv("RECOMP_NV2A_DEFER_COLOR", "1", 0);
    setenv("RECOMP_NV2A_DEFER_VISIBILITY", "1", 0);
    setenv("RECOMP_NV2A_FIXED_DEPTH", "1", 0);
    setenv("RECOMP_NV2A_GPU_STENCIL", "1", 0);
#endif
    const char *renderer = getenv("RECOMP_NV2A_GL");
    if (renderer && strcmp(renderer, "1") == 0) {
        nv2a_backend_register_flat_draw(nv2a_gl_draw_flat);
        {
            const char *vsh_env = getenv("RECOMP_NV2A_GPU_VSH");
            if (!vsh_env || vsh_env[0] != '0')
                nv2a_backend_register_vsh_draw(nv2a_gl_draw_vsh);
        }
        nv2a_backend_register_write_hook(nv2a_gl_guest_write);
        if (getenv("RECOMP_NV2A_DEFER_COLOR"))
            nv2a_backend_register_accel_clear(nv2a_gl_clear);
        if (getenv("RECOMP_NV2A_DEFER_VISIBILITY")) {
            nv2a_backend_register_visibility_read(nv2a_gl_read_visibility);
#ifdef __APPLE__
            if (!getenv("RECOMP_NV2A_SYNC_VISIBILITY"))
                nv2a_backend_register_visibility_report(nv2a_gl_submit_visibility_report,
                                                        nv2a_gl_poll_visibility);
#endif
        }
        if (getenv("RECOMP_NV2A_DEFER_COLOR"))
            nv2a_backend_register_surface_sync(nv2a_gl_sync_surfaces);
        fprintf(stderr, "[NV2A GL] enabled for eligible batches\n");
    }
#endif
    xbox_FramebufferWindowSetTitle(title, 23);
    return xbox_HostWindowMain(boot_and_run);
}
