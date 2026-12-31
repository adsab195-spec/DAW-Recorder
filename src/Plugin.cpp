// Passes audio through untouched and copies it to the recorder over localhost UDP.
#include <juce_audio_processors/juce_audio_processors.h>

class Send : public juce::AudioProcessor, private juce::Thread
{
public:
    Send() : AudioProcessor(BusesProperties()
                 .withInput("In", juce::AudioChannelSet::stereo())
                 .withOutput("Out", juce::AudioChannelSet::stereo())),
             Thread("send") { startThread(); }
    ~Send() override { stopThread(1000); }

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
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}

private:
    static constexpr int frames = 256, capacity = 1 << 16;
    struct Packet { juce::uint32 rate; float samples[frames * 2]; };

    void run() override
    {
        juce::DatagramSocket socket;
        Packet p;
        while (! threadShouldExit())
        {
            while (fifo.getNumReady() >= frames)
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
                socket.write("127.0.0.1", 49555, &p, sizeof(p));
            }
            wait(2);
        }
    }

    juce::AbstractFifo fifo { capacity };
    float data[capacity * 2] {};
    std::atomic<juce::uint32> rate { 48000 };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Send(); }
