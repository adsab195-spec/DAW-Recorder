// Click-through overlays that ARE recorded: cursor highlight, mouse buttons and pressed keys.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "WindowList.h"

struct Effects : private juce::Timer
{
    // ||| mouse panel: left, middle (shorter), right. Drag to move, scroll to resize.
    struct Pad : juce::Component
    {
        int lit[3] = {}; // ticks each bar stays lit
        float scale = 1.0f;
        bool moved = false;
        juce::ComponentDragger dragger;
        Pad() { setOpaque(false); setAlwaysOnTop(true); setSize(90, 86); }
        void paint(juce::Graphics& g) override
        {
            g.fillAll(juce::Colours::black.withAlpha(0.01f)); // so it can be grabbed
            g.addTransform(juce::AffineTransform::scale(scale));
            for (int i = 0; i < 3; ++i)
            {
                const juce::Rectangle<float> bar(10.0f + i * 26.0f, 10.0f, 18.0f, i == 1 ? 42.0f : 66.0f);
                if (lit[i] > 0)
                {
                    g.setColour(juce::Colours::white.withAlpha(0.18f));
                    g.fillRoundedRectangle(bar.expanded(8), 16);
                    g.setColour(juce::Colours::white.withAlpha(0.35f));
                    g.fillRoundedRectangle(bar.expanded(4), 12);
                }
                g.setColour(lit[i] > 0 ? juce::Colours::white : juce::Colour(0xcc6b7280));
                g.fillRoundedRectangle(bar, 8);
            }
        }
        void mouseDown(const juce::MouseEvent& e) override { dragger.startDraggingComponent(this, e); }
        void mouseDrag(const juce::MouseEvent& e) override { moved = true; dragger.dragComponent(this, e, nullptr); }
        void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            scale = juce::jlimit(0.6f, 2.5f, scale + (w.deltaY > 0 ? 0.1f : -0.1f));
            setSize(juce::roundToInt(90 * scale), juce::roundToInt(86 * scale));
            repaint();
        }
    };

    struct Layer : juce::Component
    {
        std::function<void(juce::Graphics&)> draw;
        Layer() { setOpaque(false); setAlwaysOnTop(true); setInterceptsMouseClicks(false, false); }
        void paint(juce::Graphics& g) override { draw(g); }
        void show(bool on)
        {
            if (on && ! isOnDesktop())
                addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks);
            setVisible(on);
        }
    };

    bool active = false, clicks = false, keys = false, halo = false;
    juce::Rectangle<int> area; // recorded area, empty = whole screen

    Effects()
    {
        mouse.setSize(90, 90);
        text.setSize(420, 60);
        mouse.draw = [this](juce::Graphics& g) {
            if (halo) { g.setColour(juce::Colour(0x55ffd60a)); g.fillEllipse(17, 17, 56, 56); }
        };
        text.draw = [this](juce::Graphics& g) {
            g.setFont(24.0f);
            const int w = juce::jmin(420, 40 + 14 * combo.length());
            const auto box = text.getLocalBounds().withSizeKeepingCentre(w, 48);
            g.setColour(juce::Colour(0xe6111318));
            g.fillRoundedRectangle(box.toFloat(), 12);
            g.setColour(juce::Colours::white);
            g.drawText(combo, box, juce::Justification::centred);
        };
        startTimerHz(30);
    }

private:
    void timerCallback() override
    {
        const bool wantHalo = active && halo, wantKeys = active && keys;
        if (! wantKeys) keyTicks = 0;
        if (! clicks) pad.setVisible(false);
        if (! wantHalo) mouse.show(false);
        if (! wantKeys) text.show(false);
        if (! wantHalo && ! wantKeys && ! clicks) return;

        const auto in = readInput(wantKeys);
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        double s = 1.0;
       #if JUCE_WINDOWS
        s = d->scale;
       #endif
        if (wantHalo)
        {
            mouse.show(true);
            mouse.setCentrePosition(juce::roundToInt(in.x / s), juce::roundToInt(in.y / s));
        }

        if (clicks)
        {
            const bool pressed[3] = { in.left, in.middle, in.right };
            bool changed = false;
            for (int i = 0; i < 3; ++i)
            {
                const bool was = pad.lit[i] > 0;
                pad.lit[i] = pressed[i] ? 4 : juce::jmax(0, pad.lit[i] - 1); // quick clicks stay visible
                changed = changed || was != (pad.lit[i] > 0);
            }
            if (! pad.moved) // bottom right, above the recording bar
            {
                const auto r = area.isEmpty() ? d->userArea : area;
                pad.setTopLeftPosition(r.getRight() - pad.getWidth() - 24, r.getBottom() - pad.getHeight() - 96);
            }
            if (! pad.isOnDesktop()) pad.addToDesktop(juce::ComponentPeer::windowIsTemporary);
            pad.setVisible(true);
            if (changed) pad.repaint();
        }

        if (in.combo != nullptr) { combo = in.combo; keyTicks = 45; text.repaint(); }
        else if (keyTicks > 0) --keyTicks;
        const auto a = area.isEmpty() ? d->userArea : area;
        text.setCentrePosition(a.getCentreX(), a.getBottom() - 70);
        text.show(keyTicks > 0);
    }

    Layer mouse, text;
    Pad pad;
    juce::String combo;
    int keyTicks = 0;
};
