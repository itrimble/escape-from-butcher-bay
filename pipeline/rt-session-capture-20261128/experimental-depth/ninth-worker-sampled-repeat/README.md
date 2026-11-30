# Ninth worker stall: sample and heap inspection

2026-11-28. A diagnostic build temporarily changed `XBOX_MAX_THREAD_STACKS` from 8 to 9. RT was disabled; the probe used a disposable overlay and copied saves. Infirmary became active, then fresh FPS stayed at zero. This repeated the earlier ninth-worker observation.

`sample.txt` shows the main guest thread predominantly sleeping through `sub_001EDB60` -> `sub_0041E84F` -> `KeDelayExecutionThread`, rather than spinning in `sub_004218E0` as in the earlier Final Battle stall. `heap.lldb.txt` walks the large-heap sentinel through six aligned nodes back to the sentinel; the displayed forward and backward links are consistent at this observation point. This does not validate all heap structures, find the missing condition or prove a separate root cause.

The initial sampled attempt is saved in `../ninth-worker-sampled/`; its LLDB import failed because the script filename contained hyphens, but the process sample was captured. This repeat corrected the import.

Afterward the cap was restored to 8 and the executable rebuilt. SHA-256 again matches the original control: `28e7b6f0073d4610f48a074a9af0ccdb3c5921d5a645e04da3c4dfde7150b9ba`. The recorded diagnostic binary used the one-line nine-stack change; `probe.py` is evidence of the run, and assumes that diagnostic build.
