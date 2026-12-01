#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>
#include <vector>

using APVTS = juce::AudioProcessorValueTreeState;

static const std::vector<std::vector<int>> chords = {
    {0,4,7}, {0,3,7}, {0,2,7}, {0,5,7}, {0,4,8}, {0,3,6},
    {0,4,7,11}, {0,3,7,10}, {0,4,7,10}, {0,3,7,11}, {0,3,6,9}, {0,3,6,10}, {0,4,8,10},
    {0,4,7,11,14}, {0,3,7,10,14}, {0,4,7,10,14}, {0,4,7,14}, {0,7}
};

static APVTS::ParameterLayout makeLayout()
{
    using Choice = juce::AudioParameterChoice;
    using Int = juce::AudioParameterInt;
    APVTS::ParameterLayout p;
    p.add(std::make_unique<Choice>(juce::ParameterID{"chord", 1}, "Chord", juce::StringArray{
        "Major", "Minor", "Sus2", "Sus4", "Augmented", "Diminished",
        "Major 7", "Minor 7", "Dominant 7", "Minor Major 7", "Diminished 7", "Half Diminished", "Augmented 7",
        "Major 9", "Minor 9", "Dominant 9", "Add 9", "Power"}, 0));
    p.add(std::make_unique<Choice>(juce::ParameterID{"pattern", 1}, "Pattern", juce::StringArray{
        "Up", "Down", "Up-Down", "Down-Up", "Random", "Converge", "Diverge", "Skip", "Pedal"}, 0));
    p.add(std::make_unique<Choice>(juce::ParameterID{"rate", 1}, "Rate", juce::StringArray{
        "1/4", "1/8", "1/16", "1/32", "1/8 triplet", "1/16 triplet"}, 2));
    p.add(std::make_unique<Int>(juce::ParameterID{"octaves", 1}, "Octaves", 1, 3, 2));
    p.add(std::make_unique<Int>(juce::ParameterID{"gate", 1}, "Gate %", 10, 100, 80));
    p.add(std::make_unique<Int>(juce::ParameterID{"mix", 1}, "Mix %", 0, 100, 100));
    return p;
}

class Arp : public juce::AudioProcessor
{
public:
    Arp() : AudioProcessor(BusesProperties()
                .withInput("Input", juce::AudioChannelSet::stereo(), true)
                .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
            state(*this, nullptr, "state", makeLayout()) {}

    void prepareToPlay(double sampleRate, int) override
    {
        sr = sampleRate;
        ring.setSize(2, (int) (sr * 16.0));
        ring.clear();
        writePos = count = age = 0;
        len = 0;
        lastStep = -1;
        phase = 0.0;
    }
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& l) const override
    {
        auto out = l.getMainOutputChannelSet();
        return out == l.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        auto value = [this](const char* id) { return (int) state.getRawParameterValue(id)->load(); };

        double bpm = 120.0;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
            {
                if (auto b = pos->getBpm()) bpm = *b;
                if (pos->getIsPlaying())
                    if (auto q = pos->getPpqPosition()) phase = *q;
            }
        bpm = juce::jlimit(30.0, 400.0, bpm);

        const double rates[] = {1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0};
        const double beats = rates[value("rate")];
        const auto& chord = chords[(size_t) value("chord")];
        const int pattern = value("pattern"), octaves = value("octaves");
        const float mix = value("mix") / 100.0f;
        const double gate = value("gate") / 100.0;
        const int size = ring.getNumSamples();
        const int channels = juce::jmin(2, buffer.getNumChannels());

        for (int s = 0; s < buffer.getNumSamples(); ++s)
        {
            for (int c = 0; c < channels; ++c)
                ring.setSample(c, writePos, buffer.getSample(c, s));

            const auto step = (long long) std::floor(phase / beats);
            if (step != lastStep)
            {
                lastStep = step;
                std::vector<int>::size_type n = chord.size();
                const int total = (int) n * octaves;
                const int i = noteIndex(pattern, total);
                count = (count + 1) % 100000;

                const int semi = chord[(size_t) i % n] + 12 * (i / (int) n);
                ratio = std::pow(2.0, semi / 12.0);
                len = juce::jmax(64, (int) (beats * 60.0 / bpm * sr * gate));
                // start far enough back that reading never passes the write head
                const int back = juce::jmin(size - 1, (int) std::ceil(len * juce::jmax(ratio, 1.0)) + 2);
                readPos = (writePos - back + size) % size;
                age = 0;
            }

            float env = 0.0f;
            if (age < len)
            {
                const double fade = juce::jmin(sr * 0.005, len / 2.0);
                env = (float) juce::jmin(1.0, age / fade, (len - age) / fade);
            }

            const int a = (int) readPos, b = (a + 1) % size;
            const float f = (float) (readPos - a);
            for (int c = 0; c < channels; ++c)
            {
                const float wet = env * (ring.getSample(c, a) * (1.0f - f) + ring.getSample(c, b) * f);
                buffer.setSample(c, s, buffer.getSample(c, s) * (1.0f - mix) + wet * mix);
            }

            if (age < len)
            {
                ++age;
                readPos += ratio;
                if (readPos >= size) readPos -= size;
            }
            writePos = (writePos + 1) % size;
            phase += bpm / 60.0 / sr;
        }
    }

    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Audio Arpeggiator"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& data) override
    {
        if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, data);
    }
    void setStateInformation(const void* data, int bytes) override
    {
        if (auto xml = getXmlFromBinary(data, bytes)) state.replaceState(juce::ValueTree::fromXml(*xml));
    }

private:
    int noteIndex(int pattern, int total)
    {
        const int k = count % total;
        const int cycle = juce::jmax(1, total * 2 - 2);
        const int t = count % cycle;
        const int upDown = t < total ? t : cycle - t;
        switch (pattern)
        {
            case 1: return total - 1 - k;
            case 2: return upDown;
            case 3: return total - 1 - upDown;
            case 4: return random.nextInt(total);
            case 5: return k % 2 == 0 ? k / 2 : total - 1 - k / 2;               // outside in
            case 6: { const int r = total - 1 - k;                              // inside out
                      return r % 2 == 0 ? r / 2 : total - 1 - r / 2; }
            case 7: { const int m = count % (total * 2);                        // 1-3, 2-4, ...
                      return (m / 2 + (m % 2) * 2) % total; }
            case 8: return count % 2 == 0 ? 0 : 1 + (count / 2) % (total - 1);  // root between notes
            default: return k;
        }
    }

    APVTS state;
    juce::AudioBuffer<float> ring;
    juce::Random random;
    double sr = 44100.0, phase = 0.0, ratio = 1.0, readPos = 0.0;
    int writePos = 0, count = 0, age = 0, len = 0;
    long long lastStep = -1;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Arp(); }
