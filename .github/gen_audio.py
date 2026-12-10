#!/usr/bin/env python3
# BrewShop - generates meta/banner.wav, the jingle that plays on the Home
# Menu when the BrewShop banner is highlighted (packed into banner.bnr by
# bannertool).
#
# 3DS banner audio format: 16-bit signed PCM, mono, 32728 Hz.
#
# Sound design: a short, modern "store open" chime - a rising C-major bell
# arpeggio (sparkle -> answer), a warm low pad bloom and a gentle sub. Fully
# synthesized here, no assets required. Roughly 2.8 s with a clean fade.
#
# Copyright (c) 2026 MikePinku (pinkythegawd)
# SPDX-License-Identifier: MIT

import struct
import wave

import numpy as np

SR = 32728            # fixed by the 3DS banner format
DUR = 1.8
N = int(SR * DUR)
t_all = np.arange(N, dtype=np.float64) / SR

mix = np.zeros(N, dtype=np.float64)


def add_bell(freq, t0, amp, tau):
    """Inharmonic bell voice with a fast attack and exponential decay."""
    start = int(t0 * SR)
    dur = min(DUR - t0, tau * 5.0)
    n = int(dur * SR)
    if n <= 0:
        return
    t = np.arange(n, dtype=np.float64) / SR
    env = np.exp(-t / tau)
    attack = np.minimum(t / 0.008, 1.0)  # 8 ms soft attack, no click
    voice = np.zeros(n)
    for ratio, pamp, ptau in ((1.0, 1.0, tau),
                              (2.004, 0.34, tau * 0.55),
                              (2.995, 0.16, tau * 0.40),
                              (4.196, 0.07, tau * 0.28)):
        voice += pamp * np.exp(-t / ptau) * np.sin(2 * np.pi * freq * ratio * t)
    voice *= env * attack * amp
    mix[start:start + n] += voice


def add_pad(freq, amp, attack, release_start):
    """Soft detuned sine pad with slow attack and smooth release."""
    f1, f2 = freq * (1 - 0.0012), freq * (1 + 0.0012)  # gentle chorus
    ph1 = np.random.default_rng(7).uniform(0, 2 * np.pi)
    ph2 = np.random.default_rng(11).uniform(0, 2 * np.pi)
    v = (np.sin(2 * np.pi * f1 * t_all + ph1)
         + np.sin(2 * np.pi * f2 * t_all + ph2)) * 0.5
    env = np.ones(N)
    a = int(attack * SR)
    env[:a] = np.linspace(0.0, 1.0, a) ** 2
    r = int(release_start * SR)
    env[r:] = np.linspace(1.0, 0.0, N - r) ** 1.5
    mix[:] += v * env * amp


def add_sparkle(t0, amp):
    """Tiny band-limited shimmer: fast-decaying differentiated noise."""
    start = int(t0 * SR)
    n = int(0.09 * SR)
    rng = np.random.default_rng(3)
    noise = rng.standard_normal(n)
    noise = np.diff(noise, prepend=0.0)  # crude high-pass
    noise /= np.abs(noise).max() + 1e-9
    env = np.exp(-np.arange(n) / (0.02 * SR))
    mix[start:start + n] += noise * env * amp


# ---- arrangement (compact: banner payload should stay <= 0x40000 bytes) -----

# Rising bell arpeggio (sparkle)
add_bell(1046.5, 0.00, 0.24, 0.40)   # C6
add_bell(1318.5, 0.10, 0.24, 0.40)   # E6
add_bell(1568.0, 0.20, 0.26, 0.45)   # G6
add_sparkle(0.20, 0.05)
# Main chime
add_bell(2093.0, 0.33, 0.42, 0.70)   # C7
add_sparkle(0.33, 0.07)
# Answer shimmer
add_bell(1568.0, 0.62, 0.13, 0.50)   # G6
add_bell(2093.0, 0.70, 0.10, 0.55)   # C7 echo

# Warm pad chord (C3 G3 C4 E4) blooming under the chime
add_pad(130.81, 0.115, 0.30, 1.55)   # C3
add_pad(196.00, 0.080, 0.32, 1.55)   # G3
add_pad(261.63, 0.105, 0.30, 1.55)   # C4
add_pad(329.63, 0.075, 0.35, 1.50)   # E4
# Sub foundation
add_pad(65.41, 0.060, 0.25, 1.45)    # C2

# ---- stereo + master ---------------------------------------------------------

# gentle soft-clip for warmth, then normalize
mix = np.tanh(mix * 1.4)
peak = np.abs(mix).max()
mix = mix / peak * 0.82

# fade in/out
fi = int(0.006 * SR)
mix[:fi] *= np.linspace(0.0, 1.0, fi)
fo = int(0.25 * SR)
mix[-fo:] *= np.linspace(1.0, 0.0, fo) ** 1.2

# The 3DS banner BCWAV MUST be stereo (2 channels) - a mono payload makes the
# Home Menu banner loader fail (see 3dbrew CBMD). Build a narrow stereo image
# from the mono master: right channel delayed ~0.4 ms and slightly softer.
shift = 13  # ~0.4 ms at 32728 Hz
left = mix
right = np.zeros(N)
right[shift:] = mix[:-shift] * 0.96
stereo = np.empty(N * 2, dtype=np.int16)
stereo[0::2] = (left * 32767).astype(np.int16)
stereo[1::2] = (right * 32767).astype(np.int16)

with wave.open("meta/banner.wav", "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(stereo.tobytes())

print("meta/banner.wav written (%d samples, %.2fs, %d Hz, stereo)"
      % (N, DUR, SR))
