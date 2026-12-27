#include "PluginEditor.h"
#include <complex>
using namespace rm;

namespace
{
const juce::Colour bg (0xff1a1c20), panel (0xff23262b), line (0xff353a42), text (0xffd7dbe0), dim (0xff848b95), accent (0xff45b4e6);

juce::Colour sourceColour (int s)
{
    static const juce::uint32 c[] { 0xff45c8f0, 0xffe77bb5, 0xff9ed66b, 0xfff0b552, 0xffd7dbe0, 0xffb9bfc8, 0xff9ba2ac, 0xff7f8793 };
    return juce::Colour (c[s]);
}
juce::String sourceName (int s) { return s < kNumLfos ? "L" + juce::String (s + 1) : "M" + juce::String (s - kNumLfos + 1); }
juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }

struct Lnf : juce::LookAndFeel_V4
{
    Lnf()
    {
        setColour (juce::ComboBox::backgroundColourId, bg);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, line);
        setColour (juce::TextButton::buttonColourId, panel);
        setColour (juce::TextButton::buttonOnColourId, accent.withAlpha (0.35f));
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::Slider::thumbColourId, accent);
        setColour (juce::Slider::trackColourId, accent.withAlpha (0.6f));
    }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (12.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (12.5f); }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (over ? c.brighter (0.12f) : c);
        g.fillRoundedRectangle (r, 4);
        g.setColour (line);
        g.drawRoundedRectangle (r, 4, 1);
    }
};

struct Ui   // estado compartido de la interfaz
{
    RackMachineProcessor& p;
    int activeLfo = 0;
    int linkSource = -1;              // >= 0: modo vinculación
    juce::Component* root = nullptr;
};

// ------------------------------------------------------------ popover de enlaces
class LinkPanel : public juce::Component
{
public:
    LinkPanel (RackMachineProcessor& pr, int s, int par, juce::uint32 g) : p (pr), slot (s), param (par), gen (g)
    {
        for (int src = 0; src < kNumSources; ++src)
            if (p.isLinked (slot, param, src))
            {
                auto* sl = sliders.add (new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight));
                sl->setRange (-100, 100, 1);
                sl->setTextValueSuffix ("%");
                sl->setValue (p.getDepth (slot, param, src) * 100, juce::dontSendNotification);
                sl->onDragStart = [this] { p.checkpoint(); };
                sl->onValueChange = [this, sl, src] { if (alive()) p.link (slot, param, src, (float) sl->getValue() / 100); };
                auto* name = names.add (new juce::Label ({}, sourceName (src)));
                name->setColour (juce::Label::textColourId, sourceColour (src));
                auto* del = removes.add (new juce::TextButton ("Quitar"));
                del->onClick = [this, src, sl, del]
                {
                    if (! alive()) return;
                    p.checkpoint(); p.unlink (slot, param, src);
                    sl->setEnabled (false); del->setEnabled (false);
                };
                addAndMakeVisible (sl); addAndMakeVisible (name); addAndMakeVisible (del);
            }
        setSize (330, juce::jmax (1, sliders.size()) * 30 + 8);
    }
    void resized() override
    {
        for (int i = 0; i < sliders.size(); ++i)
        {
            auto r = juce::Rectangle<int> (4, 4 + i * 30, getWidth() - 8, 26);
            names[i]->setBounds (r.removeFromLeft (36));
            removes[i]->setBounds (r.removeFromRight (56));
            sliders[i]->setBounds (r);
        }
    }
private:
    bool alive() const { for (auto& i : p.getRack()) if (i.slot == slot) return i.gen == gen; return false; }
    RackMachineProcessor& p; int slot, param; juce::uint32 gen;
    juce::OwnedArray<juce::Slider> sliders;
    juce::OwnedArray<juce::Label> names;
    juce::OwnedArray<juce::TextButton> removes;
};

// ------------------------------------------------------------ perilla
class Knob : public juce::Component, public juce::DragAndDropTarget
{
public:
    Ui& ui;
    juce::String label;
    juce::Colour colour = accent;
    std::function<float()> get;
    std::function<void (float)> set;
    std::function<juce::String (float)> show;
    std::function<void()> begin, end;
    float def = 0;
    int slot = -1, param = -1; juce::uint32 gen = 0;   // solo las perillas de efecto son vinculables

    Knob (Ui& u, juce::String l) : ui (u), label (std::move (l)) { setRepaintsOnMouseActivity (true); }

    bool linkable() const { return slot >= 0; }

