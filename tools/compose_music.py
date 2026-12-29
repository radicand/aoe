#!/usr/bin/env python3
"""
Compose full-form, humanized ancient-world MIDI soundtrack pieces for Dawn of Antiquity.
Checkpoint 1 Pilot Tracks:
  - assets/music/open.mid   (~66s looping main menu anthem: "Cradle of Civilizations")
  - assets/music/music1.mid (~166s 5-section gameplay journey: "Floodplains of the Nile")
"""

import math
import os
import random
import struct

TPQ = 480  # ticks per quarter note


class MidiTrackBuilder:
    def __init__(self, name: str = ""):
        self.events = []  # (tick, priority, bytes)
        if name:
            nb = name.encode("utf-8")
            self.events.append((0, 0, b"\xFF\x03" + self._vlq(len(nb)) + nb))

    @staticmethod
    def _vlq(val: int) -> bytes:
        val = max(0, int(val))
        out = [val & 0x7F]
        val >>= 7
        while val > 0:
            out.append((val & 0x7F) | 0x80)
            val >>= 7
        return bytes(reversed(out))

    def tempo(self, beat: float, bpm: float):
        mpqn = int(round(60_000_000.0 / bpm))
        tick = max(0, int(round(beat * TPQ)))
        self.events.append((tick, 0, b"\xFF\x51\x03" + struct.pack(">I", mpqn)[1:]))

    def program(self, beat: float, ch: int, prog: int):
        tick = max(0, int(round(beat * TPQ)))
        self.events.append((tick, 1, bytes([0xC0 | (ch & 0x0F), prog & 0x7F])))

    def cc(self, beat: float, ch: int, ctrl: int, val: int):
        tick = max(0, int(round(beat * TPQ)))
        self.events.append((tick, 2, bytes([0xB0 | (ch & 0x0F), ctrl & 0x7F, max(0, min(127, int(val)))])))

    def note(self, beat: float, dur_beats: float, ch: int, pitch: int, vel: int, jitter_ticks: int = 0, rng: random.Random = None):
        dt = rng.randint(-jitter_ticks, jitter_ticks) if (rng and jitter_ticks > 0) else 0
        t0 = max(0, int(round(beat * TPQ)) + dt)
        t1 = max(t0 + 20, int(round((beat + dur_beats) * TPQ)) + dt)
        p = max(0, min(127, int(pitch)))
        v = max(1, min(127, int(vel)))
        self.events.append((t0, 4, bytes([0x90 | (ch & 0x0F), p, v])))
        self.events.append((t1, 3, bytes([0x80 | (ch & 0x0F), p, 0])))

    def expr_swell(self, start_beat: float, dur_beats: float, ch: int, v_start: int, v_peak: int, v_end: int, peak_pos: float = 0.45):
        steps = max(4, int(dur_beats * 4))
        for s in range(steps + 1):
            frac = s / steps
            b = start_beat + frac * dur_beats
            if frac <= peak_pos:
                u = frac / max(0.01, peak_pos)
                val = v_start + (v_peak - v_start) * math.sin(u * math.pi * 0.5)
            else:
                u = (frac - peak_pos) / max(0.01, 1.0 - peak_pos)
                val = v_peak + (v_end - v_peak) * (1.0 - math.cos(u * math.pi * 0.5))
            self.cc(b, ch, 11, int(round(val)))

    def serialize(self, end_beat: float) -> bytes:
        end_tick = max(0, int(round(end_beat * TPQ)))
        ev = sorted(self.events, key=lambda x: (x[0], x[1]))
        buf = bytearray()
        cur = 0
        for tick, _, payload in ev:
            if tick < cur:
                tick = cur
            buf.extend(self._vlq(tick - cur))
            buf.extend(payload)
            cur = tick
        if end_tick > cur:
            buf.extend(self._vlq(end_tick - cur))
        else:
            buf.extend(b"\x00")
        buf.extend(b"\xFF\x2F\x00")
        return b"MTrk" + struct.pack(">I", len(buf)) + bytes(buf)


def write_midi(path: str, tracks: list[MidiTrackBuilder], end_beat: float):
    header = b"MThd" + struct.pack(">IHhH", 6, 1, len(tracks), TPQ)
    body = b"".join(t.serialize(end_beat) for t in tracks)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(header + body)
    total_notes = sum(1 for t in tracks for _, pr, pl in t.events if pr == 4 and (pl[0] & 0xF0) == 0x90)
    print(f"Composed {path}: {os.path.getsize(path)} bytes, {len(tracks)} tracks, {total_notes} notes")


def compose_open_mid(dst_path: str):
    """
    'Cradle of Civilizations' — 80 BPM, 22 bars (88 beats = 66.0s), D Dorian -> Epic Brass Anthem -> Seamless Loop.
    Channels:
      0: Orchestral Harp (46)
      1: Santur / Dulcimer (15)
      2: English Horn / Duduk (69)
      3: Shakuhachi / Ancient Flute (77)
      4: String Ensemble 1 (48)
      5: French Horns (60)
      6: Choir Aahs (52)
      7: Pizzicato Strings & Contrabass (43 / 45)
      8: Timpani & Taiko (116 / 47)
      9: Orchestral / World Percussion (Bank 128, Prog 0)
      10: Tubular Bells (14)
    """
    rng = random.Random(10001)
    meta = MidiTrackBuilder("Conductor")
    meta.tempo(0, 80.0)
    meta.tempo(48, 82.0)  # subtle majestic push in anthem section
    meta.tempo(72, 79.0)  # gentle breadth into loop coda

    t_harp = MidiTrackBuilder("Ancient Harp")
    t_santur = MidiTrackBuilder("Santur")
    t_duduk = MidiTrackBuilder("Duduk (English Horn)")
    t_flute = MidiTrackBuilder("Shakuhachi")
    t_str = MidiTrackBuilder("Strings")
    t_horn = MidiTrackBuilder("French Horns")
    t_choir = MidiTrackBuilder("Ancient Choir")
    t_bass = MidiTrackBuilder("Contrabass")
    t_taiko = MidiTrackBuilder("Taiko & Timpani")
    t_perc = MidiTrackBuilder("World Percussion")
    t_bell = MidiTrackBuilder("Bronze Bells")

    setups = [
        (t_harp, 0, 46, 108, 42),
        (t_santur, 1, 15, 98, 86),
        (t_duduk, 2, 69, 114, 72),
        (t_flute, 3, 77, 106, 54),
        (t_str, 4, 48, 104, 64),
        (t_horn, 5, 60, 112, 48),
        (t_choir, 6, 52, 98, 64),
        (t_bass, 7, 43, 108, 64),
        (t_taiko, 8, 116, 112, 64),
        (t_perc, 9, 0, 102, 64),
        (t_bell, 10, 14, 96, 78),
    ]
    for tr, ch, prog, vol, pan in setups:
        tr.program(0, ch, prog)
        tr.cc(0, ch, 7, vol)
        tr.cc(0, ch, 10, pan)
        tr.cc(0, ch, 11, 110)

    # Chord progression per 4-beat bar across 22 bars:
    # Bars 0..3 (Intro): Dm9, Dm(add4), C6/D, Dm
    # Bars 4..11 (Duduk Theme A): Dm, C, G/B, Dm | Dm, F, C, Asus4->A
    # Bars 12..17 (Anthem Climax): Dm, Bb, F, C | Gm7, Dm/F, Asus4, A
    # Bars 18..21 (Mystic Coda): Dm, C/D, Gm/D, Dm
    chords = [
        # Intro (0..3)
        (38, [50, 57, 62, 64, 69]),
        (38, [50, 57, 60, 65, 69]),
        (38, [50, 55, 60, 64, 67]),
        (38, [50, 57, 62, 65, 69]),
        # Theme A (4..11)
        (38, [50, 57, 62, 65, 69]),
        (36, [48, 55, 60, 64, 67]),
        (35, [47, 55, 59, 62, 67]),
        (38, [50, 57, 62, 65, 69]),
        (38, [50, 57, 62, 65, 72]),
        (41, [53, 60, 65, 69, 72]),
        (36, [48, 55, 60, 64, 67]),
        (33, [45, 52, 57, 62, 64]),
        # Anthem B (12..17)
        (38, [50, 57, 62, 65, 69]),
        (34, [46, 53, 58, 62, 65]),
        (41, [53, 60, 65, 69, 72]),
        (36, [48, 55, 60, 64, 67]),
        (31, [43, 50, 55, 58, 62]),
        (33, [45, 52, 57, 61, 64]),
        # Coda (18..21)
        (38, [50, 57, 62, 65, 69]),
        (38, [50, 55, 60, 64, 67]),
        (38, [50, 55, 58, 62, 67]),
        (38, [50, 57, 62, 65, 69]),
    ]

    # Harp flowing ancient ostinato + Santur sparkle + Bass + Percussion
    arp_pattern = [
        (0.0, 0, 74), (0.5, 1, 66), (1.0, 2, 72), (1.5, 3, 68),
        (2.0, 4, 78), (2.5, 3, 64), (3.0, 2, 70), (3.5, 1, 62),
    ]
    for bar, (root, notes) in enumerate(chords):
        b0 = bar * 4.0
        # Deep Contrabass & String pads
        bass_vel = 68 if bar < 4 else (92 if 12 <= bar <= 17 else 76)
        t_bass.note(b0, 3.8, 7, root, bass_vel, 4, rng)
        t_bass.expr_swell(b0, 3.8, 7, 78, 112, 82)

        if bar >= 2:
            str_vel = 64 if bar < 12 else (90 if bar <= 17 else 66)
            for p in notes[:3]:
                t_str.note(b0, 3.9, 4, p, str_vel + rng.randint(-4, 4), 8, rng)
            t_str.expr_swell(b0, 3.9, 4, 72, 115 if 12 <= bar <= 17 else 96, 76)

        # Harp ostinato
        for off, idx, vbase in arp_pattern:
            if bar == 21 and off >= 2.5:
                continue
            v = vbase + (10 if 12 <= bar <= 17 else 0) + rng.randint(-5, 5)
            t_harp.note(b0 + off, 0.95, 0, notes[idx], v, 7, rng)

        # Santur syncopated answers on beats 1.5, 3.0, 3.75
        if 1 <= bar <= 20:
            t_santur.note(b0 + 1.5, 0.7, 1, notes[4] + 12 if bar % 4 == 3 else notes[3], 64 + rng.randint(-5, 5), 8, rng)
            if bar % 2 == 1:
                t_santur.note(b0 + 3.0, 0.5, 1, notes[2], 58 + rng.randint(-4, 4), 8, rng)
                t_santur.note(b0 + 3.5, 0.5, 1, notes[4], 62 + rng.randint(-4, 4), 8, rng)

        # World Percussion & Taiko Heartbeat
        # GM Drum map: 35/36 Bass Drum, 64 Low Conga, 63 Open Hi Conga, 62 Mute Conga, 70 Maracas/Shaker, 55 Splash/Cymbal
        taiko_vel = 78 if bar < 4 else (104 if 12 <= bar <= 17 else 86)
        t_taiko.note(b0 + 0.0, 1.2, 8, root + 12, taiko_vel, 3, rng)
        if bar < 21:
            t_taiko.note(b0 + 2.5, 0.8, 8, root + 7, taiko_vel - 16, 5, rng)
        if 4 <= bar <= 19:
            for s_off in [0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5]:
                sv = 48 if (s_off % 1.0 == 0.0) else 36
                t_perc.note(b0 + s_off, 0.25, 9, 70, sv + rng.randint(-4, 4), 6, rng)
            t_perc.note(b0 + 1.0, 0.4, 9, 64, 68 + rng.randint(-5, 5), 6, rng)
            t_perc.note(b0 + 2.0, 0.35, 9, 62, 58 + rng.randint(-5, 5), 6, rng)
            t_perc.note(b0 + 3.0, 0.45, 9, 63, 72 + rng.randint(-5, 5), 6, rng)
            if bar % 4 == 3:
                t_perc.note(b0 + 3.5, 0.35, 9, 64, 70, 5, rng)
                t_perc.note(b0 + 3.75, 0.25, 9, 63, 76, 5, rng)

    # Duduk (English Horn) Solo Melody — Bars 4..11 (beats 16..48)
    duduk_melody = [
        # Phrase 1 (bars 4..7): expressive Dorian call
        (16.0, 1.5, 62, 92), (17.5, 0.5, 64, 84), (18.0, 1.5, 65, 96), (19.5, 0.5, 67, 88),
        (20.0, 2.0, 69, 102), (22.0, 1.0, 67, 90), (23.0, 1.0, 64, 84),
        (24.0, 1.5, 67, 94), (25.5, 0.5, 65, 86), (26.0, 1.0, 64, 88), (27.0, 1.0, 62, 82),
        (28.0, 3.2, 62, 94),
        # Phrase 2 (bars 8..11): climbs to B-natural Dorian sixth & A dominant suspense
        (32.0, 1.0, 62, 90), (33.0, 1.0, 65, 94), (34.0, 1.5, 69, 102), (35.5, 0.5, 71, 96),
        (36.0, 2.0, 72, 106), (38.0, 1.0, 69, 94), (39.0, 1.0, 65, 88),
        (40.0, 1.5, 67, 98), (41.5, 0.5, 69, 94), (42.0, 1.5, 64, 90), (43.5, 0.5, 62, 84),
        (44.0, 2.0, 64, 96), (46.0, 1.8, 61, 92),  # C# Picardy leading tone on A major!
    ]
    for b, dur, p, v in duduk_melody:
        t_duduk.note(b, dur * 0.96, 2, p, v, 8, rng)
        if dur >= 1.5:
            t_duduk.expr_swell(b, dur * 0.95, 2, 82, 118, 86)

    # Shakuhachi / Ancient Flute counter-echoes (bars 7, 11, and Coda 18..21)
    flute_notes = [
        (29.0, 1.0, 69, 78), (30.0, 1.5, 71, 84), (31.5, 0.5, 69, 74),
        (46.0, 1.8, 69, 82),
        # Coda (bars 18..21 = beats 72..88)
        (72.0, 2.0, 74, 88), (74.0, 1.5, 72, 82), (75.5, 0.5, 69, 76),
        (76.0, 2.5, 67, 84), (78.5, 1.5, 65, 78),
        (80.0, 2.5, 64, 80), (82.5, 1.5, 62, 74),
        (84.0, 3.4, 62, 78),
    ]
    for b, dur, p, v in flute_notes:
        t_flute.note(b, dur * 0.95, 3, p, v, 8, rng)
        t_flute.expr_swell(b, dur * 0.95, 3, 76, 108, 72)

    # Noble French Horns + Choir + Tubular Bells Anthem — Bars 12..17 (beats 48..72)
    horn_anthem = [
        (48.0, 1.5, [62, 69], 104), (49.5, 0.5, [64, 72], 96), (50.0, 2.0, [65, 74], 110),
        (52.0, 2.5, [62, 70], 106), (54.5, 1.5, [65, 74], 104),
        (56.0, 2.0, [69, 77], 114), (58.0, 1.0, [65, 74], 104), (59.0, 1.0, [62, 69], 98),
        (60.0, 2.5, [64, 72], 108), (62.5, 1.5, [60, 67], 96),
        (64.0, 1.5, [58, 67], 102), (65.5, 0.5, [60, 69], 98), (66.0, 2.0, [62, 70], 106),
        (68.0, 2.0, [64, 69], 110), (70.0, 1.9, [61, 69], 106),
    ]
    for b, dur, pitches, v in horn_anthem:
        for p in pitches:
            t_horn.note(b, dur * 0.96, 5, p, v, 6, rng)
        t_horn.expr_swell(b, dur * 0.95, 5, 84, 120, 88)

    for bar in range(12, 18):
        b0 = bar * 4.0
        _, cnotes = chords[bar]
        for p in cnotes[1:4]:
            t_choir.note(b0, 3.85, 6, p + 12 if p < 58 else p, 82, 8, rng)
        t_choir.expr_swell(b0, 3.85, 6, 70, 110, 74)

    # Tubular bell accents at Anthem entry (beat 48), peak (beat 56), and Coda entry (beat 72)
    for b, p, v in [(48.0, 74, 88), (56.0, 77, 92), (72.0, 74, 80)]:
        t_bell.note(b, 3.5, 10, p, v, 3, rng)

    write_midi(
        dst_path,
        [meta, t_harp, t_santur, t_duduk, t_flute, t_str, t_horn, t_choir, t_bass, t_taiko, t_perc, t_bell],
        end_beat=88.0,
    )


