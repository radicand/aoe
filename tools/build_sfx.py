#!/usr/bin/env python3
"""
Craft and master the complete native SFX, 18 building selection vignettes,
combat/siege/naval/fauna foley, collapses, ambient terrain beds, and event stings
for Dawn of Antiquity.

All assets combine verified CC0 1.0 real-world acoustic recordings with studio
acoustic instrument layers from antiquity_gm.sf3 via numpy/scipy DSP.
Every strike-frame cue has < 4 ms onset latency so audio locks tightly to
gameplay animation contact frames.
"""

import os
import subprocess
import numpy as np
import soundfile as sf
from scipy import signal

ROOT = "/Users/nickpappas/Downloads/aoe-src"
SCRATCH = "/Users/nickpappas/.gemini/antigravity/brain/12ad6c8e-6c89-47ee-801a-10f2cf58337a/scratch"
STEMS = os.path.join(SCRATCH, "cc0_stems")
SF3 = os.path.join(ROOT, "assets/music/antiquity_gm.sf3")
SF3_BIN = os.path.join(SCRATCH, "render_sf3_snippet")
OUT_SFX = os.path.join(ROOT, "assets/sfx")
SR = 44100

os.makedirs(OUT_SFX, exist_ok=True)


def load_stem(name: str, mono: bool = True) -> np.ndarray:
    path = os.path.join(STEMS, name)
    data, sr = sf.read(path, dtype="float32", always_2d=True)
    if mono:
        x = np.mean(data, axis=1)
    else:
        x = data if data.shape[1] == 2 else np.column_stack([data[:, 0], data[:, 0]])
    if sr != SR:
        g = np.gcd(sr, SR)
        x = signal.resample_poly(x, SR // g, sr // g, axis=0).astype(np.float32)
    return x


def render_sf3(total_sec: float, notes: list[str], mono: bool = False) -> np.ndarray:
    tmp = os.path.join(SCRATCH, "_tmp_sf3.wav")
    subprocess.run([SF3_BIN, SF3, tmp, f"{total_sec:.3f}", *notes], check=True)
    data, sr = sf.read(tmp, dtype="float32", always_2d=True)
    if sr != SR:
        g = np.gcd(sr, SR)
        data = signal.resample_poly(data, SR // g, sr // g, axis=0).astype(np.float32)
    return np.mean(data, axis=1) if mono else data


def trim_onset(x: np.ndarray, thresh_db: float = -38.0) -> np.ndarray:
    peak = float(np.max(np.abs(x)))
    if peak < 1e-6:
        return x
    mag = np.abs(x) if x.ndim == 1 else np.max(np.abs(x), axis=1)
    thresh = peak * (10.0 ** (thresh_db / 20.0))
    idx = int(np.argmax(mag >= thresh))
    start = max(0, idx - int(0.0015 * SR))
    return x[start:]


def slice_peak_window(x: np.ndarray, win_sec: float) -> np.ndarray:
    n = int(round(win_sec * SR))
    if len(x) <= n:
        return x.copy()
    mag = np.abs(x) if x.ndim == 1 else np.max(np.abs(x), axis=1)
    # Find densest energetic region
    kernel = np.ones(min(len(mag), int(0.08 * SR)), dtype=np.float32)
    env = np.convolve(mag, kernel, mode="same")
    center = int(np.argmax(env))
    i0 = max(0, min(len(x) - n, center - n // 4))
    return x[i0 : i0 + n].copy()


def pitch_shift(x: np.ndarray, semitones: float) -> np.ndarray:
    if abs(semitones) < 0.01:
        return x
    ratio = 2.0 ** (-semitones / 12.0)
    up = 1000
    down = max(1, int(round(1000 / ratio)))
    g = np.gcd(up, down)
    return signal.resample_poly(x, up // g, down // g, axis=0).astype(np.float32)


def pitch_glide(x: np.ndarray, semi_start: float, semi_end: float) -> np.ndarray:
    n = len(x)
    if n < 16:
        return x
    semis = np.linspace(semi_start, semi_end, n, dtype=np.float64)
    rates = 2.0 ** (semis / 12.0)
    pos = np.cumsum(rates)
    pos = pos - pos[0]
    valid = pos < (n - 1)
    pos = pos[valid]
    idx = np.arange(n, dtype=np.float64)
    if x.ndim == 1:
        return np.interp(pos, idx, x).astype(np.float32)
    return np.column_stack([
        np.interp(pos, idx, x[:, 0]),
        np.interp(pos, idx, x[:, 1]),
    ]).astype(np.float32)


def biquad_filter(x: np.ndarray, kind: str, freq, order: int = 2) -> np.ndarray:
    nyq = SR * 0.5
    norm = [f / nyq for f in freq] if isinstance(freq, (list, tuple)) else (freq / nyq)
    sos = signal.butter(order, norm, btype=kind, output="sos")
    return signal.sosfilt(sos, x, axis=0).astype(np.float32)


def env_fade(x: np.ndarray, max_sec: float, fade_in_ms: float = 1.2, fade_out_ms: float = 45.0) -> np.ndarray:
    max_n = int(round(max_sec * SR))
    x = x[:max_n].copy() if len(x) > max_n else x.copy()
    if len(x) < 8:
        return x
    fi = min(len(x) // 4, max(1, int(round(fade_in_ms * 0.001 * SR))))
    fo = min(len(x) // 2, max(1, int(round(fade_out_ms * 0.001 * SR))))
    w_in = np.linspace(0.0, 1.0, fi, dtype=np.float32)
    w_out = (np.linspace(1.0, 0.0, fo, dtype=np.float32) ** 1.6)
    if x.ndim == 2:
        w_in = w_in[:, None]
        w_out = w_out[:, None]
    x[:fi] *= w_in
    x[-fo:] *= w_out
    return x


def mix_layers(total_sec: float, layers: list[tuple[float, np.ndarray, float]], stereo: bool = False) -> np.ndarray:
    n = int(round(total_sec * SR))
    out = np.zeros((n, 2) if stereo else (n,), dtype=np.float32)
    for offset_sec, clip, gain in layers:
        i0 = max(0, int(round(offset_sec * SR)))
        if i0 >= n or len(clip) == 0:
            continue
        c = clip
        if stereo and c.ndim == 1:
            c = np.column_stack([c, c])
        elif not stereo and c.ndim == 2:
            c = np.mean(c, axis=1)
        take = min(len(c), n - i0)
        out[i0 : i0 + take] += c[:take] * gain
    return out


def pan_mono(x: np.ndarray, pan: float) -> np.ndarray:
    c = np.mean(x, axis=1) if x.ndim == 2 else x
    angle = (np.clip(pan, -1.0, 1.0) + 1.0) * (np.pi * 0.25)
    return np.column_stack([c * np.cos(angle), c * np.sin(angle)]).astype(np.float32)


def add_room_slap(x: np.ndarray, wet: float = 0.14) -> np.ndarray:
    out = x.copy()
    for delay_ms, g in [(17.0, 0.45), (31.0, 0.30), (53.0, 0.18)]:
        d = int(round(delay_ms * 0.001 * SR))
        if d < len(x):
            refl = biquad_filter(x[:-d], "lowpass", 3400.0)
            out[d:] += refl * (wet * g)
    return out


def save_mastered(rel_name: str, x: np.ndarray, target_peak_db: float = -1.8, fade_out_ms: float = 40.0, sat: float = 1.16):
    x = biquad_filter(x, "highpass", 32.0)
    peak = float(np.max(np.abs(x)))
    if peak > 1e-6:
        x = x / peak
    if sat > 1.01:
        x = np.tanh(x * sat) / np.tanh(sat)
    fo = min(len(x) // 3, max(1, int(round(fade_out_ms * 0.001 * SR))))
    w_out = np.linspace(1.0, 0.0, fo, dtype=np.float32)
    if x.ndim == 2:
        w_out = w_out[:, None]
    x[-fo:] *= w_out
    target = 10.0 ** (target_peak_db / 20.0)
    p2 = float(np.max(np.abs(x)))
    if p2 > 1e-6:
        x = x * (target / p2)
    dst = os.path.join(OUT_SFX, rel_name)
    sf.write(dst, x, SR, subtype="PCM_16")
    print(f"Wrote {rel_name:26s} ({len(x)/SR:4.2f}s, peak={target_peak_db:4.1f} dBFS)")


# ==============================================================================
# 1. GATHERING & CONSTRUCTION FOLEY (Zero-latency < 4 ms strike-frame contact!)
# ==============================================================================

# Woodcutting (3 crisp axe-on-timber blows)
chop_base = trim_onset(load_stem("chop.ogg"))
for idx, (wh_name, hit_name, crk_name, st_chop, st_body) in enumerate([
    ("impactWood_heavy_000.ogg", "wood_hit_01.ogg", "wood_cracking_01.ogg", 0.0, -1.0),
    ("impactWood_heavy_001.ogg", "wood_hit_02.ogg", "wood_cracking_02.ogg", 1.2, 0.5),
    ("impactWood_heavy_002.ogg", "wood_hit_03.ogg", "wood_cracking_03.ogg", -1.4, -2.0),
], start=1):
    c1 = env_fade(pitch_shift(chop_base, st_chop), 0.23, 0.8, 50.0)
    body = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(wh_name)), st_body), "lowpass", 1800.0), 0.21, 0.8, 55.0)
    bark = env_fade(pitch_shift(trim_onset(load_stem(hit_name)), st_chop * 0.5), 0.24, 0.8, 65.0)
    crk = env_fade(biquad_filter(trim_onset(load_stem(crk_name)), "highpass", 520.0), 0.18, 2.0, 80.0)
    swish = env_fade(trim_onset(load_stem(f"Swish_{idx}.wav")), 0.055, 1.0, 18.0)
    mix = mix_layers(0.31, [
        (0.000, swish, 0.20),
        (0.002, c1, 0.88),
        (0.003, body, 0.95),
        (0.006, bark, 0.55),
        (0.022, crk, 0.30),
    ])
    save_mastered(f"chop_{idx}.wav", add_room_slap(mix, 0.13), -1.8, 42.0)

# Mining (3 crisp pickaxe-on-ore/stone strikes)
anvil_hi = biquad_filter(trim_onset(load_stem("Anvil_Hit1_v1_Sum.wav")), "highpass", 1650.0)
for idx, (m_name, st_name, semi) in enumerate([
    ("impactMining_000.ogg", "item_stone_01.ogg", 0.0),
    ("impactMining_001.ogg", "item_stone_02.ogg", 1.5),
    ("impactMining_002.ogg", "stones_01.ogg", -1.6),
], start=1):
    pick = env_fade(pitch_shift(trim_onset(load_stem(m_name)), semi), 0.26, 0.8, 60.0)
    ring = env_fade(pitch_shift(anvil_hi, 4.0 + semi), 0.20, 0.8, 85.0)
    pebbles = env_fade(pitch_shift(trim_onset(load_stem(st_name)), semi * 0.7), 0.30, 3.0, 85.0)
    mix = mix_layers(0.35, [
        (0.000, pick, 0.95),
        (0.002, ring, 0.22),
        (0.030, pebbles, 0.42),
    ])
    save_mastered(f"mine_{idx}.wav", add_room_slap(mix, 0.15), -2.2, 48.0)

# Construction Hammering (3 carpenter mallet/plank/saw variations)
for idx, (wh, pl, hm, semi) in enumerate([
    ("wood_hammer_01.ogg", "impactPlank_medium_000.ogg", "hammer_01.ogg", 0.0),
    ("wood_hammer_02.ogg", "impactPlank_medium_001.ogg", "hammer_02.ogg", 1.4),
    ("wood_hammer_01.ogg", "wood_hit_02.ogg",            "hammer_02.ogg", -1.5),
], start=1):
    a = env_fade(pitch_shift(trim_onset(load_stem(wh)), semi), 0.23, 0.8, 50.0)
    b = env_fade(pitch_shift(trim_onset(load_stem(pl)), semi - 1.0), 0.21, 0.8, 50.0)
    c = env_fade(pitch_shift(trim_onset(load_stem(hm)), semi), 0.19, 0.8, 50.0)
    mix = mix_layers(0.28, [(0.000, a, 0.82), (0.002, b, 0.65), (0.004, c, 0.44)])
    save_mastered(f"build_{idx}.wav", add_room_slap(mix, 0.12), -2.6, 38.0)

# Foraging Berries / Carcass Gathering (2 organic bush/basket rustles)
for idx, (lf_name, gr_name, cl_name, semi) in enumerate([
    ("leaf_rustle_1.ogg", "footstep_grass_000.ogg", "cloth1.ogg", 0.0),
    ("leaf_rustle_2.ogg", "footstep_grass_001.ogg", "cloth2.ogg", 1.5),
], start=1):
    lf = env_fade(pitch_shift(trim_onset(load_stem(lf_name)), semi), 0.28, 1.5, 65.0)
    gr = env_fade(pitch_shift(trim_onset(load_stem(gr_name)), semi - 1.0), 0.22, 1.5, 55.0)
    cl = env_fade(biquad_filter(trim_onset(load_stem(cl_name)), "lowpass", 3200.0), 0.24, 1.5, 60.0)
    mix = mix_layers(0.32, [(0.000, gr, 0.72), (0.004, lf, 0.85), (0.015, cl, 0.45)])
    save_mastered(f"forage_{idx}.wav", add_room_slap(mix, 0.08), -4.0, 45.0)

# Farming Tilling & Sickle Harvest (2 warm grain/hoe sweeps)
for idx, (gr_name, lf_name, wd_name, semi) in enumerate([
    ("footstep_grass_002.ogg", "leaf_rustle_1.ogg", "foley_wood_slide.wav", -1.0),
    ("footstep_grass_001.ogg", "leaf_rustle_2.ogg", "foley_fabric_slide.wav", 0.8),
], start=1):
    hoe = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(gr_name)), semi - 2.0), "lowpass", 2400.0), 0.26, 1.5, 60.0)
    stalks = env_fade(pitch_shift(trim_onset(load_stem(lf_name)), semi - 1.5), 0.30, 2.0, 75.0)
    sweep = env_fade(biquad_filter(trim_onset(load_stem(wd_name)), "bandpass", [300.0, 3400.0]), 0.26, 2.0, 65.0)
    mix = mix_layers(0.35, [(0.000, hoe, 0.80), (0.006, sweep, 0.50), (0.012, stalks, 0.75)])
    save_mastered(f"farm_{idx}.wav", add_room_slap(mix, 0.08), -4.2, 50.0)

