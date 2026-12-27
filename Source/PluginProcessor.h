#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Effects.h"
#include "Lfo.h"

struct FxItem { int slot; juce::uint32 gen; int type; bool enabled; };

// Intercambio lock-free (un escritor, un lector) del orden del rack y las tablas de los LFO
struct Snapshot
{
    int count = 0;
    FxItem items[rm::kMaxSlots] {};
    float lut[rm::kNumLfos][rm::kLutSize + 1] {};
};
class TripleBuffer
{
public:
    Snapshot& back() { return buf[w]; }
    void publish() { w = mid.exchange (w | 4) & 3; }
    const Snapshot& front() { if (mid.load() & 4) r = mid.exchange (r) & 3; return buf[r]; }
private:
    Snapshot buf[3]; int w = 0, r = 2; std::atomic<int> mid { 1 };
};

// Ajustes de cada LFO
struct LfoState
{
    rm::LfoShape shape;                       // solo hilo de mensajes (bajo modelLock)
    std::atomic<int> mode { 0 }, sync { 1 };  // FREE/TRIG/ENV, Hz/BPM
    std::atomic<float> rate { 6.0f / 13.0f }, smooth { 0.05f };
    int grid = 8;
};

class RackMachineProcessor : public juce::AudioProcessor
{
public:
    RackMachineProcessor();

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Rack Machine"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass; }

    // ---- modelo (hilo de mensajes) ----
    std::vector<FxItem> getRack() const;
    int addFx (int type);                       // -1 si el rack está lleno
    void removeFx (int slot);
    int duplicateFx (int slot);
    void moveFx (int from, int to);
    void toggleFx (int slot);
    void clearRack();
    float getParam (int slot, int p) const       { return slots[slot].base[p].load(); }
    void setParam (int slot, int p, float n)     { slots[slot].base[p] = juce::jlimit (0.0f, 1.0f, n); }
    bool isLinked (int slot, int p, int s) const { return slots[slot].linked[p][s].load(); }
    float getDepth (int slot, int p, int s) const { return slots[slot].depth[p][s].load(); }
    void link (int slot, int p, int s, float d)  { slots[slot].depth[p][s] = juce::jlimit (-1.0f, 1.0f, d); slots[slot].linked[p][s] = true; }
    void unlink (int slot, int p, int s)         { slots[slot].linked[p][s] = false; slots[slot].depth[p][s] = 0; }
    float modulated (int slot, int p) const;
    juce::CriticalSection& getLock() const       { return modelLock; }   // para editar las curvas
    LfoState& lfo (int i) { return lfos[i]; }
    void lfoShapeChanged() { const juce::ScopedLock l (modelLock); publish(); }

    void checkpoint();
    void undo();
    void redo();
    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree&);
    static juce::StringArray factoryNames();
    void loadFactory (int);

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<int> structureVersion { 0 };
    std::atomic<float> lfoPhase[rm::kNumLfos] {}, peak[2] {};
    juce::String presetName { "INIT - Clean Space" };

private:
    struct SlotModel
    {
        std::atomic<float> base[rm::kMaxParams] {};
        std::atomic<float> depth[rm::kMaxParams][rm::kNumSources] {};
        std::atomic<bool> linked[rm::kMaxParams][rm::kNumSources] {};
    };
    struct SlotDsp { rm::FxSlot fx; juce::uint32 gen = 0; float cur[rm::kMaxParams] {}; float on = 0; };

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void publish();
    int createSlot (int type);                  // requiere modelLock; no publica

    mutable juce::CriticalSection modelLock;    // nunca se usa en el hilo de audio
    std::array<SlotModel, rm::kMaxSlots> slots;
    std::vector<FxItem> rack;
    juce::uint32 nextGen = 1;
    LfoState lfos[rm::kNumLfos];
    TripleBuffer exchange;
    std::vector<juce::ValueTree> undoStack, redoStack;

    std::array<SlotDsp, rm::kMaxSlots> dsp;     // pool fijo de 50 slots
    std::atomic<float> sourceValue[rm::kNumSources] {};
    std::atomic<float>* macroRaw[rm::kNumMacros] {};
    std::atomic<float>* masterRaw = nullptr;
    juce::AudioParameterBool* bypass = nullptr;
    double sr = 44100;
    double phase[rm::kNumLfos] {};
    float lfoOut[rm::kNumLfos] {}, fastEnv = 0, slowEnv = 0, lastGain = 1, bypassMix = 0;
    int retrigHold = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackMachineProcessor)
};
