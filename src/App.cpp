// Screen video comes from ffmpeg, audio from the plugin. They are merged on Stop.
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Picker.h"

static juce::String findFfmpeg()
{
    auto dir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
   #if JUCE_WINDOWS
    auto local = dir.getChildFile("ffmpeg.exe");
    return local.existsAsFile() ? local.getFullPathName() : juce::String("ffmpeg");
   #else
    for (auto f : { dir.getChildFile("ffmpeg"), juce::File("/opt/homebrew/bin/ffmpeg"),
                    juce::File("/usr/local/bin/ffmpeg") })
        if (f.existsAsFile()) return f.getFullPathName();
    return "ffmpeg";
   #endif
}

class Main : public juce::Component, private juce::Thread, private juce::Timer
{
public:
    Main() : Thread("receive")
    {
        addAndMakeVisible(button);
        addAndMakeVisible(status);
        addAndMakeVisible(offset);
        addAndMakeVisible(pick);
        addAndMakeVisible(full);
        pick.onClick = [this] { choose(); };
        full.onClick = [this] { region = {}; message = "Full screen"; };
        offset.setRange(0, 2000, 10);
        offset.setValue(300);
        offset.setTextValueSuffix(" ms sync");
        button.onClick = [this] { recording ? stop() : start(); };
        bound = socket.bindToPort(49555, "127.0.0.1");
        setSize(360, 170);
        startThread();
        startTimerHz(4);
    }

    ~Main() override
    {
        if (recording) stop();
        signalThreadShouldExit();
        socket.shutdown();
        stopThread(1000);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        button.setBounds(r.removeFromTop(40));
        auto row = r.removeFromTop(35).reduced(0, 3);
        pick.setBounds(row.removeFromLeft(row.getWidth() / 2).reduced(2, 0));
        full.setBounds(row.reduced(2, 0));
        offset.setBounds(r.removeFromTop(35));
        status.setBounds(r);
    }

private:
    void choose()
    {
        getTopLevelComponent()->setVisible(false);
        juce::Component::SafePointer<Main> self(this);
        juce::Timer::callAfterDelay(250, [self] {
            if (self == nullptr) return;
            self->picker = std::make_unique<Picker>();
            self->picker->done = [self](juce::Rectangle<int> r, bool ok) {
                juce::MessageManager::callAsync([self, r, ok] {
                    if (self == nullptr) return;
                    self->picker.reset();
                    self->getTopLevelComponent()->setVisible(true);
                    if (! ok) return;
                    self->region = r;
                    self->message = "Area " + juce::String(r.getWidth()) + " x " + juce::String(r.getHeight());
                });
            };
        });
    }

