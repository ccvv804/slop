"""Write an original short GS test piece for MiniKeys or a GM/GS SF2."""
from pathlib import Path
from struct import pack


def vlq(n):
    parts = [n & 127]
    while (n := n >> 7):
        parts.insert(0, (n & 127) | 128)
    return bytes(parts)


events = []


def gs(tick, page, address, *values):
    body = bytes([0x40, page, address, *values])
    msg = bytes([0x41, 0x10, 0x42, 0x12]) + body + bytes([-sum(body) % 128, 0xf7])
    events.append((tick, b'\xf0' + vlq(len(msg)) + msg))


def note(t, channel, key, vel, duration):
    events.append((t, bytes([0x90+channel, key, vel])))
    events.append((t+duration, bytes([0x80+channel, key, 0])))


gs(0, 0, 0x7f, 0)            # GS reset
gs(60, 0x1a, 0x15, 2)      # Part 11, drum map 2
gs(60, 0x11, 0, 0, 0)
gs(60, 0x12, 0, 0, 33)
gs(60, 0x13, 0, 0, 11)
gs(60, 0x14, 0, 0, 48)
gs(60, 0x01, 0x30, 3)
gs(60, 0x01, 0x33, 76, 62)
gs(60, 0x01, 0x38, 2)
gs(60, 0x13, 0x21, 84, 46)
gs(60, 0x13, 0x1c, 88)
gs(60, 0x1a, 0x1c, 38)
gs(60, 0x1a, 0x19, 93)
for bar, chord in enumerate([(57, 60, 64), (53, 57, 60), (60, 64, 67), (55, 59, 62)]):
    t = 120+bar*1920
    for k in chord:
        note(t, 3, k+12, 52, 1830)
    for beat in range(4):
        start = t+beat*480
        note(start, 0, chord[(beat+1) % 3]+12, 90, 335)
        note(start, 1, chord[0]-12+(7 if beat == 3 else 0), 96, 392)
        note(start+240, 2, chord[(beat+2) % 3]+12, 76, 220)
        note(start, 9, 36 if beat % 2 == 0 else 38, 99, 90)
        note(start+240, 10, 42, 90, 112)
    if bar == 1:
        gs(t+1919, 0x13, 0x1c, 25)
track = b''
last = 0
for t, data in sorted(events, key=lambda e:e[0]):
    track += vlq(t-last)+data
    last = t
track += vlq(7800-last)+b'\xff\x2f\x00'
Path(__file__).with_name('Two Maps.mid').write_bytes(
    b'MThd'+pack('>IHHH', 6, 0, 1, 480)+b'MTrk'+pack('>I', len(track))+track)