# Fishing Net & Spear Splash (2 gentle water plunges)
for idx, (sp_name, semi) in enumerate([
    ("splash_01.ogg", 0.5),
    ("splash_02.ogg", -1.0),
], start=1):
    sp = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(sp_name), 0.14), semi), "lowpass", 4800.0), 0.42, 1.5, 110.0)
    bub = env_fade(pitch_shift(trim_onset(load_stem("bubble_01.ogg")), semi + 1.0), 0.32, 3.0, 90.0)
    rope = env_fade(trim_onset(load_stem("rope_whoosh.wav")), 0.14, 1.5, 35.0)
    mix = mix_layers(0.45, [(0.000, sp, 0.90), (0.002, rope, 0.35), (0.055, bub, 0.35)])
    save_mastered(f"fish_{idx}.wav", mix, -3.5, 90.0)

# Hunter Javelin Throw (2 crisp spear-throw releases)
for idx, (sw_name, semi) in enumerate([
    ("Classic_Swish_1.wav", 1.8),
    ("Classic_Swish_3.wav", 0.4),
], start=1):
    thong = env_fade(pitch_shift(trim_onset(load_stem("clothBelt.ogg")), 2.0 + semi), 0.10, 1.0, 30.0)
    shaft = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("wood_hit_01.ogg")), 3.0 + semi), "highpass", 450.0), 0.09, 1.0, 30.0)
    air = env_fade(pitch_shift(trim_onset(load_stem(sw_name)), semi + 2.0), 0.24, 1.2, 65.0)
    mix = mix_layers(0.30, [(0.000, thong, 0.55), (0.001, shaft, 0.40), (0.004, air, 0.92)])
    save_mastered(f"hunt_{idx}.wav", add_room_slap(mix, 0.10), -2.4, 45.0)


# ==============================================================================
# 2. COMBAT, SIEGE, NAVAL, & FAUNA FOLEY (Zero-latency strike-frame contact!)
# ==============================================================================

# Sword & Shield Melee Clashes (4 bronze/iron clashes)
sword_ring = trim_onset(load_stem("sword.wav"))
for idx, (bl_name, sw_name, sh_name, semi) in enumerate([
    ("blade_01.ogg",   "Classic_Swish_1.wav", "impactPlate_medium_000.ogg", 0.0),
    ("blade_02.ogg",   "Slash.wav",           "impactMetal_heavy_000.ogg",  1.8),
    ("blade_03.ogg",   "Classic_Swish_2.wav", "impactPlate_medium_001.ogg", -1.5),
    ("drawKnife2.ogg", "Classic_Swish_3.wav", "impactMetal_heavy_001.ogg",  0.8),
], start=1):
    whoosh = env_fade(trim_onset(load_stem(sw_name)), 0.09, 1.0, 24.0)
    blade = env_fade(pitch_shift(trim_onset(load_stem(bl_name)), semi), 0.34, 0.8, 85.0)
    ring = env_fade(biquad_filter(pitch_shift(sword_ring, semi + 1.0), "highpass", 900.0), 0.40, 1.0, 150.0)
    shield = env_fade(pitch_shift(trim_onset(load_stem(sh_name)), semi - 1.0), 0.24, 0.8, 60.0)
    mix = mix_layers(0.44, [
        (0.000, whoosh, 0.38),
        (0.002, blade, 0.92),
        (0.003, shield, 0.74),
        (0.006, ring, 0.48),
    ])
    save_mastered(f"sword_{idx}.wav", add_room_slap(mix, 0.14), -1.8, 65.0)

