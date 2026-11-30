# Ninth worker diagnostic, 2026-11-28

A temporary diagnostic change made the maximum worker stack count selectable using `RECOMP_THREAD_STACK_LIMIT` (range 1–32, default 8). The probe set it to 9 and disabled RT. The extra worker spawned, the Infirmary active-map marker appeared, and fresh FPS fell to zero within the next seconds, remaining zero for the final five reported samples. This was one run; no process sample was captured. It does not establish a heap corruption cause.

The earlier eight-stack RT-off control reached Infirmary, Diner, Hangar and Cryo with fresh frames near 60 FPS before stalling at Final Battle. Runs were separate, with timing differences possible.

The temporary diagnostic code was removed after the experiment and the default binary rebuilt. Its SHA-256 matches the earlier control (`28e7b6f0073d4610f48a074a9af0ccdb3c5921d5a645e04da3c4dfde7150b9ba`). The diagnostic binary hash is in `binary.sha256`. The saved `probe.py` is evidence of the experiment and requires that temporary diagnostic change; it is not runnable against the restored default binary to reproduce the nine-stack condition.

The LLDB-based attempts stopped on an expected guest memory fault before the experiment and yielded no result. Their temporary logs are retained at `efbb-ninth-worker-2dzawbro` and `efbb-ninth-worker-d9t1k20l` under the macOS temporary directory.
