# Experimental ray-tracing depth investigation — 2026-11-28

All experiments ran on the local Apple M4 Max. Source patches and hashes are in the associated session directories. Raw frames have hard links under `../raw-frames/`; their originals were retained in the temporary sessions. JSON files identify session paths, binaries, maps, and frames.

The baseline captured constant near-far depth in Corporate Office and Final Battle. Disabling blended two-triangle W-depth writes as a diagnostic restored varied depth. A separate diagnostic copied depth before such a draw while preserving game depth behavior; this also restored varied depth in both levels. Neither experiment is enabled by default. Including small meshes increased sampled Final Battle camera-view shadow-ray hits, but comparisons were separate runs and are not a controlled performance or visual-quality assessment.

With depth copying and small meshes, camera rays matched reconstructed depth within 5% or five units for 508141/518400 Corporate Office samples and 515093/518400 Final Battle samples. The A/B panels still show small edge changes, not verified correct shadows. Courtyard movement was acknowledged, but both A/B images contain major geometry artifacts and performance dropped during capture. No complete ray-tracing fix or campaign-wide validation is claimed.

Experimental settings: `RECOMP_RT_DIAG_PRESERVE_DEPTH=1`, optionally `RECOMP_RT_DIAG_SMALL_MESHES=1`; trace classification uses `RECOMP_RT_TRACE_DIAG=1`, raw depth uses `2`, camera depth alignment uses `5`. The skip experiment uses `RECOMP_RT_DIAG_SKIP_BLEND_QUAD_DEPTH=1` and changes depth behavior. Do not treat classification masks as shadow images.

## Courtyard shape correction, 2026-11-28

The foreground feature previously described as a triangular floor artifact is not established as a defect. A closer crop shows yellow edge markings, textured side walls, and regularly spaced crosspieces consistent with an intentional recessed structure. Stencil-disabled and stencil-enabled images from separate runs both show it. The external walkthrough reference examined so far does not provide a matched Xbox view of this exact feature, so its intended appearance is unverified. Other geometry and shadow artifacts remain possible; do not use this shape alone as a renderer regression.