# Club / Unarmed Melee (2 hardwood club impacts)
for idx, (th_name, wh_name, semi) in enumerate([
    ("Thunk_1.wav", "impactWood_heavy_001.ogg", 0.0),
    ("Thunk_2.wav", "impactWood_heavy_002.ogg", -1.5),
], start=1):
    sw = env_fade(trim_onset(load_stem(f"Swish_{idx}.wav")), 0.08, 1.0, 22.0)
    th = env_fade(pitch_shift(trim_onset(load_stem(th_name)), semi), 0.21, 0.8, 48.0)
    wd = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(wh_name)), semi - 2.0), "lowpass", 1450.0), 0.19, 0.8, 50.0)
    mix = mix_layers(0.29, [(0.000, sw, 0.36), (0.002, th, 0.92), (0.003, wd, 0.76)])
    save_mastered(f"club_{idx}.wav", add_room_slap(mix, 0.10), -2.0, 42.0)

# Bow & Arrow Release (3 taut bowstring twangs + feathered flight)
bow_pluck_sf3 = trim_onset(render_sf3(0.32, ["0.0,0.16,0,0,45,50,0.92"], mono=True))
pluck_cc0 = trim_onset(load_stem("cc_pluck.wav"))
for idx, (sw_name, semi) in enumerate([
    ("Classic_Swish_1.wav", 3.0),
    ("Classic_Swish_2.wav", 4.5),
    ("Classic_Swish_3.wav", 2.0),
], start=1):
    twang1 = env_fade(biquad_filter(pitch_shift(pluck_cc0, semi - 5.0), "lowpass", 2800.0), 0.15, 0.8, 60.0)
    twang2 = env_fade(biquad_filter(pitch_shift(bow_pluck_sf3, semi * 0.6), "lowpass", 2400.0), 0.17, 0.8, 70.0)
    arrow_air = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(sw_name)), semi + 4.0), "highpass", 750.0), 0.22, 1.5, 60.0)
    leather = env_fade(trim_onset(load_stem("clothBelt.ogg")), 0.08, 1.0, 25.0)
    mix = mix_layers(0.33, [
        (0.000, leather, 0.26),
        (0.001, twang1, 0.68),
        (0.003, twang2, 0.56),
        (0.012, arrow_air, 0.88),
    ])
    save_mastered(f"bow_{idx}.wav", add_room_slap(mix, 0.12), -2.0, 48.0)

# Cavalry Melee Strike (2 heavy mounted saber/lance impacts + harness + hoof)
for idx, (bl_name, sh_name, ch_name, semi) in enumerate([
    ("Slash.wav",    "impactMetal_heavy_000.ogg", "chain_01.ogg", -1.2),
    ("blade_02.ogg", "impactPlate_medium_001.ogg", "chain_02.ogg", 0.8),
], start=1):
    slash = env_fade(pitch_shift(trim_onset(load_stem(bl_name)), semi), 0.34, 0.8, 80.0)
    impact = env_fade(pitch_shift(trim_onset(load_stem(sh_name)), semi - 1.5), 0.28, 0.8, 70.0)
    hoof = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impactWood_medium_000.ogg")), -5.0 + semi), "lowpass", 900.0), 0.16, 0.8, 45.0)
    harness = env_fade(biquad_filter(trim_onset(load_stem(ch_name)), "highpass", 1400.0), 0.22, 1.5, 65.0)
    mix = mix_layers(0.42, [
        (0.000, slash, 0.85),
        (0.002, impact, 0.88),
        (0.005, hoof, 0.65),
        (0.018, harness, 0.32),
    ])
    save_mastered(f"cav_atk_{idx}.wav", add_room_slap(mix, 0.14), -1.8, 60.0)

# War Elephant Tusk Slam
ele_slam = env_fade(trim_onset(load_stem("impact_deep_hard.wav")), 0.50, 0.8, 140.0)
ele_wood = env_fade(pitch_shift(trim_onset(load_stem("wood_breaking_01.ogg")), -3.0), 0.45, 1.0, 120.0)
ele_roar = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("creature_roar_01.ogg")), -3.5), "lowpass", 1900.0), 0.58, 4.0, 160.0)
ele_brass = env_fade(pitch_glide(trim_onset(render_sf3(0.55, ["0.0,0.42,0,0,57,46,0.92"], mono=True)), 1.5, -2.5), 0.48, 4.0, 140.0)
ele_atk_mix = mix_layers(0.62, [
    (0.000, ele_slam, 0.95),
    (0.004, ele_wood, 0.72),
    (0.015, ele_roar, 0.62),
    (0.020, biquad_filter(ele_brass, "lowpass", 1600.0), 0.38),
])
save_mastered("ele_atk_1.wav", add_room_slap(ele_atk_mix, 0.18), -1.5, 95.0)

# Catapult / Stone Thrower Torsion Launch (2 heavy wooden arm snaps + boulder whoosh)
for idx, (cr_name, rt_name, semi) in enumerate([
    ("creak1.ogg", "ratchet_heavy.wav", 0.0),
    ("creak2.ogg", "ratchet_muted_1.wav", -1.4),
], start=1):
    arm_hit = env_fade(pitch_shift(trim_onset(load_stem("impactWood_heavy_000.ogg")), -3.5 + semi), 0.34, 0.8, 80.0)
    beam_snap = env_fade(pitch_shift(trim_onset(load_stem("wood_cracking_01.ogg")), -2.0 + semi), 0.32, 0.8, 80.0)
    ratchet = env_fade(pitch_shift(slice_peak_window(load_stem(rt_name), 0.24), -2.0 + semi), 0.22, 1.0, 55.0)
    creak = env_fade(pitch_shift(trim_onset(load_stem(cr_name)), -1.5 + semi), 0.38, 2.0, 100.0)
    hurl = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("rope_whoosh.wav")), -5.0 + semi), "lowpass", 2200.0), 0.48, 2.0, 130.0)
    mix = mix_layers(0.66, [
        (0.000, arm_hit, 0.95),
        (0.002, beam_snap, 0.78),
        (0.004, ratchet, 0.55),
        (0.015, hurl, 0.88),
        (0.030, creak, 0.48),
    ])
    save_mastered(f"catapult_atk_{idx}.wav", add_room_slap(mix, 0.18), -1.6, 110.0)

# Ballista / Helepolis Giant Torsion Bolt Fire (2 heavy steel-bow & bolt snaps)
for idx, (rt_name, sw_name, semi) in enumerate([
    ("ratchet_muted_2.wav", "Classic_Swish_2.wav", 0.0),
    ("ratchet_heavy.wav",   "Slash.wav",           1.2),
], start=1):
    latch = env_fade(pitch_shift(trim_onset(load_stem("metalLatch.ogg")), -2.0 + semi), 0.16, 0.8, 40.0)
    cord = env_fade(pitch_shift(bow_pluck_sf3, -7.0 + semi), 0.28, 0.8, 80.0)
    wood_thud = env_fade(pitch_shift(trim_onset(load_stem("impactWood_heavy_002.ogg")), -1.5 + semi), 0.24, 0.8, 60.0)
    bolt = env_fade(pitch_shift(trim_onset(load_stem(sw_name)), 1.0 + semi), 0.34, 1.0, 85.0)
    ratch = env_fade(slice_peak_window(load_stem(rt_name), 0.18), 0.16, 1.0, 45.0)
    mix = mix_layers(0.50, [
        (0.000, latch, 0.75),
        (0.001, wood_thud, 0.82),
        (0.002, cord, 0.85),
        (0.008, bolt, 0.92),
        (0.020, ratch, 0.38),
    ])
    save_mastered(f"ballista_atk_{idx}.wav", add_room_slap(mix, 0.15), -1.8, 80.0)

# Catapult Boulder Landing Impact (2 thunderous stone/earth crashes synced to boulder touchdown!)
for idx, (rk_brk, rk_fall, semi) in enumerate([
    ("rock_breaking_01.ogg", "rock_falling_01.ogg", 0.0),
    ("rock_breaking_02.ogg", "rock_falling_02.ogg", -1.5),
], start=1):
    boom = env_fade(pitch_shift(trim_onset(load_stem("impact_deep_hard.wav")), -2.0 + semi), 0.62, 0.8, 180.0)
    shatter = env_fade(pitch_shift(trim_onset(load_stem(rk_brk)), semi), 0.68, 0.8, 180.0)
    debris = env_fade(pitch_shift(trim_onset(load_stem(rk_fall)), semi), 0.78, 3.0, 220.0)
    ember = env_fade(slice_peak_window(load_stem("fire_loop.ogg"), 0.55), 0.52, 8.0, 180.0)
    mix = mix_layers(0.84, [
        (0.000, boom, 0.95),
        (0.003, shatter, 0.90),
        (0.045, debris, 0.68),
        (0.030, ember, 0.25),
    ])
    save_mastered(f"boulder_hit_{idx}.wav", add_room_slap(mix, 0.22), -1.4, 150.0)