def compose_music1_mid(dst_path: str):
    """
    'Floodplains of the Nile' — ~90 BPM, 64 bars (256 beats ~= 2m51s), 5 distinct evolving sections:
      I.   Bars  0..7  ( 0..32):  Morning Mist on the River (Harp, Kalimba, Bass, Breathy Flute, Shakers)
      II.  Bars  8..23 (32..96):  Stone & Timber Settlement (Oboe & Flute Dorian melody, Nylon Lute, Pizzicato, Hand Drums)
      III. Bars 24..35 (96..144): Sun Over Limestone Pillars (F Lydian / C Major modulation, French Horns, Strings, Marimba)
      IV.  Bars 36..47 (144..192): Caravan & Bronze Forge (A Phrygian Dominant / Hijaz tension, Duduk, Santur, Driving Taiko/Congas)
      V.   Bars 48..63 (192..256): Grand Dorian Return & River Sunset Coda
    """
    rng = random.Random(20002)
    meta = MidiTrackBuilder("Conductor")
    meta.tempo(0, 88.0)
    meta.tempo(32, 91.0)
    meta.tempo(96, 94.0)
    meta.tempo(144, 96.0)
    meta.tempo(192, 92.0)
    meta.tempo(236, 84.0)

    t_harp = MidiTrackBuilder("Harp")
    t_lute = MidiTrackBuilder("Nylon Oud & Santur")
    t_kal = MidiTrackBuilder("Kalimba & Marimba")
    t_flute = MidiTrackBuilder("Shakuhachi Flute")
    t_reed = MidiTrackBuilder("English Horn / Duduk")
    t_horn = MidiTrackBuilder("French Horns")
    t_str = MidiTrackBuilder("String Ensemble")
    t_cello = MidiTrackBuilder("Cello Drone")
    t_bass = MidiTrackBuilder("Acoustic Bass")
    t_perc = MidiTrackBuilder("World Percussion")
    t_taiko = MidiTrackBuilder("Taiko & Melodic Tom")

    setups = [
        (t_harp, 0, 46, 102, 40),
        (t_lute, 1, 24, 98, 86),
        (t_kal, 2, 108, 96, 76),
        (t_flute, 3, 77, 110, 50),   # 77 = Shakuhachi (breathy ancient bamboo flute)
        (t_reed, 4, 69, 108, 76),    # 69 = English Horn (warm ancient duduk-like reed)
        (t_horn, 5, 60, 106, 46),
        (t_str, 6, 48, 98, 64),
        (t_cello, 7, 42, 92, 74),    # 42 = Cello warm modal pedal/counter-drone
        (t_bass, 8, 32, 106, 64),
        (t_perc, 9, 0, 102, 64),
        (t_taiko, 10, 116, 104, 64),
    ]
    for tr, ch, prog, vol, pan in setups:
        tr.program(0, ch, prog)
        tr.cc(0, ch, 7, vol)
        tr.cc(0, ch, 10, pan)
        tr.cc(0, ch, 11, 108)

    # Define harmonic progression for all 64 bars
    sec1 = [  # 8 bars D Dorian intro
        (38, [50, 57, 62, 65, 69]), (38, [50, 57, 64, 67, 71]),
        (36, [48, 55, 60, 64, 67]), (38, [50, 57, 62, 65, 69]),
        (38, [50, 57, 62, 65, 69]), (31, [43, 55, 59, 62, 67]),
        (36, [48, 55, 60, 64, 67]), (38, [50, 57, 62, 65, 69]),
    ]
    sec2_half = [  # 8 bars x 2 = 16 bars D Dorian groove
        (38, [50, 57, 62, 65, 69]), (36, [48, 55, 60, 64, 67]),
        (31, [43, 50, 59, 62, 67]), (38, [50, 57, 62, 65, 69]),
        (41, [53, 60, 65, 69, 72]), (36, [48, 55, 60, 64, 67]),
        (31, [43, 50, 59, 62, 67]), (33, [45, 52, 57, 61, 64]),
    ]
    sec3 = [  # 12 bars F Lydian / C Major uplifting vista
        (41, [53, 60, 65, 69, 72]), (36, [48, 55, 60, 64, 67]),
        (38, [50, 57, 62, 65, 69]), (36, [48, 55, 60, 64, 67]),
        (41, [53, 60, 65, 69, 72]), (43, [55, 62, 67, 71, 74]),
        (38, [50, 57, 62, 65, 69]), (33, [45, 52, 57, 60, 64]),
        (34, [46, 53, 58, 62, 65]), (41, [53, 60, 65, 69, 72]),
        (36, [48, 55, 60, 64, 67]), (33, [45, 52, 57, 61, 64]),
    ]
    sec4 = [  # 12 bars A Phrygian Dominant (Hijaz: A Bb C# D E F G)
        (33, [45, 52, 57, 61, 64]), (34, [46, 53, 58, 62, 65]),
        (33, [45, 52, 57, 61, 64]), (31, [43, 50, 55, 58, 62]),
        (33, [45, 52, 57, 61, 64]), (34, [46, 53, 58, 62, 65]),
        (38, [50, 57, 62, 65, 69]), (33, [45, 52, 57, 61, 64]),
        (34, [46, 53, 58, 62, 65]), (31, [43, 50, 55, 58, 62]),
        (34, [46, 53, 58, 62, 65]), (33, [45, 52, 57, 61, 64]),
    ]
    sec5 = sec2_half + [  # 8 bars Grand Return + 8 bars River Sunset Coda
        (38, [50, 57, 62, 65, 69]), (36, [48, 55, 60, 64, 67]),
        (31, [43, 55, 59, 62, 67]), (38, [50, 57, 62, 65, 69]),
        (38, [50, 57, 62, 64, 69]), (38, [50, 55, 60, 64, 67]),
        (38, [50, 57, 62, 65, 69]), (38, [50, 57, 62, 69, 74]),
    ]
    chords = sec1 + sec2_half + sec2_half + sec3 + sec4 + sec5
    assert len(chords) == 64

    # Instrument patch switches across sections for authentic timbral variety
    t_kal.program(96, 2, 12)    # Marimba in Section III
    t_lute.program(144, 1, 15)  # Santur/Dulcimer in Section IV Hijaz bridge
    t_reed.program(144, 4, 69)  # Duduk (English Horn) in Section IV
    t_lute.program(192, 1, 24)  # Nylon Oud/Lute returns in Section V
    t_reed.program(192, 4, 69)  # Warm English Horn / Duduk continues in Section V
    t_kal.program(224, 2, 108)  # Kalimba returns in Coda

    for bar, (root, notes) in enumerate(chords):
        b0 = bar * 4.0
        in_intro = bar < 8
        in_s2 = 8 <= bar < 24
        in_s3 = 24 <= bar < 36
        in_s4 = 36 <= bar < 48
        in_climax = 48 <= bar < 56
        in_coda = bar >= 56

        # 1. Bass groove
        if in_intro or in_coda:
            if bar < 63:
                t_bass.note(b0, 2.4, 8, root, 68, 5, rng)
                t_bass.note(b0 + 2.5, 1.3, 8, root + 7, 58, 6, rng)
            else:
                t_bass.note(b0, 3.8, 8, root, 64, 4, rng)
        else:
            t_bass.note(b0 + 0.0, 1.4, 8, root, 84, 4, rng)
            t_bass.note(b0 + 1.5, 0.45, 8, root + 7, 68, 6, rng)
            t_bass.note(b0 + 2.0, 0.9, 8, root, 78, 5, rng)
            t_bass.note(b0 + 3.0, 0.9, 8, root + (12 if bar % 2 == 1 else 7), 74, 5, rng)

        # 2. Harp & Lute/Santur interlocking patterns
        if not in_s4:
            for step, idx, vel in [(0.0, 0, 72), (0.5, 1, 62), (1.0, 2, 70), (1.5, 3, 64), (2.0, 4, 74), (2.5, 2, 60), (3.0, 3, 68), (3.5, 1, 58)]:
                if bar == 63 and step > 2.0:
                    continue
                t_harp.note(b0 + step, 0.85, 0, notes[idx], vel + rng.randint(-5, 5), 7, rng)

        if in_s2 or in_climax:
            # Sparse, atmospheric Nylon Oud syncopations (no bouncy folk strumming)
            for step, idx, vel in [(0.0, 1, 68), (1.5, 3, 72), (2.75, 2, 64), (3.5, 1, 58)]:
                t_lute.note(b0 + step, 0.75, 1, notes[idx], vel + rng.randint(-4, 4), 8, rng)
            # Warm Cello modal drone & fifth swell underneath
            t_cello.note(b0, 3.85, 7, notes[0], (72 if in_climax else 62) + rng.randint(-3, 3), 6, rng)
            if bar % 2 == 1:
                t_cello.note(b0 + 2.0, 1.85, 7, notes[1], 58 + rng.randint(-3, 3), 7, rng)
            t_cello.expr_swell(b0, 3.85, 7, 68, 98 if in_climax else 88, 70)

        if in_intro or in_s2 or in_coda:
            # Kalimba polyrhythmic river droplets (softer & sparser during Section II)
            kal_steps = [(1.5, 4), (3.5, 3)] if in_s2 else [(0.5, 4), (1.5, 3), (2.75, 4), (3.5, 2)]
            for step, idx in kal_steps:
                if bar < 63:
                    t_kal.note(b0 + step, 0.65, 2, notes[idx] + (0 if in_s2 else 12), 56 + rng.randint(-5, 5), 8, rng)
        elif in_s3:
            # Marimba warm rolling 8ths
            for step, idx in [(0.0, 1), (0.5, 2), (1.0, 3), (1.5, 2), (2.0, 4), (2.5, 3), (3.0, 2), (3.5, 1)]:
                t_kal.note(b0 + step, 0.45, 2, notes[idx], 74 + rng.randint(-5, 5), 6, rng)
        elif in_s4:
            # Santur fast Middle-Eastern tremolo/ostinato
            for step, idx, vel in [
                (0.0, 0, 82), (0.25, 0, 64), (0.5, 2, 76), (1.0, 3, 84),
                (1.5, 2, 74), (2.0, 4, 86), (2.5, 3, 78), (3.0, 2, 80), (3.5, 1, 72),
            ]:
                t_lute.note(b0 + step, 0.45, 1, notes[idx], vel + rng.randint(-5, 5), 6, rng)

        # 3. Warm Strings pad in Sections III, IV (second half), and V Climax
        if in_s3 or (in_s4 and bar >= 42) or in_climax or (in_coda and bar < 60):
            svel = 78 if in_climax else 68
            for p in notes[1:4]:
                t_str.note(b0, 3.85, 6, p, svel + rng.randint(-4, 4), 8, rng)
            t_str.expr_swell(b0, 3.85, 6, 70, 108 if in_climax else 94, 74)

        # 4. World Percussion Groove
        if bar == 63:
            t_taiko.note(b0, 2.5, 10, root + 12, 70, 3, rng)
            continue

        # Shakers (70) & Woodblock/Clave (76/77)
        for s_off in [0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5]:
            if in_coda and bar >= 60 and s_off % 1.0 != 0.0:
                continue
            sv = (54 if s_off % 1.0 == 0 else 40) + (8 if in_s4 or in_climax else 0)
            t_perc.note(b0 + s_off, 0.2, 9, 70, sv + rng.randint(-4, 4), 6, rng)

        if not in_intro and not (in_coda and bar >= 60):
            # Darbuka / Conga groove: DUM - tek - ka - DUM - tek
            t_perc.note(b0 + 0.0, 0.4, 9, 64, 82 + rng.randint(-4, 4), 4, rng)
            t_perc.note(b0 + 0.75, 0.25, 9, 62, 60 + rng.randint(-5, 5), 6, rng)
            t_perc.note(b0 + 1.5, 0.35, 9, 63, 76 + rng.randint(-4, 4), 5, rng)
            t_perc.note(b0 + 2.0, 0.4, 9, 64, 74 + rng.randint(-4, 4), 5, rng)
            t_perc.note(b0 + 3.0, 0.4, 9, 63, 80 + rng.randint(-4, 4), 5, rng)
            if in_s4 or in_climax or (bar % 4 == 3):
                t_perc.note(b0 + 3.5, 0.25, 9, 62, 68, 5, rng)
                t_perc.note(b0 + 3.75, 0.25, 9, 63, 78, 5, rng)

        if in_s4 or in_climax:
            t_taiko.note(b0 + 0.0, 0.9, 10, root + 12, 92, 4, rng)
            t_taiko.note(b0 + 1.5, 0.6, 10, root + 19, 76, 5, rng)
            t_taiko.note(b0 + 2.5, 0.7, 10, root + 12, 82, 5, rng)

    # --- Melodies & Counter-Melodies ---
    # Section I (beats 8..31): Breathy Flute morning call
    intro_flute = [
        (8.0, 2.0, 69, 82), (10.0, 1.5, 72, 86), (11.5, 0.5, 71, 78),
        (12.0, 3.2, 69, 84),
        (20.0, 1.5, 74, 88), (21.5, 0.5, 72, 82), (22.0, 1.5, 69, 84), (23.5, 0.5, 67, 78),
        (24.0, 2.5, 64, 82), (26.5, 1.5, 65, 80), (28.0, 3.4, 62, 84),
    ]
    for b, d, p, v in intro_flute:
        t_flute.note(b, d * 0.95, 3, p, v, 8, rng)
        t_flute.expr_swell(b, d * 0.95, 3, 74, 106, 72)

    # Section II (beats 32..96) & Section V Return (beats 192..224): Main Dorian Theme!
    # Unhurried, evocative ancient phrases with breathing space:
    #   32..64:  Breathy Shakuhachi bamboo flute lead with soft Duduk sighs
    #   64..96:  Warm Duduk / English Horn lead with gentle mid-register Shakuhachi counter-phrases
    #   192..224: Grand Dorian Return (Duduk + Shakuhachi + noble French Horns)
    main_theme_8bars = [
        # Bar 0..1: D -> F -> A -> B-natural Dorian sixth, settling warmly on G
        (0.0, 1.5, 62, 90), (1.5, 0.5, 65, 84), (2.0, 2.0, 69, 98),
        (4.0, 1.5, 71, 94), (5.5, 0.5, 69, 86), (6.0, 1.8, 67, 88),
        # Bar 2..3: Gentle descent with open breathing space in bar 3
        (8.0, 1.5, 67, 90), (9.5, 0.5, 69, 88), (10.0, 1.5, 65, 92), (11.5, 0.5, 64, 84),
        (12.0, 3.2, 62, 90),
        # Bar 4..5: Rising over F -> C to mystical D5 and lingering on C5 -> G4
        (16.0, 1.5, 65, 90), (17.5, 0.5, 69, 92), (18.0, 2.0, 74, 100),
        (20.0, 2.0, 72, 96), (22.0, 1.8, 67, 88),
        # Bar 6..7: Modal Dorian cadence into A Phrygian/Picardy C# suspense
        (24.0, 1.5, 71, 92), (25.5, 0.5, 69, 86), (26.0, 1.5, 67, 88), (27.5, 0.5, 65, 82),
        (28.0, 2.0, 64, 92), (30.0, 1.8, 61, 88),
    ]
    counter_echoes_8bars = [
        (6.5, 1.4, 74, 76),
        (13.5, 1.2, 69, 78), (14.75, 1.1, 67, 72),
        (22.5, 1.4, 74, 78),
        (30.0, 1.8, 69, 80),
    ]
    for base_b, mode in [(32.0, "flute"), (64.0, "duduk_duet"), (192.0, "grand")]:
        for off, d, p, v in main_theme_8bars:
            b = base_b + off
            if mode == "flute":
                t_flute.note(b, d * 0.96, 3, p + 12 if p < 64 else p, v, 8, rng)
                if d >= 1.5:
                    t_flute.expr_swell(b, d * 0.95, 3, 76, 112, 78)
            elif mode == "duduk_duet":
                t_reed.note(b, d * 0.96, 4, p, v + 2, 7, rng)
                if d >= 1.5:
                    t_reed.expr_swell(b, d * 0.95, 4, 80, 116, 84)
            else:  # grand
                t_reed.note(b, d * 0.96, 4, p, v + 6, 7, rng)
                t_reed.expr_swell(b, d * 0.95, 4, 84, 120, 86)
                t_flute.note(b, d * 0.95, 3, p, v - 4, 8, rng)
                if off in (0.0, 4.0, 8.0, 12.0, 16.0, 20.0, 24.0, 28.0):
                    t_horn.note(b, 2.9, 5, p - (12 if p >= 67 else 0), 92, 6, rng)
        if mode in ("flute", "duduk_duet"):
            for off, d, cp, cv in counter_echoes_8bars:
                cb = base_b + off
                target_tr, ch = (t_reed, 4) if mode == "flute" else (t_flute, 3)
                target_tr.note(cb, d * 0.95, ch, cp - (12 if mode == "flute" and cp > 70 else 0), cv, 8, rng)
                target_tr.expr_swell(cb, d * 0.95, ch, 70, 102, 70)

    # Section III (beats 96..144): Soaring French Horn & Flute Lydian Vista
    lydian_mel = [
        (96.0, 2.0, 69, 98), (98.0, 1.0, 72, 100), (99.0, 1.0, 74, 102),
        (100.0, 2.5, 76, 106), (102.5, 1.5, 72, 96),
        (104.0, 1.5, 74, 100), (105.5, 0.5, 72, 92), (106.0, 2.0, 69, 96),
        (108.0, 3.5, 67, 94),
        (112.0, 2.0, 69, 98), (114.0, 1.0, 72, 102), (115.0, 1.0, 76, 106),
        (116.0, 2.5, 79, 110), (118.5, 1.5, 74, 100),
        (120.0, 2.0, 77, 106), (122.0, 1.0, 76, 100), (123.0, 1.0, 74, 96),
        (124.0, 3.5, 72, 98),
        (128.0, 1.5, 70, 98), (129.5, 0.5, 72, 94), (130.0, 2.0, 74, 102),
        (132.0, 2.0, 72, 100), (134.0, 2.0, 69, 96),
        (136.0, 2.5, 67, 98), (138.5, 1.5, 64, 92),
        (140.0, 3.6, 69, 102),
    ]
    for b, d, p, v in lydian_mel:
        t_horn.note(b, d * 0.95, 5, p - 12, v, 6, rng)
        t_horn.expr_swell(b, d * 0.95, 5, 80, 114, 82)
        t_flute.note(b, d * 0.95, 3, p, v - 6, 8, rng)

    # Section IV (beats 144..192): Exotic A Phrygian Dominant / Hijaz Duduk Solo
    hijaz_mel = [
        (144.0, 1.5, 64, 98), (145.5, 0.5, 65, 92), (146.0, 1.0, 64, 94), (147.0, 1.0, 61, 92),
        (148.0, 1.5, 62, 96), (149.5, 0.5, 64, 92), (150.0, 2.0, 65, 100),
        (152.0, 1.0, 64, 96), (153.0, 0.5, 61, 90), (153.5, 0.5, 62, 92), (154.0, 2.0, 57, 94),
        (156.0, 2.0, 58, 92), (158.0, 1.8, 57, 90),
        (160.0, 1.0, 64, 98), (161.0, 1.0, 65, 100), (162.0, 1.5, 69, 106), (163.5, 0.5, 67, 98),
        (164.0, 1.5, 65, 102), (165.5, 0.5, 64, 96), (166.0, 2.0, 62, 98),
        (168.0, 1.5, 69, 106), (169.5, 0.5, 70, 102), (170.0, 1.0, 69, 104), (171.0, 1.0, 65, 96),
        (172.0, 3.5, 64, 102),
        (176.0, 1.5, 65, 100), (177.5, 0.5, 64, 94), (178.0, 2.0, 62, 96),
        (180.0, 1.5, 64, 98), (181.5, 0.5, 62, 92), (182.0, 2.0, 58, 94),
        (184.0, 2.0, 62, 98), (186.0, 2.0, 65, 102),
        (188.0, 3.6, 64, 106),
    ]
    for b, d, p, v in hijaz_mel:
        t_reed.note(b, d * 0.96, 4, p, v, 7, rng)
        if d >= 1.5:
            t_reed.expr_swell(b, d * 0.95, 4, 82, 118, 86)

    # Section V Coda (beats 224..256): Peaceful river sunset flute farewell
    coda_flute = [
        (224.0, 2.5, 74, 86), (226.5, 1.5, 72, 80),
        (228.0, 3.0, 69, 82), (231.0, 1.0, 67, 74),
        (232.0, 2.5, 65, 80), (234.5, 1.5, 64, 74),
        (236.0, 3.5, 62, 78),
        (242.0, 2.0, 69, 74), (244.0, 3.5, 74, 76),
        (248.0, 6.0, 62, 70),
    ]
    for b, d, p, v in coda_flute:
        t_flute.note(b, d * 0.95, 3, p, v, 8, rng)
        t_flute.expr_swell(b, d * 0.95, 3, 70, 98, 64)

    write_midi(
        dst_path,
        [meta, t_harp, t_lute, t_kal, t_flute, t_reed, t_horn, t_str, t_cello, t_bass, t_perc, t_taiko],
        end_beat=256.0,
    )