    void paint (juce::Graphics& g) override
    {
        const float v = get();
        const float cx = (float) getWidth() / 2, cy = 24, r = 15;
        const float a0 = -2.36f, a1 = 2.36f;
        auto ang = [&] (float x) { return a0 + (a1 - a0) * juce::jlimit (0.0f, 1.0f, x); };
        auto arc = [&] (float rad, float from, float to, juce::Colour c, float w)
        {
            juce::Path path;
            path.addCentredArc (cx, cy, rad, rad, 0, juce::jmin (from, to), juce::jmax (from, to), true);
            g.setColour (c);
            g.strokePath (path, juce::PathStrokeType (w));
        };
        const bool picking = ui.linkSource >= 0 && linkable();
        if (picking)
        {
            g.setColour (sourceColour (ui.linkSource).withAlpha (isMouseOver() ? 0.3f : 0.14f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1), 6);
            g.setColour (sourceColour (ui.linkSource));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1), 6, 1);
        }
        g.setColour (bg);
        g.fillEllipse (cx - 11, cy - 11, 22, 22);
        arc (r, a0, a1, line, 2.5f);
        arc (r, a0, ang (v), colour, 2.5f);
        g.setColour (text);
        g.drawLine (cx, cy, cx + 10 * std::sin (ang (v)), cy - 10 * std::cos (ang (v)), 1.6f);

        juce::String badges;
        int ring = 0;
        if (linkable())
        {
            for (int s = 0; s < kNumSources; ++s)
                if (ui.p.isLinked (slot, param, s))
                {
                    if (ring < 2) arc (r + 3.5f + (float) ring * 2.5f, ang (v), ang (v + ui.p.getDepth (slot, param, s)), sourceColour (s), 1.8f);
                    ++ring;
                    badges << sourceName (s) << " ";
                }
            if (ring > 0)
            {
                const float m = ang (ui.p.modulated (slot, param));
                g.setColour (juce::Colours::white);
                g.fillEllipse (cx + r * std::sin (m) - 2, cy - r * std::cos (m) - 2, 4, 4);
            }
        }
        g.setFont (font (9.5f, true));
        if (picking) { g.setColour (sourceColour (ui.linkSource)); g.drawText ("+" + sourceName (ui.linkSource), 0, 1, getWidth() - 2, 10, juce::Justification::right); }
        else if (ring > 0) { g.setColour (dim); g.drawText (badges.trim(), 0, 1, getWidth() - 2, 10, juce::Justification::right); }
        g.setFont (font (10.0f));
        g.setColour (isMouseOverOrDragging() ? text : dim);
        g.drawFittedText (isMouseOverOrDragging() ? show (v) : label, 0, 44, getWidth(), 12, juce::Justification::centred, 1, 0.8f);
    }

    void openLinks()
    {
        auto box = std::make_unique<LinkPanel> (ui.p, slot, param, gen);
        juce::CallOutBox::launchAsynchronously (std::move (box), ui.root->getLocalArea (this, getLocalBounds()), ui.root);
    }
    void addLink (int source)
    {
        ui.p.checkpoint();
        if (! ui.p.isLinked (slot, param, source)) ui.p.link (slot, param, source, 0.25f);
        openLinks();
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = false;
        if (linkable() && ui.linkSource >= 0) { addLink (ui.linkSource); return; }
        if (linkable() && e.mods.isPopupMenu()) { openLinks(); return; }
        dragging = true;
        startValue = get();
        if (begin) begin();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        set (juce::jlimit (0.0f, 1.0f, startValue - (float) e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 800.0f : 160.0f)));
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { if (dragging && end) end(); dragging = false; }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (ui.linkSource >= 0 && linkable()) return;
        if (begin) begin();
        set (def);
        if (end) end();
        repaint();
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! e.mods.isCommandDown()) { Component::mouseWheelMove (e, w); return; }   // la rueda desplaza el rack
        if (begin) begin();
        set (juce::jlimit (0.0f, 1.0f, get() + w.deltaY * 0.25f));
        if (end) end();
        repaint();
    }
    bool isInterestedInDragSource (const SourceDetails& d) override { return linkable() && d.description.toString().startsWith ("src:"); }
    void itemDropped (const SourceDetails& d) override { addLink (d.description.toString().substring (4).getIntValue()); }

private:
    float startValue = 0;
    bool dragging = false;
};

// botón que además se puede arrastrar (fuente de modulación)
struct SourceButton : juce::TextButton
{
    int source = 0;
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() > 6)
            if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
                if (! c->isDragAndDropActive()) c->startDragging ("src:" + juce::String (source), this);
    }
};

