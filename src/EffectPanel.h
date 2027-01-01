// Settings window for the 3D effect.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "ScreenEffect.h"

struct EffectPanel : juce::Component
{
    std::function<void(EffectSettings, bool)> run; // true = preview
    std::function<void()> closed;

    EffectPanel(EffectSettings s)
    {
        const double values[] = { s.angle, s.zoom, s.x, s.y, s.blur, s.tilt };
        const double lo[] = { -80, 1, 0, 0, 0, -80 }, hi[] = { 80, 2.5, 1, 1, 10, 80 };
        const char* names[] = { "Side angle", "Zoom", "Left / right", "Up / down", "Edge blur", "Top / bottom" };
        for (int i = 0; i < 6; ++i)
        {
            addAndMakeVisible(slider[i]);
            slider[i].setSliderStyle(juce::Slider::LinearHorizontal);
            slider[i].setTextBoxStyle(juce::Slider::TextBoxRight, false, 50, 22);
            slider[i].setRange(lo[i], hi[i], i % 5 == 0 ? 1.0 : 0.05);
            slider[i].setValue(values[i]);
            label[i].setText(names[i], juce::dontSendNotification);
            addAndMakeVisible(label[i]);
        }
        addAndMakeVisible(animation);
        animation.addItemList({ "No animation", "Slow zoom in", "Pan across", "Swing camera" }, 1);
        animation.setSelectedId(s.animation);
        for (auto* b : { &preview, &render, &close })
            addAndMakeVisible(b);
        preview.onClick = [this] { run(current(), true); };
        render.onClick = [this] { run(current(), false); };
        close.onClick = [this] { closed(); };
        setOpaque(true);
        setSize(340, 280);
        centreWithSize(340, 280);
        addToDesktop(juce::ComponentPeer::windowAppearsOnTaskbar);
        setAlwaysOnTop(true);
        setVisible(true);
    }
    EffectSettings current() const
    {
        return { slider[0].getValue(), slider[1].getValue(), slider[2].getValue(), slider[3].getValue(),
                 slider[4].getValue(), animation.getSelectedId(), slider[5].getValue() };
    }
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff111318)); }
    void resized() override
    {
        for (int i = 0; i < 6; ++i)
        {
            label[i].setBounds(12, 10 + i * 30, 90, 24);
            slider[i].setBounds(104, 10 + i * 30, 224, 24);
        }
        animation.setBounds(12, 196, 316, 26);
        preview.setBounds(12, 236, 100, 30);
        render.setBounds(120, 236, 100, 30);
        close.setBounds(228, 236, 100, 30);
    }
    void mouseDown(const juce::MouseEvent& e) override { dragger.startDraggingComponent(this, e); }
    void mouseDrag(const juce::MouseEvent& e) override { dragger.dragComponent(this, e, nullptr); }

    juce::Slider slider[6];
    juce::Label label[6];
    juce::ComboBox animation;
    juce::TextButton preview { "Preview" }, render { "Render" }, close { "Close" };
    juce::ComponentDragger dragger;
};
