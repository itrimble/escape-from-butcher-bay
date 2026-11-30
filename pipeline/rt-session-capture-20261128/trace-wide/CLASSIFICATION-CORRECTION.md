# Trace-mask interpretation correction

The historical `results.json` contains `occluded_pct` values calculated as though trace mode 3 were a shadow-visibility mask. That interpretation is wrong: mode 3 writes diagnostic category codes. In both recorded masks, value 96 is one degenerate-normal pixel, value 128 is an unlit/back-facing classification for 518,399 pixels, and value 223 (ray hit) occurs zero times. The original files are retained unchanged.

`reinterpreted-classification-20261128.json` records the corrected category counts for these historical captures. They were taken using the older binary identified in that file; they do not establish current-build shadow coverage. The capture harness now stores category counts and ray-hit percentages only for applicable diagnostic modes, identifies packed-depth masks separately, and does not label diagnostic pixels as shadow occlusion.