// ------------------------------------------------------------ visualizador
class Visual : public juce::Component
{
public:
    Visual (RackMachineProcessor& pr, FxSlot& s, FxItem i) : p (pr), scratch (s), item (i) {}
    void refresh()
    {
        float h = 0;
        for (int k = 0; k < kMaxParams; ++k) h = h * 1.31f + p.modulated (item.slot, k);
        if (h != lastHash) { lastHash = h; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        const auto& info = fxInfo()[(size_t) item.type];
        const auto colour = juce::Colour (info.colour);
        g.setColour (bg); g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
        g.setColour (line); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4, 1);

        float v[kMaxParams] {}, nv[kMaxParams] {};
        for (int k = 0; k < (int) info.params.size(); ++k) { nv[k] = p.modulated (item.slot, k); v[k] = info.params[(size_t) k].map (nv[k]); }

        const float W = (float) getWidth(), H = (float) getHeight();
        auto plot = [&] (juce::Colour c, auto fn)   // fn(x 0..1) -> y 0..1
        {
            juce::Path path;
            for (int i = 0; i <= (int) W - 6; ++i)
            {
                const float x = (float) i / (W - 6), y = juce::jlimit (0.0f, 1.0f, (float) fn (x));
                const juce::Point<float> pt (3 + (float) i, H - 3 - y * (H - 6));
                if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
            }
            g.setColour (c); g.strokePath (path, juce::PathStrokeType (1.5f));
        };
        const double sr = 48000;
        auto freqAt = [] (float x) { return 20.0 * std::pow (1000.0, (double) x); };
        auto response = [] (const Biquad& b, double w)
        {
            const auto z = std::polar (1.0, -w);
            return ((double) b.b0 + (double) b.b1 * z + (double) b.b2 * z * z) / (1.0 + (double) b.a1 * z + (double) b.a2 * z * z);
        };
        const double tau = juce::MathConstants<double>::twoPi;

        switch (item.type)
        {
            case Distortion:
                plot (colour, [&] (float x) { return 0.5f + 0.45f * shapeSample ((int) v[0], x * 2 - 1, v[4]); });
                break;
            case Filter: case Phaser: case Flanger: case Chorus: case Delay:
            {
                if (item.type == Delay)
                {
                    Svf s; s.set (sr, v[6], v[7]);
                    plot (colour, [&] (float x)
                    {
                        Svf f = s; double re = 0, im = 0; const double w = tau * freqAt (x) / sr;
                        for (int n = 0; n < 512; ++n) { f.tick (n == 0 ? 1.0f : 0.0f); const double y = f.bp * 2 * f.R; re += y * std::cos (w * n); im -= y * std::sin (w * n); }
                        return 0.75 + juce::Decibels::gainToDecibels (std::hypot (re, im), -60.0) / 48.0;
                    });
                    break;
                }
                // respuesta real: se pasa un impulso por una copia del efecto
                constexpr int N = 2048;
                std::vector<float> l (N, 0.0f), r (N, 0.0f);
                l[0] = r[0] = 0.01f;
                scratch.reset();
                for (int o = 0; o < N; o += kSub) scratch.process (item.type, l.data() + o, r.data() + o, kSub, v, nv, 120.0);
                plot (colour, [&] (float x)
                {
                    const auto step = std::polar (1.0, -tau * freqAt (x) / sr);
                    std::complex<double> z (1, 0), sum;
                    for (int n = 0; n < N; ++n) { sum += (double) l[(size_t) n] * z; z *= step; }
                    return 0.6 + juce::Decibels::gainToDecibels (std::abs (sum) / 0.01, -80.0) / 60.0;
                });
                break;
            }
            case Disperser:
            {
                Biquad b[8];
                for (int k = 0; k < 8; ++k) b[k].set (6, sr, v[0] * std::pow (2.0f, v[3] * ((float) k - 3.5f) * 0.6f), v[2], 0);
                auto groupDelay = [&] (double f)
                {
                    const double w = tau * f / sr, d = 1.0e-4;
                    double total = 0;
                    for (int s = 0; s < (int) v[1]; ++s) total += -std::arg (response (b[s & 7], w + d) / response (b[s & 7], w - d)) / (2 * d);
                    return total * 1000 / sr;   // ms
                };
                double top = 1;
                for (int i = 0; i < 80; ++i) top = std::max (top, groupDelay (freqAt ((float) i / 79)));
                plot (colour, [&] (float x) { return 0.05 + 0.9 * groupDelay (freqAt (x)) / top; });
                g.setColour (dim); g.setFont (font (9.0f));
                g.drawText (juce::String (top, 1) + " ms", getLocalBounds().reduced (4, 2), juce::Justification::topRight);
                break;
            }
            case EQ:
            {
                Biquad b[3];
                for (int k = 0; k < 3; ++k) b[k].set ((int) v[k * 4], sr, v[k * 4 + 1], v[k * 4 + 2], v[k * 4 + 3]);
                auto y = [&] (const Biquad& q, float x) { return juce::Decibels::gainToDecibels (std::abs (response (q, tau * freqAt (x) / sr)), -60.0); };
                const juce::uint32 cols[] { 0xffe8924a, 0xff6cc98a, 0xffa57ae0 };
                for (int k = 0; k < 3; ++k) plot (juce::Colour (cols[k]).withAlpha (0.6f), [&] (float x) { return 0.5 + y (b[k], x) / 44.0; });
                plot (juce::Colours::white, [&] (float x) { return 0.5 + (y (b[0], x) + y (b[1], x) + y (b[2], x)) / 44.0; });
                break;
            }
            case Compressor:
                plot (colour, [&] (float x)
                {
                    const float in = x * 60 - 60;
                    float out = in > v[1] ? v[1] + (in - v[1]) / v[2] : in;
                    if ((int) v[0] == 0 && in < v[1] - 6) out = in + juce::jmin (18.0f, (v[1] - 6 - in) * (1 - 1 / v[2]) * 0.6f);
                    return (out + v[5] + 60) / 66;
                });
                break;
            case Reverb:
                plot (colour, [&] (float x) { return x < 0.04f ? x * 22 : 0.88f * std::exp (-3.0f * (x - 0.04f) * 10.0f / v[2]); });
                break;
            default:   // Hyper / Dimension
                for (int u = 0; u < (int) v[2]; ++u)
                    plot (colour.withAlpha (0.75f), [&] (float x) { return 0.5f + (0.08f + v[1] * 0.35f) * std::sin (6.2832f * (x * 2 + (float) u / v[2])); });
        }
    }
private:
    RackMachineProcessor& p; FxSlot& scratch; FxItem item; float lastHash = -1;
};

