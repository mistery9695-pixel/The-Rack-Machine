#include "PluginProcessor.h"
#include "PluginEditor.h"
using namespace rm;

juce::AudioProcessorValueTreeState::ParameterLayout RackMachineProcessor::layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "master", 1 }, "Master Output",
                                                        juce::NormalisableRange<float> (-36, 12), 0.0f));
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "bypass", 1 }, "Bypass", false));
    for (int i = 1; i <= kNumMacros; ++i)
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "macro" + juce::String (i), 1 },
                                                            "Macro " + juce::String (i), 0.0f, 1.0f, 0.0f));
    return l;
}

RackMachineProcessor::RackMachineProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "P", layout())
{
    masterRaw = apvts.getRawParameterValue ("master");
    bypass = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));
    for (int i = 0; i < kNumMacros; ++i) macroRaw[i] = apvts.getRawParameterValue ("macro" + juce::String (i + 1));
    rack.reserve (kMaxSlots);
    publish();
}

bool RackMachineProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto out = b.getMainOutputChannelSet();
    return b.getMainInputChannelSet() == out
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void RackMachineProcessor::prepareToPlay (double rate, int)
{
    sr = rate;
    for (auto& d : dsp) { d.fx.prepare (rate); d.gen = 0; d.on = 0; }
    fastEnv = slowEnv = 0; retrigHold = 0;
    lastGain = juce::Decibels::decibelsToGain (masterRaw->load());
    bypassMix = bypass->get() ? 1.0f : 0.0f;
}

void RackMachineProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), chans = buffer.getNumChannels();
    if (total == 0 || chans == 0) return;

    double bpm = 120, ppq = 0; bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = juce::jlimit (20.0, 400.0, *b);
            if (auto q = pos->getPpqPosition()) { ppq = *q; playing = pos->getIsPlaying(); }
        }

    const Snapshot& snap = exchange.front();
    float peaks[2] {};

    for (int offset = 0; offset < total; offset += kSub)
    {
        const int n = juce::jmin (kSub, total - offset);
        float L[kSub], R[kSub], inL[kSub], inR[kSub];
        std::copy_n (buffer.getReadPointer (0) + offset, n, L);
        std::copy_n (buffer.getReadPointer (chans > 1 ? 1 : 0) + offset, n, R);
        std::copy_n (L, n, inL); std::copy_n (R, n, inR);

        // detector de transitorios para TRIG / ENV
        float blockPeak = 0;
        for (int i = 0; i < n; ++i) blockPeak = juce::jmax (blockPeak, std::abs (L[i]), std::abs (R[i]));
        const float fa = std::exp (-(float) n / (float) (sr * 0.002)), sl = std::exp (-(float) n / (float) (sr * 0.15));
        fastEnv = blockPeak + (blockPeak > fastEnv ? fa : sl) * (fastEnv - blockPeak);
        const bool trigger = retrigHold <= 0 && fastEnv > slowEnv * 2.0f + 0.02f;
        slowEnv = fastEnv + sl * (slowEnv - fastEnv);
        retrigHold = trigger ? (int) (sr * 0.09) : juce::jmax (0, retrigHold - n);

        float src[kNumSources];
        for (int i = 0; i < kNumLfos; ++i)
        {
            auto& s = lfos[i];
            const int mode = s.mode.load();
            const bool synced = s.sync.load() == 1;
            const float rate = s.rate.load();
            const double beats = divisionBeats (rate);
            const double hz = synced ? bpm / 60.0 / beats : 0.02 * std::pow (1000.0, (double) rate);
            if (trigger && mode != 0) phase[i] = 0;
            if (mode == 0 && synced && playing)
            {
                const double p = (ppq + offset * bpm / (60.0 * sr)) / beats;
                phase[i] = p - std::floor (p);
            }
            const float x = (float) phase[i] * kLutSize;
            const int a = juce::jlimit (0, kLutSize - 1, (int) x);
            const float raw = snap.lut[i][a] + (x - (float) a) * (snap.lut[i][a + 1] - snap.lut[i][a]);
            const float tau = 0.001f + s.smooth.load() * 0.25f;
            lfoOut[i] += (1 - std::exp (-(float) n / ((float) sr * tau))) * (raw - lfoOut[i]);
            src[i] = lfoOut[i];
            lfoPhase[i] = (float) phase[i];
            phase[i] += hz * n / sr;
            if (mode == 2) phase[i] = juce::jmin (phase[i], 1.0);
            else phase[i] -= std::floor (phase[i]);
        }
        for (int i = 0; i < kNumMacros; ++i) src[kNumLfos + i] = macroRaw[i]->load();
        for (int i = 0; i < kNumSources; ++i) sourceValue[i] = src[i];

        const float smooth = 1 - std::exp (-(float) n / (float) (sr * 0.012));
        for (int r = 0; r < snap.count; ++r)
        {
            const FxItem& item = snap.items[r];
            SlotDsp& d = dsp[(size_t) item.slot];
            SlotModel& m = slots[(size_t) item.slot];
            const auto& info = fxInfo()[(size_t) item.type];
            const int np = (int) info.params.size();
            const bool fresh = d.gen != item.gen;
            if (fresh) { d.fx.reset (usesDelayLines (item.type)); d.gen = item.gen; d.on = 0; }

            const float onTarget = item.enabled ? 1.0f : 0.0f;
            if (onTarget == 0 && d.on <= 0) continue;

            float v[kMaxParams] {}, nv[kMaxParams] {};
            for (int p = 0; p < np; ++p)
            {
                const auto& q = info.params[(size_t) p];
                float target = m.base[p].load();
                const bool choice = q.kind == Kind::Choice;
                if (! choice)
                    for (int s = 0; s < kNumSources; ++s)
                        if (m.linked[p][s].load()) target += m.depth[p][s].load() * src[s];
                target = juce::jlimit (0.0f, 1.0f, target);
                const bool snapValue = fresh || choice || (item.type == Delay && (p == 3 || p == 4));
                d.cur[p] = snapValue ? target : d.cur[p] + smooth * (target - d.cur[p]);
                nv[p] = d.cur[p];
                v[p] = q.map (nv[p]);
            }

            float dl[kSub], dr[kSub];
            std::copy_n (L, n, dl); std::copy_n (R, n, dr);
            d.fx.process (item.type, L, R, n, v, nv, bpm);

            // fundido al activar/desactivar y protección frente a NaN
            const float step = (float) n / (float) (sr * 0.01);
            const float next = juce::jlimit (0.0f, 1.0f, d.on + (onTarget > d.on ? step : -step));
            bool ok = true;
            for (int i = 0; i < n; ++i)
            {
                const float k = d.on + (next - d.on) * (float) (i + 1) / (float) n;
                L[i] = dl[i] + k * (L[i] - dl[i]);
                R[i] = dr[i] + k * (R[i] - dr[i]);
                ok = ok && std::isfinite (L[i]) && std::isfinite (R[i]);
            }
            d.on = next;
            if (! ok) { d.fx.reset(); std::copy_n (dl, n, L); std::copy_n (dr, n, R); }
        }

        const float gain = juce::Decibels::decibelsToGain (masterRaw->load());
        const float byTarget = bypass->get() ? 1.0f : 0.0f;
        const float step = (float) n / (float) (sr * 0.01);
        const float nextBy = juce::jlimit (0.0f, 1.0f, bypassMix + (byTarget > bypassMix ? step : -step));
        for (int i = 0; i < n; ++i)
        {
            const float a = (float) (i + 1) / (float) n;
            const float g = lastGain + (gain - lastGain) * a, b = bypassMix + (nextBy - bypassMix) * a;
            L[i] = juce::jlimit (-8.0f, 8.0f, L[i] * g) * (1 - b) + inL[i] * b;
            R[i] = juce::jlimit (-8.0f, 8.0f, R[i] * g) * (1 - b) + inR[i] * b;
            peaks[0] = juce::jmax (peaks[0], std::abs (L[i])); peaks[1] = juce::jmax (peaks[1], std::abs (R[i]));
        }
        lastGain = gain; bypassMix = nextBy;

        if (chans > 1) { std::copy_n (L, n, buffer.getWritePointer (0) + offset); std::copy_n (R, n, buffer.getWritePointer (1) + offset); }
        else for (int i = 0; i < n; ++i) buffer.setSample (0, offset + i, 0.5f * (L[i] + R[i]));
    }
    for (int c = 0; c < 2; ++c) peak[c] = juce::jmax (peaks[c], peak[c].load() * 0.85f);
}

float RackMachineProcessor::modulated (int slot, int p) const
{
    float v = slots[(size_t) slot].base[p].load();
    for (int s = 0; s < kNumSources; ++s)
        if (isLinked (slot, p, s)) v += getDepth (slot, p, s) * sourceValue[s].load();
    return juce::jlimit (0.0f, 1.0f, v);
}

// ------------------------------------------------------------------ modelo
void RackMachineProcessor::publish()
{
    auto& s = exchange.back();
    s.count = (int) rack.size();
    std::copy (rack.begin(), rack.end(), s.items);
    for (int i = 0; i < kNumLfos; ++i)
        for (int k = 0; k <= kLutSize; ++k)
            s.lut[i][k] = lfos[i].shape.eval ((float) k / kLutSize);
    exchange.publish();
}

