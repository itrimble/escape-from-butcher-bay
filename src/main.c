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
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <fcntl.h>
#include <limits.h>
#include <mach-o/dyld.h>
#endif

#include <xbox/xboxrecomp.h>
#include "video_player.h"
#include "nv2a_render_config.h"
#include "xinput_xbox.h"
#include "mkb_input.h"
#include "warp_hotkeys.h"
#include "mod_manager.h"
#include "mod_overlay.h"
#include "mod_catalog.h"
#include "recomp_mod_hooks.h"
#include "mod_plugin.h"
#include "awesome_fx_grade.h"
#include "posix_div_guard.h"

#ifdef HAVE_NV2A_METAL
#include <SDL_keycode.h>
#include "nv2a_metal.h"
#include "nv2a_glyphs.h"
#include "metal_present.h"
#endif

#ifdef HAVE_NV2A_GL
#include <SDL_keycode.h>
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
void nv2a_gl_discard_range(uint32_t address, uint64_t bytes);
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
    /* A guest div/idiv by zero is #DE on this host and SDIV 0 on arm64. The
     * guard completes it with the arm64 result so the port matches the
     * reference build; see platform/posix_div_guard.h. */
    if (sig == SIGFPE && xbox_PosixDivFault(uc))
        return;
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

#ifdef RECOMP_PROFILE_HOOKS
/* The -pg build writes gmon.out from exit(); a benchmark harness stops the
 * title with SIGTERM, so flush the profile before leaving. */
static void on_profile_term(int sig)
{
    extern void _mcleanup(void);
    (void)sig;
    _mcleanup();
    _exit(0);
}
#endif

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

#ifdef __APPLE__
/* Native .app bundle bootstrap so CFBundleExecutable is the real arm64 Mach-O
 * binary (required for macOS Game Mode / gamepolicyd bundle identification)
 * instead of a shell-script wrapper. Handles --metal-hud flags, log redirection
 * when launched from Finder/open, and locating game_files/default.xbe. */
static void macos_bundle_bootstrap(int argc, char **argv)
{
    char exe_path[PATH_MAX];
    uint32_t exe_sz = sizeof exe_path;
    int in_bundle = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--metal-hud") == 0) {
            setenv("MTL_HUD_ENABLED", "1", 0);
        } else if (strcmp(argv[i], "--metal-hud-log") == 0) {
            setenv("MTL_HUD_ENABLED", "1", 0);
            setenv("MTL_HUD_LOGGING_ENABLED", "1", 0);
        }
    }

    if (_NSGetExecutablePath(exe_path, &exe_sz) == 0 &&
        strstr(exe_path, ".app/Contents/MacOS/") != NULL)
        in_bundle = 1;

    const char *home = getenv("HOME");
    const char *data_env = getenv("BUTCHER_BAY_DATA");
    char data_dir[PATH_MAX];
    if (data_env && *data_env) {
        snprintf(data_dir, sizeof data_dir, "%s", data_env);
    } else if (home && *home) {
        snprintf(data_dir, sizeof data_dir,
                 "%s/Library/Application Support/ButcherBayRecomp", home);
    } else {
        data_dir[0] = '\0';
    }

    if (data_dir[0]) {
        char hud_marker[PATH_MAX];
        snprintf(hud_marker, sizeof hud_marker, "%s/metal-hud", data_dir);
        if (access(hud_marker, F_OK) == 0)
            setenv("MTL_HUD_ENABLED", "1", 0);
    }

    if (in_bundle && !isatty(STDOUT_FILENO) && data_dir[0]) {
        struct stat st;
        int already_redirected = (fstat(STDOUT_FILENO, &st) == 0 &&
                                  (S_ISREG(st.st_mode) || S_ISFIFO(st.st_mode)));
        if (!already_redirected) {
            char log_dir[PATH_MAX], log_path[PATH_MAX];
            mkdir(data_dir, 0755);
            snprintf(log_dir, sizeof log_dir, "%s/logs", data_dir);
            mkdir(log_dir, 0755);
            snprintf(log_path, sizeof log_path, "%s/ButcherBay-latest.log", log_dir);
            int fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) {
                dup2(fd, STDOUT_FILENO);
                dup2(fd, STDERR_FILENO);
                if (fd > STDERR_FILENO)
                    close(fd);
                setvbuf(stdout, NULL, _IONBF, 0);
                setvbuf(stderr, NULL, _IONBF, 0);
            }
        }
    }

    if (access(GAME_XBE, R_OK) != 0) {
        static const char *const roots[] = {
            "/Users/ian/projects/escape-from-butcher-bay",
            "/Volumes/nas/projects/escape-from-butcher-bay",
            "/tmp/efbb",
            NULL
        };
        for (int i = 0; roots[i]; i++) {
            char probe[PATH_MAX];
            snprintf(probe, sizeof probe, "%s/%s", roots[i], GAME_XBE);
            if (access(probe, R_OK) == 0) {
                if (chdir(roots[i]) == 0)
                    break;
            }
        }
    }
}
#endif

