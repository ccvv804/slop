"""Generate Pedal Lights, an original two-port sustain study for Studio."""
from pathlib import Path
from struct import pack


def vlq(n):
    out = [n & 127]
    while (n := n >> 7):
        out.insert(0, (n & 127) | 128)
    return bytes(out)


def track(events, stop):
    previous, data = 0, bytearray()
    for at, msg in sorted(events, key=lambda item: item[0]):
        data.extend(vlq(at - previous) + msg)
        previous = at
    data.extend(vlq(stop - previous) + b'\xff\x2f\x00')
    return b'MTrk' + pack('>I', len(data)) + data


# An eight-bar cycle at 80 bpm. Pedal each bar on 16 independently panned pianos.
bars = [(38, 45, 50, 54, 57, 61, 64, 69),
        (35, 42, 47, 50, 54, 57, 61, 66),
        (31, 38, 43, 47, 50, 54, 57, 62),
        (33, 40, 45, 50, 52, 57, 59, 64),
        (30, 37, 42, 45, 49, 52, 57, 61),
        (31, 38, 43, 47, 50, 54, 59, 62),
        (33, 40, 45, 49, 52, 55, 59, 64),
        (38, 45, 50, 54, 57, 61, 64, 69)]
stop = len(bars) * 1920 + 1500
parts = [track([(0, b'\xff\x51\x03' + (750000).to_bytes(3, 'big')),
                (0, bytes.fromhex('f0 0a 41 10 42 12 40 00 7f 00 41 f7'))], stop)]
for port in range(2):
    events = [(0, bytes([255, 33, 1, port]))]
    for channel in range(8):
        index = 2 * channel + port
        for cc, value in [(7, 99), (10, 16 + (index * 37) % 97), (91, 36)]:
            events.append((12, bytes([176+channel, cc, value])))
        events.append((24, bytes([192+channel, 0])))
        for bar, chord in enumerate(bars):
            t = 72 + 1920 * bar
            events.append((t, bytes([176+channel, 64, 127])))
            # Stagger accents and octave doublings, retaining all attacks under the pedal.
            for j in range(8):
                at = t + j * 192 + index * 9
                key = chord[j] + (12 if index in (3, 6, 8, 12, 15) else 0)
                vel = (96 if index == 0 else 48 + (index * 7 + j * 3) % 21)
                events.append((at, bytes([144+channel, key, vel])))
                events.append((at+132, bytes([128+channel, key, 0])))
            events.append((t+1810, bytes([176+channel, 64, 0])))
    parts.append(track(events, stop))
Path(__file__).with_name('Pedal Lights.mid').write_bytes(
    b'MThd'+pack('>IHHH', 6, 1, len(parts), 480)+b''.join(parts))