std::vector<FxItem> RackMachineProcessor::getRack() const { const juce::ScopedLock l (modelLock); return rack; }

int RackMachineProcessor::createSlot (int type)
{
    if ((int) rack.size() >= kMaxSlots || type < 0 || type >= kNumTypes) return -1;
    int slot = 0;
    while (std::any_of (rack.begin(), rack.end(), [slot] (const FxItem& i) { return i.slot == slot; })) ++slot;
    auto& m = slots[(size_t) slot];
    for (int p = 0; p < kMaxParams; ++p)
    {
        m.base[p] = p < (int) fxInfo()[(size_t) type].params.size() ? defaultNorm (type, p) : 0.0f;
        for (int s = 0; s < kNumSources; ++s) unlink (slot, p, s);
    }
    rack.push_back ({ slot, nextGen++, type, true });
    return slot;
}

int RackMachineProcessor::addFx (int type)
{
    const juce::ScopedLock l (modelLock);
    const int s = createSlot (type);
    if (s >= 0) { publish(); ++structureVersion; }
    return s;
}

void RackMachineProcessor::removeFx (int slot)
{
    const juce::ScopedLock l (modelLock);
    std::erase_if (rack, [slot] (const FxItem& i) { return i.slot == slot; });
    publish(); ++structureVersion;
}

int RackMachineProcessor::duplicateFx (int slot)
{
    const juce::ScopedLock l (modelLock);
    const auto it = std::find_if (rack.begin(), rack.end(), [slot] (const FxItem& i) { return i.slot == slot; });
    if (it == rack.end() || (int) rack.size() >= kMaxSlots) return -1;
    const auto index = it - rack.begin();
    const FxItem src = *it;
    const int d = createSlot (src.type);
    for (int p = 0; p < kMaxParams; ++p)
    {
        setParam (d, p, getParam (slot, p));
        for (int s = 0; s < kNumSources; ++s)
            if (isLinked (slot, p, s)) link (d, p, s, getDepth (slot, p, s));
    }
    rack.back().enabled = src.enabled;
    std::rotate (rack.begin() + index + 1, rack.end() - 1, rack.end());
    publish(); ++structureVersion;
    return d;
}

void RackMachineProcessor::moveFx (int from, int to)
{
    const juce::ScopedLock l (modelLock);
    const int n = (int) rack.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
    const FxItem item = rack[(size_t) from];
    rack.erase (rack.begin() + from);
    rack.insert (rack.begin() + to, item);
    publish(); ++structureVersion;
}

void RackMachineProcessor::toggleFx (int slot)
{
    const juce::ScopedLock l (modelLock);
    for (auto& i : rack) if (i.slot == slot) i.enabled = ! i.enabled;
    publish(); ++structureVersion;
}

void RackMachineProcessor::clearRack()
{
    const juce::ScopedLock l (modelLock);
    rack.clear(); publish(); ++structureVersion;
}

// ------------------------------------------------------------------ estado
juce::ValueTree RackMachineProcessor::toTree() const
{
    const juce::ScopedLock l (modelLock);
    juce::ValueTree t ("RACKMACHINE");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("preset", presetName, nullptr);
    for (auto* id : { "master", "bypass", "macro1", "macro2", "macro3", "macro4" })
        t.setProperty (id, apvts.getParameter (id)->getValue(), nullptr);
    for (auto& item : rack)
    {
        juce::ValueTree fx ("FX");
        fx.setProperty ("type", item.type, nullptr);
        fx.setProperty ("on", item.enabled, nullptr);
        for (int p = 0; p < (int) fxInfo()[(size_t) item.type].params.size(); ++p)
        {
            fx.setProperty ("p" + juce::String (p), getParam (item.slot, p), nullptr);
            for (int s = 0; s < kNumSources; ++s)
                if (isLinked (item.slot, p, s))
                {
                    juce::ValueTree ln ("LINK");
                    ln.setProperty ("p", p, nullptr); ln.setProperty ("src", s, nullptr);
                    ln.setProperty ("depth", getDepth (item.slot, p, s), nullptr);
                    fx.appendChild (ln, nullptr);
                }
        }
        t.appendChild (fx, nullptr);
    }
    for (auto& f : lfos)
    {
        juce::ValueTree x ("LFO");
        x.setProperty ("nodes", f.shape.toString(), nullptr);
        x.setProperty ("mode", f.mode.load(), nullptr);
        x.setProperty ("sync", f.sync.load(), nullptr);
        x.setProperty ("rate", f.rate.load(), nullptr);
        x.setProperty ("smooth", f.smooth.load(), nullptr);
        x.setProperty ("grid", f.grid, nullptr);
        t.appendChild (x, nullptr);
    }
    return t;
}