def _build_ancient_journey(
    dst_path: str,
    seed: int,
    bpms: tuple[float, float, float, float, float, float],
    palette: dict,
    groove_style: str,
    chords_60: list[tuple[int, list[int]]],
    intro_mel: list[tuple[float, float, int, int]],
    theme_a_8bars: list[tuple[float, float, int, int]],
    counter_a_8bars: list[tuple[float, float, int, int]],
    vista_b_12bars: list[tuple[float, float, int, int]],
    bridge_c_12bars: list[tuple[float, float, int, int]],
    coda_mel: list[tuple[float, float, int, int]],
):
    """
    60-bar (240-beat, ~2m40s-3m05s) 5-section ancient-world gameplay composition engine
    where each track brings its own distinct tempo map, modal chord progression,
    instrument palette, rhythmic groove pattern, and handcrafted melodies:
      I.   Bars  0..7  (  0..32):  Atmospheric Intro (32 beats)
      II.  Bars  8..23 ( 32..96):  Primary Modal Theme A1 (Lead 1) + A2 (Lead 2 + Counter) (64 beats)
      III. Bars 24..35 ( 96..144): Modulation / Sunlit Vista Section B (48 beats)
      IV.  Bars 36..47 (144..192): Dramatic Caravan / Forge / Ceremonial Bridge C (48 beats)
      V.   Bars 48..59 (192..240): Grand Thematic Return (48..55) + Sunset Coda (56..59) (48 beats)
    """
    assert len(chords_60) == 60
    rng = random.Random(seed)
    meta = MidiTrackBuilder("Conductor")
    for beat_pt, bpm in zip([0, 32, 96, 144, 192, 224], bpms):
        meta.tempo(beat_pt, bpm)

    t_pluck1 = MidiTrackBuilder("Primary Pluck")
    t_pluck2 = MidiTrackBuilder("Secondary Pluck")
    t_mallet = MidiTrackBuilder("Mallet / Bell")
    t_wind1 = MidiTrackBuilder("Lead Wind 1")
    t_wind2 = MidiTrackBuilder("Lead Wind 2")
    t_horn = MidiTrackBuilder("Horns / Brass")
    t_str = MidiTrackBuilder("Strings / Choir")
    t_drone = MidiTrackBuilder("Cello / Drone")
    t_bass = MidiTrackBuilder("Deep Bass")
    t_perc = MidiTrackBuilder("World Percussion")
    t_taiko = MidiTrackBuilder("Taiko / Timpani")

    setups = [
        (t_pluck1, 0, palette["pluck1"], 100, 38),
        (t_pluck2, 1, palette["pluck2"], 96, 88),
        (t_mallet, 2, palette["mallet"], 94, 76),
        (t_wind1,  3, palette["wind1"],  108, 50),
        (t_wind2,  4, palette["wind2"],  108, 76),
        (t_horn,   5, palette["horn"],   104, 46),
        (t_str,    6, palette["str"],    96, 64),
        (t_drone,  7, palette["drone"],  92, 72),
        (t_bass,   8, palette["bass"],   106, 64),
        (t_perc,   9, 0,                 100, 64),
        (t_taiko,  10, palette["taiko"], 102, 64),
    ]
    for tr, ch, prog, vol, pan in setups:
        tr.program(0, ch, prog)
        tr.cc(0, ch, 7, vol)
        tr.cc(0, ch, 10, pan)
        tr.cc(0, ch, 11, 106)

    if "bridge_pluck2" in palette:
        t_pluck2.program(144, 1, palette["bridge_pluck2"])
        t_pluck2.program(192, 1, palette["pluck2"])
    if "vista_mallet" in palette:
        t_mallet.program(96, 2, palette["vista_mallet"])
        t_mallet.program(224, 2, palette["mallet"])

    for bar, (root, notes) in enumerate(chords_60):
        b0 = bar * 4.0
        in_intro = bar < 8
        in_s2 = 8 <= bar < 24
        in_s3 = 24 <= bar < 36
        in_s4 = 36 <= bar < 48
        in_climax = 48 <= bar < 56
        in_coda = bar >= 56
        last_bar = bar == 59

        # 1. Bass & Drone foundation
        if last_bar:
            t_bass.note(b0, 3.8, 8, root, 62, 4, rng)
            t_drone.note(b0, 3.8, 7, notes[0], 58, 5, rng)
        elif groove_style == "indus_drone":
            # Hypnotic Vedic tonic-fifth tambura pedal
            t_bass.note(b0, 1.9, 8, root, 76 if not in_intro else 64, 4, rng)
            t_bass.note(b0 + 2.0, 1.85, 8, root + 7, 68 if not in_intro else 56, 5, rng)
            t_drone.note(b0, 3.85, 7, notes[0], 64, 6, rng)
            t_drone.expr_swell(b0, 3.85, 7, 66, 92, 68)
        elif groove_style == "babylon_332" and not (in_intro or in_coda):
            # Asymmetric 3+3+2 (0.0, 1.5, 3.0) Mesopotamian pulse
            t_bass.note(b0 + 0.0, 1.35, 8, root, 84, 4, rng)
            t_bass.note(b0 + 1.5, 1.35, 8, root, 78, 5, rng)
            t_bass.note(b0 + 3.0, 0.90, 8, root + 7, 74, 5, rng)
        elif groove_style == "roman_march" and not (in_intro or in_coda):
            t_bass.note(b0 + 0.0, 0.9, 8, root, 86, 4, rng)
            t_bass.note(b0 + 1.0, 0.9, 8, root + 7, 72, 4, rng)
            t_bass.note(b0 + 2.0, 0.9, 8, root, 82, 4, rng)
            t_bass.note(b0 + 3.0, 0.9, 8, root + (12 if bar % 2 == 1 else 7), 76, 4, rng)
        else:
            t_bass.note(b0, 2.3, 8, root, 68 if (in_intro or in_coda) else 80, 5, rng)
            t_bass.note(b0 + 2.5, 1.35, 8, root + 7, 58 if (in_intro or in_coda) else 70, 5, rng)

        if (in_s2 or in_climax) and groove_style != "indus_drone":
            t_drone.note(b0, 3.85, 7, notes[0], 64 if in_s2 else 74, 6, rng)
            if bar % 2 == 1:
                t_drone.note(b0 + 2.0, 1.85, 7, notes[1], 58, 6, rng)
            t_drone.expr_swell(b0, 3.85, 7, 68, 96, 70)

        # 2. Pluck & Arpeggio textures (distinct per groove_style!)
        if groove_style == "waves_6_8":
            # Mediterranean rolling 6-note triplet wave arpeggio
            wave_steps = [(0.0, 0, 72), (0.67, 1, 62), (1.33, 2, 68), (2.0, 4, 74), (2.67, 3, 64), (3.33, 2, 60)]
        elif groove_style == "babylon_332":
            wave_steps = [(0.0, 0, 76), (0.5, 1, 62), (1.0, 2, 66), (1.5, 3, 78), (2.0, 2, 62), (2.5, 1, 64), (3.0, 4, 76), (3.5, 2, 60)]
        elif groove_style == "shang_pentatonic":
            # Spacious East Asian koto cascades with meditative pauses
            wave_steps = [(0.0, 0, 74), (0.5, 2, 68), (1.0, 3, 72), (2.0, 4, 76), (2.75, 2, 64), (3.5, 1, 60)]
        elif groove_style == "oasis_nocturne":
            wave_steps = [(0.0, 0, 68), (0.75, 2, 62), (1.5, 3, 66), (2.5, 4, 70), (3.25, 1, 58)]
        else:
            wave_steps = [(0.0, 0, 72), (0.5, 1, 62), (1.0, 2, 68), (1.5, 3, 64), (2.0, 4, 74), (2.5, 2, 60), (3.0, 3, 66), (3.5, 1, 58)]

        if not in_s4 or groove_style in ("shang_pentatonic", "oasis_nocturne"):
            for step, idx, vel in wave_steps:
                if last_bar and step > 2.0:
                    continue
                t_pluck1.note(b0 + step, 0.85, 0, notes[idx], vel + rng.randint(-5, 5), 7, rng)

        if in_s2 or in_climax:
            p2_steps = [(0.0, 1, 68), (1.5, 3, 72), (3.0, 2, 64)] if groove_style != "babylon_332" else [(0.0, 1, 74), (1.5, 4, 76), (3.0, 2, 72)]
            for step, idx, vel in p2_steps:
                t_pluck2.note(b0 + step, 0.7, 1, notes[idx], vel + rng.randint(-4, 4), 8, rng)
        elif in_s4:
            for step, idx, vel in [(0.0, 0, 80), (0.5, 2, 72), (1.0, 3, 78), (1.5, 4, 82), (2.0, 2, 72), (2.5, 3, 76), (3.0, 4, 80), (3.5, 1, 68)]:
                t_pluck2.note(b0 + step, 0.45, 1, notes[idx], vel + rng.randint(-5, 5), 6, rng)

        # 3. Mallet / Kalimba / Bell accents
        if in_intro or in_coda:
            for step, idx in [(0.5, 4), (2.5, 3)]:
                if not last_bar:
                    t_mallet.note(b0 + step, 0.7, 2, notes[idx] + (12 if notes[idx] < 68 else 0), 56 + rng.randint(-4, 4), 8, rng)
        elif in_s3:
            for step, idx in [(0.0, 1), (1.0, 2), (2.0, 4), (3.0, 3)]:
                t_mallet.note(b0 + step, 0.65, 2, notes[idx], 70 + rng.randint(-4, 4), 6, rng)

        # 4. Warm Strings / Choir Pad in Section III, second half of IV, and V Climax
        if in_s3 or (in_s4 and bar >= 42) or in_climax or (in_coda and bar < 58):
            svel = 78 if in_climax else 66
            for p in notes[1:4]:
                t_str.note(b0, 3.85, 6, p, svel + rng.randint(-4, 4), 8, rng)
            t_str.expr_swell(b0, 3.85, 6, 68, 108 if in_climax else 94, 72)

        # 5. World Percussion & Taiko
        if last_bar:
            t_taiko.note(b0, 2.8, 10, root + 12, 68, 3, rng)
            continue

        if not (in_coda and bar >= 58):
            shaker_grid = [0.0, 1.0, 2.0, 3.0] if groove_style in ("shang_pentatonic", "oasis_nocturne") else [0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5]
            for s_off in shaker_grid:
                sv = (50 if s_off % 1.0 == 0 else 36) + (8 if in_s4 or in_climax else 0)
                t_perc.note(b0 + s_off, 0.2, 9, 70, sv + rng.randint(-4, 4), 6, rng)

        if not in_intro and not in_coda:
            if groove_style == "babylon_332":
                t_perc.note(b0 + 0.0, 0.4, 9, 64, 84, 4, rng)
                t_perc.note(b0 + 1.0, 0.25, 9, 62, 60, 5, rng)
                t_perc.note(b0 + 1.5, 0.4, 9, 64, 80, 4, rng)
                t_perc.note(b0 + 2.5, 0.25, 9, 63, 66, 5, rng)
                t_perc.note(b0 + 3.0, 0.4, 9, 63, 82, 4, rng)
            elif groove_style == "shang_pentatonic":
                t_taiko.note(b0 + 0.0, 1.1, 10, root + 12, 78, 4, rng)
                if bar % 2 == 1:
                    t_perc.note(b0 + 2.5, 0.25, 9, 76, 64, 5, rng)  # Woodblock
                    t_taiko.note(b0 + 3.0, 0.8, 10, root + 19, 68, 5, rng)
            elif groove_style == "roman_march":
                t_perc.note(b0 + 0.0, 0.4, 9, 64, 82, 4, rng)
                t_perc.note(b0 + 1.5, 0.3, 9, 62, 62, 5, rng)
                t_perc.note(b0 + 2.0, 0.4, 9, 63, 76, 4, rng)
                t_perc.note(b0 + 3.0, 0.35, 9, 64, 74, 4, rng)
                if bar % 2 == 1:
                    t_perc.note(b0 + 3.5, 0.25, 9, 63, 70, 5, rng)
            else:
                t_perc.note(b0 + 0.0, 0.4, 9, 64, 78 + rng.randint(-4, 4), 4, rng)
                t_perc.note(b0 + 1.5, 0.35, 9, 63, 72 + rng.randint(-4, 4), 5, rng)
                t_perc.note(b0 + 2.5, 0.35, 9, 64, 68 + rng.randint(-4, 4), 5, rng)
                if bar % 2 == 1:
                    t_perc.note(b0 + 3.5, 0.3, 9, 62, 64, 5, rng)

            if in_s4 or in_climax:
                t_taiko.note(b0 + 0.0, 0.9, 10, root + 12, 88, 4, rng)
                t_taiko.note(b0 + 2.5, 0.7, 10, root + 19, 74, 5, rng)

    # --- Melodic Sections ---
    for b, d, p, v in intro_mel:
        t_wind1.note(b, d * 0.95, 3, p, v, 8, rng)
        t_wind1.expr_swell(b, d * 0.95, 3, 72, 104, 70)

    for base_b, mode in [(32.0, "lead1"), (64.0, "lead2"), (192.0, "grand")]:
        for off, d, p, v in theme_a_8bars:
            b = base_b + off
            if mode == "lead1":
                t_wind1.note(b, d * 0.96, 3, p, v, 8, rng)
                if d >= 1.5:
                    t_wind1.expr_swell(b, d * 0.95, 3, 76, 112, 78)
            elif mode == "lead2":
                t_wind2.note(b, d * 0.96, 4, p, v + 2, 7, rng)
                if d >= 1.5:
                    t_wind2.expr_swell(b, d * 0.95, 4, 80, 116, 82)
            else:
                t_wind2.note(b, d * 0.96, 4, p, v + 5, 7, rng)
                t_wind2.expr_swell(b, d * 0.95, 4, 84, 120, 86)
                t_wind1.note(b, d * 0.95, 3, p, v - 5, 8, rng)
                if off in (0.0, 4.0, 8.0, 12.0, 16.0, 20.0, 24.0, 28.0):
                    t_horn.note(b, 2.9, 5, p - (12 if p >= 66 else 0), 90, 6, rng)
        if mode in ("lead1", "lead2"):
            for off, d, cp, cv in counter_a_8bars:
                cb = base_b + off
                tr, ch = (t_wind2, 4) if mode == "lead1" else (t_wind1, 3)
                tr.note(cb, d * 0.95, ch, cp, cv, 8, rng)
                tr.expr_swell(cb, d * 0.95, ch, 70, 100, 68)

    # Section III Vista (96..144)
    for off, d, p, v in vista_b_12bars:
        b = 96.0 + off
        t_horn.note(b, d * 0.95, 5, p - (12 if p >= 67 else 0), v, 6, rng)
        t_horn.expr_swell(b, d * 0.95, 5, 78, 112, 80)
        t_wind1.note(b, d * 0.95, 3, p, v - 6, 8, rng)

    # Section IV Bridge (144..192)
    for off, d, p, v in bridge_c_12bars:
        b = 144.0 + off
        t_wind2.note(b, d * 0.96, 4, p, v, 7, rng)
        if d >= 1.5:
            t_wind2.expr_swell(b, d * 0.95, 4, 82, 118, 84)

    # Section V Coda (224..240)
    for off, d, p, v in coda_mel:
        b = 224.0 + off
        t_wind1.note(b, d * 0.95, 3, p, v, 8, rng)
        t_wind1.expr_swell(b, d * 0.95, 3, 68, 96, 62)

    write_midi(
        dst_path,
        [meta, t_pluck1, t_pluck2, t_mallet, t_wind1, t_wind2, t_horn, t_str, t_drone, t_bass, t_perc, t_taiko],
        end_beat=240.0,
    )


