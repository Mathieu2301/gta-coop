#!/usr/bin/env python3
"""Build a 1.0.1 main.scm with the exact 1.0.0 layout (so 1.0.0 saves load).
1.0.1 only removed 9 commands from the HELP script (hospital/police tip scene): keep the 1.0.0 bytes and
turn each removed span into a jump over it. Then prove the result equals 1.0.1 up to the offset mapping."""
import struct, sys
old = open(sys.argv[1], 'rb').read(); new = open(sys.argv[2], 'rb').read()
oimg = open(sys.argv[3], 'rb').read(); nimg = open(sys.argv[4], 'rb').read()
out_scm, out_img = sys.argv[5], sys.argv[6]
MS, EA, EB = 56012, 194188, 193963
# removed spans in old (command boundaries), checked against their expected opcodes below
SPANS = [(92362, 92373, b'\xb4\x01'), (92373, 92424, b'\x5f\x01'), (92493, 92495, b'\xeb\x02'), (92511, 92522, b'\xb4\x01'),
         (92554, 92565, b'\xb4\x01'), (92565, 92616, b'\x5f\x01'), (92678, 92680, b'\xeb\x02'), (92696, 92707, b'\xb4\x01'),
         (92764, 92775, b'\xb4\x01'), (92775, 92826, b'\x5f\x01'), (92899, 92901, b'\xeb\x02'), (92917, 92928, b'\xb4\x01')]
# merge adjacent spans for the mapping
removed = []
for s, e, op in SPANS:
    assert old[s:s+2] == op, (s, old[s:s+8].hex())
    if removed and removed[-1][1] == s: removed[-1][1] = e
    else: removed.append([s, e])
assert sum(e - s for s, e in removed) == EA - EB == 225, removed
def o2n(p):  # old offset -> new offset (main-section offsets only)
    d = 0
    for s, e in removed:
        if p >= e: d += e - s
        elif p > s:  # a label between two removed sub-spans (HELP_110): lands where the merged span was
            assert p in {e2 for _, e2, _ in SPANS}, p
            return s - d
    return p - d
def o2n_any(p):  # header tables also hold mission offsets (after the main section: shifted by 225)
    return p - (EA - EB) if p >= EA else o2n(p)
# 1) old minus removed spans == new, except int32 main-label references that differ by the mapping
stripped = bytearray(); omap = []
for p in range(len(old)):
    if any(s <= p < e for s, e in removed): continue
    stripped.append(old[p]); omap.append(p)
assert len(stripped) == len(new)
def check(o, n, base_o, base_n, mapping, label):
    bad = 0; i = 0; refs = 0
    while i < len(n):
        if o[i] == n[i]: i += 1; continue
        ok = False
        for st in range(i - 3, i + 1):
            if st < 1 or st + 4 > len(n): continue
            vo = struct.unpack_from('<i', o, st)[0]; vn = struct.unpack_from('<i', n, st)[0]
            raw_ok = vo >= EA and vo - vn == EA - EB  # raw sizes/offsets past the main section (header, footer)
            if raw_ok or ((MS <= vo < len(old)) and o[st-1] == 0x01 and n[st-1] == 0x01 and mapping(vo) == vn):
                ok = True; refs += 1; i = st + 4; break
        if not ok:
            bad += 1; print(label, 'unexplained diff at', base_o + i, o[i-4:i+6].hex(), n[i-4:i+6].hex()); i += 1
            if bad > 10: break
    print(label, 'shifted refs', refs, 'unexplained', bad); return bad == 0
ok = check(bytes(stripped[:MS]), new[:MS], 0, 0, o2n_any, 'header')
ok &= check(bytes(stripped[MS:]), new[MS:], MS, MS, o2n_any, 'code')
ok &= check(oimg, nimg, 0, 0, o2n, 'script.img')
assert ok, 'differences other than the HELP spans'
# 2) patch: jump over each removed span (0002 jump, int32 absolute main offset), rest zeroed
out = bytearray(old)
for s, e, _ in SPANS:
    if e - s >= 7:
        out[s:s+7] = b'\x02\x00\x01' + struct.pack('<i', e); out[s+7:e] = b'\x00' * (e - s - 7)
    else:
        assert (e - s) % 2 == 0; out[s:e] = b'\x00' * (e - s)  # 0000: NOP
assert len(out) == len(old)
open(out_scm, 'wb').write(out); open(out_img, 'wb').write(oimg)
print('OK', out_scm, len(out))