void RackMachineProcessor::fromTree (const juce::ValueTree& t)
{
    if (! t.hasType ("RACKMACHINE")) return;
    const juce::ScopedLock l (modelLock);
    presetName = t.getProperty ("preset", "User").toString();
    for (auto* id : { "master", "bypass", "macro1", "macro2", "macro3", "macro4" })
        if (t.hasProperty (id)) apvts.getParameter (id)->setValueNotifyingHost ((float) t.getProperty (id));
    rack.clear();
    int lfoIndex = 0;
    for (const auto& c : t)
    {
        if (c.hasType ("FX"))
        {
            const int s = createSlot ((int) c.getProperty ("type", -1));
            if (s < 0) continue;
            rack.back().enabled = (bool) c.getProperty ("on", true);
            for (int p = 0; p < kMaxParams; ++p)
                if (c.hasProperty ("p" + juce::String (p))) setParam (s, p, (float) c.getProperty ("p" + juce::String (p)));
            for (const auto& ln : c)
            {
                const int p = ln.getProperty ("p", -1), src = ln.getProperty ("src", -1);
                if (p >= 0 && p < kMaxParams && src >= 0 && src < kNumSources) link (s, p, src, (float) ln.getProperty ("depth", 0.0f));
            }
        }
        else if (c.hasType ("LFO") && lfoIndex < kNumLfos)
        {
            auto& f = lfos[lfoIndex++];
            f.shape.fromString (c.getProperty ("nodes").toString());
            f.mode = juce::jlimit (0, 2, (int) c.getProperty ("mode", 0));
            f.sync = juce::jlimit (0, 1, (int) c.getProperty ("sync", 1));
            f.rate = juce::jlimit (0.0f, 1.0f, (float) c.getProperty ("rate", 0.46f));
            f.smooth = juce::jlimit (0.0f, 1.0f, (float) c.getProperty ("smooth", 0.05f));
            f.grid = juce::jlimit (1, 32, (int) c.getProperty ("grid", 8));
        }
    }
    publish(); ++structureVersion;
}

void RackMachineProcessor::checkpoint()
{
    auto now = toTree();
    if (! undoStack.empty() && undoStack.back().isEquivalentTo (now)) return;
    undoStack.push_back (now);
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void RackMachineProcessor::undo()
{
    const auto now = toTree();
    while (! undoStack.empty() && undoStack.back().isEquivalentTo (now)) undoStack.pop_back();
    if (undoStack.empty()) return;
    redoStack.push_back (now);
    const auto t = undoStack.back(); undoStack.pop_back();
    fromTree (t);
}

void RackMachineProcessor::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (toTree());
    const auto t = redoStack.back(); redoStack.pop_back();
    fromTree (t);
}

juce::StringArray RackMachineProcessor::factoryNames()
{
    return { "INIT - Clean Space", "OTT + Dual Disperser Stack", "Dub Delay Hall", "Wobble Grit" };
}

void RackMachineProcessor::loadFactory (int index)
{
    if (index < 0 || index >= factoryNames().size()) return;
    checkpoint();
    const juce::ScopedLock l (modelLock);
    clearRack();
    presetName = factoryNames()[index];
    for (auto& f : lfos) { f.shape = {}; f.mode = 0; f.sync = 1; f.rate = 6.0f / 13.0f; f.smooth = 0.05f; f.grid = 8; }
    auto set = [this] (int slot, int p, float value)
    {
        for (auto& i : getRack())
            if (i.slot == slot) setParam (slot, p, fxInfo()[(size_t) i.type].params[(size_t) p].unmap (value));
    };
    if (index == 1)
    {
        const int a = addFx (Disperser), b = addFx (Disperser); addFx (Compressor);
        set (a, 0, 180); set (b, 0, 1400); set (b, 1, 16);
        link (a, 0, 0, 0.25f);
    }
    else if (index == 2) { addFx (Filter); addFx (Delay); const int r = addFx (Reverb); set (r, 2, 4.5f); }
    else if (index == 3)
    {
        const int d = addFx (Distortion), f = addFx (Filter); addFx (EQ);
        set (d, 0, 6); set (d, 4, 0.35f); set (f, 1, 250); set (f, 2, 0.6f);
        lfos[0].shape.setPreset (1); lfos[0].rate = 9.0f / 13.0f;
        link (f, 1, 0, 0.5f);
    }
    lfoShapeChanged();
}

void RackMachineProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = toTree().createXml()) copyXmlToBinary (*xml, dest);
}

void RackMachineProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size)) fromTree (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* RackMachineProcessor::createEditor() { return new RackMachineEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RackMachineProcessor(); }