static int efbb_live_cmd_handler(const char *cmd)
{
    if (!cmd || !*cmd)
        return 0;
    if (strncasecmp(cmd, "warp:", 5) == 0) {
        const char *target = cmd + 5;
        while (*target == ' ' || *target == '\t')
            target++;
        return efbb_warp_to_name(target);
    }
    if (strcasecmp(cmd, "next_chapter") == 0) {
        efbb_warp_step_chapter(1);
        return 1;
    }
    if (strcasecmp(cmd, "prev_chapter") == 0) {
        efbb_warp_step_chapter(-1);
        return 1;
    }
    return 0;
}

#ifdef HAVE_NV2A_METAL
/* Live in-game graphics, level switcher, controls, and glyph hotkeys (F2..F10, F12). */
static int efbb_hotkey_handler(int sdl_keycode, int shift_held, int cmd_held)
{
    (void)cmd_held;
    Nv2aRenderConfig *cfg = nv2a_render_config_mut();
    char msg[128];

    switch (sdl_keycode) {
    case SDLK_F2:
        if (!efbb_warp_enabled())
            return 0;
        efbb_warp_toggle_menu();
        return 1;
    case SDLK_F3:
        if (!efbb_warp_enabled())
            return 0;
        if (shift_held)
            efbb_warp_step_chapter(-1);
        else
            efbb_warp_step(-1);
        return 1;
    case SDLK_F4:
        if (!efbb_warp_enabled())
            return 0;
        if (shift_held)
            efbb_warp_step_chapter(1);
        else
            efbb_warp_step(1);
        return 1;
    case SDLK_F5:
        if (shift_held) {
            cfg->enable_hdr_display = !cfg->enable_hdr_display;
            int active = metal_present_set_hdr_display(cfg->enable_hdr_display);
            if (cfg->enable_hdr_display && !active) {
                cfg->enable_hdr_display = 0;
                snprintf(msg, sizeof msg, "XDR HDR Output: Display SDR Only");
            } else {
                snprintf(msg, sizeof msg, "XDR HDR Output: %s", active ? "ON (EDR)" : "OFF (SDR)");
            }
        } else {
            cfg->enable_hybrid_rt_shadows = !cfg->enable_hybrid_rt_shadows;
            snprintf(msg, sizeof msg, "Hybrid RT Shadows: %s",
                     cfg->enable_hybrid_rt_shadows ? "ON" : "OFF");
        }
        nv2a_render_config_save(cfg);
        metal_present_show_toast(msg);
        fprintf(stderr, "  [HOTKEY] %s\n", msg);
        return 1;
    case SDLK_F6:
        cfg->enable_metalfx_spatial = !cfg->enable_metalfx_spatial;
        nv2a_render_config_save(cfg);
        snprintf(msg, sizeof msg, "MetalFX 4K Spatial Upscaling: %s",
                 cfg->enable_metalfx_spatial ? "ON" : "OFF");
        metal_present_show_toast(msg);
        fprintf(stderr, "  [HOTKEY] %s\n", msg);
        return 1;
    case SDLK_F7:
        if (shift_held) {
            if (nv2a_glyphs_resolved_style() == XBOX_GLYPH_PC) {
                cfg->mkb_sensitivity -= 0.10f;
                if (cfg->mkb_sensitivity < 0.20f) cfg->mkb_sensitivity = 0.20f;
                mkb_set_config(cfg->mkb_sensitivity, cfg->mkb_invert_y);
                snprintf(msg, sizeof msg, "Mouse Aim Sensitivity: %.2fx", cfg->mkb_sensitivity);
            } else {
                cfg->stick_sensitivity -= 0.10f;
                if (cfg->stick_sensitivity < 0.25f) cfg->stick_sensitivity = 0.25f;
                xbox_InputSetStickTuning(cfg->stick_deadzone, cfg->stick_curve, cfg->stick_sensitivity);
                snprintf(msg, sizeof msg, "Controller Stick Sensitivity: %.2fx", cfg->stick_sensitivity);
            }
            nv2a_render_config_save(cfg);
            metal_present_show_toast(msg);
            fprintf(stderr, "  [HOTKEY] %s\n", msg);
            return 1;
        }
        if (!cfg->enable_cas) {
            cfg->enable_cas = 1;
            cfg->cas_sharpness = 0.35f;
        } else if (cfg->cas_sharpness < 0.45f) {
            cfg->cas_sharpness = 0.55f;
        } else if (cfg->cas_sharpness < 0.70f) {
            cfg->cas_sharpness = 0.80f;
        } else {
            cfg->enable_cas = 0;
        }
        nv2a_render_config_save(cfg);
        if (cfg->enable_cas)
            snprintf(msg, sizeof msg, "CAS Sharpening: ON (%.2f)", cfg->cas_sharpness);
        else
            snprintf(msg, sizeof msg, "CAS Sharpening: OFF");
        metal_present_show_toast(msg);
        fprintf(stderr, "  [HOTKEY] %s\n", msg);
        return 1;
    case SDLK_F8:
        if (shift_held) {
            if (nv2a_glyphs_resolved_style() == XBOX_GLYPH_PC) {
                cfg->mkb_sensitivity += 0.10f;
                if (cfg->mkb_sensitivity > 3.00f) cfg->mkb_sensitivity = 3.00f;
                mkb_set_config(cfg->mkb_sensitivity, cfg->mkb_invert_y);
                snprintf(msg, sizeof msg, "Mouse Aim Sensitivity: %.2fx", cfg->mkb_sensitivity);
            } else {
                cfg->stick_sensitivity += 0.10f;
                if (cfg->stick_sensitivity > 2.50f) cfg->stick_sensitivity = 2.50f;
                xbox_InputSetStickTuning(cfg->stick_deadzone, cfg->stick_curve, cfg->stick_sensitivity);
                snprintf(msg, sizeof msg, "Controller Stick Sensitivity: %.2fx", cfg->stick_sensitivity);
            }
            nv2a_render_config_save(cfg);
            metal_present_show_toast(msg);
            fprintf(stderr, "  [HOTKEY] %s\n", msg);
            return 1;
        }
        cfg->enable_procedural_detail = !cfg->enable_procedural_detail;
        nv2a_render_config_save(cfg);
        snprintf(msg, sizeof msg, "Procedural Micro-Detail: %s",
                 cfg->enable_procedural_detail ? "ON" : "OFF");
        metal_present_show_toast(msg);
        fprintf(stderr, "  [HOTKEY] %s\n", msg);
        return 1;
    case SDLK_F9:
        snprintf(msg, sizeof msg, "Mouse+Keyboard Capture: %s (F9 to toggle)",
                 mkb_is_captured() ? "LOCKED" : "FREE");
        metal_present_show_toast(msg);
        return 1;
    case SDLK_F10:
        cfg->show_osd = !cfg->show_osd;
        metal_present_notify_osd_dirty();
        fprintf(stderr, "  [HOTKEY] Live Controls/Settings OSD: %s\n",
                cfg->show_osd ? "ON" : "OFF");
        return 1;
    case SDLK_F12:
        if (shift_held) {
            cfg->widescreen = !cfg->widescreen;
            snprintf(msg, sizeof msg, "Aspect Ratio: %s",
                     cfg->widescreen ? "16:9 Hor+" : "4:3 Original");
        } else {
            /* Cycle: Auto (-1) -> PlayStation (1) -> Computer PC (2) -> Xbox (0) -> Auto */
            if (cfg->glyph_style < 0)      cfg->glyph_style = XBOX_GLYPH_PS;
            else if (cfg->glyph_style == XBOX_GLYPH_PS) cfg->glyph_style = XBOX_GLYPH_PC;
            else if (cfg->glyph_style == XBOX_GLYPH_PC) cfg->glyph_style = XBOX_GLYPH_XBOX;
            else                           cfg->glyph_style = -1;

            if (cfg->glyph_style < 0)
                snprintf(msg, sizeof msg, "Button Glyphs: Auto (%s)",
                         nv2a_glyphs_style_name(nv2a_glyphs_resolved_style()));
            else
                snprintf(msg, sizeof msg, "Button Glyphs: %s",
                         nv2a_glyphs_style_name(cfg->glyph_style));
        }
        nv2a_render_config_save(cfg);
        metal_present_show_toast(msg);
        fprintf(stderr, "  [HOTKEY] %s\n", msg);
        return 1;
    default:
        return 0;
    }
}
#endif