// ------------------------------------------------------------ módulo del rack
class ModuleView : public juce::Component
{
public:
    ModuleView (Ui& u, FxSlot& scratch, FxItem it) : ui (u), item (it), visual (u.p, scratch, it)
    {
        const auto& info = fxInfo()[(size_t) item.type];
        addAndMakeVisible (visual);
        for (int i = 0; i < (int) info.params.size(); ++i)
        {
            const auto& q = info.params[(size_t) i];
            if (q.kind == Kind::Choice)
            {
                auto* c = combos.add (new juce::ComboBox());
                c->addItemList (q.choices, 1);
                c->setSelectedId (1 + (int) q.map (ui.p.getParam (item.slot, i)), juce::dontSendNotification);
                c->setTooltip (q.name);
                c->onChange = [this, c, i]
                {
                    ui.p.checkpoint();
                    ui.p.setParam (item.slot, i, fxInfo()[(size_t) item.type].params[(size_t) i].unmap ((float) (c->getSelectedId() - 1)));
                };
                addAndMakeVisible (c);
                continue;
            }
            auto* k = knobs.add (new Knob (ui, q.name));
            k->slot = item.slot; k->param = i; k->gen = item.gen;
            k->colour = juce::Colour (info.colour);
            k->def = defaultNorm (item.type, i);
            k->get = [this, i] { return ui.p.getParam (item.slot, i); };
            k->set = [this, i] (float v) { ui.p.setParam (item.slot, i, v); };
            k->show = [this, i] (float n) { return valueText (i, n); };
            k->begin = [this] { ui.p.checkpoint(); };
            addAndMakeVisible (k);
        }
    }
    juce::String valueText (int i, float n) const
    {
        const auto& ps = fxInfo()[(size_t) item.type].params;
        auto choice = [&] (int k) { return ps[(size_t) k].map (ui.p.getParam (item.slot, k)) > 0.5f; };
        const bool rate = i == 1 && (item.type == Phaser || item.type == Flanger || item.type == Chorus);
        if (rate && choice (0)) return divisionNames()[juce::roundToInt (n * 13)];
        if (item.type == Delay && (i == 3 || i == 4))
            return choice (1) ? divisionNames()[juce::roundToInt (n * 13)] : juce::String (std::pow (2000.0f, n), 0) + " ms";
        return ps[(size_t) i].text (n);
    }
    void refresh() { visual.refresh(); for (auto* k : knobs) k->repaint(); }
    void paint (juce::Graphics& g) override
    {
        const auto& info = fxInfo()[(size_t) item.type];
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (panel); g.fillRoundedRectangle (r, 6);
        g.setColour (juce::Colour (info.colour)); g.fillRoundedRectangle (r.withWidth (6), 3);
        g.setColour (line); g.drawRoundedRectangle (r, 6, 1);
        g.setColour (juce::Colour (info.colour)); g.setFont (font (13.0f, true));
        g.drawText (info.name, 16, 6, 150, 18, juce::Justification::left);
    }
    void resized() override
    {
        const int rows = juce::jmax (1, combos.size());
        const int h = juce::jmin (22, (getHeight() - 30) / rows);
        for (int i = 0; i < combos.size(); ++i) combos[i]->setBounds (16, 28 + i * h, 148, h - 2);
        visual.setBounds (174, 14, 136, getHeight() - 28);
        const int w = juce::jmin (62, (getWidth() - 322) / juce::jmax (1, knobs.size()));
        for (int i = 0; i < knobs.size(); ++i) knobs[i]->setBounds (318 + i * w, (getHeight() - 58) / 2, w, 58);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! item.enabled) { g.setColour (bg.withAlpha (0.55f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6); }
    }
private:
    Ui& ui; FxItem item; Visual visual;
    juce::OwnedArray<juce::ComboBox> combos;
    juce::OwnedArray<Knob> knobs;
};

// ------------------------------------------------------------ cadena activa (barra lateral)
class ChainRow : public juce::Component
{
public:
    ChainRow (Ui& u, FxItem it, int idx) : item (it), index (idx), ui (u)
    {
        const char* labels[] { "^", "v", "+", "x" };
        const char* tips[] { "Subir", "Bajar", "Duplicar", "Eliminar" };
        for (int i = 0; i < 4; ++i) { buttons[i].setButtonText (labels[i]); buttons[i].setTooltip (tips[i]); addAndMakeVisible (buttons[i]); }
        power.setTooltip ("Activar / desactivar");
        power.setToggleState (item.enabled, juce::dontSendNotification);
        power.setColour (juce::ToggleButton::tickColourId, juce::Colour (fxInfo()[(size_t) item.type].colour));
        addAndMakeVisible (power);
        power.onClick = [this] { ui.p.checkpoint(); ui.p.toggleFx (item.slot); };
        buttons[0].onClick = [this] { ui.p.checkpoint(); ui.p.moveFx (index, index - 1); };
        buttons[1].onClick = [this] { ui.p.checkpoint(); ui.p.moveFx (index, index + 1); };
        buttons[2].onClick = [this] { ui.p.checkpoint(); ui.p.duplicateFx (item.slot); };
        buttons[3].onClick = [this] { ui.p.checkpoint(); ui.p.removeFx (item.slot); };
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (bg); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4);
        g.setColour (item.enabled ? text : dim); g.setFont (font (11.0f));
        g.drawFittedText (juce::String (fxInfo()[(size_t) item.type].name) + " #" + juce::String (index + 1),
                          24, 0, getWidth() - 106, getHeight(), juce::Justification::centredLeft, 1, 0.8f);
    }
    void resized() override
    {
        power.setBounds (2, 2, 22, getHeight() - 4);
        for (int i = 0; i < 4; ++i) buttons[i].setBounds (getWidth() - 80 + i * 20, 3, 18, getHeight() - 6);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() > 5)
            if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
                if (! c->isDragAndDropActive()) c->startDragging ("row:" + juce::String (index), this);
    }
    FxItem item; int index;
private:
    Ui& ui; juce::ToggleButton power; juce::TextButton buttons[4];
};

class ChainList : public juce::Component, public juce::DragAndDropTarget
{
public:
    explicit ChainList (Ui& u) : ui (u) {}
    void rebuild (const std::vector<FxItem>& rack)
    {
        rows.clear();
        for (int i = 0; i < (int) rack.size(); ++i) addAndMakeVisible (rows.add (new ChainRow (ui, rack[(size_t) i], i)));
        setSize (getWidth(), (int) rack.size() * 27);
        resized();
    }
    void resized() override { for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * 27, getWidth(), 25); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("row:"); }
    void itemDropped (const SourceDetails& d) override
    {
        const int from = d.description.toString().substring (4).getIntValue();
        const int to = juce::jlimit (0, juce::jmax (0, rows.size() - 1), d.localPosition.y / 27);
        ui.p.checkpoint(); ui.p.moveFx (from, to);
    }
private:
    Ui& ui; juce::OwnedArray<ChainRow> rows;
};

