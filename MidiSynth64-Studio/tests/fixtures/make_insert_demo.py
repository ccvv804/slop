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


# Three seconds per algorithm, 120 bpm. Same notes and dynamics for comparisons.
codes=[0x100,0x101,0x102,0x103,0x110,0x111,0x120,0x121,0x122,0x123,0x124,0x125,0x126,0x130,0x131,0x140,0x141,0x142,0x143,0x144,0x150,0x151,0x152,0x153,0x154,0x155,0x156,0x157,0x160,0x161,0x170,0x171,0x172,0x173,0x200,0x201,0x202,0x203,0x204,0x205,0x206,0x207,0x208,0x209,0x20a,0x20b,0x300,0x400,0x401,0x402,0x403,0x404,0x405,0x406,0x500,0x1100,0x1101,0x1102,0x1103,0x1104,0x1105,0x1106,0x1107,0x1108]
assert len(set(codes))==64
gs(0,0,0x7f,0)
gs(48,0x41,0x22,1)
gs(60,0x42,0x22,1)
for part,pan in [(0,25),(1,103)]:
    for cc,v in [(0,0),(32,3),(7,92),(10,pan),(91,0)]:
        events.append((72,bytes([0xb0+part,cc,v])))
    events.append((72,bytes([0xc0+part,0])))
for i,code in enumerate(codes):
    t=2880*i
    gs(t if i else 96,3,0,code>>8,code&127)
    gs(t+112,3,23,0,0,0)
    for offset,channel,key,vel,length in [
        (144,0,50,87,520),(264,1,57,82,440),(504,0,65,78,200),
        (744,1,69,93,280),(984,0,64,75,220),(1224,1,60,81,360),
        (1584,0,53,92,525),(1584,1,67,84,525),(1824,0,62,75,270)]:
        note(t+offset,channel,key,vel,length)
track = b''
last = 0
for t, data in sorted(events, key=lambda e:e[0]):
    track += vlq(t-last)+data
    last = t
track += vlq(2880*len(codes)-last)+b'\xff\x2f\x00'
Path(__file__).with_name('Insert 64.mid').write_bytes(
    b'MThd'+pack('>IHHH', 6, 0, 1, 480)+b'MTrk'+pack('>I', len(track))+track)

