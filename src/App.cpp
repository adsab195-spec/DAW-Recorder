// Screen video comes from ffmpeg, audio from the plugin. They are merged on Stop.
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Picker.h"
#include "BinaryData.h"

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
        for (auto* b : { &button, &pick, &full, &mini, &close })
        {
            addAndMakeVisible(b);
            b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff252a33));
        }
        button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffe5484d));
        addAndMakeVisible(offset);
        offset.setRange(-500, 500, 10);
        offset.setValue(0);
        offset.setTextValueSuffix(" ms");
        button.onClick = [this] {
            if (recording) stop();
            else if (countEnd > 0) { countEnd = 0; button.setButtonText("Record"); }
            else { countEnd = juce::Time::getMillisecondCounterHiRes() + 5000; button.setButtonText("Cancel"); }
        };
        pick.onClick = [this] { choose(); };
        full.onClick = [this] { region = {}; message = "Full screen"; };
        mini.onClick = [this] { getPeer()->setMinimised(true); };
        close.onClick = [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); };
        bound = server.createListener(49555, "127.0.0.1");
        disk.startThread();
        setOpaque(true);
        setSize(340, 270);
        centreWithSize(getWidth(), getHeight());
        addToDesktop(juce::ComponentPeer::windowAppearsOnTaskbar);
        setAlwaysOnTop(true);
        setVisible(true);
        styleWindow(getPeer()->getNativeHandle());
        getPeer()->setIcon(icon);
        startThread();
        startTimerHz(10);
    }

    ~Main() override
    {
        if (recording) stop();
        if (saving) { mux.waitForProcessToFinish(600000); updateSaving(); }
        stopThread(2000);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff111318));
        g.setColour(juce::Colours::white);
        g.setFont(14.0f);
        g.drawImage(icon, juce::Rectangle<float>(14, 9, 22, 22));
        g.drawText("DAW Recorder", 44, 8, 200, 24, juce::Justification::centredLeft);

        const auto now = juce::Time::getMillisecondCounterHiRes();
        juce::String big = "00:00";
        if (saving) big = juce::String(percent) + "%";
        else if (countEnd > 0) big = juce::String(juce::jmax(1, (int) std::ceil((countEnd - now) / 1000.0)));
        else if (recording && rolling)
        {
            const int t = (int) ((now - startMs) / 1000.0);
            big = juce::String(t / 60).paddedLeft('0', 2) + ":" + juce::String(t % 60).paddedLeft('0', 2);
        }
        g.setColour(recording ? juce::Colour(0xffe5484d) : juce::Colours::white);
        g.setFont(44.0f);
        g.drawText(big, 0, 36, getWidth(), 52, juce::Justification::centred);

        if (saving)
        {
            g.setColour(juce::Colour(0xff35d39a));
            g.fillRect(16, 110, 308 * percent / 100, 3);
        }
        const bool signal = juce::Time::getMillisecondCounter() - lastPacket.load() < 500;
        g.setColour(juce::Colour(signal ? 0xff35d39a : 0xff6b7280));
        g.setFont(13.0f);
        g.drawText(! bound ? "Port busy: already open?" : signal ? "DAW connected" : "No DAW signal",
                   0, 90, getWidth(), 18, juce::Justification::centred);
        g.setColour(juce::Colour(0xff9ca3af));
        g.drawText(message, 16, 242, getWidth() - 32, 18, juce::Justification::centred);
    }

    void resized() override
    {
        close.setBounds(getWidth() - 36, 8, 26, 24);
        mini.setBounds(getWidth() - 66, 8, 26, 24);
        button.setBounds(16, 116, 308, 44);
        pick.setBounds(16, 168, 150, 32);
        full.setBounds(174, 168, 150, 32);
        offset.setBounds(16, 208, 308, 28);
    }

    void mouseDown(const juce::MouseEvent& e) override { dragger.startDraggingComponent(this, e); }
    void mouseDrag(const juce::MouseEvent& e) override { dragger.dragComponent(this, e, nullptr); }

