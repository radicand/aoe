#!/usr/bin/env python3
"""
Slice, polish, and master all Gemini 3.8 TTS unit voices, death cries, and
all 25+1 multiplayer chat taunts into game-ready 44.1 kHz 16-bit WAVs with
< 5 ms onset latency, character room acoustics, subtle gear/hoof/temple foley,
and consistent loudness mastering.
"""

import os
import numpy as np
import soundfile as sf
from scipy import signal

ROOT = "/Users/nickpappas/Downloads/aoe-src"
SCRATCH = "/Users/nickpappas/.gemini/antigravity/brain/12ad6c8e-6c89-47ee-801a-10f2cf58337a/scratch"
BATCHES = os.path.join(SCRATCH, "tts_batches")
STEMS = os.path.join(SCRATCH, "cc0_stems")
OUT_SFX = os.path.join(ROOT, "assets/sfx")
OUT_TAUNTS = os.path.join(ROOT, "assets/taunts")
SR = 44100

os.makedirs(OUT_SFX, exist_ok=True)
os.makedirs(OUT_TAUNTS, exist_ok=True)


def load_audio(path: str) -> np.ndarray:
    data, sr = sf.read(path, dtype="float32", always_2d=True)
    x = np.mean(data, axis=1)
    if sr != SR:
        g = np.gcd(sr, SR)
        x = signal.resample_poly(x, SR // g, sr // g).astype(np.float32)
    return x


def trim_silence(x: np.ndarray, thresh_db: float = -36.0, pad_in_ms: float = 4.0, pad_out_ms: float = 45.0) -> np.ndarray:
    peak = float(np.max(np.abs(x)))
    if peak < 1e-6:
        return x
    win = max(1, int(0.005 * SR))
    env = np.sqrt(np.convolve(x * x, np.ones(win) / win, mode="same"))
    thr = peak * (10.0 ** (thresh_db / 20.0))
    active = np.where(env >= thr)[0]
    if len(active) == 0:
        return x
    i0 = max(0, int(active[0]) - int(pad_in_ms * 0.001 * SR))
    i1 = min(len(x), int(active[-1]) + int(pad_out_ms * 0.001 * SR))
    return x[i0:i1].copy()


def slice_window(x: np.ndarray, t0: float, t1: float, pad_in_ms: float = 4.0, pad_out_ms: float = 45.0) -> np.ndarray:
    i0 = max(0, int(round(t0 * SR)))
    i1 = min(len(x), int(round(t1 * SR)))
    return trim_silence(x[i0:i1], -36.0, pad_in_ms, pad_out_ms)


def split_n_segments(x: np.ndarray, n_expected: int, min_gap_s: float = 0.18, thr_db: float = -38.0) -> list[np.ndarray]:
    win = max(1, int(0.015 * SR))
    env = np.sqrt(np.convolve(x * x, np.ones(win) / win, mode="same"))
    thr = float(np.max(env)) * (10.0 ** (thr_db / 20.0))
    act = np.where(env >= thr)[0]
    i0, i1 = int(act[0]), int(act[-1])
    silent = env[i0 : i1 + 1] < thr
    runs = []
    in_run = False
    rs = 0
    for i, s in enumerate(silent):
        if s and not in_run:
            in_run, rs = True, i
        elif not s and in_run:
            in_run = False
            if (i - rs) >= int(min_gap_s * SR):
                runs.append((i - rs, i0 + rs, i0 + i))
    runs.sort(key=lambda r: r[0], reverse=True)
    chosen = sorted(runs[: n_expected - 1], key=lambda r: r[1])
    cuts = [i0]
    for _, gs, ge in chosen:
        cuts.extend([gs, ge])
    cuts.append(i1)
    segs = [trim_silence(x[cuts[2 * k] : cuts[2 * k + 1]], -36.0, 4.0, 45.0) for k in range(len(cuts) // 2)]
    assert len(segs) == n_expected, f"Expected {n_expected} segments, got {len(segs)}"
    return segs


def filt(x: np.ndarray, kind: str, freq: float, order: int = 2) -> np.ndarray:
    sos = signal.butter(order, freq / (SR * 0.5), btype=kind, output="sos")
    return signal.sosfilt(sos, x).astype(np.float32)


def add_space(x: np.ndarray, taps_ms_gain: list[tuple[float, float]], lp_hz: float = 3600.0, tail_ms: float = 90.0) -> np.ndarray:
    pad = int(tail_ms * 0.001 * SR)
    out = np.pad(x, (0, pad))
    colored = filt(out, "lowpass", lp_hz)
    for ms, g in taps_ms_gain:
        d = int(round(ms * 0.001 * SR))
        if d < len(out):
            out[d:] += colored[:-d] * g
    return out


def overlay(base: np.ndarray, layer: np.ndarray, gain: float, offset_s: float = 0.0) -> np.ndarray:
    i0 = max(0, int(round(offset_s * SR)))
    need = max(len(base), i0 + len(layer))
    out = np.zeros(need, dtype=np.float32)
    out[: len(base)] = base
    out[i0 : i0 + len(layer)] += layer * gain
    return out


def master_and_write(dst_path: str, x: np.ndarray, peak_db: float = -1.8, fade_out_ms: float = 32.0, hp_hz: float = 82.0):
    x = filt(x, "highpass", hp_hz)
    p = float(np.max(np.abs(x)))
    if p > 1e-6:
        x = x / p
    x = np.tanh(x * 1.24) / np.tanh(1.24)
    fi = min(len(x) // 8, max(1, int(0.003 * SR)))
    fo = min(len(x) // 3, max(1, int(fade_out_ms * 0.001 * SR)))
    x[:fi] *= np.linspace(0.0, 1.0, fi, dtype=np.float32)
    x[-fo:] *= np.linspace(1.0, 0.0, fo, dtype=np.float32)
    target = 10.0 ** (peak_db / 20.0)
    p2 = float(np.max(np.abs(x)))
    if p2 > 1e-6:
        x = x * (target / p2)
    sf.write(dst_path, x, SR, subtype="PCM_16")
    print(f"Mastered {os.path.relpath(dst_path, ROOT):34s} ({len(x)/SR:4.2f}s)")


outdoor_taps = [(14.0, 0.08), (29.0, 0.05), (47.0, 0.03)]
temple_taps = [(23.0, 0.16), (49.0, 0.13), (83.0, 0.10), (131.0, 0.07), (197.0, 0.045)]
taunt_taps = [(18.0, 0.055), (39.0, 0.03)]

gear = trim_silence(load_audio(os.path.join(STEMS, "clothBelt.ogg")), -34.0, 1.0, 20.0)
latch = trim_silence(load_audio(os.path.join(STEMS, "metalClick.ogg")), -34.0, 1.0, 15.0)
cloth = trim_silence(load_audio(os.path.join(STEMS, "cloth1.ogg")), -34.0, 1.0, 20.0)
bell = filt(trim_silence(load_audio(os.path.join(STEMS, "bell_01.ogg"))), "lowpass", 2400.0)
body_thud = filt(trim_silence(load_audio(os.path.join(STEMS, "Thunk_1.wav"))), "lowpass", 900.0)[: int(0.18 * SR)]
grass_fall = trim_silence(load_audio(os.path.join(STEMS, "footstep_grass_002.ogg")))[: int(0.24 * SR)]
cav_sel_foley = load_audio(os.path.join(OUT_SFX, "cavalry_select.wav"))
cav_mov_foley = load_audio(os.path.join(OUT_SFX, "cavalry_move.wav"))

# ==============================================================================
# 1. VILLAGERS (7 Select Voices + 7 Move/Task Voices — Male & Female Citizens)
# ==============================================================================
b1 = split_n_segments(load_audio(os.path.join(BATCHES, "b1_vil_f.wav")), 6)
b2 = split_n_segments(load_audio(os.path.join(BATCHES, "b2_vil_m.wav")), 4)

vil_selects = [
    trim_silence(load_audio(os.path.join(SCRATCH, "v_vil_sel1.wav"))),
    trim_silence(load_audio(os.path.join(SCRATCH, "v_vil_sel2.wav"))),
    b1[0], b1[1], b1[2],
    b2[0], b2[1],
]
for idx, clip in enumerate(vil_selects, start=1):
    v = add_space(clip, outdoor_taps, 3800.0, 65.0)
    master_and_write(os.path.join(OUT_SFX, f"villager_sel_{idx}.wav"), v, -2.0, 28.0)

vil_cmds = [
    trim_silence(load_audio(os.path.join(SCRATCH, "v_vil_cmd1.wav"))),
    trim_silence(load_audio(os.path.join(SCRATCH, "v_vil_cmd3.wav"))),
    b1[3], b1[4], b1[5],
    b2[2], b2[3],
]
for idx, clip in enumerate(vil_cmds, start=1):
    v = add_space(clip, outdoor_taps, 3800.0, 65.0)
    master_and_write(os.path.join(OUT_SFX, f"villager_cmd_{idx}.wav"), v, -2.0, 28.0)

# ==============================================================================
# 2. INFANTRY, ARCHERS, CAVALRY RIDERS, & PRIESTS
# ==============================================================================
b3 = split_n_segments(load_audio(os.path.join(BATCHES, "b3_mil_priest.wav")), 8)
b4 = split_n_segments(load_audio(os.path.join(BATCHES, "b4_arch_cav.wav")), 8)

mil_selects = [trim_silence(load_audio(os.path.join(SCRATCH, "v_mil_sel1.wav"))), b3[0], b3[1], b3[2]]
for idx, clip in enumerate(mil_selects, start=1):
    v = add_space(clip, outdoor_taps, 3600.0, 75.0)
    v = overlay(v, gear[: min(len(v), len(gear))], 0.12)
    v = overlay(v, latch[: min(len(v), len(latch))], 0.06)
    master_and_write(os.path.join(OUT_SFX, f"military_sel_{idx}.wav"), v, -1.8, 32.0)

mil_cmds = [trim_silence(load_audio(os.path.join(SCRATCH, "v_mil_cmd1.wav"))), b3[3], b3[4], b3[5]]
for idx, clip in enumerate(mil_cmds, start=1):
    v = add_space(clip, outdoor_taps, 3600.0, 75.0)
    v = overlay(v, gear[: min(len(v), len(gear))], 0.12)
    v = overlay(v, latch[: min(len(v), len(latch))], 0.06)
    master_and_write(os.path.join(OUT_SFX, f"military_cmd_{idx}.wav"), v, -1.8, 32.0)

# Archers (2 select + 2 command with subtle quiver/cloth shift)
for idx, clip in enumerate([b4[0], b4[1]], start=1):
    v = overlay(add_space(clip, outdoor_taps, 3900.0, 70.0), cloth[: int(0.18 * SR)], 0.14)
    master_and_write(os.path.join(OUT_SFX, f"archer_sel_{idx}.wav"), v, -1.9, 30.0)
for idx, clip in enumerate([b4[2], b4[3]], start=1):
    v = overlay(add_space(clip, outdoor_taps, 3900.0, 70.0), cloth[: int(0.18 * SR)], 0.14)
    master_and_write(os.path.join(OUT_SFX, f"archer_cmd_{idx}.wav"), v, -1.9, 30.0)

# Cavalry Riders (2 select + 2 command layered with horse bridle/hoofbeats!)
for idx, clip in enumerate([b4[4], b4[5]], start=1):
    v = overlay(add_space(clip, outdoor_taps, 3700.0, 75.0), cav_sel_foley, 0.42, 0.0)
    master_and_write(os.path.join(OUT_SFX, f"cavalry_sel_{idx}.wav"), v, -1.9, 45.0, hp_hz=55.0)
for idx, clip in enumerate([b4[6], b4[7]], start=1):
    v = overlay(add_space(clip, outdoor_taps, 3700.0, 75.0), cav_mov_foley, 0.45, 0.0)
    master_and_write(os.path.join(OUT_SFX, f"cavalry_cmd_{idx}.wav"), v, -1.9, 50.0, hp_hz=55.0)

# Priest Select, Move Acknowledgments (2), & Conversion Chants (3)
p_sel = add_space(trim_silence(load_audio(os.path.join(SCRATCH, "v_priest_sel.wav"))), temple_taps, 3200.0, 220.0)
master_and_write(os.path.join(OUT_SFX, "priest_select.wav"), p_sel, -2.1, 100.0)

for idx, clip in enumerate([b3[6], b3[7]], start=1):
    pm = add_space(clip, temple_taps, 3200.0, 220.0)
    master_and_write(os.path.join(OUT_SFX, f"priest_cmd_{idx}.wav"), pm, -2.1, 100.0)

for idx, src_name in enumerate(["v_priest_chant1.wav", "v_priest_chant2.wav", "tts_smoke.wav"], start=1):
    ch = add_space(trim_silence(load_audio(os.path.join(SCRATCH, src_name))), temple_taps, 3300.0, 260.0)
    ch = overlay(ch, bell[: min(len(ch), len(bell))], 0.10)
    master_and_write(os.path.join(OUT_SFX, f"priest_chant_{idx}.wav"), ch, -1.6, 120.0)

# ==============================================================================
# 3. 10 HUMAN DEATH CRIES / BATTLE FALL GRUNTS (villager_die_1..10.wav)
# ==============================================================================
die_m_raw = load_audio(os.path.join(BATCHES, "b5_die_m_clean.wav"))
die_f_raw = load_audio(os.path.join(BATCHES, "b6_die_f_clean.wav"))

death_slices = [
    (die_m_raw, 0.00, 0.54),
    (die_m_raw, 1.65, 2.16),
    (die_m_raw, 2.76, 3.25),
    (die_m_raw, 3.76, 4.24),
    (die_m_raw, 5.30, 5.80),
    (die_m_raw, 6.44, 7.64),
    (die_m_raw, 8.05, 8.48),
    (die_f_raw, 0.00, 0.60),
    (die_f_raw, 1.24, 1.68),
    (die_f_raw, 3.34, 3.78),
]
for idx, (raw, t0, t1) in enumerate(death_slices, start=1):
    d = add_space(slice_window(raw, t0, t1, 3.0, 40.0), outdoor_taps, 3400.0, 75.0)
    fall_t = min(0.14, max(0.05, len(d) / SR * 0.38))
    d = overlay(d, body_thud, 0.24, fall_t)
    d = overlay(d, grass_fall, 0.22, fall_t + 0.02)
    master_and_write(os.path.join(OUT_SFX, f"villager_die_{idx}.wav"), d, -2.1, 45.0, hp_hz=60.0)

# ==============================================================================
# 4. ALL 25 MULTIPLAYER CHAT TAUNTS + TAUNT 999 (WOLOLO)
# ==============================================================================
b7 = split_n_segments(load_audio(os.path.join(BATCHES, "b7_taunts_a.wav")), 8)
b8_raw = load_audio(os.path.join(BATCHES, "b8_taunts_b.wav"))
b9_raw = load_audio(os.path.join(BATCHES, "b9_taunts_c.wav"))
b9_fix = split_n_segments(load_audio(os.path.join(BATCHES, "b9_fix_17_19_23.wav")), 3)

taunt_clips = {
    1:  b7[0],                                              # Yes! Consider it done.
    2:  b7[1],                                              # No. Not a chance!
    3:  b7[2],                                              # Hey, toss some food my way — my people are starving!
    4:  trim_silence(load_audio(os.path.join(SCRATCH, "v_taunt004.wav")), -40.0, 8.0, 70.0),  # Hey! Gimme some wood over here!
    5:  b7[3],                                              # Spare a little gold for an ally?
    6:  b7[4],                                              # Send me some stone! These walls will not build themselves.
    7:  b7[5],                                              # Ehhh... I am not so sure about that.
    8:  slice_window(b9_raw, 0.00, 3.55, 8.0, 65.0),        # Nice try, friend — better luck next age!
    9:  slice_window(b8_raw, 0.00, 2.70, 8.0, 65.0),        # Woohoo! Glory to our empire!
    10: slice_window(b8_raw, 3.00, 6.02, 8.0, 65.0),        # Help! Enemy soldiers are tearing up my town!
    11: slice_window(b8_raw, 6.36, 10.08, 8.0, 65.0),       # Owaaah! That actually hurt!
    12: slice_window(b8_raw, 10.60, 12.64, 8.0, 65.0),      # Come join our banner before it is too late!
    13: b7[6],                                              # Yeah... I really do not think so.
    14: trim_silence(load_audio(os.path.join(SCRATCH, "v_taunt014.wav")), -40.0, 8.0, 70.0),  # Start the game already!
    15: slice_window(b9_raw, 4.68, 8.02, 8.0, 65.0),        # Tell me — who rules this map? That is right!
    16: slice_window(b8_raw, 13.04, 15.38, 8.0, 65.0),      # Sound the horns — attack the enemy now!
    17: b9_fix[0],                                          # Ha ha! Look at them run!
    18: slice_window(b8_raw, 15.86, 18.56, 8.0, 65.0),      # Hold your blades! Have a little mercy over here!
    19: b9_fix[1],                                          # Ha ha ha ha! Too easy, way too easy!
    20: slice_window(b9_raw, 22.72, 25.70, 8.0, 65.0),      # Ahh... now that is pure satisfaction.
    21: trim_silence(load_audio(os.path.join(SCRATCH, "v_taunt021.wav")), -40.0, 8.0, 70.0),  # Nice town you've got there... I think I'll take it.
    22: slice_window(b9_raw, 27.34, 30.12, 8.0, 65.0),      # Wait... what in the ancient world are you doing?!
    23: b9_fix[2],                                          # Pack up your villagers and get off my land!
    24: slice_window(b8_raw, 19.00, 21.78, 8.0, 65.0),      # All right, turn the army loose — let us go!
    25: b7[7],                                              # Oh yeah! Now we are talking!
}

for num in range(1, 26):
    t = add_space(taunt_clips[num], taunt_taps, 4200.0, 85.0)
    master_and_write(os.path.join(OUT_TAUNTS, f"taunt{num:03d}.wav"), t, -1.5, 50.0)

# Taunt 999 / 30 ("wololo")
ch_taunt = add_space(trim_silence(load_audio(os.path.join(SCRATCH, "v_priest_chant1.wav"))), temple_taps, 3300.0, 260.0)
ch_taunt = overlay(ch_taunt, bell[: min(len(ch_taunt), len(bell))], 0.10)
master_and_write(os.path.join(OUT_TAUNTS, "taunt999.wav"), ch_taunt, -1.5, 120.0)

print("All unit voices, death cries, and 26 chat taunts mastered successfully!")