def compose_music2_mid(dst_path: str):
    """'Cedars of Phoenicia' — 84 BPM, E Phrygian / A Aeolian / G Lydian maritime cedar coast."""
    em, f_maj, g_maj, am, dm, c_maj, b_phr = (
        (40, [52, 59, 64, 67, 71]),
        (41, [53, 60, 65, 69, 72]),
        (43, [55, 62, 67, 71, 74]),
        (33, [45, 52, 57, 60, 64]),
        (38, [50, 57, 62, 65, 69]),
        (36, [48, 55, 60, 64, 67]),
        (35, [47, 54, 59, 63, 66]),
    )
    sec1 = [em, f_maj, em, dm, em, g_maj, f_maj, em]
    sec2_8 = [em, g_maj, am, f_maj, em, dm, f_maj, em]
    sec3 = [g_maj, c_maj, g_maj, dm, c_maj, g_maj, am, f_maj, g_maj, c_maj, f_maj, b_phr]
    sec4 = [em, f_maj, g_maj, f_maj, em, dm, f_maj, b_phr, em, f_maj, dm, b_phr]
    sec5 = sec2_8 + [em, f_maj, dm, em]
    _build_ancient_journey(
        dst_path, 20003, (82.0, 84.0, 87.0, 89.0, 85.0, 78.0),
        {"pluck1": 46, "pluck2": 24, "bridge_pluck2": 15, "mallet": 11, "vista_mallet": 12,
         "wind1": 75, "wind2": 69, "horn": 60, "str": 49, "drone": 41, "bass": 43, "taiko": 47},
        "waves_6_8", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 2.5, 71, 82), (10.5, 1.5, 72, 80), (12.0, 3.5, 71, 84), (20.0, 2.0, 76, 86), (22.0, 2.0, 74, 82), (24.0, 3.5, 72, 80), (28.0, 3.5, 71, 82)],
        theme_a_8bars=[
            (0.0, 2.0, 64, 92), (2.0, 1.5, 67, 88), (3.5, 0.5, 69, 86),
            (4.0, 2.0, 71, 96), (6.0, 1.8, 74, 92),
            (8.0, 1.5, 72, 94), (9.5, 0.5, 71, 88), (10.0, 2.0, 69, 92),
            (12.0, 2.5, 65, 90), (14.5, 1.4, 64, 86),
            (16.0, 1.5, 64, 90), (17.5, 0.5, 67, 88), (18.0, 2.0, 71, 96),
            (20.0, 1.5, 69, 92), (21.5, 0.5, 67, 86), (22.0, 1.8, 65, 88),
            (24.0, 2.0, 69, 92), (26.0, 2.0, 65, 88),
            (28.0, 3.6, 64, 94),
        ],
        counter_a_8bars=[(6.5, 1.4, 71, 76), (14.0, 1.8, 69, 78), (22.5, 1.4, 71, 76), (30.0, 1.8, 71, 78)],
        vista_b_12bars=[
            (0.0, 2.5, 71, 96), (2.5, 1.5, 74, 98), (4.0, 2.5, 76, 102), (6.5, 1.5, 72, 94),
            (8.0, 2.0, 74, 98), (10.0, 2.0, 71, 92), (12.0, 3.5, 69, 90),
            (16.0, 2.0, 72, 96), (18.0, 2.0, 76, 102), (20.0, 2.5, 79, 106), (22.5, 1.5, 74, 96),
            (24.0, 2.0, 76, 100), (26.0, 2.0, 72, 94), (28.0, 3.5, 69, 92),
            (32.0, 2.0, 71, 96), (34.0, 2.0, 74, 98), (36.0, 2.5, 72, 96), (38.5, 1.5, 69, 90),
            (40.0, 2.0, 65, 92), (42.0, 2.0, 69, 94), (44.0, 3.6, 66, 98),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 64, 96), (1.5, 1.5, 65, 98), (3.0, 1.0, 67, 94),
            (4.0, 2.0, 69, 102), (6.0, 1.8, 65, 94),
            (8.0, 1.5, 67, 98), (9.5, 1.5, 65, 94), (11.0, 1.0, 64, 92),
            (12.0, 3.5, 64, 96),
            (16.0, 1.5, 71, 102), (17.5, 1.5, 72, 104), (19.0, 1.0, 71, 98),
            (20.0, 2.0, 69, 100), (22.0, 1.8, 65, 94),
            (24.0, 1.5, 67, 96), (25.5, 1.5, 65, 94), (27.0, 1.0, 64, 90),
            (28.0, 3.5, 63, 98),
            (32.0, 2.0, 64, 96), (34.0, 2.0, 65, 98), (36.0, 2.0, 69, 102), (38.0, 2.0, 67, 96),
            (40.0, 2.0, 65, 96), (42.0, 2.0, 62, 92), (44.0, 3.6, 63, 100),
        ],
        coda_mel=[(0.0, 3.0, 71, 82), (4.0, 3.0, 69, 78), (8.0, 3.5, 65, 76), (12.0, 3.8, 64, 72)],
    )