// ------------------------------------------------------------ editor de curva
class CurveEditor : public juce::Component
{
public:
    explicit CurveEditor (Ui& u) : ui (u) {}
    void paint (juce::Graphics& g) override
    {
        auto& f = ui.p.lfo (ui.activeLfo);
        const auto colour = sourceColour (ui.activeLfo);
        g.setColour (bg); g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
        g.setColour (line.withAlpha (0.6f));
        for (int i = 1; i < f.grid; ++i) g.drawVerticalLine (juce::roundToInt (toScreen ((float) i / (float) f.grid, 0).x), 4, (float) getHeight() - 4);
        for (int i = 1; i < 4; ++i) g.drawHorizontalLine (juce::roundToInt (toScreen (0, (float) i / 4).y), 4, (float) getWidth() - 4);
        juce::Path path;
        for (int i = 0; i <= 500; ++i)
        {
            const auto pt = toScreen ((float) i / 500, f.shape.eval ((float) i / 500));
            if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
        }
        g.setColour (colour); g.strokePath (path, juce::PathStrokeType (2));
        for (int i = 0; i < (int) f.shape.nodes.size(); ++i)
        {
            const auto pt = toScreen (f.shape.nodes[(size_t) i].x, f.shape.nodes[(size_t) i].y);
            g.setColour (bg); g.fillEllipse (pt.x - 5, pt.y - 5, 10, 10);
            g.setColour (i == 0 ? dim : colour); g.drawEllipse (pt.x - 5, pt.y - 5, 10, 10, 2);
        }
        const float ph = ui.p.lfoPhase[ui.activeLfo].load();
        const auto head = toScreen (ph, f.shape.eval (ph));
        g.setColour (juce::Colours::white.withAlpha (0.5f)); g.drawVerticalLine ((int) head.x, 4, (float) getHeight() - 4);
        g.setColour (juce::Colours::white); g.fillEllipse (head.x - 3.5f, head.y - 3.5f, 7, 7);
        g.setColour (dim); g.setFont (font (10.0f));
        g.drawText (juce::String ((int) f.shape.nodes.size() - 1) + " banda(s). Doble clic: crear o quitar. Arrastra la curva para doblarla.",
                    getLocalBounds().reduced (6, 2), juce::Justification::topRight);
    }
    void addBand()
    {
        auto& s = ui.p.lfo (ui.activeLfo).shape;
        // en el centro del hueco más ancho
        float best = 0, x = 0.5f;
        for (size_t i = 0; i < s.nodes.size(); ++i)
        {
            const float next = i + 1 < s.nodes.size() ? s.nodes[i + 1].x : 1.0f;
            if (next - s.nodes[i].x > best) { best = next - s.nodes[i].x; x = s.nodes[i].x + best / 2; }
        }
        insert (x, s.eval (x));
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& s = ui.p.lfo (ui.activeLfo).shape;
        node = hit (e.position); bend = -1;
        if (node >= 0 && e.mods.isPopupMenu()) { erase (node); node = -1; return; }
        ui.p.checkpoint();
        if (node < 0)
        {
            const float x = fromScreen (e.position).x;
            bend = 0;
            for (int i = 0; i < (int) s.nodes.size(); ++i) if (s.nodes[(size_t) i].x <= x) bend = i;
            startCurve = s.nodes[(size_t) bend].curve > 1.5f ? 0.0f : s.nodes[(size_t) bend].curve;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto& f = ui.p.lfo (ui.activeLfo);
        auto& n = f.shape.nodes;
        const juce::ScopedLock l (ui.p.getLock());
        if (node >= 0 && node < (int) n.size())
        {
            auto pt = fromScreen (e.position);
            if (f.grid > 1 && ! e.mods.isShiftDown()) pt.x = std::round (pt.x * (float) f.grid) / (float) f.grid;
            n[(size_t) node].y = pt.y;
            if (node > 0)
                n[(size_t) node].x = juce::jlimit (n[(size_t) node - 1].x + 0.001f,
                                                   node + 1 < (int) n.size() ? n[(size_t) node + 1].x - 0.001f : 0.999f, pt.x);
        }
        else if (bend >= 0 && bend < (int) n.size())
        {
            const float next = bend + 1 < (int) n.size() ? n[(size_t) bend + 1].y : n[0].y;
            const float dir = next >= n[(size_t) bend].y ? 1.0f : -1.0f;
            n[(size_t) bend].curve = juce::jlimit (-1.0f, 1.0f, startCurve + dir * (float) e.getDistanceFromDragStartY() / 80.0f);
        }
        ui.p.lfoShapeChanged();
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int h = hit (e.position);
        if (h >= 0) erase (h);
        else { const auto pt = fromScreen (e.position); insert (pt.x, pt.y); }
    }
private:
    juce::Point<float> toScreen (float x, float y) const { return { 8 + x * ((float) getWidth() - 16), (float) getHeight() - 8 - y * ((float) getHeight() - 22) }; }
    juce::Point<float> fromScreen (juce::Point<float> p) const
    {
        return { juce::jlimit (0.0f, 1.0f, (p.x - 8) / ((float) getWidth() - 16)),
                 juce::jlimit (0.0f, 1.0f, ((float) getHeight() - 8 - p.y) / ((float) getHeight() - 22)) };
    }
    int hit (juce::Point<float> p) const
    {
        const auto& n = ui.p.lfo (ui.activeLfo).shape.nodes;
        for (int i = 0; i < (int) n.size(); ++i) if (toScreen (n[(size_t) i].x, n[(size_t) i].y).getDistanceFrom (p) < 9) return i;
        return -1;
    }
    void insert (float x, float y)
    {
        auto& s = ui.p.lfo (ui.activeLfo).shape;
        if (s.nodes.size() >= 64) return;
        ui.p.checkpoint();
        const juce::ScopedLock l (ui.p.getLock());
        s.nodes.push_back ({ juce::jlimit (0.001f, 0.999f, x), y, 0 });
        s.sortNodes(); ui.p.lfoShapeChanged(); repaint();
    }
    void erase (int i)
    {
        auto& s = ui.p.lfo (ui.activeLfo).shape;
        if (i <= 0 || i >= (int) s.nodes.size()) return;   // el ancla no se elimina
        ui.p.checkpoint();
        const juce::ScopedLock l (ui.p.getLock());
        s.nodes.erase (s.nodes.begin() + i);
        ui.p.lfoShapeChanged(); repaint();
    }
    Ui& ui; int node = -1, bend = -1; float startCurve = 0;
};
}

