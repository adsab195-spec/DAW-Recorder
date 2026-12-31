// Overlay: hover highlights a window, click picks it, drag draws an area.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "WindowList.h"

struct Picker : juce::Component
{
    using Rect = juce::Rectangle<int>;
    std::function<void(Rect, bool)> done; // area in screen coords, false = cancelled
    Rect screen, hover;
    std::vector<Rect> windows;

    Picker()
    {
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        screen = d->totalArea;
        double s = 1.0;
       #if JUCE_WINDOWS
        s = d->scale; // Windows reports physical pixels
       #endif
        for (auto w : listWindows())
        {
            auto r = Rect(juce::roundToInt(w.x / s), juce::roundToInt(w.y / s),
                          juce::roundToInt(w.w / s), juce::roundToInt(w.h / s)).getIntersection(screen);
            if (r.getWidth() > 60 && r.getHeight() > 60) windows.push_back(r);
        }
        setOpaque(false);
        setAlwaysOnTop(true);
        setBounds(screen);
        addToDesktop(juce::ComponentPeer::windowIsTemporary);
        setVisible(true);
        setWantsKeyboardFocus(true);
        grabKeyboardFocus();
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
    }

    void paint(juce::Graphics& g) override
    {
        const auto r = hover - getScreenPosition();
        {
            juce::Graphics::ScopedSaveState save(g);
            g.excludeClipRegion(r);
            g.fillAll(juce::Colours::black.withAlpha(0.4f));
        }
        g.setColour(juce::Colours::black.withAlpha(0.02f)); // still catches clicks
        g.fillRect(r);
        g.setColour(juce::Colours::red);
        g.drawRect(r, 3);
        g.setColour(juce::Colours::white);
        g.setFont(18.0f);
        g.drawText("Click a window or drag an area. Esc cancels.",
                   getLocalBounds().removeFromTop(90), juce::Justification::centred);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        hover = screen;
        for (auto& w : windows)
            if (w.contains(e.getScreenPosition())) { hover = w; break; }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 5) return;
        hover = Rect(e.getMouseDownScreenPosition(), e.getScreenPosition()).getIntersection(screen);
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        done(hover, ! e.mods.isRightButtonDown() && hover.getWidth() >= 32 && hover.getHeight() >= 32);
    }

    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k != juce::KeyPress::escapeKey) return false;
        done({}, false);
        return true;
    }
};