def compose_music3_mid(dst_path: str):
    """'Ziggurats of Babylon' — 95 BPM, G Dorian / D Hijaz Mesopotamian 3+3+2 bronze-age grandeur."""
    gm, f_maj, c_maj, eb_maj, bb_maj, d_hij = (
        (43, [55, 62, 67, 70, 74]),
        (41, [53, 60, 65, 69, 72]),
        (36, [48, 55, 60, 64, 67]),
        (39, [51, 58, 63, 67, 70]),
        (34, [46, 53, 58, 62, 65]),
        (38, [50, 57, 62, 66, 69]),
    )
    sec1 = [gm, gm, f_maj, gm, gm, c_maj, f_maj, gm]
    sec2_8 = [gm, f_maj, c_maj, gm, bb_maj, f_maj, eb_maj, d_hij]
    sec3 = [bb_maj, f_maj, gm, eb_maj, bb_maj, c_maj, f_maj, d_hij, eb_maj, bb_maj, f_maj, d_hij]
    sec4 = [d_hij, eb_maj, d_hij, gm, d_hij, eb_maj, c_maj, d_hij, eb_maj, gm, eb_maj, d_hij]
    sec5 = sec2_8 + [gm, f_maj, eb_maj, gm]
    _build_ancient_journey(
        dst_path, 20004, (92.0, 95.0, 97.0, 99.0, 95.0, 86.0),
        {"pluck1": 46, "pluck2": 15, "bridge_pluck2": 24, "mallet": 108, "vista_mallet": 12,
         "wind1": 69, "wind2": 77, "horn": 60, "str": 48, "drone": 42, "bass": 32, "taiko": 116},
        "babylon_332", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 2.0, 67, 86), (10.0, 2.0, 70, 88), (12.0, 3.5, 67, 84), (20.0, 1.5, 74, 90), (21.5, 1.5, 72, 86), (23.0, 1.0, 70, 84), (24.0, 3.6, 67, 86)],
        theme_a_8bars=[
            (0.0, 1.5, 67, 96), (1.5, 1.5, 70, 98), (3.0, 1.0, 72, 94),
            (4.0, 1.5, 74, 102), (5.5, 1.5, 72, 96), (7.0, 1.0, 70, 92),
            (8.0, 1.5, 72, 98), (9.5, 1.5, 76, 102), (11.0, 1.0, 74, 96),
            (12.0, 3.2, 67, 94),
            (16.0, 1.5, 74, 100), (17.5, 1.5, 77, 104), (19.0, 1.0, 74, 96),
            (20.0, 1.5, 72, 98), (21.5, 1.5, 69, 92), (23.0, 1.0, 67, 90),
            (24.0, 1.5, 70, 96), (25.5, 1.5, 67, 92), (27.0, 1.0, 63, 90),
            (28.0, 3.5, 66, 98),
        ],
        counter_a_8bars=[(13.5, 2.0, 74, 78), (30.0, 1.8, 74, 80)],
        vista_b_12bars=[
            (0.0, 2.0, 74, 98), (2.0, 2.0, 77, 102), (4.0, 2.5, 72, 98), (6.5, 1.5, 69, 92),
            (8.0, 2.0, 70, 96), (10.0, 2.0, 74, 100), (12.0, 3.5, 67, 94),
            (16.0, 2.0, 74, 100), (18.0, 2.0, 79, 106), (20.0, 2.5, 76, 102), (22.5, 1.5, 72, 96),
            (24.0, 2.0, 72, 98), (26.0, 2.0, 69, 94), (28.0, 3.5, 66, 96),
            (32.0, 2.0, 70, 96), (34.0, 2.0, 74, 100), (36.0, 2.5, 77, 104), (38.5, 1.5, 74, 98),
            (40.0, 2.0, 72, 98), (42.0, 2.0, 69, 94), (44.0, 3.6, 66, 100),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 66, 100), (1.5, 1.5, 67, 98), (3.0, 1.0, 70, 102),
            (4.0, 1.5, 67, 98), (5.5, 1.5, 66, 96), (7.0, 1.0, 63, 92),
            (8.0, 2.0, 66, 98), (10.0, 1.8, 62, 94),
            (12.0, 3.4, 67, 96),
            (16.0, 1.5, 69, 102), (17.5, 1.5, 70, 104), (19.0, 1.0, 74, 108),
            (20.0, 1.5, 70, 102), (21.5, 1.5, 67, 98), (23.0, 1.0, 66, 96),
            (24.0, 2.0, 67, 98), (26.0, 2.0, 64, 94),
            (28.0, 3.5, 66, 100),
            (32.0, 1.5, 70, 102), (33.5, 1.5, 67, 98), (35.0, 1.0, 63, 94),
            (36.0, 2.0, 67, 98), (38.0, 2.0, 70, 102),
            (40.0, 2.0, 67, 98), (42.0, 2.0, 63, 94), (44.0, 3.6, 66, 104),
        ],
        coda_mel=[(0.0, 2.5, 74, 84), (2.5, 1.5, 70, 78), (4.0, 3.5, 69, 80), (8.0, 3.5, 67, 78), (12.0, 3.8, 67, 72)],
    )


