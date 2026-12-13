"""Regenerate MiniKeys.sf2 with Python 3. Uses only synthesized waveforms."""
from math import sin, tau, exp
from pathlib import Path
from struct import pack


def chunk(tag, data):
    return tag + pack('<I', len(data)) + data + bytes(len(data) % 2)


def group(tag, *chunks):
    return chunk(b'LIST', tag + b''.join(chunks))


def zones(items):
    headers, bags, gens = bytearray(), bytearray(), bytearray()
    for name, bank, program, layers in items:
        if bank is None:
            headers += pack('<20sH', name, len(bags)//4)
        else:
            headers += pack('<20sHHHIII', name, program, bank, len(bags)//4, 0, 0, 0)
        for layer in layers:
            bags += pack('<HH', len(gens)//4, 0)
            for op, val in layer:
                gens += pack('<HH', op, val & 65535)
    return headers, bags + pack('<HH', len(gens)//4, 0), gens + bytes(4)


def span(lo, hi):
    return lo + 256*hi


info = group(b'INFO', chunk(b'ifil', pack('<HH', 2, 1)), chunk(b'isng', b'EMU8000\0'),
             chunk(b'INAM', b'MidiSynth64 MiniKeys\0\0'))
pcm, shdr = bytearray(), bytearray()


def sample(name, wave, root, loop_end):
    start = len(pcm)//2
    for y in wave:
        pcm.extend(pack('<h', int(y * 18000)))
    shdr.extend(pack('<20sIIIII BbHH', name, start, len(pcm)//2, start, start+loop_end,
                     22050, root, 0, 0, 1))
    pcm.extend(bytes(92))


# Five cycles per 441 samples, at a sample rate of 22050 Hz.
phase = [tau*5*i/441 for i in range(530)]
sample(b'Round', [sin(t) for t in phase], 60, 441)
sample(b'Bright', [.68*sin(t)+.22*sin(t*2)+.1*sin(t*3) for t in phase], 60, 441)
seed = 17
noise = []
for i in range(5512):
    seed = (1664525*seed+1013904223) % 2**32
    noise.append((seed/2**31-1)*exp(-i/920))
sample(b'Shaker', noise, 60, 5500)
sample(b'Kick', [sin(tau*(74*i/22050+.9*(1-exp(-i/325))))*exp(-i/1500)
                 for i in range(8820)], 36, 8800)
shdr.extend(pack('<20s26x', b'EOS'))
ph, pb, pg = zones([
    (b'Mini Keys', 0, 0, [[(41, 0)]]),
    (b'Bell', 0, 11, [[(41, 1)]]),
    (b'Bass', 0, 33, [[(41, 2)]]),
    (b'Pad', 0, 48, [[(41, 3)]]),
    (b'Left Bell', 1, 0, [[(17, -500)], [(43, span(48,84)), (41, 1)]]),
    (b'Drum Set', 128, 0, [[(41, 4)]]),
    (b'EOP', 0, 0, [])
])
ih, ib, ig = zones([
    (b'Keys', None, 0, [[(36, 3600), (37, 150), (38, -1600)],
                        [(44, span(0,79)), (54, 1), (53, 0)],
                        [(44, span(80,127)), (54, 1), (53, 1)]]),
    (b'Bell', None, 0, [[(36, 900), (37, 950), (38, -300), (54, 3), (53, 1)]]),
    (b'Bass', None, 0, [[(38, -4500), (54, 1), (53, 0)]]),
    (b'Pad', None, 0, [[(6, 8), (8, 8200), (11, 2300), (24, -900), (26, -900), (34, -3900), (38, 600), (48, 95)],
                       [(17, -370), (52, -6), (54, 1), (53, 1)],
                       [(17, 370), (52, 6), (54, 1), (53, 1)]]),
    (b'Drum', None, 0, [[(43, span(35,36)), (53, 3)],
                        [(43, span(37,81)), (48, 45), (57, 1), (53, 2)]]),
    (b'EOI', None, 0, [])
])
pdta = group(b'pdta', chunk(b'phdr', ph), chunk(b'pbag', pb), chunk(b'pmod', bytes(10)),
             chunk(b'pgen', pg), chunk(b'inst', ih), chunk(b'ibag', ib),
             chunk(b'imod', bytes(10)), chunk(b'igen', ig), chunk(b'shdr', shdr))
Path(__file__).with_name('MiniKeys.sf2').write_bytes(
    chunk(b'RIFF', b'sfbk' + info + group(b'sdta', chunk(b'smpl', pcm)) + pdta))