#if defined(HAVE_NV2A_GL) && !defined(HAVE_NV2A_METAL)
/* GL-only builds have no Metal present hooks, but the level switcher keys are
 * portable, and a hotkey hook is what makes RECOMP_HOTKEY_LIVE (and its
 * "warp:<level>" commands) get polled at all. */
static int efbb_hotkey_handler(int sdl_keycode, int shift_held, int cmd_held)
{
    (void)cmd_held;
    switch (sdl_keycode) {
    case SDLK_F2:
        if (!efbb_warp_enabled())
            return 0;
        efbb_warp_toggle_menu();
        return 1;
    case SDLK_F3:
        if (!efbb_warp_enabled())
            return 0;
        if (shift_held)
            efbb_warp_step_chapter(-1);
        else
            efbb_warp_step(-1);
        return 1;
    case SDLK_F4:
        if (!efbb_warp_enabled())
            return 0;
        if (shift_held)
            efbb_warp_step_chapter(1);
        else
            efbb_warp_step(1);
        return 1;
    default:
        return 0;
    }
}
#endif

static int efbb_overlay_event(const void *sdl_event, int win_w, int win_h)
{
    if (efbb_mod_manager_handle_sdl_event(sdl_event, win_w, win_h))
        return 1;
    return efbb_warp_handle_sdl_event(sdl_event, win_w, win_h);
}

