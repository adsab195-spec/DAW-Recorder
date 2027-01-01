// Floating camera window. It is part of the screen, so it is recorded too.
// Drag its frame to move it; scroll on the frame to resize.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_USE_CAMERA
 #include <juce_video/juce_video.h>
#endif

struct Webcam : juce::Component
{
    bool open()
    {
       #if JUCE_USE_CAMERA
        camera.reset(juce::CameraDevice::openDevice(0, 320, 240, 1280, 720));
        if (camera == nullptr) return false;
        view.reset(camera->createViewerComponent());
        addAndMakeVisible(*view);
        setOpaque(true);
        const auto a = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        setBounds(a.getX() + 24, a.getBottom() - 264, 320, 240);
        addToDesktop(juce::ComponentPeer::windowIsTemporary);
        setAlwaysOnTop(true);
        setVisible(true);
        resized();
        return true;
       #else
        return false;
       #endif
    }
    void close()
    {
        removeFromDesktop();
        view.reset();
       #if JUCE_USE_CAMERA
        camera.reset();
       #endif
    }
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff111318)); }
    void resized() override { if (view != nullptr) view->setBounds(getLocalBounds().reduced(8)); }
    void mouseDown(const juce::MouseEvent& e) override { dragger.startDraggingComponent(this, e); }
    void mouseDrag(const juce::MouseEvent& e) override { dragger.dragComponent(this, e, nullptr); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const int width = juce::jlimit(160, 800, getWidth() + (w.deltaY > 0 ? 32 : -32));
        setSize(width, width * 3 / 4);
    }

   #if JUCE_USE_CAMERA
    std::unique_ptr<juce::CameraDevice> camera;
   #endif
    std::unique_ptr<juce::Component> view;
    juce::ComponentDragger dragger;
};