# Naval Warship Volley (2 bow/ballista volleys over hull timber & spray)
for idx, semi in enumerate([0.0, 1.4], start=1):
    bow_v1 = env_fade(pitch_shift(bow_pluck_sf3, -1.0 + semi), 0.20, 0.8, 60.0)
    bow_v2 = env_fade(pitch_shift(pluck_cc0, -3.0 + semi), 0.18, 0.8, 55.0)
    air_v = env_fade(pitch_shift(trim_onset(load_stem(f"Classic_Swish_{idx}.wav")), 3.0 + semi), 0.28, 1.2, 70.0)
    hull = env_fade(biquad_filter(trim_onset(load_stem("impactPlank_medium_000.ogg")), "lowpass", 1500.0), 0.22, 1.0, 60.0)
    spray = env_fade(biquad_filter(trim_onset(load_stem(f"splash_0{idx}.ogg")), "lowpass", 3800.0), 0.34, 4.0, 110.0)
    mix = mix_layers(0.46, [
        (0.000, hull, 0.52),
        (0.001, bow_v1, 0.72),
        (0.018, bow_v2, 0.65),
        (0.008, air_v, 0.88),
        (0.035, spray, 0.28),
    ])
    save_mastered(f"ship_atk_{idx}.wav", add_room_slap(mix, 0.14), -2.0, 75.0)

# Lion Attack (2 ferocious feline snarls + claw swipe)
for idx, (gr_name, semi) in enumerate([
    ("beast_growl_1.wav", 0.5),
    ("beast_growl_2.wav", -1.0),
], start=1):
    growl = env_fade(biquad_filter(pitch_shift(slice_peak_window(trim_onset(load_stem(gr_name)), 0.54), semi), "bandpass", [110.0, 4200.0]), 0.52, 2.0, 130.0)
    claw = env_fade(pitch_shift(trim_onset(load_stem("Slash.wav")), 2.0 + semi), 0.20, 0.8, 50.0)
    thud = env_fade(trim_onset(load_stem(f"Thunk_{idx}.wav")), 0.18, 0.8, 45.0)
    mix = mix_layers(0.56, [(0.000, claw, 0.65), (0.002, thud, 0.60), (0.004, growl, 0.92)])
    save_mastered(f"lion_atk_{idx}.wav", add_room_slap(mix, 0.12), -2.0, 90.0)

# Alligator Bite (2 wet jaw snaps + guttural reptilian hiss)
for idx, (gt_name, semi) in enumerate([
    ("creature_grunt_01.ogg", -2.5),
    ("creature_grunt_02.ogg", -3.8),
], start=1):
    jaw = env_fade(pitch_shift(trim_onset(load_stem("impactWood_heavy_001.ogg")), 2.5 + semi * 0.3), 0.18, 0.8, 40.0)
    splash = env_fade(trim_onset(load_stem(f"splash_0{idx}.ogg")), 0.36, 1.0, 95.0)
    hiss = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(gt_name)), semi), "lowpass", 3200.0), 0.44, 2.0, 110.0)
    mix = mix_layers(0.50, [(0.000, jaw, 0.88), (0.003, splash, 0.68), (0.008, hiss, 0.82)])
    save_mastered(f"gator_atk_{idx}.wav", mix, -2.2, 85.0)


# ==============================================================================
# 3. NON-VOCAL UNIT SELECT / MOVE / DEATH & BUILDING COLLAPSES
# ==============================================================================

# Cavalry Select & Move (bridle chain + rhythmic hoof canter on turf)
hoof_a = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impactWood_medium_000.ogg")), -3.0), "lowpass", 1300.0), 0.14, 0.8, 40.0)
hoof_b = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impactWood_medium_001.ogg")), -1.5), "lowpass", 1400.0), 0.14, 0.8, 40.0)
turf_a = env_fade(trim_onset(load_stem("footstep_grass_000.ogg")), 0.16, 1.0, 45.0)
bridle = env_fade(biquad_filter(trim_onset(load_stem("chain_01.ogg")), "highpass", 1600.0), 0.34, 1.5, 95.0)
leather_s = env_fade(trim_onset(load_stem("clothBelt.ogg")), 0.28, 1.5, 75.0)
snort = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("beast_voice_1.wav")), 1.5), "bandpass", [180.0, 2800.0]), 0.36, 3.0, 100.0)

cav_sel = mix_layers(0.56, [
    (0.000, leather_s, 0.72),
    (0.008, bridle, 0.55),
    (0.020, hoof_a, 0.70),
    (0.025, snort, 0.48),
    (0.160, hoof_b, 0.58),
])
save_mastered("cavalry_select.wav", add_room_slap(cav_sel, 0.10), -2.6, 80.0)

cav_mov = mix_layers(0.64, [
    (0.000, leather_s, 0.55),
    (0.005, hoof_a, 0.82), (0.008, turf_a, 0.55),
    (0.095, hoof_b, 0.72),
    (0.210, hoof_a, 0.86), (0.215, turf_a, 0.55),
    (0.320, hoof_b, 0.68),
    (0.430, pitch_shift(hoof_a, -1.0), 0.52),
    (0.015, bridle, 0.42),
])
save_mastered("cavalry_move.wav", add_room_slap(cav_mov, 0.12), -2.6, 95.0)

# War Elephant Select & Move (deep organic beast bellow/rumble + heavy earth footfalls)
ele_step = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impact_heavy_firm.wav")), -4.0), "lowpass", 650.0), 0.32, 1.5, 90.0)
ele_sub_breath = env_fade(pitch_glide(trim_onset(render_sf3(0.70, [
    "0.0,0.52,0,0,58,39,0.85",
], mono=True)), 0.5, -2.0), 0.60, 8.0, 180.0)
ele_growl_low = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("roar_01.ogg")), -3.5), "lowpass", 1750.0), 0.64, 4.0, 170.0)
ele_voice_mid = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("creature_roar_02.ogg")), -2.5), "bandpass", [160.0, 2100.0]), 0.56, 4.0, 150.0)
ele_sel = mix_layers(0.74, [
    (0.000, ele_step, 0.88),
    (0.012, ele_growl_low, 0.82),
    (0.020, ele_voice_mid, 0.60),
    (0.025, biquad_filter(ele_sub_breath, "lowpass", 700.0), 0.24),
    (0.030, bridle, 0.28),
])
save_mastered("elephant_select.wav", add_room_slap(ele_sel, 0.16), -2.2, 120.0)

ele_mov = mix_layers(0.78, [
    (0.000, ele_step, 0.92),
    (0.020, pitch_shift(ele_growl_low, -1.5), 0.65),
    (0.360, pitch_shift(ele_step, -1.2), 0.82),
    (0.035, leather_s, 0.45),
])
save_mastered("elephant_move.wav", add_room_slap(ele_mov, 0.16), -2.4, 120.0)

# Siege Select & Move (heavy timber carriage creak + iron winch ratchet)
sg_creak1 = env_fade(pitch_shift(trim_onset(load_stem("creak1.ogg")), -2.0), 0.48, 1.5, 110.0)
sg_creak2 = env_fade(pitch_shift(trim_onset(load_stem("creak3.ogg")), -1.5), 0.52, 1.5, 120.0)
sg_ratch = env_fade(slice_peak_window(load_stem("ratchet_muted_1.wav"), 0.36), 0.34, 1.5, 80.0)
sg_thud = env_fade(pitch_shift(trim_onset(load_stem("impactWood_heavy_001.ogg")), -3.0), 0.26, 1.0, 65.0)
save_mastered("siege_select.wav", add_room_slap(mix_layers(0.56, [
    (0.000, sg_thud, 0.78), (0.010, sg_ratch, 0.68), (0.035, sg_creak1, 0.75),
]), 0.12), -2.5, 90.0)
save_mastered("siege_move.wav", add_room_slap(mix_layers(0.66, [
    (0.000, sg_creak2, 0.82), (0.020, bridle, 0.40), (0.140, sg_ratch, 0.55), (0.260, sg_thud, 0.62),
]), 0.12), -2.6, 100.0)

# Naval Ship Select & Move (hull timber creak + ship bell / rhythmic oar water sweep)
sh_water = env_fade(slice_peak_window(load_stem("loop_water_01.ogg"), 0.72), 0.70, 8.0, 180.0)
sh_splash = env_fade(biquad_filter(trim_onset(load_stem("splash_01.ogg")), "lowpass", 3600.0), 0.45, 2.0, 120.0)
sh_creak = env_fade(pitch_shift(trim_onset(load_stem("creak2.ogg")), -1.0), 0.52, 2.0, 120.0)
sh_bell = env_fade(pitch_shift(trim_onset(load_stem("bell_02.ogg")), 2.0), 0.50, 1.5, 160.0)
save_mastered("ship_select.wav", mix_layers(0.72, [
    (0.000, sh_creak, 0.75), (0.008, sh_bell, 0.48), (0.020, sh_water, 0.62),
]), -2.6, 130.0)
save_mastered("ship_move.wav", mix_layers(0.74, [
    (0.000, trim_onset(load_stem("rope_whoosh.wav"))[:int(0.2*SR)], 0.45),
    (0.008, sh_splash, 0.82),
    (0.025, sh_creak, 0.62),
    (0.040, sh_water, 0.55),
]), -2.6, 130.0)

