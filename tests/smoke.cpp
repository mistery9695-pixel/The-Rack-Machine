// Prueba de humo: procesa todos los efectos y modos, el límite de 50, el estado y la interfaz
#include "PluginProcessor.h"
#include <chrono>
#include <cstdio>
using namespace rm;

static int failures = 0;
#define CHECK(x) do { if (! (x)) { std::printf ("FALLO linea %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static float run (RackMachineProcessor& p, int blocks, int size = 512)
{
    juce::AudioBuffer<float> b (2, size);
    juce::MidiBuffer m;
    juce::Random r (1);
    float peak = 0;
    for (int k = 0; k < blocks; ++k)
    {
        for (int c = 0; c < 2; ++c) for (int i = 0; i < size; ++i) b.setSample (c, i, (r.nextFloat() - 0.5f) * 0.5f);
        p.processBlock (b, m);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < size; ++i)
        {
            if (! std::isfinite (b.getSample (c, i))) return 1.0e9f;
            peak = juce::jmax (peak, std::abs (b.getSample (c, i)));
        }
    }
    return peak;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    for (double sr : { 44100.0, 192000.0 })
    {
        auto owner = std::make_unique<RackMachineProcessor>();
        auto& p = *owner;
        p.prepareToPlay (sr, 512);
        for (int t = 0; t < kNumTypes; ++t)
        {
            const auto& params = fxInfo()[(size_t) t].params;
            p.clearRack();
            const int s = p.addFx (t);
            float worst = run (p, 20);
            for (int i = 0; i < (int) params.size(); ++i)
            {
                const int steps = params[(size_t) i].kind == Kind::Choice ? params[(size_t) i].choices.size() : 2;
                const float before = p.getParam (s, i);
                for (int k = 0; k < steps; ++k)
                {
                    p.setParam (s, i, (float) k / (float) (steps - 1));
                    worst = juce::jmax (worst, run (p, 6));
                }
                p.setParam (s, i, before);
            }
            std::printf ("%-12s sr=%6.0f pico=%.2f\n", fxInfo()[(size_t) t].name, sr, worst);
            CHECK (worst < 8.01f);
        }
    }

    auto owner = std::make_unique<RackMachineProcessor>();
        auto& p = *owner;
    p.prepareToPlay (48000, 512);
    for (int i = 0; i < 60; ++i) p.addFx (i % kNumTypes);
    CHECK ((int) p.getRack().size() == kMaxSlots);
    CHECK (p.duplicateFx (0) == -1);
    const auto t0 = std::chrono::steady_clock::now();
    CHECK (run (p, 94, 512) < 8.01f);
    std::printf ("50 efectos: %.2f s de CPU por 1 s de audio\n",
                 std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
    run (p, 3, 17);

    p.clearRack();
    const int a = p.addFx (Filter); p.addFx (Delay); p.addFx (Disperser);
    p.link (a, 1, 0, 0.5f); p.link (a, 2, 4, -0.3f);
    p.lfo (0).shape.nodes.push_back ({ 0.75f, 0.3f, 0.2f }); p.lfoShapeChanged();
    p.moveFx (2, 0);
    juce::MemoryBlock state;
    p.getStateInformation (state);
    auto owner2 = std::make_unique<RackMachineProcessor>();
    auto& q = *owner2;
    q.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (q.toTree().isEquivalentTo (p.toTree()));
    CHECK (q.getRack().size() == 3 && q.getRack()[0].type == Disperser);

    p.checkpoint(); p.clearRack();
    p.undo(); CHECK (p.getRack().size() == 3);
    p.redo(); CHECK (p.getRack().empty());
    for (int i = 0; i < RackMachineProcessor::factoryNames().size(); ++i) { p.loadFactory (i); CHECK (run (p, 40) < 8.01f); }

    // sin efectos la señal pasa intacta
    p.clearRack();
    juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m;
    for (int i = 0; i < 256; ++i) { b.setSample (0, i, 0.25f); b.setSample (1, i, -0.25f); }
    p.prepareToPlay (48000, 256); p.apvts.getParameter ("master")->setValueNotifyingHost (0.75f);
    p.prepareToPlay (48000, 256); p.processBlock (b, m);
    CHECK (std::abs (b.getSample (0, 200) - 0.25f) < 1.0e-4f);

    // captura de la interfaz (opcional): rm_smoke captura.png
    if (argc > 1)
    {
        p.loadFactory (0);
        for (int t : { Distortion, Disperser, Filter, Compressor, Delay, Reverb, EQ }) p.addFx (t);
        const auto first = p.getRack()[2].slot;
        p.link (first, 1, 0, 0.35f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        run (p, 10);
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
        f.deleteFile();
        juce::FileOutputStream out (f);
        juce::PNGImageFormat().writeImageToStream (img, out);
    }
    std::printf (failures == 0 ? "OK\n" : "%d fallos\n", failures);
    return failures == 0 ? 0 : 1;
}
