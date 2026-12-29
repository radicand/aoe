#!/usr/bin/env python3
"""
Build a compact, 100% General-MIDI-compatible .sf3 SoundFont (antiquity_gm.sf3)
from the MIT-licensed MuseScore_General.sf3 for Dawn of Antiquity.

Retains full studio multi-samples for ~55 orchestral, ancient-world, woodwind,
brass, string, choir, pad, bass, and percussion presets (+ Standard & Orchestral
drum kits), and aliases remaining heavy modern keyboard/synth presets to their
closest lightweight acoustic counterparts so all 128 GM programs + drum kits
play without silence while keeping the file under ~7 MB for desktop/web/mobile.
"""

import os
import struct
import sys

GEN_INSTRUMENT = 41
GEN_SAMPLE_ID = 53

# Core Bank-0 General MIDI programs retained with their native studio instruments.
# Covers every instrument used by Dawn of Antiquity AND classic AoE / RoR MIDIs,
# excluding massive multi-velocity Grand Pianos / Electric Organs / Distortion FX.
KEEP_BANK0_PROGRAMS = {
    6,    # Harpsichord (also light keyboard fallback)
    8,    # Celesta
    9,    # Glockenspiel
    11,   # Vibraphone
    12,   # Marimba
    13,   # Xylophone
    14,   # Tubular Bells
    15,   # Dulcimer / Santur
    20,   # Reed Organ
    24,   # Acoustic Guitar (nylon / lute)
    25,   # Acoustic Guitar (steel)
    32,   # Acoustic Bass
    34,   # Electric Bass (pick)
    35,   # Fretless Bass
    40,   # Violin
    41,   # Viola
    42,   # Cello
    43,   # Contrabass
    44,   # Tremolo Strings
    45,   # Pizzicato Strings
    46,   # Orchestral Harp
    47,   # Timpani
    48,   # String Ensemble 1
    49,   # String Ensemble 2 (Slow Strings)
    52,   # Choir Aahs
    53,   # Voice Oohs
    56,   # Trumpet
    57,   # Trombone
    58,   # Tuba
    60,   # French Horn
    61,   # Brass Section
    68,   # Oboe
    69,   # English Horn (Duduk / Cor Anglais)
    70,   # Bassoon
    71,   # Clarinet
    72,   # Piccolo
    73,   # Flute
    74,   # Recorder
    75,   # Pan Flute
    76,   # Blown Bottle
    77,   # Shakuhachi
    79,   # Ocarina
    88,   # Pad 1 (New Age / Fantasia)
    89,   # Pad 2 (Warm)
    104,  # Sitar
    105,  # Banjo / Oud-like pluck
    106,  # Shamisen
    107,  # Koto
    108,  # Kalimba
    109,  # Bagpipe
    110,  # Fiddle
    111,  # Shanai (ancient shawm / double-reed)
    112,  # Tinkle Bell
    113,  # Agogo
    115,  # Woodblock
    116,  # Taiko Drum
    117,  # Melodic Tom
    118,  # Synth Drum
    119,  # Reverse Cymbal
    122,  # Seashore / Wind
    123,  # Bird Tweet
}

# Bank 128 drum kits to retain natively (Standard=0, Room=8, Power=16, Orchestral=48)
KEEP_DRUM_PROGRAMS = {0, 48}

# Fallback mapping for non-retained Bank 0 programs -> retained Bank 0 program
FALLBACK_BANK0 = {
    0: 6, 1: 6, 2: 6, 3: 6, 4: 8, 5: 8, 7: 6,
    10: 8,
    16: 20, 17: 20, 18: 20, 19: 20, 21: 20, 22: 20, 23: 20,
    26: 24, 27: 25, 28: 25, 29: 25, 30: 25, 31: 24,
    33: 35, 36: 34, 37: 34, 38: 32, 39: 32,
    50: 48, 51: 49, 54: 52, 55: 61,
    59: 56, 62: 61, 63: 61,
    64: 68, 65: 69, 66: 71, 67: 70,
    78: 79,
    80: 71, 81: 61, 82: 75, 83: 75, 84: 25, 85: 53, 86: 60, 87: 34,
    90: 89, 91: 52, 92: 49, 93: 88, 94: 89, 95: 89,
    96: 88, 97: 89, 98: 8, 99: 88, 100: 88, 101: 89, 102: 88, 103: 89,
    114: 12,
    120: 24, 121: 75, 124: 112, 125: 122, 126: 122, 127: 116,
}