    void start()
    {
        auto folder = juce::File::getSpecialLocation(juce::File::userMoviesDirectory);
        folder.createDirectory();
        out = folder.getNonexistentChildFile("rec_" + juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S"), ".mp4");
        video = out.withFileExtension("video.mkv");
        audio = out.withFileExtension("audio.wav");

        juce::StringArray args { findFfmpeg(), "-loglevel", "quiet", "-nostdin", "-y" };
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        juce::String filter = "scale=trunc(iw/2)*2:trunc(ih/2)*2";
       #if JUCE_WINDOWS
        args.addArray({ "-f", "gdigrab", "-framerate", "30" });
        if (! region.isEmpty())
        {
            auto px = [d](int v) { return juce::String(juce::roundToInt(v * d->scale)); };
            args.addArray({ "-offset_x", px(region.getX()), "-offset_y", px(region.getY()),
                            "-video_size", px(region.getWidth()) + "x" + px(region.getHeight()) });
        }
        args.addArray({ "-i", "desktop" });
       #else
        args.addArray({ "-f", "avfoundation", "-capture_cursor", "1", "-framerate", "30", "-i", "Capture screen 0:none" });
        if (! region.isEmpty()) // fractions work at any Retina scale
        {
            const auto a = d->totalArea;
            auto f = [](int v, int total) { return juce::String((double) v / total, 6); };
            filter = "crop=iw*" + f(region.getWidth(), a.getWidth()) + ":ih*" + f(region.getHeight(), a.getHeight())
                   + ":iw*" + f(region.getX() - a.getX(), a.getWidth()) + ":ih*" + f(region.getY() - a.getY(), a.getHeight())
                   + "," + filter;
        }
       #endif
        args.addArray({ "-vf", filter, "-c:v", "libx264", "-preset", "ultrafast",
                        "-tune", "zerolatency", "-pix_fmt", "yuv420p", "-flush_packets", "1", video.getFullPathName() });

        if (! ffmpeg.start(args, 0) || (juce::Thread::sleep(200), ! ffmpeg.isRunning()))
        {
            message = "ffmpeg failed. Is it installed?";
            return;
        }

        const juce::ScopedLock sl(lock);
        sampleRate = lastRate.load();
        auto stream = audio.createOutputStream();
        if (stream != nullptr)
            writer.reset(juce::WavAudioFormat().createWriterFor(stream.get(), sampleRate, 2, 24, {}, 0));
        if (writer == nullptr) { ffmpeg.kill(); message = "Cannot write audio file"; return; }
        stream.release();
        written = 0;
        startMs = juce::Time::getMillisecondCounterHiRes();
        recording = true;
        pick.setEnabled(false);
        full.setEnabled(false);
        button.setButtonText("Stop");
    }

    void stop()
    {
        ffmpeg.kill(); // MKV stays readable when ffmpeg is killed
        {
            const juce::ScopedLock sl(lock);
            recording = false;
            writer.reset();
        }
        button.setButtonText("Record");
        pick.setEnabled(true);
        full.setEnabled(true);

        juce::ChildProcess mux;
        juce::StringArray args { findFfmpeg(), "-loglevel", "quiet", "-nostdin", "-y",
                                 "-i", video.getFullPathName(),
                                 "-ss", juce::String(offset.getValue() / 1000.0), "-i", audio.getFullPathName(),
                                 "-c:v", "copy", "-c:a", "aac", "-b:a", "256k", "-shortest", out.getFullPathName() };
        if (mux.start(args, 0) && mux.waitForProcessToFinish(600000) && mux.getExitCode() == 0)
        {
            video.deleteFile();
            audio.deleteFile();
            message = "Saved " + out.getFileName();
        }
        else message = "Merge failed, raw files kept in Movies";
    }

    // Keeps the audio as long as real time, even if the DAW stops sending.
    void padTo(juce::int64 target)
    {
        juce::AudioBuffer<float> silence(2, 1024);
        silence.clear();
        while (writer != nullptr && written < target)
        {
            const int n = (int) juce::jmin((juce::int64) 1024, target - written);
            writer->writeFromAudioSampleBuffer(silence, 0, n);
            written += n;
        }
    }

    void run() override
    {
        struct Packet { juce::uint32 rate; float samples[512]; } p;
        juce::AudioBuffer<float> buf(2, 256);
        while (! threadShouldExit())
        {
            const bool got = socket.waitUntilReady(true, 50) == 1
                          && socket.read(&p, sizeof(p), false) == (int) sizeof(p);
            if (got)
            {
                lastRate = p.rate;
                lastPacket = juce::Time::getMillisecondCounter();
                for (int i = 0; i < 256; ++i)
                {
                    buf.setSample(0, i, p.samples[2 * i]);
                    buf.setSample(1, i, p.samples[2 * i + 1]);
                }
            }
            const juce::ScopedLock sl(lock);
            if (! recording) continue;
            const auto expected = (juce::int64) ((juce::Time::getMillisecondCounterHiRes() - startMs) * 0.001 * sampleRate);
            if (written + sampleRate / 4 < expected) padTo(expected - sampleRate / 10);
            if (got && p.rate == (juce::uint32) sampleRate)
            {
                writer->writeFromAudioSampleBuffer(buf, 0, 256);
                written += 256;
            }
        }
    }

    void timerCallback() override
    {
        const bool signal = juce::Time::getMillisecondCounter() - lastPacket.load() < 500;
        juce::String s = ! bound ? "Port busy: is the app already open?"
                       : signal ? "DAW connected" : "No DAW signal";
        if (recording) s = "REC - " + s;
        status.setText(s + "\n" + message, juce::dontSendNotification);
    }

    juce::TextButton button { "Record" };
    juce::Label status;
    juce::TextButton pick { "Select window / area" }, full { "Full screen" };
    juce::Rectangle<int> region; // empty = full screen
    std::unique_ptr<Picker> picker;
    juce::Slider offset { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::DatagramSocket socket;
    juce::ChildProcess ffmpeg;
    juce::CriticalSection lock;
    std::unique_ptr<juce::AudioFormatWriter> writer;
    juce::File out, video, audio;
    juce::String message;
    std::atomic<juce::uint32> lastRate { 48000 }, lastPacket { 0 };
    std::atomic<bool> recording { false };
    double sampleRate = 48000, startMs = 0;
    juce::int64 written = 0;
    bool bound = false;
};

struct Window : juce::DocumentWindow
{
    Window() : DocumentWindow("DAW Recorder", juce::Colours::darkgrey, closeButton | minimiseButton)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(new Main(), true);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

struct App : juce::JUCEApplication
{
    const juce::String getApplicationName() override { return "DAW Recorder"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    void initialise(const juce::String&) override { window = std::make_unique<Window>(); }
    void shutdown() override { window.reset(); }
    std::unique_ptr<Window> window;
};
START_JUCE_APPLICATION(App)