def compose_music4_mid(dst_path: str):
    """'Aegean Marble & Olive Groves' — 88 BPM, A Dorian / C Lydian Hellenic archipelago."""
    am, g_maj, d_maj, f_maj, c_maj, em, e_phr = (
        (33, [45, 52, 57, 60, 64]),
        (31, [43, 50, 55, 59, 62]),
        (38, [50, 57, 62, 66, 69]),
        (41, [53, 60, 65, 69, 72]),
        (36, [48, 55, 60, 64, 67]),
        (40, [52, 59, 64, 67, 71]),
        (40, [52, 59, 64, 68, 71]),
    )
    sec1 = [am, g_maj, am, d_maj, am, g_maj, f_maj, am]
    sec2_8 = [am, g_maj, d_maj, am, c_maj, g_maj, f_maj, em]
    sec3 = [c_maj, g_maj, f_maj, c_maj, f_maj, c_maj, d_maj, g_maj, c_maj, g_maj, f_maj, e_phr]
    sec4 = [em, f_maj, em, dm := (38, [50, 57, 62, 65, 69]), em, f_maj, g_maj, e_phr, am, f_maj, dm, e_phr]
    sec5 = sec2_8 + [am, g_maj, d_maj, am]
    _build_ancient_journey(
        dst_path, 20005, (86.0, 88.0, 91.0, 93.0, 89.0, 82.0),
        {"pluck1": 46, "pluck2": 25, "bridge_pluck2": 15, "mallet": 108, "vista_mallet": 11,
         "wind1": 71, "wind2": 77, "horn": 60, "str": 48, "drone": 42, "bass": 32, "taiko": 47},
        "aegean_lyre", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 2.0, 69, 82), (10.0, 2.0, 71, 80), (12.0, 3.5, 69, 84), (20.0, 2.0, 72, 86), (22.0, 2.0, 71, 82), (24.0, 3.5, 67, 80), (28.0, 3.5, 69, 84)],
        theme_a_8bars=[
            (0.0, 1.5, 69, 92), (1.5, 0.5, 71, 86), (2.0, 2.0, 72, 96),
            (4.0, 1.5, 71, 94), (5.5, 0.5, 69, 88), (6.0, 1.8, 67, 90),
            (8.0, 2.0, 66, 92), (10.0, 2.0, 69, 94),
            (12.0, 3.2, 69, 92),
            (16.0, 1.5, 72, 96), (17.5, 0.5, 74, 92), (18.0, 2.0, 76, 100),
            (20.0, 2.0, 74, 96), (22.0, 1.8, 71, 90),
            (24.0, 1.5, 72, 94), (25.5, 0.5, 71, 88), (26.0, 2.0, 69, 92),
            (28.0, 3.5, 67, 90),
        ],
        counter_a_8bars=[(6.5, 1.4, 74, 76), (13.5, 2.0, 72, 78), (22.5, 1.4, 74, 76), (30.0, 1.8, 71, 78)],
        vista_b_12bars=[
            (0.0, 2.0, 72, 96), (2.0, 2.0, 76, 100), (4.0, 2.5, 74, 98), (6.5, 1.5, 71, 92),
            (8.0, 2.0, 72, 96), (10.0, 2.0, 69, 92), (12.0, 3.5, 67, 94),
            (16.0, 2.0, 77, 102), (18.0, 2.0, 76, 100), (20.0, 2.5, 72, 98), (22.5, 1.5, 69, 92),
            (24.0, 2.0, 74, 98), (26.0, 2.0, 71, 94), (28.0, 3.5, 74, 96),
            (32.0, 2.0, 76, 100), (34.0, 2.0, 72, 96), (36.0, 2.5, 71, 94), (38.5, 1.5, 67, 90),
            (40.0, 2.0, 69, 94), (42.0, 2.0, 65, 90), (44.0, 3.6, 68, 96),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 64, 94), (1.5, 0.5, 67, 90), (2.0, 2.0, 71, 98),
            (4.0, 2.0, 69, 96), (6.0, 1.8, 65, 92),
            (8.0, 2.0, 64, 94), (10.0, 2.0, 67, 96),
            (12.0, 3.4, 62, 90),
            (16.0, 1.5, 71, 98), (17.5, 0.5, 72, 96), (18.0, 2.0, 69, 96),
            (20.0, 2.0, 65, 94), (22.0, 1.8, 64, 90),
            (24.0, 2.0, 67, 94), (26.0, 2.0, 71, 98),
            (28.0, 3.5, 68, 98),
            (32.0, 2.0, 69, 98), (34.0, 2.0, 72, 100), (36.0, 2.0, 69, 96), (38.0, 2.0, 65, 92),
            (40.0, 2.0, 62, 90), (42.0, 2.0, 65, 94), (44.0, 3.6, 68, 100),
        ],
        coda_mel=[(0.0, 3.0, 72, 80), (4.0, 3.0, 71, 76), (8.0, 3.5, 66, 74), (12.0, 3.8, 69, 72)],
    )


def compose_music5_mid(dst_path: str):
    """'Jade Rivers of Shang' — 78 BPM, E Minor Pentatonic / G Major Pentatonic East Asian bronze age."""
    em_p, g_p, am_p, bm_p, c_p, d_p = (
        (40, [52, 59, 64, 67, 71]),
        (43, [55, 62, 67, 69, 74]),
        (33, [45, 52, 57, 60, 64]),
        (35, [47, 54, 59, 62, 66]),
        (36, [48, 55, 60, 64, 67]),
        (38, [50, 57, 62, 64, 69]),
    )
    sec1 = [em_p, em_p, g_p, em_p, am_p, g_p, d_p, em_p]
    sec2_8 = [em_p, g_p, am_p, em_p, c_p, g_p, d_p, bm_p]
    sec3 = [g_p, c_p, g_p, d_p, c_p, g_p, am_p, d_p, g_p, c_p, d_p, bm_p]
    sec4 = [em_p, c_p, d_p, em_p, am_p, em_p, c_p, bm_p, em_p, g_p, d_p, bm_p]
    sec5 = sec2_8 + [em_p, c_p, d_p, em_p]
    _build_ancient_journey(
        dst_path, 20006, (76.0, 78.0, 81.0, 83.0, 79.0, 72.0),
        {"pluck1": 107, "pluck2": 106, "bridge_pluck2": 107, "mallet": 108, "vista_mallet": 8,
         "wind1": 77, "wind2": 69, "horn": 60, "str": 49, "drone": 42, "bass": 43, "taiko": 116},
        "shang_pentatonic", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 3.0, 71, 82), (12.0, 3.5, 67, 78), (20.0, 2.5, 74, 84), (22.5, 1.5, 71, 78), (24.0, 3.5, 69, 80), (28.0, 3.5, 64, 80)],
        theme_a_8bars=[
            (0.0, 2.0, 64, 90), (2.0, 2.0, 67, 92),
            (4.0, 2.5, 71, 98), (6.5, 1.4, 74, 92),
            (8.0, 2.0, 72, 94), (10.0, 2.0, 69, 90),
            (12.0, 3.4, 67, 88),
            (16.0, 2.0, 72, 94), (18.0, 2.0, 76, 100),
            (20.0, 2.5, 74, 96), (22.5, 1.4, 71, 90),
            (24.0, 2.0, 69, 92), (26.0, 2.0, 67, 88),
            (28.0, 3.5, 66, 90),
        ],
        counter_a_8bars=[(13.5, 2.2, 71, 74), (29.5, 2.2, 71, 76)],
        vista_b_12bars=[
            (0.0, 2.5, 74, 96), (2.5, 1.5, 76, 98), (4.0, 3.5, 79, 104),
            (8.0, 2.0, 76, 98), (10.0, 2.0, 74, 94), (12.0, 3.5, 69, 90),
            (16.0, 2.5, 72, 96), (18.5, 1.5, 74, 98), (20.0, 3.5, 71, 94),
            (24.0, 2.0, 69, 92), (26.0, 2.0, 67, 90), (28.0, 3.5, 69, 94),
            (32.0, 2.5, 74, 98), (34.5, 1.5, 76, 100), (36.0, 3.5, 72, 96),
            (40.0, 2.0, 69, 94), (42.0, 2.0, 74, 96), (44.0, 3.6, 71, 94),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 71, 96), (1.5, 0.5, 67, 88), (2.0, 2.0, 64, 94),
            (4.0, 2.0, 67, 96), (6.0, 1.8, 72, 98),
            (8.0, 2.0, 69, 96), (10.0, 2.0, 67, 92),
            (12.0, 3.5, 64, 94),
            (16.0, 2.0, 69, 98), (18.0, 2.0, 72, 102),
            (20.0, 2.5, 71, 98), (22.5, 1.4, 67, 90),
            (24.0, 2.0, 64, 94), (26.0, 2.0, 67, 96),
            (28.0, 3.5, 66, 94),
            (32.0, 2.0, 71, 98), (34.0, 2.0, 74, 102), (36.0, 2.5, 71, 98), (38.5, 1.4, 69, 92),
            (40.0, 2.0, 69, 94), (42.0, 2.0, 67, 90), (44.0, 3.6, 66, 96),
        ],
        coda_mel=[(0.0, 3.5, 71, 80), (4.0, 3.5, 67, 76), (8.0, 3.5, 69, 74), (12.0, 3.8, 64, 70)],
    )


def compose_music6_mid(dst_path: str):
    """'Monsoon Over the Indus' — 92 BPM, D Mixolydian (Khamaj: D E F# G A B C) over tonic-fifth drone."""
    d_mix, c_add9, g_d, dm_dor, bb_d, am_d = (
        (38, [50, 57, 62, 66, 69]),  # D major over D
        (38, [50, 55, 60, 64, 67]),  # C/D Mixolydian flat-VII!
        (38, [50, 55, 59, 62, 67]),  # G/D
        (38, [50, 57, 62, 65, 69]),  # Dm Dorian shift
        (34, [46, 53, 58, 62, 65]),
        (33, [45, 52, 57, 60, 64]),
    )
    sec1 = [d_mix, c_add9, d_mix, g_d, d_mix, c_add9, g_d, d_mix]
    sec2_8 = [d_mix, c_add9, g_d, d_mix, d_mix, c_add9, am_d, d_mix]
    sec3 = [g_d, d_mix, c_add9, d_mix, g_d, c_add9, am_d, d_mix, bb_d, c_add9, g_d, d_mix]
    sec4 = [dm_dor, c_add9, bb_d, am_d, dm_dor, c_add9, g_d, am_d, bb_d, c_add9, dm_dor, d_mix]
    sec5 = sec2_8 + [d_mix, c_add9, g_d, d_mix]
    _build_ancient_journey(
        dst_path, 20007, (90.0, 92.0, 95.0, 96.0, 92.0, 84.0),
        {"pluck1": 46, "pluck2": 104, "bridge_pluck2": 24, "mallet": 108, "vista_mallet": 12,
         "wind1": 73, "wind2": 69, "horn": 60, "str": 48, "drone": 42, "bass": 35, "taiko": 117},
        "indus_drone", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 2.0, 66, 82), (10.0, 2.0, 69, 86), (12.0, 3.5, 67, 82), (20.0, 2.0, 72, 88), (22.0, 2.0, 69, 84), (24.0, 3.5, 66, 84)],
        theme_a_8bars=[
            (0.0, 1.5, 62, 92), (1.5, 0.5, 66, 90), (2.0, 2.0, 69, 98),
            (4.0, 1.5, 72, 98), (5.5, 0.5, 71, 92), (6.0, 1.8, 67, 92),  # C-natural -> B -> G over C/D!
            (8.0, 1.5, 67, 92), (9.5, 0.5, 69, 90), (10.0, 2.0, 66, 94),
            (12.0, 3.2, 62, 90),
            (16.0, 1.5, 69, 96), (17.5, 0.5, 71, 94), (18.0, 2.0, 74, 102),
            (20.0, 1.5, 72, 98), (21.5, 0.5, 69, 92), (22.0, 1.8, 67, 90),
            (24.0, 2.0, 69, 94), (26.0, 2.0, 64, 88),
            (28.0, 3.5, 66, 96),
        ],
        counter_a_8bars=[(6.5, 1.4, 72, 76), (13.5, 2.0, 69, 78), (22.5, 1.4, 72, 76), (30.0, 1.8, 69, 78)],
        vista_b_12bars=[
            (0.0, 2.0, 71, 96), (2.0, 2.0, 74, 100), (4.0, 2.5, 69, 96), (6.5, 1.5, 66, 90),
            (8.0, 2.0, 72, 98), (10.0, 2.0, 67, 92), (12.0, 3.5, 69, 94),
            (16.0, 2.0, 74, 100), (18.0, 2.0, 76, 102), (20.0, 2.5, 72, 98), (22.5, 1.5, 69, 92),
            (24.0, 2.0, 69, 94), (26.0, 2.0, 67, 90), (28.0, 3.5, 66, 94),
            (32.0, 2.0, 70, 96), (34.0, 2.0, 74, 100), (36.0, 2.5, 72, 98), (38.5, 1.5, 67, 92),
            (40.0, 2.0, 71, 96), (42.0, 2.0, 67, 92), (44.0, 3.6, 66, 98),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 65, 96), (1.5, 0.5, 69, 94), (2.0, 2.0, 74, 102),
            (4.0, 2.0, 72, 98), (6.0, 1.8, 67, 92),
            (8.0, 2.0, 70, 96), (10.0, 2.0, 65, 92),
            (12.0, 3.5, 64, 94),
            (16.0, 1.5, 62, 94), (17.5, 0.5, 65, 92), (18.0, 2.0, 69, 98),
            (20.0, 2.0, 72, 100), (22.0, 1.8, 67, 94),
            (24.0, 2.0, 71, 96), (26.0, 2.0, 67, 92),
            (28.0, 3.5, 69, 96),
            (32.0, 2.0, 70, 98), (34.0, 2.0, 65, 94), (36.0, 2.0, 67, 96), (38.0, 2.0, 72, 100),
            (40.0, 2.0, 69, 98), (42.0, 2.0, 65, 94), (44.0, 3.6, 66, 102),
        ],
        coda_mel=[(0.0, 3.0, 74, 82), (4.0, 3.0, 72, 78), (8.0, 3.5, 67, 76), (12.0, 3.8, 66, 72)],
    )