def iter_chunks(buf, start, end):
    pos = start
    while pos + 8 <= end:
        cid = buf[pos : pos + 4].decode("latin1")
        csz = struct.unpack_from("<I", buf, pos + 4)[0]
        yield cid, pos + 8, csz
        pos += 8 + csz + (csz & 1)


def pack_chunk(cid: bytes, payload: bytes) -> bytes:
    pad = b"\x00" if (len(payload) & 1) else b""
    return cid + struct.pack("<I", len(payload)) + payload + pad


def build_subset(src_path: str, dst_path: str):
    data = open(src_path, "rb").read()
    assert data[:4] == b"RIFF" and data[8:12] == b"sfbk", "Not an SF2/SF3 file"

    info_raw = b""
    chunks = {}
    for cid, cpos, csz in iter_chunks(data, 12, len(data)):
        if cid == "LIST":
            lt = data[cpos : cpos + 4].decode("latin1")
            if lt == "INFO":
                info_raw = data[cpos + 4 : cpos + csz]
            for scid, spos, ssz in iter_chunks(data, cpos + 4, cpos + csz):
                chunks[scid] = data[spos : spos + ssz]

    smpl_buf = chunks["smpl"]

    # Parse phdr (38 bytes each; last is EOP sentinel)
    phdr_b = chunks["phdr"]
    phdrs = [
        list(struct.unpack_from("<20sHHHIII", phdr_b, i * 38))
        for i in range(len(phdr_b) // 38)
    ]
    pbags = [
        list(struct.unpack_from("<HH", chunks["pbag"], i * 4))
        for i in range(len(chunks["pbag"]) // 4)
    ]
    pmods = [
        chunks["pmod"][i * 10 : (i + 1) * 10]
        for i in range(len(chunks["pmod"]) // 10)
    ]
    pgens = [
        list(struct.unpack_from("<HH", chunks["pgen"], i * 4))
        for i in range(len(chunks["pgen"]) // 4)
    ]
    insts = [
        list(struct.unpack_from("<20sH", chunks["inst"], i * 22))
        for i in range(len(chunks["inst"]) // 22)
    ]
    ibags = [
        list(struct.unpack_from("<HH", chunks["ibag"], i * 4))
        for i in range(len(chunks["ibag"]) // 4)
    ]
    imods = [
        chunks["imod"][i * 10 : (i + 1) * 10]
        for i in range(len(chunks["imod"]) // 10)
    ]
    igens = [
        list(struct.unpack_from("<HH", chunks["igen"], i * 4))
        for i in range(len(chunks["igen"]) // 4)
    ]
    shdrs = [
        list(struct.unpack_from("<20sIIIIIBbHH", chunks["shdr"], i * 46))
        for i in range(len(chunks["shdr"]) // 46)
    ]

    # Index source presets by (bank, prog) -> phdr index
    src_presets = {}
    for idx in range(len(phdrs) - 1):
        name, prog, bank, pbag_i, lib, genre, morph = phdrs[idx]
        src_presets[(bank, prog)] = idx

    # Build target preset list:
    # - All 128 Bank 0 programs (0..127), using native if in KEEP_BANK0_PROGRAMS else FALLBACK_BANK0
    # - Drum kits on Bank 128: native 0 & 48, plus common GM/GS drum program numbers aliased to 0 or 48
    target_preset_specs = []  # (bank, prog, display_name_bytes, source_phdr_idx)
    for prog in range(128):
        use_prog = prog if prog in KEEP_BANK0_PROGRAMS else FALLBACK_BANK0.get(prog, 6)
        if (0, use_prog) not in src_presets:
            use_prog = 6
        s_idx = src_presets[(0, use_prog)]
        orig_name = phdrs[src_presets.get((0, prog), s_idx)][0]
        target_preset_specs.append((0, prog, orig_name, s_idx))

    for dprog in sorted({0, 8, 16, 24, 25, 32, 40, 48, 56}):
        use_d = dprog if (dprog in KEEP_DRUM_PROGRAMS and (128, dprog) in src_presets) else (48 if dprog == 40 and (128, 48) in src_presets else 0)
        s_idx = src_presets[(128, use_d)]
        orig_name = phdrs[src_presets.get((128, dprog), s_idx)][0]
        target_preset_specs.append((128, dprog, orig_name, s_idx))

    # Determine reachable instruments from unique source_phdr_idx values
    used_src_phdrs = sorted({s_idx for _, _, _, s_idx in target_preset_specs})
    used_inst_set = set()
    for s_idx in used_src_phdrs:
        pb0 = phdrs[s_idx][3]
        pb1 = phdrs[s_idx + 1][3]
        for b in range(pb0, pb1):
            g0 = pbags[b][0]
            g1 = pbags[b + 1][0]
            for g in range(g0, g1):
                if pgens[g][0] == GEN_INSTRUMENT:
                    used_inst_set.add(pgens[g][1])

    used_insts = sorted(i for i in used_inst_set if i < len(insts) - 1)
    inst_remap = {old_i: new_i for new_i, old_i in enumerate(used_insts)}

    # Determine reachable samples from used_insts (+ linked stereo samples)
    used_sample_set = set()
    for old_i in used_insts:
        ib0 = insts[old_i][1]
        ib1 = insts[old_i + 1][1]
        for b in range(ib0, ib1):
            g0 = ibags[b][0]
            g1 = ibags[b + 1][0]
            for g in range(g0, g1):
                if igens[g][0] == GEN_SAMPLE_ID:
                    sid = igens[g][1]
                    if sid < len(shdrs) - 1:
                        used_sample_set.add(sid)
                        link = shdrs[sid][8]
                        stype = shdrs[sid][9]
                        if (stype & 0x06) and link < len(shdrs) - 1:
                            used_sample_set.add(link)

    used_samples = sorted(used_sample_set)
    sample_remap = {old_s: new_s for new_s, old_s in enumerate(used_samples)}

    # Rebuild smpl & shdr
    new_smpl_parts = []
    new_smpl_len = 0
    new_shdrs = []
    for old_s in used_samples:
        sname, s_start, s_end, l_start, l_end, rate, pitch, corr, link, stype = shdrs[old_s]
        if stype & 0x30:
            raw_slice = smpl_buf[s_start:s_end]
            n_start = new_smpl_len
            n_end = n_start + len(raw_slice)
            pad = b"\x00" * ((4 - (len(raw_slice) & 3)) & 3)
            new_smpl_parts.append(raw_slice + pad)
            new_smpl_len += len(raw_slice) + len(pad)
            new_link = sample_remap.get(link, 0)
            new_shdrs.append((sname, n_start, n_end, l_start, l_end, rate, pitch, corr, new_link, stype))
        else:
            # Uncompressed 16-bit PCM sample indices (in 2-byte samples)
            raw_slice = smpl_buf[s_start * 2 : (s_end + 46) * 2]
            n_start = new_smpl_len // 2
            span = s_end - s_start
            n_end = n_start + span
            n_lstart = n_start + (l_start - s_start)
            n_lend = n_start + (l_end - s_start)
            new_smpl_parts.append(raw_slice)
            new_smpl_len += len(raw_slice)
            new_link = sample_remap.get(link, 0)
            new_shdrs.append((sname, n_start, n_end, n_lstart, n_lend, rate, pitch, corr, new_link, stype))

    # EOS sentinel
    new_shdrs.append((b"EOS".ljust(20, b"\x00"), 0, 0, 0, 0, 0, 0, 0, 0, 0))

    # Rebuild inst, ibag, imod, igen
    new_insts = []
    new_ibags = []
    new_imods = []
    new_igens = []
    for old_i in used_insts:
        iname, ib0 = insts[old_i]
        ib1 = insts[old_i + 1][1]
        new_insts.append((iname, len(new_ibags)))
        for b in range(ib0, ib1):
            g0, m0 = ibags[b]
            g1, m1 = ibags[b + 1]
            new_ibags.append((len(new_igens), len(new_imods)))
            for m in range(m0, m1):
                new_imods.append(imods[m])
            for g in range(g0, g1):
                oper, amount = igens[g]
                if oper == GEN_SAMPLE_ID:
                    amount = sample_remap[amount]
                new_igens.append((oper, amount))

    new_insts.append((b"EOI".ljust(20, b"\x00"), len(new_ibags)))
    new_ibags.append((len(new_igens), len(new_imods)))
    new_imods.append(b"\x00" * 10)
    new_igens.append((0, 0))

    # Rebuild phdr, pbag, pmod, pgen
    new_phdrs = []
    new_pbags = []
    new_pmods = []
    new_pgens = []
    for bank, prog, disp_name, s_idx in target_preset_specs:
        _, _, _, pb0, lib, genre, morph = phdrs[s_idx]
        pb1 = phdrs[s_idx + 1][3]
        new_phdrs.append((disp_name, prog, bank, len(new_pbags), lib, genre, morph))
        for b in range(pb0, pb1):
            g0, m0 = pbags[b]
            g1, m1 = pbags[b + 1]
            new_pbags.append((len(new_pgens), len(new_pmods)))
            for m in range(m0, m1):
                new_pmods.append(pmods[m])
            for g in range(g0, g1):
                oper, amount = pgens[g]
                if oper == GEN_INSTRUMENT:
                    amount = inst_remap[amount]
                new_pgens.append((oper, amount))

    new_phdrs.append((b"EOP".ljust(20, b"\x00"), 255, 255, len(new_pbags), 0, 0, 0))
    new_pbags.append((len(new_pgens), len(new_pmods)))
    new_pmods.append(b"\x00" * 10)
    new_pgens.append((0, 0))

    # Serialize chunks
    smpl_bytes = b"".join(new_smpl_parts)
    phdr_out = b"".join(struct.pack("<20sHHHIII", *p) for p in new_phdrs)
    pbag_out = b"".join(struct.pack("<HH", *b) for b in new_pbags)
    pmod_out = b"".join(new_pmods)
    pgen_out = b"".join(struct.pack("<HH", *g) for g in new_pgens)
    inst_out = b"".join(struct.pack("<20sH", *ins) for ins in new_insts)
    ibag_out = b"".join(struct.pack("<HH", *b) for b in new_ibags)
    imod_out = b"".join(new_imods)
    igen_out = b"".join(struct.pack("<HH", *g) for g in new_igens)
    shdr_out = b"".join(struct.pack("<20sIIIIIBbHH", *s) for s in new_shdrs)

    info_list = pack_chunk(b"LIST", b"INFO" + info_raw)
    sdta_list = pack_chunk(b"LIST", b"sdta" + pack_chunk(b"smpl", smpl_bytes))
    pdta_body = (
        b"pdta"
        + pack_chunk(b"phdr", phdr_out)
        + pack_chunk(b"pbag", pbag_out)
        + pack_chunk(b"pmod", pmod_out)
        + pack_chunk(b"pgen", pgen_out)
        + pack_chunk(b"inst", inst_out)
        + pack_chunk(b"ibag", ibag_out)
        + pack_chunk(b"imod", imod_out)
        + pack_chunk(b"igen", igen_out)
        + pack_chunk(b"shdr", shdr_out)
    )
    pdta_list = pack_chunk(b"LIST", pdta_body)
    riff = pack_chunk(b"RIFF", b"sfbk" + info_list + sdta_list + pdta_list)

    os.makedirs(os.path.dirname(dst_path), exist_ok=True)
    with open(dst_path, "wb") as f:
        f.write(riff)

    print(
        f"Built {dst_path}: {len(riff) / (1024 * 1024):.2f} MB "
        f"(presets={len(new_phdrs)-1}, instruments={len(new_insts)-1}, samples={len(new_shdrs)-1})"
    )


if __name__ == "__main__":
    src = sys.argv[1]
    dst = sys.argv[2]
    build_subset(src, dst)