int main(int argc, char **argv)
{
    static const uint16_t title[] = {
        'E','s','c','a','p','e',' ','f','r','o','m',' ',
        'B','u','t','c','h','e','r',' ','B','a','y', 0
    };
    struct sigaction sa;

#ifdef __APPLE__
    macos_bundle_bootstrap(argc, argv);
#endif

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--level") == 0 && i + 1 < argc) {
            efbb_warp_set_start_level(argv[++i]);
        } else if (strncmp(argv[i], "--level=", 8) == 0 && argv[i][8]) {
            efbb_warp_set_start_level(argv[i] + 8);
        }
    }
    efbb_warp_init();

    /* Mod overlays. RECOMP_MODS_DIR names a folder of mods; a mods/ folder in
     * the working directory is used when it exists; RECOMP_MOD_OVERLAY keeps
     * working for a single overlay directory. */
    {
        const char *mods = getenv("RECOMP_MODS_DIR");
        const char *single = getenv("RECOMP_MOD_OVERLAY");
        int active = 0;
        struct stat st;

        /* The resolver must exist before any hook can dispatch, and the
         * manifest handler must be installed before the loader reads one. */
        recomp_mod_hooks_install();
        atexit(mod_plugin_unload_all);

        if (mods != NULL && mods[0] != '\0') {
            active = mod_catalog_load_hooks(mods, recomp_mod_hooks_manifest,
                                               recomp_mod_plugin_apply) == 0
                     && mod_catalog_count() > 0;
            if (!active)
                fprintf(stderr, "[OVERLAY] no usable mods in %s\n", mods);
        } else if (stat("mods", &st) == 0 && S_ISDIR(st.st_mode)) {
            active = mod_catalog_load_hooks("mods", recomp_mod_hooks_manifest,
                                               recomp_mod_plugin_apply) == 0
                     && mod_catalog_count() > 0;
        }
        if (!active && single != NULL && single[0] != '\0' && mod_overlay_init(single) == 0) {
            active = 1;
            fprintf(stderr, "[OVERLAY] enabled at %s\n", single);
        }
        if (g_recomp_hook_count > 0)
            recomp_hook_dump();
        if (active) {
#if !defined(_WIN32)
            extern int (*g_xbox_asset_path_hook)(const char *, unsigned, unsigned,
                                                 unsigned, char *, unsigned);
            g_xbox_asset_path_hook = mod_overlay_asset_path;
#endif
        }
    }