def compose_music7_mid(dst_path: str):
    """'Columns of the Republic' — 98 BPM, C Aeolian / Ab Lydian / G Phrygian Iron-Age strategy."""
    cm, bb_m, ab_m, fm, g_phr, eb_m = (
        (36, [48, 55, 60, 63, 67]),
        (34, [46, 53, 58, 62, 65]),
        (32, [44, 51, 56, 60, 63]),
        (41, [53, 60, 65, 68, 72]),
        (31, [43, 50, 55, 59, 62]),
        (39, [51, 58, 63, 67, 70]),
    )
    sec1 = [cm, ab_m, bb_m, cm, cm, fm, g_phr, cm]
    sec2_8 = [cm, bb_m, ab_m, g_phr, cm, eb_m, fm, g_phr]
    sec3 = [ab_m, eb_m, bb_m, cm, ab_m, eb_m, fm, g_phr, ab_m, eb_m, fm, g_phr]
    sec4 = [g_phr, ab_m, g_phr, cm, g_phr, ab_m, fm, g_phr, ab_m, cm, fm, g_phr]
    sec5 = sec2_8 + [cm, ab_m, g_phr, cm]
    _build_ancient_journey(
        dst_path, 20008, (96.0, 98.0, 100.0, 102.0, 98.0, 90.0),
        {"pluck1": 46, "pluck2": 25, "bridge_pluck2": 15, "mallet": 14, "vista_mallet": 12,
         "wind1": 69, "wind2": 60, "horn": 61, "str": 48, "drone": 42, "bass": 43, "taiko": 47},
        "roman_march", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 2.0, 60, 86), (10.0, 2.0, 63, 88), (12.0, 3.5, 67, 90), (20.0, 2.0, 68, 88), (22.0, 2.0, 65, 84), (24.0, 3.5, 62, 86), (28.0, 3.5, 60, 88)],
        theme_a_8bars=[
            (0.0, 1.5, 60, 96), (1.5, 0.5, 63, 92), (2.0, 2.0, 67, 100),
            (4.0, 2.0, 65, 96), (6.0, 1.8, 62, 92),
            (8.0, 2.0, 63, 96), (10.0, 2.0, 60, 92),
            (12.0, 3.4, 59, 94),
            (16.0, 1.5, 67, 100), (17.5, 0.5, 68, 96), (18.0, 2.0, 72, 104),
            (20.0, 2.0, 70, 100), (22.0, 1.8, 67, 94),
            (24.0, 1.5, 68, 98), (25.5, 0.5, 65, 92), (26.0, 2.0, 63, 94),
            (28.0, 3.5, 62, 96),
        ],
        counter_a_8bars=[(6.5, 1.4, 70, 78), (13.5, 2.0, 67, 80), (22.5, 1.4, 70, 78), (30.0, 1.8, 67, 80)],
        vista_b_12bars=[
            (0.0, 2.0, 68, 98), (2.0, 2.0, 72, 102), (4.0, 2.5, 75, 106), (6.5, 1.5, 70, 96),
            (8.0, 2.0, 74, 102), (10.0, 2.0, 70, 96), (12.0, 3.5, 72, 100),
            (16.0, 2.0, 68, 98), (18.0, 2.0, 75, 106), (20.0, 2.5, 74, 102), (22.5, 1.5, 70, 96),
            (24.0, 2.0, 72, 100), (26.0, 2.0, 68, 96), (28.0, 3.5, 67, 98),
            (32.0, 2.0, 68, 98), (34.0, 2.0, 72, 102), (36.0, 2.5, 70, 100), (38.5, 1.5, 67, 94),
            (40.0, 2.0, 68, 98), (42.0, 2.0, 65, 94), (44.0, 3.6, 67, 102),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 67, 100), (1.5, 0.5, 68, 96), (2.0, 2.0, 67, 98),
            (4.0, 2.0, 63, 96), (6.0, 1.8, 60, 92),
            (8.0, 2.0, 62, 96), (10.0, 2.0, 59, 92),
            (12.0, 3.4, 60, 96),
            (16.0, 1.5, 67, 102), (17.5, 0.5, 70, 100), (18.0, 2.0, 72, 106),
            (20.0, 2.0, 68, 100), (22.0, 1.8, 67, 96),
            (24.0, 2.0, 65, 98), (26.0, 2.0, 68, 100),
            (28.0, 3.5, 67, 102),
            (32.0, 2.0, 68, 100), (34.0, 2.0, 63, 96), (36.0, 2.0, 67, 100), (38.0, 2.0, 60, 94),
            (40.0, 2.0, 65, 98), (42.0, 2.0, 62, 96), (44.0, 3.6, 67, 104),
        ],
        coda_mel=[(0.0, 3.0, 67, 84), (4.0, 3.0, 63, 78), (8.0, 3.5, 62, 76), (12.0, 3.8, 60, 74)],
    )


def compose_music8_mid(dst_path: str):
    """'Mirage of the Silk Oasis' — 76 BPM, B Dorian / F# Phrygian nocturnal desert exploration."""
    bm, a_maj, e_maj, g_maj, d_maj, fs_phr = (
        (35, [47, 54, 59, 62, 66]),
        (33, [45, 52, 57, 61, 64]),
        (40, [52, 59, 64, 68, 71]),
        (31, [43, 50, 55, 59, 62]),
        (38, [50, 57, 62, 66, 69]),
        (30, [42, 49, 54, 58, 61]),
    )
    sec1 = [bm, a_maj, bm, e_maj, bm, g_maj, a_maj, bm]
    sec2_8 = [bm, a_maj, e_maj, bm, d_maj, a_maj, g_maj, fs_phr]
    sec3 = [d_maj, a_maj, bm, g_maj, d_maj, e_maj, g_maj, a_maj, d_maj, a_maj, g_maj, fs_phr]
    sec4 = [fs_phr, g_maj, fs_phr, bm, fs_phr, g_maj, a_maj, fs_phr, g_maj, bm, g_maj, fs_phr]
    sec5 = sec2_8 + [bm, g_maj, a_maj, bm]
    _build_ancient_journey(
        dst_path, 20009, (74.0, 76.0, 79.0, 81.0, 77.0, 71.0),
        {"pluck1": 46, "pluck2": 15, "bridge_pluck2": 24, "mallet": 108, "vista_mallet": 11,
         "wind1": 79, "wind2": 69, "horn": 60, "str": 89, "drone": 42, "bass": 35, "taiko": 116},
        "oasis_nocturne", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 2.5, 66, 80), (10.5, 1.5, 69, 82), (12.0, 3.5, 66, 78), (20.0, 2.5, 71, 84), (22.5, 1.5, 69, 80), (24.0, 3.5, 64, 78), (28.0, 3.5, 66, 80)],
        theme_a_8bars=[
            (0.0, 2.0, 66, 88), (2.0, 2.0, 69, 92),
            (4.0, 2.5, 68, 94), (6.5, 1.4, 66, 88),  # G# Dorian sixth!
            (8.0, 2.0, 64, 90), (10.0, 2.0, 62, 86),
            (12.0, 3.4, 66, 90),
            (16.0, 2.0, 69, 94), (18.0, 2.0, 74, 98),
            (20.0, 2.5, 73, 96), (22.5, 1.4, 69, 90),
            (24.0, 2.0, 71, 92), (26.0, 2.0, 67, 88),
            (28.0, 3.5, 66, 92),
        ],
        counter_a_8bars=[(13.5, 2.0, 71, 74), (29.5, 2.0, 70, 76)],
        vista_b_12bars=[
            (0.0, 2.5, 74, 94), (2.5, 1.5, 73, 92), (4.0, 3.5, 69, 92),
            (8.0, 2.0, 71, 94), (10.0, 2.0, 66, 88), (12.0, 3.5, 67, 90),
            (16.0, 2.5, 74, 96), (18.5, 1.5, 76, 98), (20.0, 3.5, 73, 94),
            (24.0, 2.0, 71, 92), (26.0, 2.0, 67, 88), (28.0, 3.5, 69, 92),
            (32.0, 2.5, 74, 96), (34.5, 1.5, 71, 92), (36.0, 3.5, 69, 92),
            (40.0, 2.0, 67, 90), (42.0, 2.0, 71, 92), (44.0, 3.6, 70, 94),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 66, 94), (1.5, 0.5, 67, 92), (2.0, 2.0, 70, 98),
            (4.0, 2.0, 67, 94), (6.0, 1.8, 66, 92),
            (8.0, 2.0, 64, 90), (10.0, 2.0, 61, 88),
            (12.0, 3.5, 62, 92),
            (16.0, 2.0, 66, 96), (18.0, 2.0, 71, 100),
            (20.0, 2.5, 67, 96), (22.5, 1.4, 66, 92),
            (24.0, 2.0, 64, 92), (26.0, 2.0, 69, 96),
            (28.0, 3.5, 66, 96),
            (32.0, 2.0, 67, 94), (34.0, 2.0, 71, 98), (36.0, 2.0, 66, 94), (38.0, 2.0, 62, 90),
            (40.0, 2.0, 67, 94), (42.0, 2.0, 64, 90), (44.0, 3.6, 66, 98),
        ],
        coda_mel=[(0.0, 3.5, 71, 78), (4.0, 3.5, 67, 74), (8.0, 3.5, 64, 72), (12.0, 3.8, 66, 70)],
    )


def compose_music9_mid(dst_path: str):
    """'Iron & Empire' — 96 BPM, D Aeolian / Dorian / F Major / A Phrygian sweeping late-game finale."""
    dm, bb_m, c_m, gm, f_m, a_phr, g_dor = (
        (38, [50, 57, 62, 65, 69]),
        (34, [46, 53, 58, 62, 65]),
        (36, [48, 55, 60, 64, 67]),
        (31, [43, 50, 55, 58, 62]),
        (41, [53, 60, 65, 69, 72]),
        (33, [45, 52, 57, 61, 64]),
        (31, [43, 50, 59, 62, 67]),
    )
    sec1 = [dm, bb_m, c_m, dm, dm, gm, a_phr, dm]
    sec2_8 = [dm, bb_m, f_m, c_m, gm, dm, bb_m, a_phr]
    sec3 = [f_m, c_m, bb_m, f_m, gm, dm, bb_m, c_m, f_m, c_m, g_dor, a_phr]
    sec4 = [a_phr, bb_m, g_dor, a_phr, dm, bb_m, gm, a_phr, bb_m, c_m, dm, a_phr]
    sec5 = sec2_8 + [dm, bb_m, c_m, dm]
    _build_ancient_journey(
        dst_path, 20010, (92.0, 96.0, 98.0, 100.0, 96.0, 86.0),
        {"pluck1": 46, "pluck2": 107, "bridge_pluck2": 15, "mallet": 12, "vista_mallet": 14,
         "wind1": 77, "wind2": 69, "horn": 60, "str": 52, "drone": 48, "bass": 43, "taiko": 116},
        "roman_march", sec1 + sec2_8 + sec2_8 + sec3 + sec4 + sec5,
        intro_mel=[(8.0, 2.0, 69, 86), (10.0, 2.0, 70, 84), (12.0, 3.5, 69, 88), (20.0, 2.0, 67, 86), (22.0, 2.0, 65, 84), (24.0, 3.5, 64, 86), (28.0, 3.5, 62, 88)],
        theme_a_8bars=[
            (0.0, 1.5, 62, 96), (1.5, 0.5, 65, 92), (2.0, 2.0, 69, 102),
            (4.0, 2.0, 70, 98), (6.0, 1.8, 65, 92),
            (8.0, 2.0, 72, 102), (10.0, 2.0, 69, 96),
            (12.0, 3.4, 67, 94),
            (16.0, 1.5, 67, 96), (17.5, 0.5, 70, 96), (18.0, 2.0, 74, 104),
            (20.0, 2.0, 69, 98), (22.0, 1.8, 65, 92),
            (24.0, 2.0, 70, 98), (26.0, 2.0, 67, 94),
            (28.0, 3.5, 69, 100),
        ],
        counter_a_8bars=[(6.5, 1.4, 74, 78), (13.5, 2.0, 72, 80), (22.5, 1.4, 74, 80), (30.0, 1.8, 73, 82)],
        vista_b_12bars=[
            (0.0, 2.0, 77, 104), (2.0, 2.0, 72, 98), (4.0, 2.5, 76, 102), (6.5, 1.5, 72, 96),
            (8.0, 2.0, 74, 100), (10.0, 2.0, 70, 96), (12.0, 3.5, 69, 98),
            (16.0, 2.0, 70, 98), (18.0, 2.0, 74, 102), (20.0, 2.5, 69, 98), (22.5, 1.5, 65, 92),
            (24.0, 2.0, 70, 98), (26.0, 2.0, 74, 102), (28.0, 3.5, 72, 100),
            (32.0, 2.0, 77, 106), (34.0, 2.0, 76, 102), (36.0, 2.5, 72, 100), (38.5, 1.5, 67, 94),
            (40.0, 2.0, 71, 98), (42.0, 2.0, 74, 102), (44.0, 3.6, 73, 104),
        ],
        bridge_c_12bars=[
            (0.0, 1.5, 69, 102), (1.5, 0.5, 70, 98), (2.0, 2.0, 69, 100),
            (4.0, 2.0, 65, 96), (6.0, 1.8, 62, 94),
            (8.0, 2.0, 67, 98), (10.0, 2.0, 71, 100),
            (12.0, 3.4, 69, 102),
            (16.0, 1.5, 74, 106), (17.5, 0.5, 72, 100), (18.0, 2.0, 69, 102),
            (20.0, 2.0, 70, 100), (22.0, 1.8, 65, 96),
            (24.0, 2.0, 67, 98), (26.0, 2.0, 62, 94),
            (28.0, 3.5, 64, 98),
            (32.0, 2.0, 70, 102), (34.0, 2.0, 74, 106), (36.0, 2.0, 72, 102), (38.0, 2.0, 67, 96),
            (40.0, 2.0, 69, 102), (42.0, 2.0, 65, 98), (44.0, 3.6, 69, 106),
        ],
        coda_mel=[(0.0, 3.0, 74, 84), (4.0, 3.0, 70, 80), (8.0, 3.5, 67, 78), (12.0, 3.8, 62, 74)],
    )


