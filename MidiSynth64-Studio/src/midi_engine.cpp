#include "midi_engine.h"

namespace Aica {
void MidiEngine::Settings(uint64_t silence, int gainDb, bool limit, bool velocity, bool rev,
                          uint64_t partMute) {
    std::lock_guard lock(mutex);
    muted = silence;
    clearable = partMute;
    boost = std::pow(10.f, std::clamp(gainDb, -12, 18) / 20.f);
    limiter = limit;
    linear = velocity;
    if (reverb != rev) {
        reverb = rev;
        yam.reverb.Clear();
        yam.chorus.Clear();
        if (yam.system)
            yam.variation.Clear();
        dsp.SetEnabled(rev);
        effects.ClearRoom(dsp);
        dspB.SetEnabled(rev);
        fxB.ClearRoom(dspB);
    }
}
void MidiEngine::Snapshot(Monitor &m, int selected) {
    std::lock_guard lock(mutex);
    m = {};
    m.stats = stats;
    m.partMuteMask = clearable;
    m.patch = patchName[gs.dual && selected < 32 ? selected / 16 : 0];
    m.effect = insert.type;
    m.effectLevel = insert.value[22];
    std::copy_n(insert.reg.begin() + 23, 3, m.effectSend);
    m.names = gs.names;
    m.xg = xg;
    m.xs = yam.stats;
    if (xg) {
        if (!yam.system && yam.variation.part < 64)
            m.assigned |= 1ull << yam.variation.part;
        m.variation = yam.variation.type * 256 + yam.variation.sub;
        m.system = yam.system;
        for (int i = 0; i < 4; i++) {
            m.dest[i] = yam.insert[i].part;
            m.ins[i] = yam.insert[i].type * 256 + yam.insert[i].sub;
            if (m.dest[i] < 64)
                m.assigned |= 1ull << m.dest[i];
        }
    }
    m.gs = gs.gs;
    m.gm = gs.gm;
    m.dual = gs.dual;
    m.master = gs.Common(selected >> 4).volume;
    auto &fx = gs.dual && selected >= 16 ? fxB : effects;
    m.rev = xg ? yam.reverb.level : fx.values[3];
    m.chorus = xg ? yam.chorus.level : fx.values[10];
    m.delay = gs.dual ? 0 : fx.dly[8];
    m.eqLow = fx.eq[1] - 64;
    m.eqHigh = fx.eq[3] - 64;
    m.voiceLimit = int(voices.size());
    for (auto &v : voices) {
        if (!v.IsActive())
            continue;
        ++m.count;
        ++m.active[v.channel >> 4];
        if (v.channel == selected && v.held)
            m.keys[v.note] = true;
    }
    for (int ch = 0; ch < Parts; ch++) {
        m.preset[ch] = pins[ch] >= 0 ? pins[ch] : channels[ch].preset;
        auto &c = channels[ch];
        m.ports[ch] = c.port;
        if (c.efx)
            m.assigned |= 1ull << ch;
        m.partType[ch] = c.partType;
        m.program[ch] = c.program;
        m.assign[ch] = c.Assignment();
        m.lsb[ch] = c.xp.bankL;
        m.bank[ch] = xg ? c.selectedBank : c.drum ? 128 : c.selectedBank;
        m.toneMap[ch] = c.ToneMap();
        m.mapZero[ch] = c.defaultMap;
        m.shapes[ch] = pins[ch] < 0 ? c.shape : 0;
        m.cutoff[ch] = c.tone[2];
        m.rate[ch] = c.tone[0];
        m.drums[ch] = channels[ch].drum;
        m.rx[ch] = channels[ch].rx;
        m.levels[ch] = channels[ch].volume;
        m.pan[ch] = channels[ch].pan;
        m.level[ch] = peaks[ch];
        peaks[ch] = 0;
    }
    for (int i = 0; i < 2; i++) {
        m.lr[i] = lrPeak[i];
        lrPeak[i] = 0;
    }
}
void MidiEngine::Preview(int ch, int key, int vel) {
    std::lock_guard lock(mutex);
    if (ch >= 0 && ch < Parts && key >= 0 && key < 128)
        PartMessage(ch, 0x90, key, std::clamp(vel, 0, 127), Keyboard);
}
void MidiEngine::CloneTo(MidiEngine &e) {
    std::lock_guard lock(mutex);
    e.voices.resize(voices.size());
    e.font = font;
    e.options = options;
    *e.memory = *memory;
    e.gsEnabled = gsEnabled;
    e.xmode = xmode;
    e.useInsert = useInsert;
    e.lenientFile = lenientFile;
    e.pins = pins;
    e.volume = volume.load();
    e.boost = boost;
    e.muted = muted;
    e.clearable = clearable;
    e.limiter = limiter;
    e.linear = linear;
    e.reverb = reverb;
    e.dsp.SetEnabled(reverb);
    e.dspB.SetEnabled(reverb);
    e.ResetLocked();
}
bool MidiEngine::Init(const void *data, size_t size) {
    std::lock_guard lock(mutex);
    if (!banks.LoadBankPack(data, size))
        return false;
    font = std::make_shared<Sf2Bank>();
    pins.fill(-1);
    return true;
}
void MidiEngine::SetFont(Sf2Bank &&sf) {
    std::lock_guard lock(mutex);
    font = std::make_shared<Sf2Bank>(std::move(sf));
    banks = MpbBankManager{};
    pins.fill(-1);
    ResetLocked();
}
bool MidiEngine::Pin(int ch, int bank, int program) {
    std::lock_guard lock(mutex);
    if (!font->Count() || ch < 0 || ch >= Parts)
        return false;
    int id = font->Find(bank, program);
    if (id < 0 && !(bank == -1 && program == -1))
        return false;
    pins[ch] = id;
    return true;
}
void MidiEngine::SetPcm(bool drum, int index, const int16_t *pcm, int length, int root, int loop) {
    std::vector<int16_t> samples(pcm, pcm + length);
    std::lock_guard lock(mutex);
    for (auto &v : voices)
        v.ForceStop();
    auto &patch = patches[drum][index];
    patch.samples.swap(samples);
    patch.root = root;
    patch.loop = loop;
    dsp.Reset();
}
void MidiEngine::Reset() {
    std::lock_guard lock(mutex);
    ResetLocked();
}
void MidiEngine::ResetLocked(bool transport, int group) {
    if (group != 1)
        patchName[0] = {};
    if (group != 0)
        patchName[1] = {};
    if (group < 0)
        gs = {};
    else {
        gs.Common(group) = {};
        for (int n = 2 * group; n < 2 * group + 2; n++) {
            gs.drums[n] = {};
            gs.names[n] = {};
        }
    }
    rng = 1;
    lrPeak[0] = lrPeak[1] = 0;
    if (transport) {
        stats = {};
        for (auto &s : inputs)
            s = {};
    }
    for (auto &v : voices)
        if (group < 0 || v.channel / 16 == group)
            v.ForceStop();
    for (int ch = 0; ch < Parts; ++ch) {
        if (group >= 0 && ch / 16 != group)
            continue;
        int port = transport || xg ? ch >> 4 : channels[ch].port;
        int defaultMap = transport ? 3 : channels[ch].defaultMap;
        channels[ch] = Channel{};
        channels[ch].defaultMap = defaultMap;
        channels[ch].rx = ch & 15;
        channels[ch].port = port;
        channels[ch].drum = (ch & 15) == DRUM_CHANNEL ? 1 : 0;
        if (font->Count())
            channels[ch].preset = font->Resolve(0, 0, 0, (ch & 15) == DRUM_CHANNEL);
    }
    for (auto &p : peaks)
        p = 0;
    if (group < 0)
        clock = 0;
    if (group != 1) {
        effects.Reset(dsp);
        insert.Reset();
    }
    if (group != 0)
        fxB.Reset(dspB);
    if (group < 0)
        xg = false;
    if (transport) {
        yam.stats = {};
        if (xmode == XgMode::Force)
            StartXg();
    }
}
void MidiEngine::SetReverbEnabled(bool en) {
    std::lock_guard lock(mutex);
    dsp.SetEnabled(en);
    dspB.SetEnabled(en);
    if (!en)
        dsp.Reset();
}
int MidiEngine::GetActiveVoiceCount() const {
    std::lock_guard lock(mutex);
    int n = 0;
    for (auto &v : voices)
        n += v.IsActive();
    return n;
}
void MidiEngine::GetChannelActivity(float *out) {
    std::lock_guard lock(mutex);
    // Legacy callers provide a 16-float buffer. Snapshot exposes both groups.
    for (int i = 0; i < MIDI_CHANNELS; i++) {
        *out++ = peaks[i];
        peaks[i] *= .88f;
    }
}
void MidiEngine::Update(int ch, AicaVoice &v) {
    auto &c = channels[ch];
    int level = c.volume, send = c.reverb;
    if (c.drum) {
        auto &d = gs.drums[DrumMap(ch)][v.note];
        level = level * d.level / 127;
        send = send * d.rev / 127;
    }
    int tone[8];
    for (int i = 0; i < 8; i++)
        tone[i] = std::clamp(c.tone[i] + (pins[ch] < 0 ? c.userTone[i] : 0), -64, 63);
    if (xg) {
        int hp = c.xp.hpf;
        if (c.drum) {
            auto &d = gs.drums[DrumMap(ch)][v.note];
            hp += d.highpass;
            int delta[] = {d.cutoff + d.velCut * (v.velocityX - 64) / 64, d.resonance, d.attack, d.decay,
                           d.release};
            for (int i = 0; i < 5; i++)
                tone[i + 2] = std::clamp(tone[i + 2] + delta[i], -64, 63);
            v.drumEq[0].Set(d.eq[0], d.eq[2], 7, -1);
            v.drumEq[1].Set(d.eq[1], d.eq[3], 7, 1);
        }
        v.hp = hp ? float(1 - std::exp(-.01 * std::exp2(hp / 10.))) : 0;
    }
    v.Tone(tone);
    if (c.soft)
        level = level * 3 / 4;
    auto old = v.motion;
    auto &m = v.motion;
    m = {};
    m.filter = c.soft ? -900 : 0;
    double amount[] = {c.modulation / 127.,          c.bend / 8192.,      c.pressure / 127.,
                       c.keyPressure[v.note] / 127., c.ccValue[0] / 127., c.ccValue[1] / 127.};
    for (int i = 0; i < 6; i++) {
        if (!amount[i])
            continue;
        auto &r = c.routes[i];
        m.pitch += r.pitch * amount[i];
        m.filter += r.cutoff * 150. * amount[i];
        m.gain += r.level * amount[i] / 64.;
        for (int j = 0; j < 2; j++) {
            auto &osc = m.lfo[j];
            auto &d = r.lfo[j];
            osc.rate += amount[i] * d.rate / 6.4;
            osc.pitch += amount[i] * d.pitch / 100.;
            osc.filter += amount[i] * d.filter;
            osc.amp += amount[i] * d.amp / 127.;
        }
    }
    for (int j = 0; j < 2; j++) {
        auto &osc = m.lfo[j];
        osc.rate = 6.283185307179586 *
                   std::clamp((osc.rate + (j ? 5.7 : 5.)) * (j ? 1. : std::exp2(tone[0] / 40.)), .1, 20.);
        if (old.lfo[j].rate)
            osc.offset = std::remainder(
                old.lfo[j].offset + (old.lfo[j].rate - osc.rate) * clock / SAMPLE_RATE, 6.283185307179586);
        m.active |= osc.pitch != 0 || osc.filter != 0 || osc.amp != 0;
    }
    v.UpdateMix(int(level * std::clamp(m.gain, 0., 2.)), c.expression, c.randomPan ? v.randomPan : c.pan,
                send);
    v.UpdatePitch(Pitch(ch, v.note) + m.pitch);
    v.FilterBend(m.filter);
}
AicaVoice *MidiEngine::Victim(const int *counts) {
    // Protect GS part reserves first, then prefer release tails and older voices.
    auto protectedPart = [&](const AicaVoice &v) { return counts[v.channel] <= channels[v.channel].reserve; };
    AicaVoice *slot = nullptr;
    for (auto &v : voices) {
        if (!v.IsActive())
            continue;
        if (!slot || (protectedPart(v) != protectedPart(*slot) ? !protectedPart(v)
                      : v.Releasing() != slot->Releasing()     ? v.Releasing()
                                                               : v.age < slot->age))
            slot = &v;
    }
    return slot;
}
bool MidiEngine::SetPolyphony(int limit) {
    if (std::find(std::begin(VOICE_LIMITS), std::end(VOICE_LIMITS), limit) == std::end(VOICE_LIMITS))
        return false;
    std::lock_guard lock(mutex);
    if (limit < int(voices.size())) {
        int count = 0, counts[Parts]{};
        for (auto &v : voices)
            if (v.IsActive()) {
                ++count;
                ++counts[v.channel];
            }
        while (count > limit) {
            auto *v = Victim(counts);
            --counts[v->channel];
            v->ForceStop();
            ++stats.trimmed;
            --count;
        }
        // Keep playing voices, envelopes, sustain state and age across a live resize.
        auto tail = std::remove_if(voices.begin(), voices.end(), [](const auto &v) { return !v.IsActive(); });
        for (auto it = tail; it != voices.end(); ++it)
            it->ForceStop();
    }
    voices.resize(limit);
    return true;
}
void MidiEngine::NoteOn(int ch, int key, int vel, int source) {
    auto &c = channels[ch];
    int bank = c.bank < 0 ? MpbBankManager::MapBank(ch & 15, 0, 0) : c.bank;
    VoiceParams layers[MAX_LAYERS];
    int sub = bank >= 398 ? c.program : 0;
    if (bank >= 398 && c.msb < 116)
        sub = bank == 399 ? 81 : 0;
    const bool drum = c.drum != 0;
    if ((xg && (vel < c.xp.lo || vel > c.xp.hi)) || key < c.low || key > c.high ||
        (drum && !gs.drums[DrumMap(ch)][key].on))
        return;
    vel = std::clamp((vel * c.depth + 32) / 64 + 2 * (c.offset - 64), 1, 127);
    // CC84 targets one existing note instance, including every SF2 layer.
    // Preserve its envelope, playback cursor and source ownership.
    if (!drum && c.portSource >= 0) {
        uint64_t latest = 0;
        for (auto &v : voices)
            if (v.IsActive() && !v.Releasing() && v.channel == ch && v.source == source &&
                v.note == c.portSource)
                latest = std::max(latest, v.age);
        if (latest) {
            int from = c.portSource;
            c.portSource = -1;
            c.previous = key;
            ++stats.ties;
            if (c.portTime && from != key)
                ++stats.glides;
            for (auto &v : voices)
                if (v.IsActive() && v.channel == ch && v.age == latest) {
                    v.Glide(from - key, c.portTime);
                    v.note = key;
                    v.held = true;
                    v.latched = false;
                    Update(ch, v);
                }
            return;
        }
    }
    bool connected = false;
    if (!drum && c.legato && pins[ch] < 0)
        for (auto &v : voices)
            if (v.IsActive() && v.held && v.source == source && v.channel == ch && v.note != key &&
                v.Preset() == c.preset) {
                connected = true;
                break;
            }
    const auto &patch = patches[drum][drum ? key : c.program];
    int n = 1;
    if (patch.samples.empty() && font->Count()) {
        bool secondary = false;
        int preset = pins[ch] >= 0 ? pins[ch] : c.preset, sampleKey = key;
        if (drum && pins[ch] < 0) {
            auto &d = gs.drums[DrumMap(ch)][key];
            if (d.kit >= 0) {
                int i = font->Find(128, d.kit);
                preset = i >= 0 ? i : font->Find(128, 0);
            }
            if (d.sampleKey >= 0)
                sampleKey = d.sampleKey;
        }
        if (xg && drum && pins[ch] < 0 && c.selectedBank == 126 && font->Find(126, c.program) < 0) {
            int effect = XgSample(c.program, key);
            if (effect >= 0) {
                preset = effect;
                sampleKey = 60;
                ++yam.stats.keyFallback;
            }
        }
        n = font->Select(preset, sampleKey, vel, layers,
                         (gs.gs || xg) && pins[ch] < 0 ? &secondary : nullptr);
        for (int i = 0; i < n; i++)
            layers[i].root += key - sampleKey;
        if (!n && xg && pins[ch] < 0 && drum) {
            int main = font->Find(128, 0);
            int alt = key < 27 ? std::max(35, key + 24) : key > 87 ? 35 + (key - 88) % 45 : key;
            n = font->Select(main, alt, vel, layers, &secondary);
            if (n) {
                ++yam.stats.keyFallback;
                for (int i = 0; i < n; i++)
                    layers[i].root += key - alt;
            }
        }
        if (secondary && source == File)
            ++stats.filled;
    } else if (patch.samples.empty()) {
        n = banks.Select(bank, sub, key, vel, layers);
    } else {
        auto &v = layers[0];
        v.samples = patch.samples.data();
        v.length = int(patch.samples.size());
        v.root = patch.root;
        v.loop = patch.loop >= 0;
        v.loopStart = v.loop ? patch.loop : 0;
    }
    if (!n) {
        c.portSource = -1;
        if (xg)
            ++yam.stats.empty;
        if (source == File && font->Count())
            ++stats.emptyNotes;
        return;
    }

    int sourceKey = c.portSource >= 0 ? c.portSource : c.porta ? c.previous : -1;
    int distance = (!drum && sourceKey >= 0 && c.portTime) ? sourceKey - key : 0;
    if (distance)
        ++stats.glides;
    c.previous = key;
    c.portSource = -1;
    // Limit note instances, not SF2 layers. Never steal another live source's key in poly mode.
    int assign = gs.gs || c.assign >= 0 ? c.Assignment() : 2;
    if (xg && drum) {
        auto a = gs.drums[DrumMap(ch)][key].assign;
        if (a >= 0)
            assign = a ? 2 : 0;
    }
    if (c.mono || assign != 2) {
        uint64_t newest = 0;
        for (auto &v : voices)
            if (v.channel == ch && v.note == key && v.source == source && v.IsActive())
                newest = std::max(newest, v.age);
        for (auto &v : voices)
            if (v.channel == ch &&
                (c.mono || (v.source == source && v.note == key && (!assign || v.age < newest))))
                v.ForceStop();
    }
    int pan = RandomPan();
    for (int i = 0; i < n; i++)
        Modify(ch, key, layers[i], pan);
    if (connected && layers[0].sf2) {
        ++stats.legato;
        for (int i = 0; i < n; i++) {
            auto &layer = layers[i];
            layer.attack = std::max(layer.attack, SAMPLE_RATE / 28);
            layer.mod.envPitch = 0;
            layer.mod.envFilter = 0;
        }
    }
    if (layers[0].sf2) {
        for (int i = 0; i < n; ++i)
            if (layers[i].group)
                for (auto &v : voices)
                    if (v.IsActive() && v.channel == ch && v.Preset() == layers[i].preset &&
                        v.Group() == layers[i].group)
                        v.ForceStop();
    } else if (drum) {
        for (auto &v : voices)
            if (v.IsActive() && v.channel == ch) {
                if ((layers[0].group && v.Group() == layers[0].group) ||
                    ((key == 42 || key == 44 || key == 46) && v.note == 46))
                    v.ForceStop();
            }
    }
    ++age;
    int counts[Parts]{}, active = 0;
    for (const auto &v : voices)
        if (v.IsActive()) {
            ++counts[v.channel];
            ++active;
        }
    size_t nextFree = 0;
    for (int i = 0; i < n; ++i) {
        AicaVoice *slot;
        if (active < int(voices.size())) {
            while (voices[nextFree].IsActive())
                ++nextFree;
            slot = &voices[nextFree++];
            ++active;
            stats.peakVoices = std::max(stats.peakVoices, active);
        } else {
            slot = Victim(counts);
            ++stats.steals;
            if (slot->Releasing())
                ++stats.releaseSteals;
            --counts[slot->channel];
        }
        ++counts[ch];
        layers[i].linear = linear;
        slot->velocityX = vel;
        slot->history[0] = slot->history[1] = 0;
        slot->drumEq[0] = {};
        slot->drumEq[1] = {};
        if (xg && drum)
            layers[i].tune += gs.drums[DrumMap(ch)][key].velPitch * (vel - 64) / 640.;
        slot->KeyOn(ch, key, vel, layers[i], age);
        slot->Glide(distance, c.portTime);
        slot->source = source;
        slot->randomPan = pan;
        Update(ch, *slot);
    }
}
void MidiEngine::Control(int ch, int cc, int val) {
    auto &c = channels[ch];
    if (!xg && c.efx && (!gs.dual || !c.port) && cc > 0 && cc <= 95 &&
        (cc == insert.reg[27] || cc == insert.reg[29])) {
        insert.Control(cc, val);
        ++stats.controls;
    }
    for (int i = 0; i < 2; i++)
        if (cc == c.assignCC[i] && (gsEnabled || xg)) {
            c.ccValue[i] = val;
            Refresh(ch);
        }
    switch (cc) {
    case 0:
        c.msb = val;
        return;
    case 32:
        c.lsb = val;
        return;
    case 1:
        c.modulation = val;
        break;
    case 5:
        if (gsEnabled || xg)
            c.portTime = val;
        return;
    case 65:
        if (gsEnabled || xg)
            c.porta = val >= 64;
        return;
    case 84:
        if (gsEnabled || xg)
            c.portSource = val;
        return;
    case 66:
        if (!gsEnabled && !xg)
            return;
        if (c.sostenuto != (val >= 64)) {
            c.sostenuto = val >= 64;
            for (auto &v : voices)
                if (v.channel == ch)
                    v.latched = c.sostenuto && v.held;
        }
        break;
    case 67:
        if (gsEnabled || xg)
            c.soft = val >= 64;
        break;
    case 7:
        c.volume = val;
        break;
    case 10:
        c.randomPan = xg && !val;
        c.pan = c.randomPan ? 64 : val;
        break;
    case 11:
        c.expression = val;
        break;
    case 64:
        c.pedal = val >= 64;
        break;
    case 91:
        c.reverb = val;
        break;
    case 94:
        if (gsEnabled || xg)
            c.delay = val;
        break;
    case 75:
    case 76:
    case 77:
    case 78:
        if (xg) {
            constexpr int target[] = {5, 0, 1, 7};
            c.tone[target[cc - 75]] = val - 64;
        }
        break;
    case 71:
    case 72:
    case 73:
    case 74:
        if (gsEnabled || xg) {
            constexpr int toneIndex[] = {3, 6, 4, 2};
            c.tone[toneIndex[cc - 71]] = val - 64;
        }
        break;
    case 93:
        if (gsEnabled || xg)
            c.chorus = val;
        break;
    case 98:
        c.nrpn = true;
        c.nrpnLo = val;
        return;
    case 99:
        c.nrpn = true;
        c.nrpnHi = val;
        return;
    case 100:
        c.nrpn = false;
        c.rpnLo = val;
        return;
    case 101:
        c.nrpn = false;
        c.rpnHi = val;
        return;
    case 6:
    case 38:
        ApplyData(ch, cc, val);
        break;
    case 126:
    case 127:
        c.mono = cc == 126;
        cc = 123;
        break;
    case 120:
    case 123:
        break;
    case 124:
    case 125:
        cc = 123;
        break;
    case 121:
        c.pedal = c.sostenuto = c.soft = c.porta = false;
        c.previous = c.portSource = -1;
        for (auto &v : voices)
            if (v.channel == ch)
                v.latched = false;
        c.expression = 127;
        c.pressure = c.modulation = c.bend = 0;
        c.ccValue[0] = c.ccValue[1] = 0;
        std::fill_n(c.keyPressure, 128, 0);
        c.rpnLo = c.rpnHi = c.nrpnLo = c.nrpnHi = 127;
        c.nrpn = false;
        break;
    default:
        return;
    }
    for (auto &v : voices)
        if (v.IsActive() && v.channel == ch) {
            if (cc == 120) {
                v.ForceStop();
                continue;
            }
            if (cc == 123)
                v.held = false;
            if (!c.pedal && !v.held && !v.latched)
                v.KeyOff();
            Update(ch, v);
        }
}
void MidiEngine::Message(int status, int a, int b, int source, int port) {
    if (unsigned(port) > 3)
        return;
    if ((status & 240) == 0x90 && b)
        ++stats.notes[port];
    if (!xg && gsEnabled && (status & 240) == 0xc0 && options.patchChannel == port * 16 + (status & 15)) {
        Use(Store::Factory, a, 0, false);
        return;
    }
    uint64_t mask = Targets(status, a, port);
    if (unsigned(source) < SourceCount)
        inputs[source].touched |= mask;
    for (int ch = 0; ch < Parts; ++ch)
        if (mask & (1ull << ch))
            PartMessage(ch, status, a, b, source);
}
void MidiEngine::PartMessage(int ch, int status, int a, int b, int source) {
    auto &c = channels[ch];
    switch (status & 240) {
    case 0x90:
        if (b) {
            c.keyPressure[a] = 0;
            NoteOn(ch, a, b, source);
            break;
        }
        [[fallthrough]];
    case 0x80: {
        int off = c.drum ? gs.drums[DrumMap(ch)][a].off : 1;
        uint64_t id = UINT64_MAX;
        for (auto &v : voices)
            if (v.IsActive() && v.source == source && v.channel == ch && v.note == a && v.held &&
                (off == 1 || (off < 0 && v.LoopedFont())))
                id = std::min(id, v.age);
        for (auto &v : voices)
            if (v.age == id && v.channel == ch) {
                v.held = false;
                if (!c.pedal && !v.latched)
                    v.KeyOff();
            }
        break;
    }
    case 0xb0:
        Control(ch, a, b);
        break;
    case 0xc0:
        if (gs.gs && c.drum && c.msb)
            break;
        Program(ch, a);
        c.bank = MpbBankManager::MapBank(ch & 15, c.msb, a);
        break;
    case 0xa0:
        c.keyPressure[a] = b;
        for (auto &v : voices)
            if (v.IsActive() && v.channel == ch && v.note == a)
                Update(ch, v);
        break;
    case 0xd0:
        if (!xg && c.efx && (!gs.dual || !c.port))
            insert.Control(96, a);
        c.pressure = a;
        Refresh(ch);
        break;
    case 0xe0:
        c.bend = (b << 7) + a - 8192;
        if (!xg && c.efx && (!gs.dual || !c.port))
            insert.Control(97, c.bend / 64);
        Refresh(ch);
        break;
    }
    if (xg && (status & 240) >= 0xb0)
        XgMod(ch);
}
void MidiEngine::FileEvent(int status, int a, int b, int port) {
    std::lock_guard lock(mutex);
    Message(status, a, b, File, options.Route(port));
}
void MidiEngine::ReleaseSource(int source, bool immediate) {
    std::lock_guard lock(mutex);
    for (auto &v : voices)
        if (v.IsActive() && v.source == source) {
            if (immediate)
                v.ForceStop();
            else
                v.KeyOff();
        }
}
void MidiEngine::ResetStream(int source) {
    std::lock_guard lock(mutex);
    if (source >= 0 && source < SourceCount)
        inputs[source] = {};
}
void MidiEngine::ProcessMidiPacket(const uint8_t *data, size_t size, int source) {
    std::lock_guard lock(mutex);
    if (source < 0 || source >= SourceCount)
        return;
    Expire();
    int port = options.Route(source >= VirtualB);
    if (port < 0)
        return;
    auto &stream = inputs[source];
    if (size)
        stream.last = std::chrono::steady_clock::now();
    for (size_t i = 0; i < size; ++i) {
        auto b = data[i];
        if (b == 0xfe && source != File && source != Keyboard)
            stream.sensing = true;
        if (b >= 0xf8)
            continue;
        if (b == 0xf0 || stream.sysex.open) {
            bool consume = b < 128 || b == 0xf0 || b == 0xf7;
            stream.status = 0;
            stream.pending = false;
            stream.sysex.feed(b, [&](const uint8_t *p, size_t n) { Exclusive(p, n, false, port); });
            if (consume)
                continue;
        }
        if (b >= 128) {
            stream.status = b < 0xf0 ? b : 0;
            stream.pending = false;
        } else if (stream.status) {
            int type = stream.status & 240;
            if (type == 0xc0 || type == 0xd0)
                Message(stream.status, b, 0, source, port);
            else if (stream.pending) {
                Message(stream.status, stream.a, b, source, port);
                stream.pending = false;
            } else {
                stream.a = b;
                stream.pending = true;
            }
        }
    }
}
void MidiEngine::Render(int16_t *output, size_t frames) {
    std::lock_guard lock(mutex);
    Expire();
    const float master = boost * volume.load() / 100.f;
    float gainL[2]{}, gainR[2]{};
    int groups = gs.dual ? 2 : 1;
    for (int i = 0; i < groups; i++) {
        auto &patch = gs.Common(i);
        gainL[i] = (patch.pan <= 64 ? 1.f : (127 - patch.pan) / 63.f) * (patch.volume / 127.f);
        gainR[i] = (patch.pan >= 64 ? 1.f : (patch.pan - 1) / 63.f) * (patch.volume / 127.f);
    }
    auto limit = [master, this](int x) {
        float y = x * master;
        float excess = std::abs(y) - 24576.f;
        if (!limiter)
            return int16_t(std::clamp(y, -32768.f, 32767.f));
        if (excess > 0)
            y = std::copysign(24576.f + 8190.f * excess / (8190.f + excess), y);
        return int16_t(y);
    };
    // MIDI events split Render calls. No new voice can start during this block.
    // Walk just the active subset per sample, preserving slot order.
    int live = 0;
    for (auto &voice : voices)
        if (voice.IsActive())
            playing[live++] = &voice;
    while (frames--) {
        struct Mix {
            int l = 0, r = 0, send = 0, chorusSend = 0, echoIn = 0, eqL = 0, eqR = 0;
        } mix[2];
        int32_t bus[Parts][2]{};
        XgBus xb[Parts]{};
        uint64_t xlive = 0;
        int inL = 0, inR = 0;
        int remaining = 0;
        for (int i = 0; i < live; ++i) {
            auto &v = *playing[i];
            int ch = v.channel;
            auto &c = channels[ch];
            int32_t sl = 0, sr = 0, wet = 0;
            int chorus = c.chorus;
            if (c.drum)
                chorus = chorus * gs.drums[DrumMap(ch)][v.note].chorus / 127;
            auto &m = v.motion;
            float gain = 1;
            bool tick = !(clock & 63);
            if (m.active || (tick && (v.Sliding() || (xg && (c.xp.peg[0] || c.xp.peg[2]))))) {
                double pitch = m.pitch, filter = m.filter;
                for (auto &osc : m.lfo) {
                    if (!osc.amp && (!tick || (!osc.pitch && !osc.filter)))
                        continue;
                    double wave = std::sin(clock * osc.rate / SAMPLE_RATE + osc.offset);
                    pitch += osc.pitch * wave;
                    filter += osc.filter * wave;
                    gain *= float(1. - std::clamp(osc.amp, -1., 1.) * .5 * (1. + wave));
                }
                if (tick) {
                    v.UpdatePitch(Pitch(ch, v.note) + pitch + (xg ? v.EnvelopePitch(c.xp.peg) : 0));
                    v.FilterBend(filter);
                }
            }
            v.Step(sl, sr, wet);
            if (xg && (v.hp || v.drumEq[0].active || v.drumEq[1].active)) {
                auto apply = [&](float x, int side) {
                    if (v.hp) {
                        v.history[side] += v.hp * (x - v.history[side]);
                        x -= v.history[side];
                    }
                    for (auto &eq : v.drumEq)
                        x = eq.Step(x, side);
                    return int(std::clamp(x, -1000000.f, 1000000.f));
                };
                sl = apply(float(sl), 0);
                sr = apply(float(sr), 1);
            }
            if (v.IsActive())
                playing[remaining++] = &v;
            if (gain != 1) {
                sl = int(sl * gain);
                sr = int(sr * gain);
                wet = int(wet * gain);
            }
            if (!(muted & (1ull << ch))) {
                bus[ch][0] += sl;
                bus[ch][1] += sr;
                if (xg) {
                    auto &b = xb[ch];
                    xlive |= 1ull << ch;
                    b.l += float(sl);
                    b.r += float(sr);
                    if (c.drum) {
                        auto &d = gs.drums[DrumMap(ch)][v.note];
                        float mid = (sl + sr) / 254.f;
                        b.cho += mid * d.chorus;
                        b.rev += mid * d.rev;
                        b.var += mid * d.delay;
                    }
                    continue;
                }
                if (useInsert && insert.type && c.efx && (!gs.dual || !c.port)) {
                    inL += sl;
                    inR += sr;
                    continue;
                }
                auto &[l, r, send, chorusSend, echoIn, eqL, eqR] = mix[gs.dual && ch < 32 ? ch / 16 : 0];
                if (c.eq && !gs.dual) {
                    eqL += sl;
                    eqR += sr;
                } else {
                    l += sl;
                    r += sr;
                }
                int ds = c.delay;
                if (c.drum)
                    ds = ds * gs.drums[DrumMap(ch)][v.note].delay / 127;
                echoIn += int((sl + sr) * (ds / 254.f));
                send += wet;
                if (chorus)
                    chorusSend += int((sl + sr) * (chorus / 254.f));
            }
        }
        live = remaining;
        for (int ch = 0; ch < Parts; ch++)
            peaks[ch] = std::max(peaks[ch], std::max(std::abs(bus[ch][0]), std::abs(bus[ch][1])) / 32768.f);
        if (!xg && useInsert && insert.type) {
            insert.Step(inL, inR);
            auto &a = mix[0];
            auto &p = insert.reg;
            if (p[31] && !gs.dual) {
                a.eqL += inL;
                a.eqR += inR;
            } else {
                a.l += inL;
                a.r += inR;
            }
            double mono = (inL + inR) / 254.;
            a.send += int(mono * p[23]);
            a.chorusSend += int(mono * p[24]);
            a.echoIn += int(mono * p[25]);
        }
        float left = 0, right = 0;
        if (xg) {
            XgMix(xb, xlive, left, right);
            left *= gainL[0];
            right *= gainR[0];
        } else
            for (int i = 0; i < groups; i++) {
                auto &[l, r, send, chorusSend, echoIn, eqL, eqR] = mix[i];
                auto &fx = i ? fxB : effects;
                int wl = 0, wr = 0;
                fx.Step(i ? dspB : dsp, send, chorusSend, gs.dual ? 0 : echoIn, wl, wr);
                left += (l + fx.Equalize(eqL, 0) + wl) * gainL[i];
                right += (r + fx.Equalize(eqR, 1) + wr) * gainR[i];
            }
        *output++ = limit(int(left));
        *output++ = limit(int(right));
        lrPeak[0] = std::max(lrPeak[0], std::abs(int(output[-2])));
        lrPeak[1] = std::max(lrPeak[1], std::abs(int(output[-1])));
        ++clock;
    }
}
} // namespace Aica