private:
    void choose()
    {
        setVisible(false);
        juce::Component::SafePointer<Main> self(this);
        juce::Timer::callAfterDelay(250, [self] {
            if (self == nullptr) return;
            self->picker = std::make_unique<Picker>();
            self->picker->done = [self](juce::Rectangle<int> r, bool ok) {
                juce::MessageManager::callAsync([self, r, ok] {
                    if (self == nullptr) return;
                    self->picker.reset();
                    self->setVisible(true);
                    self->toFront(true);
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
        video = out.withFileExtension("video.ts");
        video.deleteFile();
        audio = out.withFileExtension("audio.wav");

        juce::StringArray args { findFfmpeg(), "-loglevel", "quiet", "-nostdin", "-y" };
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        juce::String filter = "scale=trunc(iw/2)*2:trunc(ih/2)*2";
        auto encode = [&](juce::StringArray a, juce::String vf) {
        a.addArray({ "-vf", vf, "-c:v", "libx264", "-preset", "ultrafast",
                        "-tune", "zerolatency", "-pix_fmt", "yuv420p", "-flush_packets", "1", "-muxdelay", "0", "-f", "mpegts", video.getFullPathName() });

            return a;
        };
        auto launch = [this](const juce::StringArray& a) {
            return ffmpeg.start(a, 0) && (juce::Thread::sleep(500), ffmpeg.isRunning());
        };
        bool ok = false;
       #if JUCE_WINDOWS
        auto px = [d](int v) { return juce::String(juce::roundToInt(v * d->scale)); };
        juce::String dda = "ddagrab=framerate=30";
        if (! region.isEmpty())
            dda += ":offset_x=" + px(region.getX()) + ":offset_y=" + px(region.getY())
                 + ":video_size=" + px(region.getWidth()) + "x" + px(region.getHeight());
        auto first = args;
        first.addArray({ "-f", "lavfi", "-i", dda });
        ok = launch(encode(first, "hwdownload,format=bgra," + filter));
        if (! ok) // some laptops and remote desktops do not support ddagrab
        {
            args.addArray({ "-f", "gdigrab", "-framerate", "30" });
            if (! region.isEmpty())
                args.addArray({ "-offset_x", px(region.getX()), "-offset_y", px(region.getY()),
                                "-video_size", px(region.getWidth()) + "x" + px(region.getHeight()) });
            args.addArray({ "-i", "desktop" });
            ok = launch(encode(args, filter));
        }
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
        ok = launch(encode(args, filter));
       #endif

        if (! ok)
        {
            message = "ffmpeg failed to start";
            button.setButtonText("Record");
            return;
        }

        const juce::ScopedLock sl(lock);
        sampleRate = lastRate.load();
        auto stream = audio.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> wav;
        if (stream != nullptr)
            wav.reset(juce::WavAudioFormat().createWriterFor(stream.get(), sampleRate, 2, 24, {}, 0));
        if (wav == nullptr) { ffmpeg.kill(); message = "Cannot write audio file"; button.setButtonText("Record"); return; }
        stream.release();
        writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(wav.release(), disk, 1 << 18);
        written = 0;
        rolling = false;
        recording = true;
        pick.setEnabled(false);
        full.setEnabled(false);
        button.setButtonText("Stop");
        message = "Recording";
    }

    void stop()
    {
        ffmpeg.kill(); // MPEG-TS stays readable when ffmpeg is killed
        {
            const juce::ScopedLock sl(lock);
            recording = false;
            writer.reset();
        }
        button.setButtonText("Record");
        pick.setEnabled(true);
        full.setEnabled(true);

        duration = (double) written / sampleRate;
        progress = out.withFileExtension("progress.txt");
        const double shift = offset.getValue() / 1000.0; // positive = audio later
        juce::StringArray args { findFfmpeg(), "-loglevel", "quiet", "-nostdin", "-y",
                                 "-stats_period", "0.2", "-progress", progress.getFullPathName(),
                                 "-i", video.getFullPathName(),
                                 shift >= 0 ? "-itsoffset" : "-ss", juce::String(std::abs(shift)),
                                 "-i", audio.getFullPathName(), "-c:v", "copy", "-c:a", "aac", "-b:a", "256k",
                                 "-shortest", out.getFullPathName() };
        // Runs in the background; the timer shows the percentage.
        if (mux.start(args, 0))
        {
            saving = true;
            percent = 0;
            message = "Saving, please wait...";
            button.setEnabled(false);
        }
        else message = "Merge failed, raw files kept in Movies";
    }

    void updateSaving()
    {
        if (mux.isRunning())
        {
            const auto t = progress.loadFileAsString().fromLastOccurrenceOf("out_time_us=", false, false).getLargeIntValue();
            if (duration > 0) percent = juce::jlimit(percent, 99, (int) (t / (duration * 10000.0)));
            return;
        }
        saving = false;
        button.setEnabled(true);
        progress.deleteFile();
        if (mux.getExitCode() == 0 && out.existsAsFile())
        {
            video.deleteFile();
            audio.deleteFile();
            message = "Saved " + out.getFileName();
        }
        else message = "Merge failed, raw files kept in Movies";
    }

    // Audio starts with the first video frame. Silence is added only if the DAW stops sending.
    void addSilence(juce::int64 target)
    {
        float zero[512] = {};
        const float* ch[2] = { zero, zero };
        while (written < target)
        {
            const int n = (int) juce::jmin((juce::int64) 512, target - written);
            if (! writer->write(ch, n)) break;
            written += n;
        }
    }

    void run() override
    {
        struct Packet { juce::uint32 rate; float samples[512]; } p;
        std::unique_ptr<juce::StreamingSocket> client;
        float left[256], right[256];
        const float* ch[2] = { left, right };
        while (! threadShouldExit())
        {
            bool got = false;
            if (client == nullptr)
            {
                if (server.waitUntilReady(true, 20) == 1) client.reset(server.waitForNextConnection());
                else wait(10);
            }
            else if (const int ready = client->waitUntilReady(true, 20); ready != 0)
            {
                got = ready == 1 && client->read(&p, sizeof(p), true) == (int) sizeof(p);
                if (! got) client.reset();
            }
            if (got)
            {
                lastRate = p.rate;
                lastPacket = juce::Time::getMillisecondCounter();
                for (int i = 0; i < 256; ++i) { left[i] = p.samples[2 * i]; right[i] = p.samples[2 * i + 1]; }
            }

            const juce::ScopedLock sl(lock);
            if (! recording) continue;
            if (! rolling)
            {
                if (video.getSize() == 0) continue;
                startMs = juce::Time::getMillisecondCounterHiRes();
                rolling = true;
            }
            if (got && p.rate == (juce::uint32) sampleRate)
            {
                if (writer->write(ch, 256)) written += 256;
            }
            else if (juce::Time::getMillisecondCounter() - lastPacket.load() > 500)
                addSilence((juce::int64) ((juce::Time::getMillisecondCounterHiRes() - startMs) * 0.001 * sampleRate));
        }
    }

    void timerCallback() override
    {
        if (countEnd > 0 && juce::Time::getMillisecondCounterHiRes() >= countEnd) { countEnd = 0; start(); }
        if (saving) updateSaving();
        repaint();
    }

    juce::TextButton button { "Record" };
    juce::TextButton pick { "Select window / area" }, full { "Full screen" };
    juce::Rectangle<int> region; // empty = full screen
    std::unique_ptr<Picker> picker;
    juce::Slider offset { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::StreamingSocket server;
    juce::TimeSliceThread disk { "disk" };
    juce::ComponentDragger dragger;
    juce::Image icon = juce::ImageCache::getFromMemory(BinaryData::icon_png, BinaryData::icon_pngSize);
    juce::ChildProcess mux;
    juce::File progress;
    double duration = 0;
    int percent = 0;
    bool saving = false;
    juce::TextButton mini { "-" }, close { "x" };
    double countEnd = 0;
    std::atomic<bool> rolling { false };
    juce::ChildProcess ffmpeg;
    juce::CriticalSection lock;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    juce::File out, video, audio;
    juce::String message;
    std::atomic<juce::uint32> lastRate { 48000 }, lastPacket { 0 };
    std::atomic<bool> recording { false };
    double sampleRate = 48000, startMs = 0;
    juce::int64 written = 0;
    bool bound = false;
};

struct App : juce::JUCEApplication
{
    const juce::String getApplicationName() override { return "DAW Recorder"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    void initialise(const juce::String&) override { window = std::make_unique<Main>(); }
    void shutdown() override { window.reset(); }
    std::unique_ptr<Main> window;
};
START_JUCE_APPLICATION(App)