def compose_won_mid(dst_path: str):
    """'Triumph of the Ages' — ~28s ceremonial ancient victory fanfare (96 BPM, 11 bars = 44 beats)."""
    rng = random.Random(30001)
    meta = MidiTrackBuilder("Conductor")
    meta.tempo(0, 96.0)
    meta.tempo(36, 86.0)

    t_horn = MidiTrackBuilder("French Horns")
    t_brass = MidiTrackBuilder("Royal Brass")
    t_str = MidiTrackBuilder("Strings")
    t_choir = MidiTrackBuilder("Choir")
    t_harp = MidiTrackBuilder("Harp")
    t_santur = MidiTrackBuilder("Santur")
    t_bass = MidiTrackBuilder("Contrabass")
    t_timp = MidiTrackBuilder("Timpani")
    t_perc = MidiTrackBuilder("World Percussion")
    t_bell = MidiTrackBuilder("Tubular Bells")

    for tr, ch, prog, vol, pan in [
        (t_horn, 0, 60, 112, 48),
        (t_brass, 1, 61, 104, 78),
        (t_str, 2, 48, 104, 64),
        (t_choir, 3, 52, 100, 64),
        (t_harp, 4, 46, 106, 40),
        (t_santur, 5, 15, 98, 86),
        (t_bass, 6, 43, 108, 64),
        (t_timp, 7, 47, 110, 64),
        (t_perc, 9, 0, 104, 64),
        (t_bell, 8, 14, 100, 74),
    ]:
        tr.program(0, ch, prog)
        tr.cc(0, ch, 7, vol)
        tr.cc(0, ch, 10, pan)
        tr.cc(0, ch, 11, 112)

    chords = [
        (38, [50, 57, 62, 65, 69]),  # Dm
        (34, [46, 53, 58, 62, 65]),  # Bb
        (41, [53, 60, 65, 69, 72]),  # F
        (36, [48, 55, 60, 64, 67]),  # C
        (31, [43, 50, 55, 59, 62]),  # G Dorian IV!
        (38, [50, 57, 62, 65, 69]),  # Dm
        (34, [46, 53, 58, 62, 65]),  # Bb
        (36, [48, 55, 60, 64, 67]),  # C
        (38, [50, 57, 62, 66, 69]),  # D Major Picardy Triumph!
        (38, [50, 57, 62, 66, 74]),  # D Major sustain
        (38, [50, 57, 62, 69, 74]),  # D open fifth ring-out
    ]
    for bar, (root, notes) in enumerate(chords):
        b0 = bar * 4.0
        t_bass.note(b0, 3.85, 6, root, 94 if bar <= 8 else 78, 4, rng)
        for p in notes[1:4]:
            t_str.note(b0, 3.85, 2, p, 88 if bar <= 8 else 72, 6, rng)
            t_choir.note(b0, 3.85, 3, p + 12 if p < 58 else p, 84 if bar <= 8 else 70, 6, rng)
        t_str.expr_swell(b0, 3.85, 2, 80, 118, 82)
        t_choir.expr_swell(b0, 3.85, 3, 76, 114, 78)

        for step, idx in [(0.0, 0), (0.5, 1), (1.0, 2), (1.5, 3), (2.0, 4), (2.5, 3), (3.0, 2), (3.5, 1)]:
            if bar >= 9 and step > 2.0:
                continue
            t_harp.note(b0 + step, 0.85, 4, notes[idx], 80 + rng.randint(-4, 4), 5, rng)
            if step in (0.0, 1.5, 3.0) and bar <= 8:
                t_santur.note(b0 + step, 0.6, 5, notes[idx] + 12, 74 + rng.randint(-4, 4), 5, rng)

        t_timp.note(b0, 1.5, 7, root, 102 if bar in (0, 4, 8) else 88, 3, rng)
        if bar < 9:
            t_timp.note(b0 + 2.5, 1.0, 7, root + 7, 82, 4, rng)
            t_perc.note(b0 + 0.0, 0.4, 9, 36, 94, 3, rng)
            t_perc.note(b0 + 1.0, 0.3, 9, 64, 76, 4, rng)
            t_perc.note(b0 + 2.0, 0.35, 9, 63, 82, 4, rng)
            t_perc.note(b0 + 3.0, 0.4, 9, 64, 84, 4, rng)
            if bar in (0, 4, 8):
                t_perc.note(b0, 2.5, 9, 57, 86, 3, rng)  # Crash cymbal

    fanfare = [
        (0.0, 1.5, [62, 69], 106), (1.5, 0.5, [64, 72], 98), (2.0, 2.0, [65, 74], 112),
        (4.0, 2.5, [62, 70], 106), (6.5, 1.5, [65, 74], 104),
        (8.0, 2.0, [69, 77], 114), (10.0, 2.0, [65, 72], 104),
        (12.0, 3.6, [64, 72], 108),
        (16.0, 1.5, [67, 74], 108), (17.5, 0.5, [69, 77], 104), (18.0, 2.0, [71, 79], 114),
        (20.0, 2.5, [69, 77], 110), (22.5, 1.5, [65, 74], 102),
        (24.0, 2.0, [62, 70], 106), (26.0, 2.0, [65, 74], 108),
        (28.0, 2.0, [67, 76], 110), (30.0, 1.9, [69, 76], 112),
        (32.0, 9.5, [66, 74], 116),  # Glorious Picardy F#4 + D5 triumph!
    ]
    for b, d, pitches, v in fanfare:
        for p in pitches:
            t_horn.note(b, d * 0.96, 0, p, v, 5, rng)
            t_brass.note(b, d * 0.95, 1, p, v - 10, 6, rng)
        t_horn.expr_swell(b, d * 0.95, 0, 86, 122, 88)

    for b, p in [(0.0, 74), (16.0, 79), (32.0, 74), (36.0, 69)]:
        t_bell.note(b, 3.8, 8, p, 92, 3, rng)

    write_midi(dst_path, [meta, t_horn, t_brass, t_str, t_choir, t_harp, t_santur, t_bass, t_timp, t_perc, t_bell], end_beat=44.0)


def compose_lost_mid(dst_path: str):
    """'Ashes of the Fallen' — ~48s mournful ancient Duduk & Harp lament (65 BPM, 13 bars = 52 beats)."""
    rng = random.Random(30002)
    meta = MidiTrackBuilder("Conductor")
    meta.tempo(0, 66.0)
    meta.tempo(40, 58.0)

    t_duduk = MidiTrackBuilder("Mournful Duduk")
    t_flute = MidiTrackBuilder("Shakuhachi Sigh")
    t_harp = MidiTrackBuilder("Sparse Harp")
    t_cello = MidiTrackBuilder("Cello")
    t_bass = MidiTrackBuilder("Contrabass")
    t_str = MidiTrackBuilder("Dark Strings")
    t_taiko = MidiTrackBuilder("Distant Drum")
    t_bell = MidiTrackBuilder("Low Bronze Toll")

    for tr, ch, prog, vol, pan in [
        (t_duduk, 0, 69, 112, 68),
        (t_flute, 1, 77, 102, 50),
        (t_harp, 2, 46, 96, 42),
        (t_cello, 3, 42, 98, 74),
        (t_bass, 4, 43, 100, 64),
        (t_str, 5, 49, 92, 64),
        (t_taiko, 6, 116, 88, 64),
        (t_bell, 7, 14, 82, 78),
    ]:
        tr.program(0, ch, prog)
        tr.cc(0, ch, 7, vol)
        tr.cc(0, ch, 10, pan)
        tr.cc(0, ch, 11, 104)

    chords = [
        (38, [50, 57, 62, 65]),  # Dm
        (34, [46, 53, 58, 62]),  # Bb
        (31, [43, 50, 55, 58]),  # Gm
        (33, [45, 52, 57, 60]),  # Am
        (38, [50, 57, 62, 65]),  # Dm
        (39, [51, 58, 63, 67]),  # Eb Phrygian bII lament!
        (38, [50, 57, 62, 65]),  # Dm
        (33, [45, 52, 57, 61]),  # A
        (34, [46, 53, 58, 62]),  # Bb
        (31, [43, 50, 55, 58]),  # Gm
        (38, [50, 57, 62, 65]),  # Dm
        (38, [50, 57, 60, 64]),  # Dm/C sigh
        (38, [50, 57, 62, 69]),  # Open D-A hollow fifth fade
    ]
    for bar, (root, notes) in enumerate(chords):
        b0 = bar * 4.0
        t_bass.note(b0, 3.85, 4, root, 72 if bar < 11 else 58, 5, rng)
        t_cello.note(b0, 3.85, 3, notes[0], 70 if bar < 11 else 56, 6, rng)
        t_cello.expr_swell(b0, 3.85, 3, 62, 92, 60)
        if 2 <= bar <= 10:
            for p in notes[1:3]:
                t_str.note(b0, 3.85, 5, p, 64, 7, rng)
            t_str.expr_swell(b0, 3.85, 5, 58, 86, 56)
        for step, idx in [(0.0, 0), (1.0, 1), (2.0, 2), (3.0, 3)]:
            if bar == 12 and step > 1.0:
                continue
            t_harp.note(b0 + step, 1.3, 2, notes[idx], 64 + rng.randint(-4, 4), 7, rng)
        if bar % 2 == 0 and bar <= 10:
            t_taiko.note(b0, 1.8, 6, 38, 68, 4, rng)
        if bar in (0, 5, 10):
            t_bell.note(b0, 3.8, 7, 62, 68, 3, rng)

    lament = [
        (4.0, 2.5, 65, 92), (6.5, 1.5, 62, 84),
        (8.0, 2.5, 62, 90), (10.5, 1.5, 58, 82),
        (12.0, 3.6, 57, 86),
        (16.0, 2.0, 62, 90), (18.0, 2.0, 69, 98),
        (20.0, 2.5, 67, 96), (22.5, 1.5, 63, 90),  # Eb Phrygian weeping second!
        (24.0, 3.0, 62, 92), (27.0, 1.0, 60, 82),
        (28.0, 3.6, 61, 88),
        (32.0, 2.5, 65, 92), (34.5, 1.5, 62, 86),
        (36.0, 2.5, 58, 86), (38.5, 1.5, 57, 80),
        (40.0, 5.5, 62, 84),
    ]
    for b, d, p, v in lament:
        t_duduk.note(b, d * 0.96, 0, p, v, 7, rng)
        t_duduk.expr_swell(b, d * 0.95, 0, 72, 112, 70)

    for b, d, p, v in [(44.0, 3.5, 69, 72), (48.0, 3.8, 62, 64)]:
        t_flute.note(b, d * 0.95, 1, p, v, 8, rng)
        t_flute.expr_swell(b, d * 0.95, 1, 60, 86, 52)

    write_midi(dst_path, [meta, t_duduk, t_flute, t_harp, t_cello, t_bass, t_str, t_taiko, t_bell], end_beat=52.0)


if __name__ == "__main__":
    root = "/Users/nickpappas/Downloads/aoe-src/assets/music"
    compose_open_mid(os.path.join(root, "open.mid"))
    compose_music1_mid(os.path.join(root, "music1.mid"))
    compose_music2_mid(os.path.join(root, "music2.mid"))
    compose_music3_mid(os.path.join(root, "music3.mid"))
    compose_music4_mid(os.path.join(root, "music4.mid"))
    compose_music5_mid(os.path.join(root, "music5.mid"))
    compose_music6_mid(os.path.join(root, "music6.mid"))
    compose_music7_mid(os.path.join(root, "music7.mid"))
    compose_music8_mid(os.path.join(root, "music8.mid"))
    compose_music9_mid(os.path.join(root, "music9.mid"))
    compose_won_mid(os.path.join(root, "won.mid"))
    compose_lost_mid(os.path.join(root, "lost.mid"))