// ================================================================ contenido (1280 x 800)
class RackContent : public juce::Component, public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit RackContent (RackMachineProcessor& pr) : p (pr), ui { pr }, chain (ui), curve (ui)
    {
        ui.root = this;
        scratch.prepare (48000);
        auto button = [this] (juce::TextButton& b, const juce::String& t, std::function<void()> f)
        { b.setButtonText (t); b.onClick = std::move (f); addAndMakeVisible (b); };

        button (prev, "<", [this] { stepPreset (-1); });
        button (next, ">", [this] { stepPreset (1); });
        presets.addItemList (RackMachineProcessor::factoryNames(), 1);
        presets.onChange = [this] { if (presets.getSelectedId() > 0) p.loadFactory (presets.getSelectedId() - 1); };
        addAndMakeVisible (presets);
        button (undo, "Undo", [this] { p.undo(); });
        button (redo, "Redo", [this] { p.redo(); });
        button (load, "Abrir", [this] { chooseFile (false); });
        button (save, "Guardar", [this] { chooseFile (true); });
        button (clear, "Limpiar", [this] { p.checkpoint(); p.clearRack(); });
        button (power, "Activo", [this]
        {
            auto* b = p.apvts.getParameter ("bypass");
            p.checkpoint(); b->setValueNotifyingHost (b->getValue() > 0.5f ? 0.0f : 1.0f);
        });
        master = hostKnob ("master", "Master");
        for (int i = 0; i < kNumMacros; ++i)
        {
            macros[i] = hostKnob ("macro" + juce::String (i + 1), "Macro " + juce::String (i + 1));
            macroLinks[i].source = kNumLfos + i;
            button (macroLinks[i], "Vincular", [this, i] { toggleLink (kNumLfos + i); });
        }
        for (int t = 0; t < kNumTypes; ++t)
        {
            const auto& info = fxInfo()[(size_t) t];
            button (adds[t], info.name, [this, t] { p.checkpoint(); p.addFx (t); scrollToEnd = true; });
            adds[t].setColour (juce::TextButton::buttonColourId, juce::Colour (info.colour).withAlpha (0.22f));
        }
        chainView.setViewedComponent (&chain, false);
        chainView.setScrollBarsShown (true, false);
        chainView.setScrollBarThickness (6);
        addAndMakeVisible (chainView);
        rackView.setViewedComponent (&rackHolder, false);
        rackView.setScrollBarsShown (true, false);
        rackView.setScrollBarThickness (8);
        addAndMakeVisible (rackView);

        for (int i = 0; i < kNumLfos; ++i)
        {
            tabs[i].source = i;
            tabs[i].setTooltip ("Clic para editar; arrastra hasta una perilla para vincular");
            button (tabs[i], "LFO " + juce::String (i + 1), [this, i]
            {
                ui.activeLfo = i;
                if (ui.linkSource >= 0 && ui.linkSource < kNumLfos) ui.linkSource = i;
                syncLfo();
            });
        }
        button (linkButton, "Vincular LFO", [this] { toggleLink (ui.activeLfo); });
        const char* shapes[] { "TRI", "SIN", "SAW", "PLK" };
        for (int i = 0; i < 4; ++i)
            button (shapeButtons[i], shapes[i], [this, i] { p.checkpoint(); const juce::ScopedLock l (p.getLock()); p.lfo (ui.activeLfo).shape.setPreset (i); p.lfoShapeChanged(); });
        button (band, "+ Banda", [this] { curve.addBand(); });
        button (reset, "Reset", [this] { p.checkpoint(); const juce::ScopedLock l (p.getLock()); p.lfo (ui.activeLfo).shape = {}; p.lfoShapeChanged(); });
        const char* modes[] { "FREE", "TRIG", "ENV" };
        for (int i = 0; i < 3; ++i)
            button (modeButtons[i], modes[i], [this, i] { p.checkpoint(); p.lfo (ui.activeLfo).mode = i; syncLfo(); });
        button (syncButton, "BPM", [this] { p.checkpoint(); auto& s = p.lfo (ui.activeLfo).sync; s = 1 - s.load(); syncLfo(); });

        rate = std::make_unique<Knob> (ui, "Rate");
        rate->get = [this] { return p.lfo (ui.activeLfo).rate.load(); };
        rate->set = [this] (float v) { p.lfo (ui.activeLfo).rate = v; };
        rate->show = [this] (float v) { return p.lfo (ui.activeLfo).sync.load() == 1 ? divisionNames()[juce::roundToInt (v * 13)]
                                                  : juce::String (0.02 * std::pow (1000.0, (double) v), 2) + " Hz"; };
        rate->def = 6.0f / 13.0f;
        smooth = std::make_unique<Knob> (ui, "Smooth");
        smooth->get = [this] { return p.lfo (ui.activeLfo).smooth.load(); };
        smooth->set = [this] (float v) { p.lfo (ui.activeLfo).smooth = v; };
        smooth->show = [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; };
        smooth->def = 0.05f;
        grid = std::make_unique<Knob> (ui, "Grid");
        grid->get = [this] { return (float) (p.lfo (ui.activeLfo).grid - 1) / 31.0f; };
        grid->set = [this] (float v) { p.lfo (ui.activeLfo).grid = 1 + juce::roundToInt (v * 31); };
        grid->show = [this] (float) { return juce::String (p.lfo (ui.activeLfo).grid); };
        grid->def = 7.0f / 31.0f;
        for (auto* k : { rate.get(), smooth.get(), grid.get() }) { k->begin = [this] { p.checkpoint(); }; addAndMakeVisible (k); }
        addAndMakeVisible (curve);

        setSize (1280, 800);
        rebuild();
        syncLfo();
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        g.setColour (panel);
        g.fillRect (0, 0, 1280, 72);
        g.fillRoundedRectangle (8, 80, 214, 462, 6);
        g.fillRoundedRectangle (8, 550, 300, 242, 6);
        g.fillRoundedRectangle (316, 550, 956, 242, 6);
        g.setColour (line);
        g.drawHorizontalLine (72, 0, 1280);

        juce::Path wave;   // logotipo
        wave.startNewSubPath (18, 36); wave.lineTo (26, 36); wave.lineTo (31, 22); wave.lineTo (38, 50); wave.lineTo (43, 36); wave.lineTo (52, 36);
        g.setColour (accent); g.strokePath (wave, juce::PathStrokeType (2.2f));
        g.setColour (text); g.setFont (font (24.0f, true));
        g.drawText ("Rack Machine", 62, 20, 190, 32, juce::Justification::left);

        g.setFont (font (12.0f, true));
        g.drawText ("Rack Manager", 18, 88, 130, 18, juce::Justification::left);
        g.setColour (dim);
        g.drawText (juce::String ((int) p.getRack().size()) + " / " + juce::String (kMaxSlots), 130, 88, 82, 18, juce::Justification::right);
        g.setColour (text);
        g.drawText ("Cadena activa", 18, 280, 130, 18, juce::Justification::left);
        g.drawText ("Macros", 18, 558, 130, 18, juce::Justification::left);

        if (p.getRack().empty())
        {
            g.setColour (dim); g.setFont (font (15.0f));
            g.drawText ("Rack vacio: elige un efecto en la barra lateral", 230, 80, 1042, 462, juce::Justification::centred);
        }
        for (int c = 0; c < 2; ++c)   // VU
        {
            const float level = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (p.peak[c].load(), -60.0f) + 60) / 66);
            const float x = 1252.0f + (float) c * 8;
            g.setColour (bg); g.fillRect (x, 10.0f, 5.0f, 52.0f);
            g.setColour (level > 0.9f ? juce::Colour (0xffe36d6d) : juce::Colour (0xff6cc98a));
            g.fillRect (x, 62 - 52 * level, 5.0f, 52 * level);
        }
    }

    void resized() override
    {
        prev.setBounds (270, 22, 28, 28); next.setBounds (302, 22, 28, 28);
        presets.setBounds (338, 22, 270, 28);
        undo.setBounds (620, 22, 56, 28); redo.setBounds (680, 22, 56, 28);
        load.setBounds (750, 22, 62, 28); save.setBounds (816, 22, 72, 28); clear.setBounds (892, 22, 70, 28);
        power.setBounds (1080, 22, 76, 28);
        master->setBounds (1174, 8, 66, 58);
        for (int t = 0; t < kNumTypes; ++t) adds[t].setBounds (18 + (t % 2) * 99, 110 + (t / 2) * 27, 95, 23);
        chainView.setBounds (16, 302, 200, 234);
        chain.setSize (192, chain.getHeight());
        rackView.setBounds (230, 80, 1042, 462);
        for (int i = 0; i < kNumMacros; ++i)
        {
            const int x = 18 + (i % 2) * 142, y = 580 + (i / 2) * 104;
            macros[i]->setBounds (x + 30, y, 68, 60);
            macroLinks[i].setBounds (x + 26, y + 64, 76, 22);
        }
        for (int i = 0; i < kNumLfos; ++i) tabs[i].setBounds (326 + i * 62, 558, 58, 24);
        linkButton.setBounds (584, 558, 104, 24);
        for (int i = 0; i < 4; ++i) shapeButtons[i].setBounds (700 + i * 46, 558, 42, 24);
        band.setBounds (892, 558, 68, 24); reset.setBounds (964, 558, 56, 24);
        curve.setBounds (326, 590, 748, 192);
        for (int i = 0; i < 3; ++i) modeButtons[i].setBounds (1084 + i * 60, 590, 56, 24);
        syncButton.setBounds (1084, 620, 176, 24);
        rate->setBounds (1084, 660, 58, 58); smooth->setBounds (1143, 660, 58, 58); grid->setBounds (1202, 660, 58, 58);
    }

