/* Guest level-state probe for the native level switcher.
 *
 * The switcher reports the map name the moment the guest REQUESTS a change
 * (CGameContext::Command_ChangeMap, 0x000258B0). That is a request, not a
 * load. This module samples the guest's own level state once per frame so the
 * host can tell when the requested level is actually live, and which level the
 * engine thinks it is in.
 *
 * The guest CStr layout (Starbreeze) is:
 *   CStr     { u32 vtable; u32 pData; }
 *   CStrData { u16 flags;  char data[]; }
 * so a CStr field at X has its data pointer at X+4 and the characters at
 * pData+2.
 *
 * Enable with RECOMP_WARP_PROBE=1. Only changes are logged:
 *   [WARP-PROBE] t=<ms> tick=<n> <field>=<value>
 */
#ifndef EFBB_WARP_PROBE_H
#define EFBB_WARP_PROBE_H

#include <stddef.h>
#include <stdint.h>

#include "nv2a_metal_frame_marker.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when RECOMP_WARP_PROBE asked for the probe to run. */
int  efbb_warp_probe_enabled(void);
/* Record the guest CGameContext pointer, captured from a guest thiscall hook.
 * The pointer is stable for the life of the process. */
void efbb_warp_probe_set_context(uint32_t context_va);
uint32_t efbb_warp_probe_context(void);

/* Sample the candidate level-state words once per frame. Cheap and silent
 * when the probe is disabled. */
int efbb_trace_enabled(void);

void efbb_warp_scene_ready(void);

void efbb_frame_mark(const char *tag, uint32_t esp, uint32_t slot);
void efbb_frame_mark_dump_once(void);

void efbb_last_frame_stack(void);

void efbb_probe_pb_slot(const char *tag, uint32_t caller, uint32_t slot,
                        uint32_t old_val, uint32_t new_val);

void efbb_warp_probe_tick(uint64_t tick);

/* The frame index the guest is currently on. The switcher logs it with the
 * map request so a request and the level-state change that answers it can be
 * lined up on the same clock. */
uint64_t efbb_warp_probe_current_frame(void);

/* The engine's own level identity: the map name the guest level object
 * carries at +0x21C (CGameContext+0x128 points at that object). The engine
 * rewrites it when it accepts a map change, so it names the level the guest
 * is in rather than the level the host asked for.
 * Returns 1 when a name was read. */
int  efbb_warp_probe_read_level_name(char *out, size_t cap);

/* The engine's level-load reference count at CGameContext+0x14C.
 *
 * sub_00022660 opens a level load scope and increments the counter;
 * sub_000226B0 closes one and decrements it. The counter is therefore
 * non-zero exactly while the guest is loading a level, and zero once every
 * load scope has closed. Returns 1 when the counter was read. */
int  efbb_warp_probe_read_load_refcount(uint32_t *out);
int  efbb_warp_probe_load_in_progress(void);

/* Publish the guest's scene identity for the presenter.
 *
 * Called once per guest frame, on the guest thread, after the scene-ready
 * check. The presenter copies the record; it does not read guest memory.
 * `post_ready_frames` is left at 0 here. The presenter counts presented
 * frames and writes that count into the snapshot's stamp. */
void efbb_scene_stamp_publish(void);

/* Copy the latest published stamp. Returns 0 when nothing has been published
 * and leaves `out` zeroed. Does not read guest memory. */
int  efbb_scene_stamp_copy(EfbbSceneStampFields *out);

/* Decode a guest CStr into `out` (NUL terminated). Returns 1 when the string
 * was read, 0 when the field is empty or unreadable. */
int  efbb_warp_probe_read_cstr(uint32_t cstr_va, char *out, size_t cap);

/* Decode a guest CStrData (the payload a CStr points at). */
int  efbb_warp_probe_read_cstr_data(uint32_t data_va, char *out, size_t cap);

/* Dump every CStr embedded in a guest object window, with the field offset.
 * Starbreeze CStr values carry a fixed vtable, so the scan finds the string
 * fields an object owns without guessing at its layout. */
void efbb_warp_probe_scan_cstrs(const char *label, uint32_t base_va,
                                 uint32_t bytes);

/* Abbott call-site probe. Silent unless RECOMP_WARP_PROBE is set.
 *
 * `efbb_abbott_probe_icall` logs ebx, edx and the dword at edx+0xC for the
 * indirect call at 0x003073A3, and dumps the contiguous object at 0x8232E534.
 * `efbb_abbott_probe_esi` logs esi and the caller's [ebp+8] around the store
 * at 0x002F3B4D. `extra` is the this-pointer or the spawn return value. */
void efbb_abbott_probe_icall(uint32_t pc, uint32_t ebx_val, uint32_t edx_val,
                             uint32_t edi_val, uint32_t ebp_val);
void efbb_abbott_probe_esi(uint32_t pc, uint32_t esi_val, uint32_t ebp_plus_8,
                           uint32_t extra, const char *when);

#ifdef __cplusplus
}
#endif

#endif /* EFBB_WARP_PROBE_H */
