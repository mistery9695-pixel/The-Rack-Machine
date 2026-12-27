#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <vector>

namespace rm
{
constexpr int kLutSize = 1024;
// curve: -1..1 = tensión del segmento que SALE del nodo; 2 = seno (ease in/out)
struct Node { float x, y, curve; };

struct LfoShape
{
    std::vector<Node> nodes { { 0, 0, 0 }, { 0.5f, 1, 0 } };   // ancla + 1 banda

    void setPreset (int i)
    {
        if      (i == 0) nodes = { { 0, 0, 0 }, { 0.5f, 1, 0 } };                 // TRI
        else if (i == 1) nodes = { { 0, 0, 2 }, { 0.5f, 1, 2 } };                 // SIN
        else if (i == 2) nodes = { { 0, 0, 0 }, { 0.998f, 1, 0 } };               // SAW
        else             nodes = { { 0, 0, 0 }, { 0.01f, 1, -0.65f } };           // PLK
    }
    float eval (float x) const
    {
        size_t i = 0;
        while (i + 1 < nodes.size() && nodes[i + 1].x <= x) ++i;
        const Node a = nodes[i];
        const Node b = i + 1 < nodes.size() ? nodes[i + 1] : Node { 1.0f, nodes[0].y, 0 };
        float t = juce::jlimit (0.0f, 1.0f, (x - a.x) / juce::jmax (1.0e-5f, b.x - a.x));
        if (a.curve > 1.5f) t = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * t);
        else                t = std::pow (t, std::pow (2.0f, a.curve * 3.0f));
        return a.y + (b.y - a.y) * t;
    }
    void sortNodes()
    {
        std::stable_sort (nodes.begin() + 1, nodes.end(), [] (const Node& a, const Node& b) { return a.x < b.x; });
    }
    juce::String toString() const
    {
        juce::String s;
        for (auto& n : nodes) s << n.x << "," << n.y << "," << n.curve << ";";
        return s;
    }
    void fromString (const juce::String& s)
    {
        std::vector<Node> v;
        for (auto& tok : juce::StringArray::fromTokens (s, ";", ""))
        {
            auto f = juce::StringArray::fromTokens (tok, ",", "");
            if (f.size() == 3 && v.size() < 64)
                v.push_back ({ juce::jlimit (0.0f, 1.0f, f[0].getFloatValue()), juce::jlimit (0.0f, 1.0f, f[1].getFloatValue()),
                               juce::jlimit (-1.0f, 2.0f, f[2].getFloatValue()) });
        }
        if (! v.empty()) { v[0].x = 0; nodes = std::move (v); sortNodes(); }
    }
};
}