#ifdef HAVE_NV2A_METAL
    if (argc == 3 && strcmp(argv[1], "--dump-glyphs") == 0)
        return nv2a_glyphs_dump_pngs(argv[2]);
#endif

    if (argc == 2 && strcmp(argv[1], "--probe-gpu") == 0) {
        const Nv2aRenderConfig *cfg = nv2a_render_config_get();
#ifdef HAVE_NV2A_METAL
        if (cfg->use_metal)
            return nv2a_metal_probe();
#endif
#ifdef HAVE_NV2A_GL
        return nv2a_gl_probe();
#else
        fprintf(stderr, "[NV2A] this build has no GPU backend\n");
        return 1;
#endif
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    /* A guest divide by zero traps #DE here and returns 0 on arm64; on_fault
     * completes it with the arm64 result instead of letting it kill us. */
    sigaction(SIGFPE, &sa, NULL);
#ifdef RECOMP_PROFILE_HOOKS
    {
        struct sigaction pa;
        memset(&pa, 0, sizeof pa);
        pa.sa_handler = on_profile_term;
        sigaction(SIGTERM, &pa, NULL);
        sigaction(SIGINT, &pa, NULL);
    }
#endif

    setenv("RECOMP_FB_WINDOW", "1", 0);
#if defined(__APPLE__) && defined(HAVE_NV2A_METAL)
    /* Guest frames are already VBlank-paced at exact 60.00 Hz, and macOS
     * WindowServer composites CAMetalLayer tear-free. Disabling Metal's
     * redundant displaySync barrier avoids double-VSync phase stalls (cutting
     * publish->commit latency from ~6-50 ms to ~0.11 ms while locking 60.00 fps).
     * Set RECOMP_PRESENT_VSYNC=1 to force displaySyncEnabled=YES. */
    {
        const Nv2aRenderConfig *vcfg = nv2a_render_config_get();
        setenv("RECOMP_PRESENT_VSYNC",
               (vcfg->use_metal && vcfg->direct_metal_present) ? "0" : "1", 0);
    }
#else
    setenv("RECOMP_PRESENT_VSYNC", "1", 0);
#endif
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
#if defined(HAVE_NV2A_METAL) || defined(HAVE_NV2A_GL)
    const Nv2aRenderConfig *rcfg = nv2a_render_config_get();
    xbox_InputSetStickTuning(rcfg->stick_deadzone, rcfg->stick_curve, rcfg->stick_sensitivity);
    mkb_set_config(rcfg->mkb_sensitivity, rcfg->mkb_invert_y);
    if (rcfg->widescreen)
        setenv("RECOMP_WIDESCREEN", "1", 0);
    else
        setenv("RECOMP_WIDESCREEN", "0", 1);
    /* The resident depth-stencil path is built from the fixed-depth programs.
     * Without RECOMP_NV2A_FIXED_DEPTH the GL initialiser returns before
     * programs 3/4 exist, resident_on() stays false and every GPU VSH draw is
     * rejected as gl-reject.  Seed it on every platform, not only macOS;
     * overwrite=0 keeps an explicit user value authoritative. */
    setenv("RECOMP_NV2A_FIXED_DEPTH", "1", 0);
    setenv("RECOMP_NV2A_GPU_STENCIL", "1", 0);
#ifdef __APPLE__
    {
        const char *hud = getenv("EFBB_METAL_HUD");
        if (hud && hud[0] != '0')
            setenv("MTL_HUD_ENABLED", "1", 0);
    }
    setenv("RECOMP_AUDIO_BUF_SAMPLES", "1024", 0);
    setenv("RECOMP_AUDIO_BUF_COUNT", "6", 0);
    setenv("RECOMP_NV2A_DEFER_COLOR", "1", 0);
    setenv("RECOMP_NV2A_DEFER_VISIBILITY", "1", 0);
#endif
    int metal_registered = 0;
#ifdef HAVE_NV2A_METAL
    if (rcfg->use_metal) {
        nv2a_backend_register_flat_draw(nv2a_metal_draw_flat);
        {
            const char *vsh_env = getenv("RECOMP_NV2A_GPU_VSH");
            if (!vsh_env || vsh_env[0] != '0')
                nv2a_backend_register_vsh_draw(nv2a_metal_draw_vsh);
        }
        nv2a_backend_register_write_hook(nv2a_metal_guest_write);
        nv2a_backend_register_accel_clear(nv2a_metal_clear);
        nv2a_backend_register_visibility_read(nv2a_metal_read_visibility);
        if (!getenv("RECOMP_NV2A_SYNC_VISIBILITY"))
            nv2a_backend_register_visibility_report(nv2a_metal_submit_visibility_report,
                                                    nv2a_metal_poll_visibility);
        nv2a_backend_register_surface_sync(nv2a_metal_sync_surfaces);
        nv2a_backend_register_discard_hook(nv2a_metal_discard_range);
        if (rcfg->direct_metal_present) {
            XboxMetalPresentHook hook = {
                .attach_layer = metal_present_attach_layer,
                .resize       = metal_present_resize,
                .detach       = metal_present_detach,
                .tick         = metal_present_tick,
                .get_stats    = metal_present_get_stats,
            };
            xbox_HostWindowRegisterMetalHook(&hook);
        }
        metal_registered = 1;
        fprintf(stderr, "[NV2A METAL] native Metal backend enabled (RECOMP_NV2A_BACKEND=gl for OpenGL fallback)\n");
    }
#endif
    xbox_HostWindowRegisterHotkeyHook(efbb_hotkey_handler);
    xbox_HostWindowRegisterOverlayEventHook(efbb_overlay_event);
    xbox_HostWindowRegisterPresentOverlayHook(efbb_mod_manager_present);
    xbox_HostWindowRegisterPresentGradeHook(efbb_awesome_fx_grade);
    xbox_HostWindowRegisterLiveCmdHook(efbb_live_cmd_handler);
#ifdef HAVE_NV2A_GL
    if (!metal_registered) {
        /* Linux has no Metal path: GL is the renderer, not an opt-in. Keep
         * RECOMP_NV2A_GL=0 as the escape hatch for diagnostics. */
        setenv("RECOMP_NV2A_GL", "1", 0);
        const char *renderer = getenv("RECOMP_NV2A_GL");
        if (!renderer || strcmp(renderer, "0") != 0) {
#if !defined(__APPLE__)
            /* The GL renderer defers colour and visibility by default on
             * desktop GL. The hooks it needs are registered from these
             * variables below, so seed them before the registration: with no
             * sync hook a deferred frame never reaches the guest framebuffer
             * and the window shows whatever RAM already held. */
            setenv("RECOMP_NV2A_DEFER_COLOR", "1", 0);
            setenv("RECOMP_NV2A_DEFER_VISIBILITY", "1", 0);
#endif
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
            if (getenv("RECOMP_NV2A_DEFER_COLOR")) {
                nv2a_backend_register_surface_sync(nv2a_gl_sync_surfaces);
                nv2a_backend_register_discard_hook(nv2a_gl_discard_range);
            }
            fprintf(stderr, "[NV2A GL] enabled for eligible batches\n");
        }
    }
#endif
#endif
    xbox_FramebufferWindowSetTitle(title, 23);
    return xbox_HostWindowMain(boot_and_run);
}
