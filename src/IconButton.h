#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

struct IconButton : juce::Button
{
    enum Kind { stop, pause, play, trash, confirm };
    Kind kind;
    IconButton(Kind k) : juce::Button({}), kind(k) {}
    void paintButton(juce::Graphics& g, bool over, bool) override
    {
        if (over || kind == confirm)
        {
            g.setColour(juce::Colour(kind == confirm ? 0xffe5484d : 0xff252a33));
            g.fillEllipse(getLocalBounds().toFloat());
        }
        g.setColour(juce::Colour(kind == stop ? 0xffff4d52 : 0xffffffff));
        const auto c = getLocalBounds().toFloat().getCentre();
        const float x = c.x, y = c.y;
        if (kind == stop) g.fillRoundedRectangle(x - 7, y - 7, 14, 14, 3);
        else if (kind == pause) { g.fillRoundedRectangle(x - 7, y - 8, 5, 16, 1.5f); g.fillRoundedRectangle(x + 2, y - 8, 5, 16, 1.5f); }
        else if (kind == play) { juce::Path p; p.addTriangle(x - 5, y - 8, x - 5, y + 8, x + 8, y); g.fillPath(p); }
        else // trash can
        {
            g.drawRoundedRectangle(x - 6, y - 5, 12, 13, 2, 1.6f);
            g.fillRect(x - 8, y - 6, 16.0f, 1.6f);
            g.fillRect(x - 3, y - 9, 6.0f, 1.6f);
        }
    }
};
