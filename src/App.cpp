// Screen video comes from ffmpeg, audio from the plugin. They are merged on Stop.
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Picker.h"
#include "IconButton.h"
#include "Effects.h"
#include "Webcam.h"
#include "EffectPanel.h"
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
            else { countEnd = juce::Time::getMillisecondCounterHiRes() + (delay.getSelectedId() - 1) * 1000; button.setButtonText("Cancel"); }
        };
        pick.onClick = [this] { choose(); };
        full.onClick = [this] { region = {}; message = "Full screen"; };
        mini.onClick = [this] { getPeer()->setMinimised(true); };
        close.onClick = [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); };
        for (auto* b : { &stopB, &pauseB, &trashB })
            addChildComponent(b);
        stopB.onClick = [this] { stop(); };
        pauseB.onClick = [this] { togglePause(); };
        trashB.onClick = [this] { discard(); };
        for (auto* t : { &showClicks, &showKeys, &showHalo })
            addAndMakeVisible(t);
        showKeys.onClick = [this] { if (showKeys.getToggleState()) requestKeyAccess(); };
        addAndMakeVisible(fps);
        fps.addItem("30 fps", 30);
        fps.addItem("60 fps", 60);
        fps.setSelectedId(30);
        addAndMakeVisible(delay);
        for (int sec : { 0, 3, 5, 10 })
            delay.addItem(sec == 0 ? juce::String("No countdown") : juce::String(sec) + " s countdown", sec + 1);
        delay.setSelectedId(6);
        lowPriority(); // ffmpeg inherits it, so the DAW always goes first
        addAndMakeVisible(showCam);
        showCam.onClick = [this] {
            if (! showCam.getToggleState()) webcam.close();
            else if (! webcam.open()) { showCam.setToggleState(false, juce::dontSendNotification); message = "No camera found"; }
        };
        for (auto* b : { &openB, &folderB, &effectB })
        {
            addAndMakeVisible(b);
            b->setEnabled(false);
            b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff252a33));
        }
        openB.onClick = [this] { lastFile.startAsProcess(); };
        folderB.onClick = [this] { lastFile.revealToUser(); };
        effectB.onClick = [this] { openEffectPanel(); };
        bound = server.createListener(49555, "127.0.0.1");
        disk.startThread();
        setOpaque(true);
        setSize(340, 440);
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
        if (bar)
        {
            const auto ms = bankedMs + (rolling ? juce::Time::getMillisecondCounterHiRes() - startMs : 0.0);
            const int t = (int) (ms / 1000.0);
            g.setColour(juce::Colour(paused ? 0xff9ca3af : 0xffff4d52));
            g.setFont(18.0f);
            g.drawText(juce::String(t / 60) + ":" + juce::String(t % 60).paddedLeft('0', 2),
                       56, 0, 80, getHeight(), juce::Justification::centredLeft);
            g.setColour(juce::Colour(0xff374151));
            g.fillRect(140, 14, 1, 24);
            return;
        }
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
        g.drawText(message, 16, getHeight() - 26, getWidth() - 32, 18, juce::Justification::centred);
    }

    void resized() override
    {
        showClicks.setBounds(16, 242, 308, 24);
        showKeys.setBounds(16, 266, 308, 24);
        showHalo.setBounds(16, 290, 308, 24);
        fps.setBounds(16, 318, 100, 24);
        delay.setBounds(124, 318, 200, 24);
        showCam.setBounds(16, 346, 308, 24);
        openB.setBounds(16, 376, 100, 30);
        folderB.setBounds(120, 376, 100, 30);
        effectB.setBounds(224, 376, 100, 30);
        stopB.setBounds(12, 8, 36, 36);
        pauseB.setBounds(160, 8, 36, 36);
        trashB.setBounds(212, 8, 36, 36);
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

    bool launchVideo()
    {
        {
            const juce::ScopedLock sl(lock);
            video = out.withFileExtension("part" + juce::String(parts.size()) + ".ts");
        }
        video.deleteFile();
        juce::StringArray args { findFfmpeg(), "-loglevel", "quiet", "-nostdin", "-y" };
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        juce::String filter = "scale=trunc(iw/2)*2:trunc(ih/2)*2";
        // Graphics-card encoders first: they leave the CPU to the DAW. x264 is the fallback.
        auto encode = [&](juce::StringArray a, juce::String codec, juce::String vf) {
            if (vf.isNotEmpty()) a.addArray({ "-vf", vf });
            a.addArray(juce::StringArray::fromTokens(codec, " ", ""));
           #if JUCE_WINDOWS
            // Label the colours so players decode them the way they were encoded.
            a.addArray({ "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv" });
           #endif
            a.addArray({ "-flush_packets", "1", "-muxdelay", "0", "-f", "mpegts", video.getFullPathName() });
            return a;
        };
        // An encoder only counts once real video reaches the file.
        auto launch = [this](const juce::StringArray& a) {
            video.deleteFile();
            if (! ffmpeg.start(a, 0)) return false;
            for (int n = 0; n < 300 && ffmpeg.isRunning(); ++n) // up to about 6 s
            {
                if (video.getSize() > 1000) return true;
                juce::Thread::sleep(20);
            }
            ffmpeg.kill();
            return false;
        };
        const juce::String x264 = "-c:v libx264 -preset ultrafast -tune zerolatency -threads 4 -pix_fmt yuv420p";
       #if JUCE_WINDOWS
        auto even = [d](int v) { return juce::roundToInt(v * d->scale) & ~1; };
        auto pos = [d](int v) { return juce::String(juce::roundToInt(v * d->scale)); };
        const juce::String rate (fps.getSelectedId());
        juce::String dda = "ddagrab=framerate=" + rate;
        auto gdi = args;
        filter << ":out_color_matrix=bt709:out_range=tv"; // RGB screen to HD video colours
        gdi.addArray({ "-f", "gdigrab", "-framerate", rate });
        if (! region.isEmpty())
        {
            const auto size = juce::String(even(region.getWidth())) + "x" + juce::String(even(region.getHeight()));
            dda += ":offset_x=" + pos(region.getX()) + ":offset_y=" + pos(region.getY()) + ":video_size=" + size;
            gdi.addArray({ "-offset_x", pos(region.getX()), "-offset_y", pos(region.getY()), "-video_size", size });
        }
        gdi.addArray({ "-i", "desktop" });
        args.addArray({ "-f", "lavfi", "-i", dda });

        const juce::String nvenc = "-c:v h264_nvenc -preset p1 -rc vbr -cq 23 -b:v 0 -delay 0 -zerolatency 1",
                           amf = "-c:v h264_amf -usage ultralowlatency -quality speed -rc cqp -qp_i 23 -qp_p 23",
                           qsv = "-c:v h264_qsv -preset veryfast -global_quality 23 -async_depth 1";
        const juce::String down = "hwdownload,format=bgra," + filter;
        const juce::StringArray attempts[] = {
            encode(args, nvenc, {}),               // frames stay on the GPU
            encode(args, amf, {}),
            encode(args, qsv, "hwmap=derive_device=qsv,format=qsv,vpp_qsv=format=nv12:out_color_matrix=bt709:out_range=tv"), // Intel Quick Sync, no CPU copy
            encode(args, qsv, down + ",format=nv12"),
            encode(args, nvenc, down + ",format=yuv420p"),
            encode(args, amf, down + ",format=nv12"),
            encode(args, x264, down + ",format=yuv420p"),
            encode(gdi, x264, filter + ",format=yuv420p") };           // last resort
       #else
        args.addArray({ "-f", "avfoundation", "-capture_cursor", "1", "-framerate", juce::String(fps.getSelectedId()), "-i", "Capture screen 0:none" });
        if (! region.isEmpty()) // fractions work at any Retina scale
        {
            const auto a = d->totalArea;
            auto f = [](int v, int total) { return juce::String((double) v / total, 6); };
            filter = "crop=iw*" + f(region.getWidth(), a.getWidth()) + ":ih*" + f(region.getHeight(), a.getHeight())
                   + ":iw*" + f(region.getX() - a.getX(), a.getWidth()) + ":ih*" + f(region.getY() - a.getY(), a.getHeight())
                   + "," + filter;
        }
        const juce::StringArray attempts[] = {
            encode(args, "-c:v h264_videotoolbox -realtime 1 -b:v 16M -pix_fmt nv12", filter),
            encode(args, x264, filter) };
       #endif

        // Remember what worked, so resume uses the same encoder straight away.
        const int count = juce::numElementsInArray(attempts);
        auto remember = [this](const juce::StringArray& a) {
            encoderName = a[a.indexOf("-c:v") + 1];
            if (a.joinIntoString(" ").contains("hwdownload")) encoderName << " + CPU copy";
        };
        if (encoder >= 0 && launch(attempts[encoder]))
            return true;
        for (int n = 0; n < count; ++n)
            if (launch(attempts[n])) { encoder = n; remember(attempts[n]); return true; }

        // Nothing worked: save ffmpeg's own error messages for troubleshooting.
        juce::String log;
        for (auto a : attempts)
        {
            a.set(a.indexOf("-loglevel") + 1, "error");
            a.insert(a.size() - 1, "-t");
            a.insert(a.size() - 1, "1");
            juce::ChildProcess test;
            if (! test.start(a, juce::ChildProcess::wantStdErr)) { log << "ffmpeg could not start: " << a[0] << "\n"; continue; }
            if (! test.waitForProcessToFinish(5000)) test.kill();
            log << "\n== " << a.joinIntoString(" ") << "\n" << test.readAllProcessOutput();
        }
        out.getSiblingFile("dawrec_log.txt").replaceWithText(log);
        return false;
    }

    void setBar(bool on)
    {
        for (juce::Component* c : { (juce::Component*) &button, (juce::Component*) &pick, (juce::Component*) &full,
                                    (juce::Component*) &offset, (juce::Component*) &mini, (juce::Component*) &close,
                                    (juce::Component*) &showClicks, (juce::Component*) &showKeys, (juce::Component*) &showHalo,
                                    (juce::Component*) &showCam, (juce::Component*) &openB, (juce::Component*) &folderB,
                                    (juce::Component*) &effectB, (juce::Component*) &fps, (juce::Component*) &delay })
            c->setVisible(! on);
        for (auto* b : { &stopB, &pauseB, &trashB })
            b->setVisible(on);
        bar = on;
        panel.reset();
        pauseB.kind = IconButton::pause;
        trashB.kind = IconButton::trash;
        if (on)
        {
            home = getPosition();
            const auto a = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
            setBounds(a.getRight() - 290, a.getBottom() - 72, 270, 52);
        }
        else setBounds(home.x, home.y, 340, 440);
        pillShape(getPeer()->getNativeHandle(), on);
    }

    void endSegment() // call with the lock held
    {
        if (! rolling) return;
        parts.add(video.getFullPathName());
        lengths.add((double) (written - segmentStart) / sampleRate);
        bankedMs += juce::Time::getMillisecondCounterHiRes() - startMs;
        rolling = false;
    }

    void togglePause()
    {
        if (! paused)
        {
            ffmpeg.kill();
            const juce::ScopedLock sl(lock);
            endSegment();
            paused = true;
        }
        else if (launchVideo())
            paused = false;
        pauseB.kind = paused ? IconButton::play : IconButton::pause;
        pauseB.repaint();
    }

    void discard()
    {
        if (trashB.kind != IconButton::confirm) // second click within 3 s deletes
        {
            trashB.kind = IconButton::confirm;
            confirmUntil = juce::Time::getMillisecondCounter() + 3000;
            trashB.repaint();
            return;
        }
        ffmpeg.kill();
        {
            const juce::ScopedLock sl(lock);
            recording = false;
            writer.reset();
        }
        for (auto& f : parts) juce::File(f).deleteFile();
        video.deleteFile();
        audio.deleteFile();
        pick.setEnabled(true);
        full.setEnabled(true);
        button.setButtonText("Record");
        message = "Recording deleted";
        setBar(false);
    }

    void start()
    {
        auto folder = juce::File::getSpecialLocation(juce::File::userMoviesDirectory);
        folder.createDirectory();
        out = folder.getNonexistentChildFile("rec_" + juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S"), ".mp4");
        video = out.withFileExtension("video.ts");
        video.deleteFile();
        audio = out.withFileExtension("audio.wav");

        parts.clear();
        encoder = -1;
        lengths.clear();
        const bool ok = launchVideo();

        if (! ok)
        {
            message = "Capture failed: see dawrec_log.txt";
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
        bankedMs = 0;
        rolling = false;
        paused = false;
        recording = true;
        pick.setEnabled(false);
        full.setEnabled(false);
        button.setButtonText("Stop");
        message = "Recording";
        setBar(true);
    }

    void stop()
    {
        ffmpeg.kill(); // MPEG-TS stays readable when ffmpeg is killed
        {
            const juce::ScopedLock sl(lock);
            endSegment();
            recording = false;
            writer.reset();
        }
        button.setButtonText("Record");
        pick.setEnabled(true);
        full.setEnabled(true);

        setBar(false);
        juce::String list;
        for (int n = 0; n < parts.size(); ++n)
            list << "file '" << parts[n].replace("\\", "/").replace("'", "'\\''") << "'\n"
                 << "duration " << juce::String(lengths[n], 4) << "\n";
        auto listFile = out.withFileExtension("list.txt");
        listFile.replaceWithText(list);
        duration = (double) written / sampleRate;
        progress = out.withFileExtension("progress.txt");
        const double shift = offset.getValue() / 1000.0; // positive = audio later
        juce::StringArray args { findFfmpeg(), "-loglevel", "quiet", "-nostdin", "-y",
                                 "-stats_period", "0.2", "-progress", progress.getFullPathName(),
                                 "-f", "concat", "-safe", "0", "-i", listFile.getFullPathName(),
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

    void openEffectPanel()
    {
        panel = std::make_unique<EffectPanel>(effectSettings);
        panel->run = [this](EffectSettings e, bool preview) { effectSettings = e; makeEffect(preview); };
        juce::Component::SafePointer<Main> self(this);
        panel->closed = [this, self] {
            effectSettings = panel->current();
            juce::MessageManager::callAsync([self] {
                if (self != nullptr) self->panel.reset();
            });
        };
    }

    // Preview shows one still frame. Render writes a new copy; the original stays untouched.
    void makeEffect(bool preview)
    {
        if (saving || recording || countEnd > 0 || ! source.existsAsFile() || duration <= 0) return;
        const auto t = preview ? std::string("0.75")
                               : "min(on/" + std::to_string((int) (duration * 30) + 1) + "\\,1)";
        juce::StringArray args { findFfmpeg(), "-loglevel", "quiet", "-nostdin", "-y" };
        auto png = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dawrec_preview.png");
        if (preview)
            args.addArray({ "-ss", juce::String(duration / 2, 3) });
        args.addArray({ "-i", source.getFullPathName(), "-filter_complex", juce::String(buildEffect(effectSettings, t, preview ? 0.0 : duration)),
                        "-map", "[out]" });
        if (preview)
        {
            png.deleteFile();
            args.addArray({ "-frames:v", "1", png.getFullPathName() });
            juce::ChildProcess still;
            if (still.start(args, 0) && still.waitForProcessToFinish(30000) && png.existsAsFile())
                png.startAsProcess();
            else message = "Preview failed";
            return;
        }
        out = source.getSiblingFile(source.getFileNameWithoutExtension() + "_3d.mp4").getNonexistentSibling();
        progress = out.withFileExtension("progress.txt");
        parts.clear();
        args.addArray({ "-map", "0:a?", "-c:v", "libx264", "-preset", "veryfast", "-crf", "18", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv", "-c:a", "copy",
                        "-t", juce::String(duration, 3), "-stats_period", "0.2",
                        "-progress", progress.getFullPathName(), out.getFullPathName() });
        if (mux.start(args, 0))
        {
            saving = true;
            percent = 0;
            message = "Rendering 3D effect...";
            button.setEnabled(false);
            effectB.setEnabled(false);
            juce::Component::SafePointer<Main> self(this);
            juce::MessageManager::callAsync([self] {
                if (self != nullptr) self->panel.reset();
            });
        }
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
        effectB.setEnabled(lastFile.existsAsFile());
        progress.deleteFile();
        if (mux.getExitCode() == 0 && out.existsAsFile())
        {
            for (auto& f : parts) juce::File(f).deleteFile();
            out.withFileExtension("list.txt").deleteFile();
            video.deleteFile();
            audio.deleteFile();
            message = "Saved (" + encoderName + ")";
            lastFile = out;
            if (! out.getFileName().contains("_3d")) source = out;
            for (auto* b : { &openB, &folderB, &effectB }) b->setEnabled(true);
        }
        else message = out.getFileName().contains("_3d") ? "3D effect failed" : "Merge failed, raw files kept in Movies";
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
            if (! recording || paused) continue;
            if (! rolling)
            {
                if (video.getSize() == 0) continue;
                startMs = juce::Time::getMillisecondCounterHiRes();
                segmentStart = written;
                rolling = true;
            }
            if (got && p.rate == (juce::uint32) sampleRate)
            {
                if (writer->write(ch, 256)) written += 256;
            }
            else if (juce::Time::getMillisecondCounter() - lastPacket.load() > 500)
                addSilence(segmentStart + (juce::int64) ((juce::Time::getMillisecondCounterHiRes() - startMs) * 0.001 * sampleRate));
        }
    }

    void timerCallback() override
    {
        if (countEnd > 0 && juce::Time::getMillisecondCounterHiRes() >= countEnd) { countEnd = 0; start(); }
        if (saving) updateSaving();
        effects.active = recording && ! paused;
        effects.clicks = showClicks.getToggleState();
        effects.keys = showKeys.getToggleState();
        effects.halo = showHalo.getToggleState();
        effects.area = region;
        if (trashB.kind == IconButton::confirm && juce::Time::getMillisecondCounter() > confirmUntil)
        {
            trashB.kind = IconButton::trash;
            trashB.repaint();
        }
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
    IconButton stopB { IconButton::stop }, pauseB { IconButton::pause }, trashB { IconButton::trash };
    juce::StringArray parts;
    juce::Array<double> lengths;
    juce::Point<int> home;
    juce::int64 segmentStart = 0;
    double bankedMs = 0;
    juce::uint32 confirmUntil = 0;
    std::atomic<bool> paused { false };
    bool bar = false;
    int encoder = -1;
    juce::String encoderName;
    juce::ToggleButton showClicks { "Show mouse buttons ||| (drag to move)" }, showKeys { "Show keyboard keys" },
                       showHalo { "Highlight cursor" };
    juce::ComboBox fps, delay;
    Effects effects;
    Webcam webcam;
    juce::ToggleButton showCam { "Webcam (drag its frame, scroll to resize)" };
    juce::TextButton openB { "Open video" }, folderB { "Show folder" }, effectB { "3D effect" };
    juce::File lastFile, source;
    EffectSettings effectSettings;
    std::unique_ptr<EffectPanel> panel;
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
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    void initialise(const juce::String&) override { window = std::make_unique<Main>(); }
    void shutdown() override { window.reset(); }
    std::unique_ptr<Main> window;
};
START_JUCE_APPLICATION(App)
