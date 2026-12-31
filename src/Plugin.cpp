// Passes audio through untouched and copies it to the recorder over localhost UDP.
#include <juce_audio_processors/juce_audio_processors.h>

struct Editor : juce::AudioProcessorEditor, private juce::Timer
{
    Editor(juce::AudioProcessor& p, std::atomic<float>& level) : AudioProcessorEditor(p), peak(level)
    {
        setSize(340, 140);
        startTimerHz(30);
    }
    void timerCallback() override
    {
        shown = juce::jmax(peak.exchange(0.0f), shown * 0.85f);
        repaint();
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff111318));
        g.setColour(juce::Colour(shown > 0.001f ? 0xff35d39a : 0xff6b7280));
        g.fillEllipse(24, 33, 10, 10);
        g.setColour(juce::Colours::white);
        g.setFont(17.0f);
        g.drawText("Sending audio to DAW Recorder", 44, 26, 280, 24, juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff252a33));
        g.fillRoundedRectangle(24, 76, 292, 8, 4);
        g.setColour(juce::Colour(0xff35d39a));
        g.fillRoundedRectangle(24, 76, 292 * juce::jmin(1.0f, shown), 8, 4);
        g.setColour(juce::Colour(0xff6b7280));
        g.setFont(13.0f);
        g.drawText("AdsMusic", 24, 104, 292, 20, juce::Justification::centredRight);
    }
    std::atomic<float>& peak;
    float shown = 0;
};

class Send : public juce::AudioProcessor, private juce::Thread
{
public:
    Send() : AudioProcessor(BusesProperties()
                 .withInput("In", juce::AudioChannelSet::stereo())
                 .withOutput("Out", juce::AudioChannelSet::stereo())),
             Thread("send") { startThread(); }
    ~Send() override { stopThread(2000); }

    void prepareToPlay(double sr, int) override { rate = (juce::uint32) sr; }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override
    {
        return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
            && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    // Audio thread: no locks, no allocation, no network.
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        if (b.getNumChannels() < 2) return;
        peak = juce::jmax(peak.load(), b.getMagnitude(0, b.getNumSamples()));
        const auto w = fifo.write(b.getNumSamples());
        int src = 0;
        w.forEach([&](int i) {
            data[2 * i] = b.getSample(0, src);
            data[2 * i + 1] = b.getSample(1, src);
            ++src;
        });
    }

    const juce::String getName() const override { return "Recorder Send"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new Editor(*this, peak); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}

private:
    static constexpr int frames = 256, capacity = 1 << 19; // about 10 s of slack
    struct Packet { juce::uint32 rate; float samples[frames * 2]; };

    // TCP: nothing is lost or reordered, unlike the old UDP link.
    void run() override
    {
        juce::StreamingSocket socket;
        bool connected = false;
        Packet p;
        while (! threadShouldExit())
        {
            if (! connected)
            {
                connected = socket.connect("127.0.0.1", 49555, 200);
                if (! connected) { fifo.read(fifo.getNumReady()); wait(300); continue; }
                fifo.read(fifo.getNumReady()); // start with fresh audio
            }
            while (connected && fifo.getNumReady() >= frames && ! threadShouldExit())
            {
                p.rate = rate;
                int n = 0;
                {
                    const auto r = fifo.read(frames);
                    r.forEach([&](int i) {
                        p.samples[n++] = data[2 * i];
                        p.samples[n++] = data[2 * i + 1];
                    });
                }
                if (socket.write(&p, sizeof(p)) != (int) sizeof(p)) { socket.close(); connected = false; }
            }
            wait(2);
        }
    }

    juce::AbstractFifo fifo { capacity };
    std::vector<float> data = std::vector<float>(capacity * 2);
    std::atomic<juce::uint32> rate { 48000 };
    std::atomic<float> peak { 0 };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Send(); }