# Building Collapses (3 thunderous timber-and-masonry collapses)
for idx, (rk_b, rk_f, wd_b, semi) in enumerate([
    ("rock_breaking_01.ogg", "rock_falling_01.ogg", "wood_breaking_01.ogg", 0.0),
    ("rock_breaking_02.ogg", "rock_falling_02.ogg", "wood_breaking_02.ogg", -1.4),
    ("rock_breaking_03.ogg", "rock_falling_03.ogg", "bfh1_breaking_01.ogg", 0.9),
], start=1):
    low_boom = env_fade(pitch_shift(trim_onset(load_stem("impact_deep_hard.wav", mono=False)), -3.0 + semi), 0.95, 1.0, 280.0)
    wood_cr = env_fade(pitch_shift(trim_onset(load_stem(wd_b, mono=False)), semi), 1.05, 1.0, 280.0)
    stone_cr = env_fade(pitch_shift(trim_onset(load_stem(rk_b, mono=False)), semi - 0.5), 1.15, 1.5, 320.0)
    rubble = env_fade(pitch_shift(trim_onset(load_stem(rk_f, mono=False)), semi), 1.35, 6.0, 380.0)
    wood_crk = env_fade(pitch_shift(trim_onset(load_stem(f"wood_cracking_0{idx}.ogg", mono=False)), -2.0), 0.95, 3.0, 250.0)
    mix = mix_layers(1.42, [
        (0.000, low_boom, 0.90),
        (0.004, wood_cr, 0.88),
        (0.025, stone_cr, 0.85),
        (0.110, wood_crk, 0.65),
        (0.160, rubble, 0.75),
    ], stereo=True)
    save_mastered(f"bld_collapse_{idx}.wav", mix, -1.4, 280.0)

# Non-human unit deaths (Siege, Ship, Cavalry, Elephant, Wild Animals)
save_mastered("siege_die.wav", add_room_slap(mix_layers(0.96, [
    (0.000, env_fade(pitch_shift(trim_onset(load_stem("wood_breaking_01.ogg")), -1.0), 0.75, 0.8, 180.0), 0.95),
    (0.010, env_fade(pitch_shift(trim_onset(load_stem("bfh1_breaking_02.ogg")), -2.0), 0.80, 1.0, 200.0), 0.80),
    (0.035, env_fade(trim_onset(load_stem("chain_02.ogg")), 0.65, 2.0, 180.0), 0.58),
    (0.120, env_fade(trim_onset(load_stem("wood_cracking_02.ogg")), 0.78, 3.0, 220.0), 0.65),
]), 0.16), -1.8, 180.0)

save_mastered("ship_die.wav", mix_layers(1.28, [
    (0.000, env_fade(pitch_shift(trim_onset(load_stem("wood_breaking_02.ogg", mono=False)), -2.0), 0.85, 1.0, 220.0), 0.90),
    (0.035, env_fade(pitch_shift(trim_onset(load_stem("dive_splash_1.ogg", mono=False)), -2.0), 0.95, 2.0, 260.0), 0.85),
    (0.180, env_fade(trim_onset(load_stem("bubble_01.ogg", mono=False)), 1.05, 8.0, 320.0), 0.72),
], stereo=True), -1.8, 260.0)

save_mastered("cavalry_die.wav", add_room_slap(mix_layers(0.82, [
    (0.000, env_fade(pitch_shift(trim_onset(load_stem("beast_voice_2.wav")), -1.5), 0.55, 2.0, 150.0), 0.78),
    (0.035, env_fade(pitch_shift(trim_onset(load_stem("impact_heavy_firm.wav")), -2.0), 0.45, 1.0, 120.0), 0.85),
    (0.055, bridle, 0.52),
    (0.080, env_fade(trim_onset(load_stem("impactPlate_medium_000.ogg")), 0.35, 1.5, 90.0), 0.50),
]), 0.14), -2.0, 140.0)

save_mastered("elephant_die.wav", add_room_slap(mix_layers(1.12, [
    (0.000, env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("roar_02.ogg")), -5.0), "lowpass", 1600.0), 0.78, 3.0, 220.0), 0.88),
    (0.020, env_fade(pitch_glide(trim_onset(render_sf3(0.75, ["0.0,0.58,0,0,58,43,0.92"], mono=True)), 1.0, -4.0), 0.68, 4.0, 200.0), 0.42),
    (0.240, env_fade(pitch_shift(trim_onset(load_stem("impact_deep_hard.wav")), -3.5), 0.80, 1.5, 240.0), 0.95),
]), 0.18), -1.6, 200.0)

for idx, (ht_name, semi) in enumerate([
    ("creature_hurt_01.ogg", -1.5),
    ("creature_hurt_02.ogg", -3.0),
], start=1):
    cry = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(ht_name)), semi), "lowpass", 3000.0), 0.48, 2.0, 130.0)
    fall = env_fade(pitch_shift(trim_onset(load_stem("footstep_grass_002.ogg")), -3.0), 0.30, 1.5, 80.0)
    th = env_fade(pitch_shift(trim_onset(load_stem("Thunk_1.wav")), -4.0), 0.24, 1.0, 65.0)
    save_mastered(f"animal_die_{idx}.wav", add_room_slap(mix_layers(0.62, [
        (0.000, cry, 0.82), (0.090, th, 0.62), (0.105, fall, 0.68),
    ]), 0.10), -2.4, 110.0)


# ==============================================================================
# 4. ALL 18 DISTINCT BUILDING SELECTION VIGNETTES (Rich Stereo Acoustic Identity)
# ==============================================================================

# 1) Town Center
tc_sf3 = render_sf3(1.10, [
    "0.00,0.85,0,0,14,74,0.65",
    "0.02,0.80,1,0,46,62,0.60",
    "0.09,0.76,1,0,46,69,0.56",
], mono=False)
save_mastered("bld_towncenter.wav", mix_layers(1.10, [
    (0.000, env_fade(biquad_filter(trim_onset(load_stem("frame_drum_16.wav", mono=False)), "lowpass", 900.0), 0.52, 1.5, 170.0), 0.52),
    (0.004, env_fade(trim_onset(load_stem("wood_hit_02.ogg", mono=False)), 0.24, 1.5, 65.0), 0.35),
    (0.010, env_fade(trim_onset(load_stem("bell_01.ogg", mono=False)), 1.00, 1.5, 260.0), 0.52),
    (0.012, tc_sf3, 0.64),
], stereo=True), -2.6, 200.0)

# 2) House (Warm domestic hearth fire crackle + wooden door latch + cozy nylon lute third)
hs_sf3 = render_sf3(0.95, [
    "0.02,0.68,0,0,24,62,0.68",
    "0.11,0.68,0,0,24,65,0.64",
], mono=False)
save_mastered("bld_house.wav", mix_layers(0.95, [
    (0.000, env_fade(trim_onset(load_stem("doorOpen_1.ogg", mono=False)), 0.36, 1.5, 95.0), 0.55),
    (0.015, env_fade(slice_peak_window(load_stem("fire_loop.ogg", mono=False), 0.85), 0.85, 12.0, 240.0), 0.52),
    (0.025, hs_sf3, 0.58),
], stereo=True), -3.0, 180.0)

# 3) Granary (Pouring grain/seed rustle + ceramic/wood storage thud + warm kalimba fifth)
gr_sf3 = render_sf3(0.95, [
    "0.03,0.62,0,0,108,67,0.70",
    "0.14,0.62,0,0,108,74,0.64",
], mono=False)
save_mastered("bld_granary.wav", mix_layers(0.95, [
    (0.000, env_fade(biquad_filter(trim_onset(load_stem("impactWood_medium_001.ogg", mono=False)), "lowpass", 1500.0), 0.25, 1.2, 65.0), 0.65),
    (0.012, env_fade(trim_onset(load_stem("leaf_rustle_1.ogg", mono=False)), 0.52, 2.0, 140.0), 0.65),
    (0.110, env_fade(trim_onset(load_stem("foley_fabric_slide.wav", mono=False)), 0.45, 3.0, 120.0), 0.48),
    (0.025, gr_sf3, 0.56),
], stereo=True), -3.0, 180.0)

# 4) Storage Pit (Heavy timber beam drop + pull-saw rasp + stone/ore clink)
save_mastered("bld_storage.wav", mix_layers(0.96, [
    (0.000, env_fade(trim_onset(load_stem("impactWood_heavy_000.ogg", mono=False)), 0.34, 1.0, 80.0), 0.80),
    (0.030, env_fade(slice_peak_window(load_stem("saw_scrape_01.wav", mono=False), 0.48), 0.46, 3.0, 110.0), 0.52),
    (0.150, env_fade(trim_onset(load_stem("impactMining_001.ogg", mono=False)), 0.32, 1.5, 85.0), 0.58),
    (0.185, env_fade(trim_onset(load_stem("stones_02.ogg", mono=False)), 0.52, 3.0, 140.0), 0.55),
], stereo=True), -2.6, 170.0)

# 5) Dock (Harbor water lap + creaking ship hull & rope + breathy pan-flute fifth)
dk_sf3 = render_sf3(1.10, [
    "0.04,0.75,0,0,75,67,0.62",
    "0.16,0.75,0,0,75,74,0.56",
], mono=False)
save_mastered("bld_dock.wav", mix_layers(1.10, [
    (0.000, env_fade(trim_onset(load_stem("creak2.ogg", mono=False)), 0.55, 1.5, 130.0), 0.70),
    (0.010, env_fade(biquad_filter(trim_onset(load_stem("splash_02.ogg", mono=False)), "lowpass", 4000.0), 0.65, 2.0, 180.0), 0.62),
    (0.030, env_fade(slice_peak_window(load_stem("loop_water_02.ogg", mono=False), 0.98), 0.96, 10.0, 260.0), 0.48),
    (0.035, dk_sf3, 0.48),
], stereo=True), -2.6, 210.0)

