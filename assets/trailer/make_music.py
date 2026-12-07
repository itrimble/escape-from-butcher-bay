#!/usr/bin/env python3
"""Generate the trailer's original 24 s ambient bed.

No sampled or licensed music: the drone, pulse and noise are synthesised here,
so the track can ship with the project. Run from this directory, then encode:
    python3 make_music.py && ffmpeg -y -i music.wav -b:a 192k music.mp3 && rm music.wav
"""
import math
import wave

import numpy as np

SR = 48000
SECONDS = 24.0
n = int(SR * SECONDS)
t = np.arange(n) / SR

left = np.zeros(n)
right = np.zeros(n)

# D minor drone, slowly breathing.
for freq, amp, detune in ((73.42, 0.16, 0.15), (110.00, 0.09, -0.12),
                          (146.83, 0.05, 0.08), (174.61, 0.035, -0.05)):
    lfo = 0.72 + 0.28 * np.sin(2 * math.pi * 0.055 * t + freq)
    left += amp * lfo * np.sin(2 * math.pi * (freq + detune) * t)
    right += amp * lfo * np.sin(2 * math.pi * (freq - detune) * t)

# A slow pulse every three seconds, like a distant door.
for start in np.arange(1.5, SECONDS, 3.0):
    length = int(0.55 * SR)
    k = np.arange(length) / SR
    env = np.exp(-k * 9.0) * (1 - np.exp(-k * 220.0))
    tone = np.sin(2 * math.pi * 46.0 * k) + 0.4 * np.sin(2 * math.pi * 92.0 * k)
    i = int(start * SR)
    end = min(n, i + length)
    left[i:end] += 0.10 * env[: end - i] * tone[: end - i]
    right[i:end] += 0.10 * env[: end - i] * tone[: end - i]

# Low-passed noise for air, different on each side.
rng = np.random.default_rng(7)
for channel in (left, right):
    noise = rng.normal(0.0, 0.03, n)
    smooth = np.empty(n)
    acc = 0.0
    for i in range(n):
        acc += 0.0025 * (noise[i] - acc)
        smooth[i] = acc
    channel += smooth * 3.0

# Edges.
fade_in = int(1.2 * SR)
fade_out = int(2.5 * SR)
left[:fade_in] *= np.linspace(0.0, 1.0, fade_in)
right[:fade_in] *= np.linspace(0.0, 1.0, fade_in)
left[-fade_out:] *= np.linspace(1.0, 0.0, fade_out)
right[-fade_out:] *= np.linspace(1.0, 0.0, fade_out)

# Normalise to -3 dBFS peak.
peak = max(np.max(np.abs(left)), np.max(np.abs(right)))
scale = 0.7079 / peak if peak else 1.0
stereo = np.stack([left * scale, right * scale], axis=1)
pcm = (np.clip(stereo, -1.0, 1.0) * 32767).astype("<i2")

with wave.open("music.wav", "wb") as handle:
    handle.setnchannels(2)
    handle.setsampwidth(2)
    handle.setframerate(SR)
    handle.writeframes(pcm.tobytes())
print(f"wrote music.wav: {SECONDS:.0f}s, {SR} Hz stereo")
