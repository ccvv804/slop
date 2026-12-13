#pragma once
// Numeric patch assignments from the SC-88Pro preset table, pp.186-187.
// Effect registers not given there start from the corresponding macro.
namespace Aica {
inline constexpr int effectCodes[] = {
    0x0100, 0x0101, 0x0102, 0x0103, 0x0110, 0x0111, 0x0120, 0x0121, 0x0122, 0x0123, 0x0124, 0x0125, 0x0126,
    0x0130, 0x0131, 0x0140, 0x0141, 0x0142, 0x0143, 0x0144, 0x0150, 0x0151, 0x0152, 0x0153, 0x0154, 0x0155,
    0x0156, 0x0157, 0x0160, 0x0161, 0x0170, 0x0171, 0x0172, 0x0173, 0x0200, 0x0201, 0x0202, 0x0203, 0x0204,
    0x0205, 0x0206, 0x0207, 0x0208, 0x0209, 0x020a, 0x020b, 0x0300, 0x0400, 0x0401, 0x0402, 0x0403, 0x0404,
    0x0405, 0x0406, 0x0500, 0x1100, 0x1101, 0x1102, 0x1103, 0x1104, 0x1105, 0x1106, 0x1107, 0x1108};
struct PatchLayer {
    int map, bank, pc, fx, drum;
};
struct FactoryPatch {
    const char *name;
    PatchLayer layer[2];
};
inline constexpr FactoryPatch factory[] = {
    {"RB STRAT", {{3, 0, 27, 0x400, 0}}},
    {"MILD OD", {{3, 16, 27, 0x400, 0}}},
    {"WAH! PEDAL", {{3, 17, 27, 0x402, 0}}},
    {"WARM OD", {{3, 16, 27, 0x401, 0}}},
    {"EC STRAT", {{3, 1, 27, 0x400, 0}}},
    {"BLUES OD", {{3, 19, 27, 0x101, 0}}},
    {"HEAVY & WILD", {{3, 17, 27, 0x401, 0}}},
    {"FLANGER GTR", {{3, 19, 27, 0x101, 0}}},
    {"SLOW GEAR", {{3, 19, 27, 0x101, 0}}},
    {"MID-BOOST", {{3, 17, 27, 0x402, 0}}},
    {"POWER RHYTHM", {{1, 0, 28, 0x401, 0}}},
    {"HEAVY RHYTHM", {{3, 1, 34, 0x401, 0}}},
    {"NOISY RHYTHM", {{3, 3, 27, 0x1103, 0}, {3, 2, 27, 0x1103, 0}}},
    {"CLEAN RHYTHM", {{3, 3, 27, 0x403, 0}}},
    {"WAH RHYTHM", {{3, 3, 27, 0x404, 0}}},
    {"T-WAH GUITAR", {{3, 3, 27, 0x121, 0}}},
    {"FUNK PHASE", {{3, 3, 27, 0x120, 0}}},
    {"MELLOW&CLEAN", {{3, 16, 27, 0x403, 0}}},
    {"COOL ARP.", {{3, 1, 27, 0x403, 0}}},
    {"SURF GUITAR", {{3, 2, 28, 0x403, 0}}},
    {"JAZZ GUITAR", {{3, 0, 26, 0x403, 0}}},
    {"NYLON BOSSA", {{3, 32, 24, 0x155, 0}}},
    {"ENH. NYLON", {{3, 0, 24, 0x208, 0}}},
    {"ENH. STEEL", {{3, 32, 25, 0x206, 0}}},
    {"COMP PK BASS", {{3, 0, 34, 0x405, 0}}},
    {"DRIVE PK BS.", {{3, 0, 34, 0x405, 0}}},
    {"JP FRETLESS", {{3, 1, 35, 0x405, 0}}},
    {"HYPER BASS", {{3, 1, 38, 0x1106, 0}, {3, 9, 36, 0x1106, 0}}},
    {"303 SAW BASS", {{3, 13, 38, 0x120, 0}}},
    {"FAT S.BASS", {{3, 0, 39, 0x120, 0}}},
    {"SYNC BASS", {{3, 24, 39, 0x120, 0}}},
    {"HUMAN BASS", {{3, 9, 38, 0x103, 0}}},
    {"PH RHODES", {{3, 0, 4, 0x120, 0}}},
    {"TREM RHODES", {{3, 0, 4, 0x141, 0}}},
    {"TREM WURLY", {{3, 24, 4, 0x406, 0}}},
    {"TREM FM EP", {{3, 16, 5, 0x141, 0}}},
    {"SC RHODES", {{3, 0, 4, 0x406, 0}}},
    {"SOFT E.PIANO", {{2, 8, 4, 0x151, 0}}},
    {"COMP PIANO", {{3, 0, 2, 0x130, 0}}},
    {"COMP CLAV.", {{3, 0, 7, 0x403, 0}}},
    {"THE E.ORGAN", {{3, 0, 16, 0x122, 0}}},
    {"TREM ORGAN", {{3, 8, 16, 0x122, 0}}},
    {"5TH ORGAN", {{3, 48, 16, 0x122, 0}}},
    {"PERC. ORGAN", {{2, 0, 17, 0x122, 0}}},
    {"OD-ROT ORGAN", {{3, 0, 16, 0x300, 0}}},
    {"THEARTER ORG", {{3, 33, 19, 0x155, 0}}},
    {"DIGI ORGAN", {{3, 28, 16, 0x151, 0}}},
    {"ORGAN BELL", {{3, 8, 100, 0x122, 0}}},
    {"CHO STRINGS", {{3, 16, 48, 0x142, 0}}},
    {"WIDE STRINGS", {{3, 2, 48, 0x157, 0}}},
    {"WIDE SYN STR", {{3, 9, 49, 0x144, 0}}},
    {"WARM STRINGS", {{3, 9, 50, 0x151, 0}}},
    {"FAT STRINGS", {{3, 12, 48, 0x151, 0}}},
    {"SPIC WALTZ", {{3, 16, 45, 0x152, 0}}},
    {"WIDE CHOIR", {{3, 9, 52, 0x157, 0}}},
    {"DUAL CHOIR", {{3, 8, 52, 0x150, 0}, {2, 32, 52, 0x150, 0}}},
    {"NYMAN BRASS", {{3, 0, 61, 0x102, 0}, {3, 16, 65, 0x0, 0}}},
    {"SAX LIVE", {{3, 9, 66, 0x161, 0}, {3, 0, 67, 0x0, 0}}},
    {"SFORZANDO", {{3, 10, 61, 0x102, 0}}},
    {"TS WIND", {{3, 3, 90, 0x160, 0}}},
    {"ANALOG BRS", {{3, 1, 62, 0x102, 0}, {3, 9, 62, 0x102, 0}}},
    {"OCT BRASS", {{3, 16, 62, 0x102, 0}, {3, 2, 62, 0x102, 0}}},
    {"M.TROMBONE", {{1, 0, 57, 0x101, 0}}},
    {"DRIVE TENOR", {{3, 0, 66, 0x200, 0}}},
    {"PM SYN LEAD", {{3, 17, 81, 0x151, 0}}},
    {"MAD CHO LEAD", {{3, 8, 83, 0x140, 0}}},
    {"MG SAW LEAD", {{3, 31, 81, 0x152, 0}}},
    {"OB SAW LEAD", {{3, 32, 81, 0x152, 0}}},
    {"SINE LEAD", {{3, 9, 80, 0x152, 0}}},
    {"BND WAH LEAD", {{3, 0, 65, 0x402, 0}}},
    {"SUPER SAW", {{3, 0, 81, 0x500, 0}}},
    {"SILKY LEAD", {{3, 32, 16, 0x500, 0}}},
    {"STEP SYNC", {{3, 17, 84, 0x124, 0}}},
    {"PHASER HPF", {{3, 11, 95, 0x120, 0}}},
    {"PHASER STR", {{3, 8, 51, 0x120, 0}}},
    {"PROLOGUE", {{3, 3, 97, 0x120, 0}}},
    {"MOD SWEEP", {{3, 11, 95, 0x151, 0}}},
    {"MOD HEAVEN", {{3, 2, 91, 0x151, 0}}},
    {"RAVE SHIFT", {{3, 8, 97, 0x160, 0}}},
    {"FB FAR OUT!", {{3, 9, 30, 0x154, 0}}},
    {"STEP BELL", {{3, 0, 92, 0x124, 0}}},
    {"STEP STRINGS", {{3, 2, 51, 0x124, 0}}},
    {"SEQ HORN PAD", {{3, 2, 89, 0x124, 0}}},
    {"THE SOFT PAD", {{2, 4, 89, 0x151, 0}}},
    {"RATTLE PAD", {{3, 4, 96, 0x151, 0}}},
    {"WARM VOX PAD", {{3, 1, 94, 0x151, 0}}},
    {"JP8 SQR PAD", {{3, 2, 92, 0x143, 0}}},
    {"OB SOFT PAD", {{3, 4, 89, 0x143, 0}}},
    {"PAN SEQENCE", {{3, 8, 102, 0x152, 0}}},
    {"ASIAN DREAM", {{3, 1, 107, 0x153, 0}, {3, 0, 88, 0x0, 0}}},
    {"ER HU LEAD", {{3, 8, 110, 0x153, 0}}},
    {"ZITHER", {{3, 16, 15, 0x150, 0}}},
    {"PSY. TABLA", {{3, 16, 31, 0x500, 0}}},
    {"SITAR DANCE", {{3, 3, 104, 0x500, 0}}},
    {"SPIN BIWA", {{3, 13, 120, 0x170, 0}}},
    {"ARABIC LEAD", {{3, 24, 111, 0x152, 0}}},
    {"3D BUBBLE", {{3, 5, 122, 0x170, 0}}},
    {"3D ROTARY", {{3, 0, 16, 0x170, 0}}},
    {"3D DIDGERIDO", {{3, 8, 109, 0x170, 0}}},
    {"3D BAG SWEEP", {{3, 11, 95, 0x144, 0}}},
    {"3D UFO......", {{3, 14, 101, 0x144, 0}}},
    {"3D CHURCH", {{3, 8, 14, 0x144, 0}}},
    {"3D IMPCT HIT", {{3, 12, 55, 0x157, 0}}},
    {"3D EXCITE !!", {{3, 6, 126, 0x157, 0}}},
    {"LO-FI AUH", {{3, 4, 101, 0x172, 0}}},
    {"LO-FI TECHNO", {{3, 13, 101, 0x172, 0}}},
    {"LO-FI ORGAN", {{3, 24, 16, 0x172, 0}}},
    {"LO-FI SQUARE", {{3, 2, 92, 0x172, 0}}},
    {"LO-FI VOX", {{3, 8, 85, 0x172, 0}}},
    {"LO-FI JAZZ", {{3, 0, 32, 0x173, 1}}},
    {"LO-FI DUO", {{3, 8, 3, 0x173, 0}, {3, 0, 32, 0x173, 0}}},
    {"LO-FI GND NZ", {{3, 3, 29, 0x173, 0}}},
    {"LEAD & SEQ", {{3, 16, 84, 0x143, 0}, {3, 24, 38, 0x143, 0}}},
    {"PIANO & BASS", {{3, 0, 0, 0x0, 0}, {3, 0, 32, 0x0, 0}}},
    {"GTR & ORGAN", {{3, 0, 16, 0x1104, 0}, {3, 16, 27, 0x1104, 0}}},
    {"VIOLIN&CELLO", {{3, 0, 40, 0x208, 0}, {3, 0, 42, 0x208, 0}}},
    {"BRS. & FLUTE", {{3, 1, 73, 0x101, 0}, {3, 8, 61, 0x161, 0}}},
    {"SYNTH SPLIT", {{3, 18, 81, 0x0, 0}, {3, 1, 62, 0x0, 0}}},
    {"PIANO & VIBE", {{3, 0, 0, 0x155, 0}, {3, 0, 11, 0x155, 0}}},
    {"JAZZ RHYTHM", {{2, 0, 32, 0x0, 0}, {3, 0, 32, 0x0, 1}}},
    {"ACID PANNER", {{3, 9, 84, 0x126, 0}}},
    {"LFO RAVE", {{3, 10, 101, 0x143, 0}}},
    {"FLANGER NZ", {{3, 16, 122, 0x123, 0}}},
    {"1 KEY STROKE", {{3, 11, 120, 0x153, 0}}},
    {"INET LIVE:-)", {{3, 7, 126, 0x173, 0}}},
    {"DOUBLE HIT", {{3, 17, 55, 0x0, 0}, {3, 16, 55, 0x172, 0}}},
    {"SCRAPE SHIFT", {{3, 6, 120, 0x161, 0}}},
    {"EPILOGUE", {{3, 16, 54, 0x161, 0}}},
};
static_assert(std::size(factory) == 128);
inline bool legatoTone(int pc, int bank) {
    switch (pc * 128 + bank) {
    case 27 * 128 + 19:
    case 29 * 128 + 9:
    case 30 * 128 + 1:
    case 30 * 128 + 3:
    case 30 * 128 + 4:
    case 39 * 128 + 7:
    case 39 * 128 + 12:
    case 39 * 128 + 22:
    case 40 * 128 + 0:
    case 40 * 128 + 1:
    case 41 * 128 + 0:
    case 41 * 128 + 1:
    case 42 * 128 + 0:
    case 42 * 128 + 1:
    case 48 * 128 + 0:
    case 48 * 128 + 1:
    case 48 * 128 + 2:
    case 56 * 128 + 2:
    case 60 * 128 + 8:
    case 66 * 128 + 1:
    case 66 * 128 + 8:
    case 67 * 128 + 1:
    case 72 * 128 + 1:
    case 73 * 128 + 1:
    case 77 * 128 + 1:
        return true;
    default:
        return false;
    }
}
} // namespace Aica