# 6) Market (Leather coin pouch + silver coin clinks + crate + exotic Santur motif)
mkt_santur = render_sf3(1.15, [
    "0.04,0.55,0,0,15,64,0.72",
    "0.16,0.55,0,0,15,71,0.68",
    "0.29,0.65,0,0,15,76,0.64",
], mono=False)
save_mastered("bld_market.wav", mix_layers(1.15, [
    (0.000, env_fade(trim_onset(load_stem("clothBelt.ogg", mono=False)), 0.42, 1.5, 85.0), 0.55),
    (0.012, env_fade(trim_onset(load_stem("handleCoins.ogg", mono=False)), 0.72, 1.5, 140.0), 0.88),
    (0.085, env_fade(trim_onset(load_stem("impactPlank_medium_000.ogg", mono=False)), 0.28, 1.5, 65.0), 0.36),
    (0.135, env_fade(trim_onset(load_stem("item_coins_02.ogg", mono=False)), 0.82, 1.5, 180.0), 0.75),
    (0.025, mkt_santur, 0.50),
], stereo=True), -2.5, 190.0)

# 7) Farm (Rustling wheat stalks + soft earth hoe pat + gentle pastoral recorder)
fm_sf3 = render_sf3(0.95, [
    "0.03,0.68,0,0,74,69,0.56",
    "0.16,0.65,0,0,74,74,0.52",
], mono=False)
save_mastered("bld_farm.wav", mix_layers(0.95, [
    (0.000, env_fade(trim_onset(load_stem("footstep_grass_000.ogg", mono=False)), 0.30, 1.5, 75.0), 0.68),
    (0.012, env_fade(trim_onset(load_stem("leaf_rustle_2.ogg", mono=False)), 0.58, 2.0, 160.0), 0.72),
    (0.030, fm_sf3, 0.46),
], stereo=True), -3.2, 180.0)

# 8) Barracks (War drum strike + bronze blade unsheathing + shield lock)
save_mastered("bld_barracks.wav", mix_layers(0.96, [
    (0.000, env_fade(trim_onset(load_stem("medieval_drum_20.wav", mono=False)), 0.78, 1.2, 210.0), 0.78),
    (0.020, env_fade(trim_onset(load_stem("drawKnife1.ogg", mono=False)), 0.46, 1.2, 80.0), 0.85),
    (0.105, env_fade(trim_onset(load_stem("blade_02.ogg", mono=False)), 0.48, 1.2, 95.0), 0.75),
    (0.110, env_fade(biquad_filter(trim_onset(load_stem("sword.wav", mono=False)), "highpass", 800.0), 0.72, 1.5, 210.0), 0.45),
], stereo=True), -2.2, 175.0)

# 9) Archery Range (Taut bowstring check-twang + arrow flight + target thud!)
save_mastered("bld_archery.wav", mix_layers(0.92, [
    (0.000, env_fade(trim_onset(load_stem("cloth1.ogg", mono=False)), 0.28, 1.2, 70.0), 0.55),
    (0.012, pan_mono(env_fade(biquad_filter(pitch_shift(pluck_cc0, -2.0), "lowpass", 2900.0), 0.22, 0.8, 70.0), -0.35), 0.80),
    (0.020, pan_mono(env_fade(pitch_shift(trim_onset(load_stem("Classic_Swish_1.wav")), 4.0), 0.22, 1.0, 55.0), 0.0), 0.75),
    (0.175, pan_mono(env_fade(pitch_shift(trim_onset(load_stem("Thunk_1.wav")), 1.5), 0.26, 0.8, 65.0), 0.35), 0.88),
    (0.178, pan_mono(env_fade(pitch_shift(trim_onset(load_stem("impactWood_medium_000.ogg")), 1.0), 0.25, 0.8, 65.0), 0.35), 0.65),
], stereo=True), -2.4, 150.0)

# 10) Stable (Bridle harness clink + hoof double-step + warm low horn call)
st_sf3 = render_sf3(0.95, ["0.03,0.68,0,0,60,55,0.62"], mono=False)
save_mastered("bld_stable.wav", mix_layers(0.95, [
    (0.000, pan_mono(leather_s, -0.2), 0.70),
    (0.008, pan_mono(bridle, 0.25), 0.58),
    (0.020, pan_mono(snort, -0.15), 0.52),
    (0.045, pan_mono(hoof_a, 0.1), 0.78),
    (0.175, pan_mono(hoof_b, 0.2), 0.68),
    (0.030, st_sf3, 0.45),
], stereo=True), -2.6, 175.0)

# 11) Academy (Disciplined phalanx spear-butt stomp + bronze cuirass lock + Dorian horn fourth)
ac_sf3 = render_sf3(1.02, [
    "0.02,0.78,0,0,60,50,0.72",
    "0.14,0.72,0,0,60,57,0.74",
], mono=False)
save_mastered("bld_academy.wav", mix_layers(1.02, [
    (0.000, env_fade(trim_onset(load_stem("medieval_drum_24.wav", mono=False)), 0.65, 1.0, 180.0), 0.78),
    (0.005, env_fade(trim_onset(load_stem("impactWood_heavy_002.ogg", mono=False)), 0.30, 1.0, 75.0), 0.72),
    (0.095, env_fade(trim_onset(load_stem("impactPlate_medium_001.ogg", mono=False)), 0.38, 1.0, 95.0), 0.75),
    (0.020, ac_sf3, 0.62),
], stereo=True), -2.3, 185.0)

# 12) Siege Workshop (Heavy iron ratchet crank + oak frame creak + anvil strike)
save_mastered("bld_siege.wav", mix_layers(1.05, [
    (0.000, env_fade(slice_peak_window(load_stem("ratchet_heavy.wav", mono=False), 0.52), 0.50, 1.2, 110.0), 0.75),
    (0.030, env_fade(pitch_shift(trim_onset(load_stem("creak1.ogg", mono=False)), -2.0), 0.60, 2.0, 140.0), 0.72),
    (0.220, env_fade(pitch_shift(trim_onset(load_stem("Anvil_Hit1_v2_Sum.wav", mono=False)), -2.0), 0.72, 1.0, 210.0), 0.68),
], stereo=True), -2.3, 190.0)

# 13) Temple (Sacred bronze temple bell + incense brazier crackle + mystical choir fifth)
tm_sf3 = render_sf3(1.25, [
    "0.00,1.05,0,0,14,69,0.68",
    "0.04,1.05,1,0,52,57,0.66",
    "0.06,1.05,1,0,52,64,0.62",
], mono=False)
save_mastered("bld_temple.wav", mix_layers(1.25, [
    (0.000, env_fade(pitch_shift(trim_onset(load_stem("impactBell_heavy_000.ogg", mono=False)), -2.0), 1.15, 1.5, 320.0), 0.58),
    (0.015, tm_sf3, 0.74),
    (0.040, env_fade(slice_peak_window(load_stem("fire_loop.ogg", mono=False), 0.95), 0.90, 15.0, 260.0), 0.30),
], stereo=True), -2.5, 250.0)

# 14) Government Center (Unrolling parchment scroll + stone seal thud + dignified harp & horn cadence)
gv_sf3 = render_sf3(1.12, [
    "0.02,0.85,0,0,46,60,0.68",
    "0.09,0.82,0,0,46,67,0.68",
    "0.17,0.80,0,0,46,72,0.66",
    "0.06,0.85,1,0,60,60,0.56",
], mono=False)
save_mastered("bld_gov.wav", mix_layers(1.12, [
    (0.000, env_fade(trim_onset(load_stem("foley_paper_slide.wav", mono=False)), 0.48, 1.5, 110.0), 0.75),
    (0.015, env_fade(biquad_filter(trim_onset(load_stem("item_stone_01.ogg", mono=False)), "lowpass", 2600.0), 0.32, 1.5, 80.0), 0.50),
    (0.025, gv_sf3, 0.68),
], stereo=True), -2.5, 210.0)

# 15) Watch / Guard / Ballista Tower (Stone battlement thud + sentry bell + high wind & bow tautness)
save_mastered("bld_tower.wav", mix_layers(0.96, [
    (0.000, env_fade(biquad_filter(trim_onset(load_stem("stones_01.ogg", mono=False)), "lowpass", 2800.0), 0.36, 1.2, 85.0), 0.72),
    (0.012, env_fade(pitch_shift(trim_onset(load_stem("bell_02.ogg", mono=False)), -3.0), 0.75, 1.5, 210.0), 0.52),
    (0.030, env_fade(slice_peak_window(load_stem("eerie_wind.ogg", mono=False), 0.85), 0.82, 12.0, 220.0), 0.38),
    (0.090, pan_mono(env_fade(biquad_filter(pitch_shift(pluck_cc0, -4.0), "lowpass", 2400.0), 0.22, 1.0, 65.0), 0.2), 0.48),
], stereo=True), -2.7, 180.0)