private:
    std::unique_ptr<Knob> hostKnob (const juce::String& id, const juce::String& label)
    {
        auto* param = p.apvts.getParameter (id);
        auto k = std::make_unique<Knob> (ui, label);
        k->get = [param] { return param->getValue(); };
        k->set = [param] (float v) { param->setValueNotifyingHost (v); };
        k->show = [param] (float v) { return param->getText (v, 6) + (param->paramID == "master" ? " dB" : ""); };
        k->def = param->getDefaultValue();
        k->begin = [this, param] { p.checkpoint(); param->beginChangeGesture(); };
        k->end = [param] { param->endChangeGesture(); };
        addAndMakeVisible (*k);
        return k;
    }
    void toggleLink (int source) { ui.linkSource = ui.linkSource == source ? -1 : source; syncLfo(); }
    void stepPreset (int delta)
    {
        const int n = RackMachineProcessor::factoryNames().size();
        const int current = juce::jmax (0, RackMachineProcessor::factoryNames().indexOf (p.presetName));
        p.loadFactory ((current + delta + n) % n);
    }
    void chooseFile (bool saving)
    {
        chooser = std::make_unique<juce::FileChooser> (saving ? "Guardar preset" : "Abrir preset",
                      juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.rackpreset");
        const int chooserFlags = juce::FileBrowserComponent::canSelectFiles
            | (saving ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                      : juce::FileBrowserComponent::openMode);
        juce::Component::SafePointer<RackContent> safe (this);
        chooser->launchAsync (chooserFlags, [safe, saving] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (safe == nullptr || file == juce::File()) return;
            auto& proc = safe->p;
            if (saving)
            {
                file = file.withFileExtension ("rackpreset");
                proc.presetName = file.getFileNameWithoutExtension();
                if (auto xml = proc.toTree().createXml()) xml->writeTo (file);
                ++proc.structureVersion;
            }
            else if (auto xml = juce::parseXML (file)) { proc.checkpoint(); proc.fromTree (juce::ValueTree::fromXml (*xml)); }
        });
    }
    void rebuild()
    {
        version = p.structureVersion.load();
        const auto items = p.getRack();
        const int scroll = rackView.getViewPositionY(), chainScroll = chainView.getViewPositionY();
        modules.clear();
        int y = 0;
        for (auto& item : items)
        {
            auto* m = modules.add (new ModuleView (ui, scratch, item));
            rackHolder.addAndMakeVisible (m);
            m->setBounds (0, y, 1030, 98);
            y += 104;
        }
        rackHolder.setSize (1030, y);
        rackView.setViewPosition (0, scrollToEnd ? y : scroll);
        scrollToEnd = false;
        chain.setSize (192, chain.getHeight());
        chain.rebuild (items);
        chainView.setViewPosition (0, chainScroll);
        for (auto& b : adds) b.setEnabled ((int) items.size() < kMaxSlots);
        presets.setText (p.presetName, juce::dontSendNotification);
        repaint();
    }
    void syncLfo()
    {
        auto& f = p.lfo (ui.activeLfo);
        for (int i = 0; i < kNumLfos; ++i) tabs[i].setToggleState (i == ui.activeLfo, juce::dontSendNotification);
        for (int i = 0; i < 3; ++i) modeButtons[i].setToggleState (f.mode.load() == i, juce::dontSendNotification);
        syncButton.setButtonText (f.sync.load() == 1 ? "Tempo: BPM" : "Tempo: Hz");
        linkButton.setToggleState (ui.linkSource >= 0 && ui.linkSource < kNumLfos, juce::dontSendNotification);
        for (int i = 0; i < kNumMacros; ++i) macroLinks[i].setToggleState (ui.linkSource == kNumLfos + i, juce::dontSendNotification);
        for (auto* k : { rate.get(), smooth.get(), grid.get() }) k->repaint();
        curve.repaint();
        for (auto* m : modules) m->repaint();
        for (auto* m : modules) m->refresh();
    }
    void timerCallback() override
    {
        if (version != p.structureVersion.load()) { rebuild(); syncLfo(); }
        const bool bypassed = p.apvts.getParameter ("bypass")->getValue() > 0.5f;
        power.setButtonText (bypassed ? "Bypass" : "Activo");
        power.setToggleState (! bypassed, juce::dontSendNotification);
        // solo se actualizan los módulos visibles
        const auto visible = rackView.getViewArea();
        for (auto* m : modules) if (m->getBounds().intersects (visible)) m->refresh();
        curve.repaint();
        master->repaint();
        for (auto& k : macros) k->repaint();
        repaint (1248, 8, 24, 56);
        // ajustes de LFO que cambian con Undo o al cargar un preset
        syncButton.setButtonText (p.lfo (ui.activeLfo).sync.load() == 1 ? "Tempo: BPM" : "Tempo: Hz");
        for (int i = 0; i < 3; ++i) modeButtons[i].setToggleState (p.lfo (ui.activeLfo).mode.load() == i, juce::dontSendNotification);
    }

    RackMachineProcessor& p;
    Ui ui;
    FxSlot scratch;
    juce::TextButton prev, next, undo, redo, load, save, clear, power, adds[kNumTypes],
                     linkButton, shapeButtons[4], band, reset, modeButtons[3], syncButton;
    SourceButton tabs[kNumLfos], macroLinks[kNumMacros];
    juce::ComboBox presets;
    juce::Component rackHolder;
    juce::Viewport rackView, chainView;
    juce::OwnedArray<ModuleView> modules;
    ChainList chain;
    CurveEditor curve;
    std::unique_ptr<Knob> master, macros[kNumMacros], rate, smooth, grid;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };
    int version = -1;
    bool scrollToEnd = false;
};

RackMachineEditor::RackMachineEditor (RackMachineProcessor& p) : AudioProcessorEditor (p)
{
    lnf = std::make_unique<Lnf>();
    setLookAndFeel (lnf.get());
    content = std::make_unique<RackContent> (p);
    addAndMakeVisible (*content);
    setResizable (true, true);
    setResizeLimits (896, 560, 1920, 1200);
    getConstrainer()->setFixedAspectRatio (1.6);
    setSize (1280, 800);
}
RackMachineEditor::~RackMachineEditor()
{
    content.reset();
    setLookAndFeel (nullptr);
}
void RackMachineEditor::paint (juce::Graphics& g) { g.fillAll (bg); }
void RackMachineEditor::resized()
{
    content->setTransform (juce::AffineTransform::scale ((float) getWidth() / 1280.0f));
}