# 16) Stone / Fortified Wall (Heavy dressed-stone masonry lock)
save_mastered("bld_wall.wav", mix_layers(0.62, [
    (0.000, env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impact_heavy_firm.wav", mono=False)), -2.0), "lowpass", 1800.0), 0.35, 1.0, 90.0), 0.82),
    (0.004, env_fade(trim_onset(load_stem("stones_02.ogg", mono=False)), 0.48, 1.5, 130.0), 0.75),
    (0.025, env_fade(trim_onset(load_stem("item_stone_02.ogg", mono=False)), 0.36, 2.0, 95.0), 0.55),
], stereo=True), -3.0, 120.0)

# 17) Wonder (Monumental awe-inspiring sacred chord + bronze shimmer + marble echo)
wn_sf3 = render_sf3(1.50, [
    "0.00,1.28,0,0,52,50,0.72",
    "0.00,1.28,0,0,52,62,0.76",
    "0.03,1.25,0,0,52,69,0.74",
    "0.05,1.22,1,0,46,62,0.72",
    "0.14,1.15,1,0,46,69,0.70",
    "0.23,1.08,1,0,46,74,0.72",
    "0.02,1.25,2,0,14,74,0.68",
], mono=False)
save_mastered("bld_wonder.wav", mix_layers(1.50, [
    (0.000, env_fade(biquad_filter(trim_onset(load_stem("gongHit_f.wav", mono=False)), "lowpass", 4200.0), 1.42, 4.0, 450.0), 0.34),
    (0.010, wn_sf3, 0.84),
], stereo=True), -2.2, 340.0)


# ==============================================================================
# 5. TONED-DOWN AGE MILESTONE, GLOBAL MATCH STINGS, & TACTILE UI
# ==============================================================================

# AGE ADVANCE (Toned down per user feedback: grounded 1.75s historical era milestone —
# warm bronze anvil/bell + deep frame drum + dignified restrained horn/harp open fifth,
# saving the big triumphant trumpet fanfare exclusively for gameover_victory!)
age_sf3 = render_sf3(1.78, [
    "0.02,0.36,0,0,60,50,0.80",  # Warm French Horn D3
    "0.02,0.36,0,0,60,57,0.76",  # Warm French Horn A3
    "0.38,1.22,0,0,60,50,0.82",  # Restrained D3 pedal
    "0.38,1.22,0,0,60,62,0.85",  # Noble D4 octave settle (no bright high trumpets!)
    "0.38,1.18,1,0,46,62,0.72",  # Harp D4
    "0.46,1.10,1,0,46,69,0.70",  # Harp A4 fifth
    "0.38,1.20,2,0,14,62,0.58",  # Low bronze chime D4
], mono=False)
age_drum = env_fade(biquad_filter(trim_onset(load_stem("frame_drum_16.wav", mono=False)), "lowpass", 1200.0), 0.85, 1.2, 260.0)
age_anvil = env_fade(biquad_filter(trim_onset(load_stem("Anvil_Hit1_v2_Sum.wav", mono=False)), "lowpass", 4800.0), 0.80, 1.0, 240.0)
age_mix = mix_layers(1.78, [
    (0.000, age_drum, 0.65),
    (0.015, age_sf3, 0.86),
    (0.380, age_anvil, 0.42),
    (0.380, age_drum, 0.52),
], stereo=True)
save_mastered("age_advance.wav", age_mix, -2.4, 520.0, sat=1.08)

# TECH RESEARCH COMPLETE (Crisp 1.10s ancient harp & celesta discovery chime)
res_sf3 = render_sf3(1.12, [
    "0.00,0.72,0,0,46,62,0.75",
    "0.09,0.72,0,0,46,69,0.78",
    "0.18,0.82,0,0,46,74,0.82",
    "0.18,0.82,1,0,8,78,0.64",
], mono=False)
res_stone = env_fade(trim_onset(load_stem("item_stone_02.ogg", mono=False)), 0.26, 1.2, 65.0)
save_mastered("research_complete.wav", mix_layers(1.12, [
    (0.000, res_stone, 0.34), (0.012, res_sf3, 0.86),
], stereo=True), -2.6, 220.0)

# BUILDING COMPLETE (Subtle, non-fatiguing 0.72s timber settle + warm marimba fifth)
bc_sf3 = render_sf3(0.72, [
    "0.02,0.48,0,0,12,62,0.68",
    "0.11,0.52,0,0,12,69,0.70",
], mono=False)
save_mastered("building_complete.wav", mix_layers(0.72, [
    (0.000, env_fade(biquad_filter(trim_onset(load_stem("impactPlank_medium_000.ogg", mono=False)), "lowpass", 1800.0), 0.22, 1.0, 55.0), 0.65),
    (0.015, bc_sf3, 0.68),
], stereo=True), -4.2, 160.0, sat=1.05)

# FARM EXPIRED (Dry fallow stalk rustle + descending wooden marimba fourth)
fe_sf3 = render_sf3(0.86, [
    "0.02,0.42,0,0,12,64,0.66",
    "0.18,0.55,0,0,12,57,0.62",
], mono=False)
save_mastered("farm_expired.wav", mix_layers(0.86, [
    (0.000, env_fade(trim_onset(load_stem("leaf_rustle_1.ogg", mono=False)), 0.55, 1.5, 150.0), 0.65),
    (0.010, env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impactWood_medium_001.ogg", mono=False)), -4.0), "lowpass", 1100.0), 0.24, 1.0, 65.0), 0.62),
    (0.020, fe_sf3, 0.65),
], stereo=True), -3.2, 180.0)

# CONVERSION WARNING & CONVERSION DONE
cw_sf3 = render_sf3(0.96, [
    "0.00,0.42,0,0,14,74,0.78",
    "0.22,0.62,0,0,14,75,0.82",  # Phrygian half-step warning!
], mono=False)
save_mastered("conversion_warn.wav", mix_layers(0.96, [
    (0.000, cw_sf3, 0.85),
    (0.005, env_fade(trim_onset(load_stem("bell_02.ogg", mono=False)), 0.65, 1.2, 180.0), 0.45),
], stereo=True), -2.6, 200.0)

cd_sf3 = render_sf3(1.28, [
    "0.00,1.05,0,0,14,69,0.74",
    "0.04,1.02,1,0,52,62,0.72",
    "0.08,0.98,1,0,52,69,0.74",
    "0.12,0.95,2,0,46,74,0.72",
], mono=False)
save_mastered("conversion_done.wav", mix_layers(1.28, [
    (0.000, env_fade(trim_onset(load_stem("bell_01.ogg", mono=False)), 1.05, 1.5, 280.0), 0.52),
    (0.010, cd_sf3, 0.82),
], stereo=True), -2.4, 260.0)

# WONDER STARTED / COMPLETED / DESTROYED
ws_sf3 = render_sf3(2.25, [
    "0.02,1.95,0,0,60,38,0.90",  # Deep ominous D2 horn
    "0.02,1.95,0,0,60,50,0.92",  # D3 horn
    "0.55,1.45,1,0,57,57,0.82",  # Trombone fifth A3
    "0.00,1.80,2,0,47,38,0.92",  # Timpani D2
], mono=False)
save_mastered("wonder_started.wav", mix_layers(2.25, [
    (0.000, env_fade(trim_onset(load_stem("medieval_drum_24.wav", mono=False)), 1.20, 1.2, 350.0), 0.78),
    (0.015, ws_sf3, 0.90),
    (0.550, env_fade(biquad_filter(trim_onset(load_stem("gongHit_f.wav", mono=False)), "lowpass", 3600.0), 1.65, 4.0, 550.0), 0.42),
], stereo=True), -1.6, 620.0)

wc_sf3 = render_sf3(2.65, [
    "0.00,2.30,0,0,52,50,0.84",
    "0.00,2.30,0,0,52,62,0.88",
    "0.00,2.30,0,0,52,69,0.86",
    "0.04,2.25,1,0,60,62,0.86",
    "0.04,2.25,1,0,60,69,0.84",
    "0.08,2.20,2,0,14,74,0.80",
    "0.16,2.10,3,0,46,62,0.78",
    "0.26,2.00,3,0,46,69,0.78",
    "0.36,1.90,3,0,46,74,0.82",
], mono=False)
save_mastered("wonder_completed.wav", mix_layers(2.65, [
    (0.000, env_fade(biquad_filter(trim_onset(load_stem("gongHit_f.wav", mono=False)), "lowpass", 5000.0), 2.50, 3.0, 750.0), 0.42),
    (0.010, wc_sf3, 0.90),
], stereo=True), -1.5, 780.0)

wd_sf3 = render_sf3(2.25, [
    "0.02,1.90,0,0,58,38,0.88",
    "0.02,1.90,1,0,14,62,0.76",
], mono=False)
save_mastered("wonder_destroyed.wav", mix_layers(2.25, [
    (0.000, env_fade(pitch_shift(trim_onset(load_stem("impact_deep_hard.wav", mono=False)), -3.0), 1.20, 1.0, 350.0), 0.92),
    (0.010, env_fade(trim_onset(load_stem("rock_breaking_02.ogg", mono=False)), 1.30, 1.2, 350.0), 0.85),
    (0.080, env_fade(trim_onset(load_stem("rock_falling_03.ogg", mono=False)), 1.60, 4.0, 450.0), 0.75),
    (0.030, env_fade(biquad_filter(trim_onset(load_stem("gongHit_f.wav", mono=False)), "lowpass", 3400.0), 2.10, 3.0, 650.0), 0.52),
    (0.020, wd_sf3, 0.72),
], stereo=True), -1.4, 650.0)

# GAMEOVER VICTORY / DEFEAT / PLAYER RESIGN / TRIBUTE
vic_sf3 = render_sf3(3.20, [
    "0.02,0.34,0,0,60,50,0.88",
    "0.02,0.34,0,0,60,62,0.90",
    "0.36,0.34,0,0,60,57,0.90",
    "0.36,0.34,0,0,60,69,0.92",
    "0.72,2.20,0,0,60,62,0.95",
    "0.72,2.20,0,0,60,69,0.92",
    "0.72,2.20,1,0,61,66,0.82",
    "0.72,2.20,1,0,56,74,0.84",
    "0.00,0.70,2,0,47,50,0.90",
    "0.72,2.15,2,0,47,38,0.95",
    "0.72,2.25,3,0,14,74,0.78",
], mono=False)
save_mastered("gameover_victory.wav", mix_layers(3.20, [
    (0.000, env_fade(trim_onset(load_stem("medieval_drum_24.wav", mono=False)), 1.35, 1.2, 380.0), 0.72),
    (0.020, vic_sf3, 0.92),
    (0.720, env_fade(biquad_filter(trim_onset(load_stem("gongHit_f.wav", mono=False)), "lowpass", 5200.0), 2.45, 4.0, 900.0), 0.38),
], stereo=True), -1.3, 980.0)

def_sf3 = render_sf3(2.85, [
    "0.02,0.75,0,0,69,62,0.84",  # Duduk D4
    "0.78,0.70,0,0,69,60,0.80",  # Duduk C4
    "1.48,1.15,0,0,69,57,0.78",  # Duduk A3 lament
    "0.02,2.55,1,0,42,50,0.78",  # Cello D3 drone
    "0.02,2.55,1,0,43,38,0.80",  # Contrabass D2
    "0.00,1.40,2,0,47,38,0.80",  # Low timpani toll
], mono=False)
save_mastered("gameover_defeat.wav", mix_layers(2.85, [
    (0.000, env_fade(biquad_filter(trim_onset(load_stem("medieval_drum_20.wav", mono=False)), "lowpass", 900.0), 1.10, 1.5, 350.0), 0.68),
    (0.020, def_sf3, 0.88),
    (0.100, env_fade(slice_peak_window(load_stem("eerie_wind.ogg", mono=False), 2.65), 2.65, 25.0, 850.0), 0.32),
], stereo=True), -1.8, 900.0)

rsn_sf3 = render_sf3(1.35, [
    "0.02,0.45,0,0,60,57,0.78",
    "0.46,0.75,0,0,60,50,0.76",
], mono=False)
save_mastered("player_resign.wav", mix_layers(1.35, [
    (0.000, env_fade(trim_onset(load_stem("medieval_drum_20.wav", mono=False)), 0.70, 1.2, 200.0), 0.65),
    (0.015, rsn_sf3, 0.82),
    (0.120, env_fade(trim_onset(load_stem("impactPlate_medium_000.ogg", mono=False)), 0.36, 1.5, 100.0), 0.45),
], stereo=True), -2.4, 350.0)

trb_sf3 = render_sf3(0.95, [
    "0.04,0.70,0,0,15,69,0.68",
    "0.14,0.70,0,0,15,76,0.66",
], mono=False)
save_mastered("tribute.wav", mix_layers(0.95, [
    (0.000, env_fade(trim_onset(load_stem("handleCoins2.ogg", mono=False)), 0.70, 1.2, 160.0), 0.88),
    (0.090, env_fade(trim_onset(load_stem("item_coins_01.ogg", mono=False)), 0.75, 1.5, 180.0), 0.80),
    (0.030, trb_sf3, 0.50),
], stereo=True), -2.5, 180.0)

# TACTILE ANCIENT UI CLICKS, PLACEMENT INVALID, QUEUE ERROR, & CHAT BELL
ui_st = env_fade(biquad_filter(trim_onset(load_stem("item_stone_02.ogg")), "lowpass", 3200.0), 0.085, 0.8, 28.0)
ui_wd = env_fade(biquad_filter(trim_onset(load_stem("impactWood_medium_000.ogg")), "lowpass", 1400.0), 0.085, 0.8, 30.0)
save_mastered("ui_click.wav", mix_layers(0.095, [(0.0, ui_st, 0.65), (0.002, ui_wd, 0.85)]), -3.5, 24.0)

hud_lt = env_fade(biquad_filter(trim_onset(load_stem("metalClick.ogg")), "lowpass", 4200.0), 0.055, 0.8, 20.0)
hud_wd = env_fade(biquad_filter(trim_onset(load_stem("impactWood_medium_001.ogg")), "lowpass", 1900.0), 0.060, 0.8, 22.0)
save_mastered("hud_click.wav", mix_layers(0.065, [(0.0, hud_lt, 0.45), (0.001, hud_wd, 0.85)]), -4.5, 18.0)

err_k1 = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impactPlank_medium_001.ogg")), -3.0), "lowpass", 1100.0), 0.09, 0.8, 30.0)
err_k2 = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impactPlank_medium_001.ogg")), -6.0), "lowpass", 950.0), 0.12, 0.8, 45.0)
save_mastered("queue_error.wav", mix_layers(0.22, [(0.0, err_k1, 0.85), (0.085, err_k2, 0.72)]), -3.0, 35.0)

inv_k = env_fade(biquad_filter(pitch_shift(trim_onset(load_stem("impactWood_medium_001.ogg")), -5.0), "lowpass", 950.0), 0.11, 0.8, 38.0)
save_mastered("invalid_select.wav", inv_k, -4.0, 32.0)

chat_b = env_fade(trim_onset(load_stem("bell_02.ogg", mono=False)), 0.48, 1.2, 150.0)
save_mastered("chat.wav", chat_b, -3.0, 120.0)


# ==============================================================================
# 6. SUBTLE STEREO AMBIENT TERRAIN MICRO-BEDS (Ocean Shore, Woodland Birds, Desert Breeze)
# ==============================================================================

# Ocean / Shoreline gentle wave wash (2 stereo variations)
for idx, (ow_name, semi) in enumerate([
    ("ocean_wave_1.ogg", 0.0),
    ("ocean_wave_2.ogg", -1.2),
], start=1):
    wv1 = env_fade(biquad_filter(pitch_shift(load_stem(ow_name, mono=False), semi), "lowpass", 3600.0), 3.4, 450.0, 900.0)
    sf3_sea = env_fade(render_sf3(3.4, [f"0.0,2.8,0,0,122,{60 - idx * 2},0.65"], mono=False), 3.4, 500.0, 950.0)
    save_mastered(f"amb_water_{idx}.wav", mix_layers(3.4, [(0.0, wv1, 0.65), (0.0, sf3_sea, 0.50)], stereo=True), -11.0, 850.0, sat=1.0)

# Forest / Woodland gentle birdsong & leaf breeze (2 stereo variations)
for idx, (b1, b2, lf_n) in enumerate([
    ("bird_chirp_1.ogg", "bird_chirp_2.ogg", "leaf_rustle_1.ogg"),
    ("bird_chirp_3.ogg", "bird_chirp_1.ogg", "leaf_rustle_2.ogg"),
], start=1):
    sf3_bird = env_fade(render_sf3(2.8, [f"0.15,1.8,0,0,123,{64 + idx * 3},0.62"], mono=False), 2.8, 120.0, 600.0)
    c1 = pan_mono(env_fade(biquad_filter(trim_onset(load_stem(b1)), "lowpass", 5800.0), 0.75, 15.0, 180.0), -0.35 if idx == 1 else 0.30)
    c2 = pan_mono(env_fade(biquad_filter(pitch_shift(trim_onset(load_stem(b2)), -1.5), "lowpass", 5600.0), 0.75, 15.0, 180.0), 0.40 if idx == 1 else -0.25)
    lf = env_fade(biquad_filter(load_stem(lf_n, mono=False), "lowpass", 2800.0), 1.4, 180.0, 420.0)
    save_mastered(f"amb_forest_{idx}.wav", mix_layers(2.8, [
        (0.05, lf, 0.28), (0.12, sf3_bird, 0.55), (0.35, c1, 0.38), (1.35, c2, 0.32),
    ], stereo=True), -12.0, 550.0, sat=1.0)

# Desert / Open Steppe warm wind sigh (2 stereo variations)
for idx, semi in enumerate([0.0, -2.0], start=1):
    wnd = env_fade(biquad_filter(pitch_shift(slice_peak_window(load_stem("eerie_wind.ogg", mono=False), 3.4), semi), "bandpass", [110.0, 1800.0]), 3.2, 550.0, 900.0)
    save_mastered(f"amb_wind_{idx}.wav", wnd, -13.0, 850.0, sat=1.0)

print("All native foley, building vignettes, stings, and ambient cues built successfully!")
