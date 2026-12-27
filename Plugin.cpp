// Plugin: carga la voz, genera, reproduce y exporta.
#include <JuceHeader.h>
#include "Engine.h"

struct Proc : juce::AudioProcessor {
    double rate = 44100, voiceRate = 44100, pos = 0;
    std::vector<float> voice, harm[4];
    vh::Analysis info;
    std::atomic<bool> playing { false }, bypass { false };
    std::atomic<float> vol[5] { 1.f, .6f, .6f, .6f, .6f }, pan[5] { 0.f, -.5f, .5f, -.8f, .8f };
    juce::SpinLock lock;

    Proc() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo(), true)
                                             .withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    // Mezcla estereo; only = -1 todas las voces, o una sola pista.
    void mixAt(double p, float& l, float& r, int only) const {
        for (int c = 0; c < 5; ++c) {
            const auto& b = c == 0 ? voice : harm[c - 1];
            if ((only >= 0 && c != only) || (bypass && c > 0) || (size_t) p + 1 >= b.size()) continue;
            const float f = (float) (p - std::floor(p));
            const float v = (b[(size_t) p] * (1 - f) + b[(size_t) p + 1] * f) * vol[c];
            l += v * juce::jmin(1.f, 1.f - pan[c]); r += v * juce::jmin(1.f, 1.f + pan[c]);
        }
    }
    void processBlock(juce::AudioBuffer<float>& a, juce::MidiBuffer&) override {
        const juce::SpinLock::ScopedTryLockType guard(lock);
        if (! playing || ! guard.isLocked()) return;          // si no, deja pasar el audio
        a.clear();
        for (int i = 0; i < a.getNumSamples(); ++i, pos += voiceRate / rate) {
            float l = 0, r = 0; mixAt(pos, l, r, -1);
            a.setSample(0, i, l);
            if (a.getNumChannels() > 1) a.setSample(1, i, r);
        }
        if (pos >= (double) voice.size()) { playing = false; pos = 0; }
    }
    const juce::String getName() const override { return "Vocal Harmony"; }
    void prepareToPlay(double r, int) override { rate = r; }
    void releaseResources() override {}
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
};

struct Editor : juce::AudioProcessorEditor, juce::FileDragAndDropTarget {
    Proc& p;
    juce::LookAndFeel_V4 look;
    juce::TextButton load {"ARRASTRA O CARGA TU VOZ"}, analyze {"ANALYZE VOICE"}, gen {"GENERATE HARMONIES"}, vary {"NEW VARIATION"},
        preview {"PREVIEW"}, stop {"STOP"}, bypass {"BYPASS"}, audio {"EXPORT AUDIO"}, midi {"EXPORT MIDI"};
    juce::ComboBox key, scale, preset, part[4];
    juce::Slider volume[5], pan[5], human;
    juce::Label status;
    std::unique_ptr<juce::FileChooser> chooser;
    unsigned seed = 1;
    static constexpr juce::uint32 colours[5] = {0xffd9d9e2, 0xffff4d9d, 0xffa855f7, 0xff3b9dff, 0xff19d3c5};
    const int steps[7] = {0, 2, -2, 4, 5, 7, 14};

    explicit Editor(Proc& owner) : AudioProcessorEditor(owner), p(owner) {
        for (auto* b : {&load, &analyze, &gen, &vary, &preview, &stop, &bypass, &audio, &midi}) addAndMakeVisible(b);
        for (auto* c : {&key, &scale, &preset}) addAndMakeVisible(c);
        key.addItemList({"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"}, 1);
        scale.addItemList({"Mayor","Menor natural","Menor armonica","Menor melodica"}, 1);
        key.setSelectedId(p.info.key + 1); scale.setSelectedId(p.info.scale + 1);
        preset.addItemList({"Merengue dominicano","Bachata","Salsa","Regueton","Pop latino","Balada"}, 1);
        preset.setTextWhenNothingSelected("Estilo");
        for (int i = 0; i < 4; ++i) {
            part[i].addItemList({"Apagada","3ra arriba","3ra abajo","5ta","6ta","Octava","Doble octava"}, 1);
            part[i].setSelectedId(i == 0 ? 2 : 1); addAndMakeVisible(part[i]);
        }
        for (int c = 0; c < 5; ++c) {
            volume[c].setRange(0, 1.2); volume[c].setValue(p.vol[c].load());
            pan[c].setRange(-1, 1); pan[c].setValue(p.pan[c].load());
            volume[c].onValueChange = [this, c] { p.vol[c] = (float) volume[c].getValue(); };
            pan[c].onValueChange = [this, c] { p.pan[c] = (float) pan[c].getValue(); };
            for (auto* s : {&volume[c], &pan[c]}) { s->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0); addAndMakeVisible(s); }
        }
        human.setRange(0, 1); human.setValue(.3); addAndMakeVisible(human); addAndMakeVisible(status);
        // Estilos: intervalos de las 4 voces y humanizacion.
        preset.onChange = [this] {
            static const int ids[6][4] = {{2,4,1,1},{2,1,1,1},{2,3,6,1},{6,2,1,1},{2,5,1,1},{3,4,1,1}};
            const int s = preset.getSelectedId() - 1;
            for (int i = 0; i < 4; ++i) part[i].setSelectedId(ids[s][i]);
            human.setValue(s == 0 ? .2 : .35);
        };
        load.onClick = [this] {
            chooser = std::make_unique<juce::FileChooser>("Voz grabada", juce::File(), "*.wav;*.aif;*.flac;*.mp3");
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                 [this](const juce::FileChooser& c) { open(c.getResult()); });
        };
        analyze.onClick = [this] { doAnalyze(); };
        gen.onClick = [this] { generate(); };
        vary.onClick = [this] { ++seed; generate(); };
        preview.onClick = [this] { p.pos = 0; p.playing = true; };
        stop.onClick = [this] { p.playing = false; };
        bypass.setClickingTogglesState(true);
        bypass.onClick = [this] { p.bypass = bypass.getToggleState(); };
        audio.onClick = [this] { exportTo(false); };
        midi.onClick = [this] { exportTo(true); };
        using C = juce::Colour;
        look.setColour(juce::TextButton::buttonColourId, C(0xff121212));
        look.setColour(juce::TextButton::buttonOnColourId, C(0xff6b35b8));
        look.setColour(juce::ComboBox::backgroundColourId, C(0xff0a0a0a));
        look.setColour(juce::ComboBox::outlineColourId, C(0xff3a3a3a));
        look.setColour(juce::PopupMenu::backgroundColourId, C(0xff0a0a0a));
        look.setColour(juce::Slider::rotarySliderOutlineColourId, C(0xff2a2a2a));
        look.setColour(juce::Slider::thumbColourId, C(0xfff2f0f6));
        setLookAndFeel(&look);
        for (int c = 0; c < 5; ++c)
            for (auto* k : {&volume[c], &pan[c]}) {
                k->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                k->setColour(juce::Slider::rotarySliderFillColourId, C(colours[c]));
            }
        human.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        human.setColour(juce::Slider::rotarySliderFillColourId, C(0xffb77bff));
        status.setText("1) Carga o arrastra tu voz (una sola voz, sin musica)", juce::dontSendNotification);
        setSize(1200, 640);
    }
    ~Editor() override { setLookAndFeel(nullptr); }
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& f, int, int) override { open(f[0]); }
    void say(const juce::String& s) { status.setText(s, juce::dontSendNotification); }

    void open(const juce::File& f) {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
        if (r == nullptr || r->lengthInSamples > r->sampleRate * 600) return say("No se pudo abrir (maximo 10 minutos)");
        juce::AudioBuffer<float> b((int) r->numChannels, (int) r->lengthInSamples);
        r->read(&b, 0, b.getNumSamples(), 0, true, true);
        const juce::SpinLock::ScopedLockType guard(p.lock);
        p.playing = false; p.voiceRate = r->sampleRate; p.info = {};
        p.voice.assign(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
        for (auto& h : p.harm) h.clear();
        say("Voz cargada: " + f.getFileName()); repaint();
    }
    void doAnalyze() {
        if (p.voice.empty()) return say("Primero carga una voz");
        p.info = vh::analyze(p.voice, p.voiceRate);
        key.setSelectedId(p.info.key + 1); scale.setSelectedId(p.info.scale + 1);
        say(juce::String((int) p.info.notes.size()) + " notas detectadas. Revisa la tonalidad y genera.");
        repaint();
    }
    void generate() {
        if (p.info.notes.empty()) doAnalyze();
        if (p.info.notes.empty()) return;
        for (int i = 0; i < 4; ++i) {
            const int s = steps[part[i].getSelectedId() - 1];
            std::vector<float> out;
            if (s != 0) out = vh::render(p.voice, p.voiceRate, p.info, key.getSelectedId() - 1, scale.getSelectedId() - 1,
                                         s, (float) human.getValue(), seed * 10 + (unsigned) i);
            const juce::SpinLock::ScopedLockType guard(p.lock);
            p.harm[i].swap(out);
        }
        say("Armonias listas. Pulsa PREVIEW."); repaint();
    }
    bool writeWav(const juce::File& f, int only) const {
        juce::AudioBuffer<float> b(2, (int) p.voice.size()); b.clear();
        for (int i = 0; i < b.getNumSamples(); ++i) {
            float l = 0, r = 0; p.mixAt(i, l, r, only); b.setSample(0, i, l); b.setSample(1, i, r);
        }
        if (b.getMagnitude(0, b.getNumSamples()) > .99f) b.applyGain(.99f / b.getMagnitude(0, b.getNumSamples()));
        f.deleteFile();
        auto stream = f.createOutputStream();
        if (stream == nullptr) return false;
        std::unique_ptr<juce::AudioFormatWriter> w(juce::WavAudioFormat().createWriterFor(stream.get(), p.voiceRate, 2, 24, {}, 0));
        if (w == nullptr) return false;
        stream.release();
        return w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
    }
    bool writeMidi(const juce::File& f) const {
        juce::MidiMessageSequence seq;
        const double tick = vh::hop / p.voiceRate * 1920.0;     // 120 BPM, 960 ticks por negra
        for (auto& n : p.info.notes) {
            seq.addEvent(juce::MidiMessage::noteOn(1, n.midi, (juce::uint8) 100), n.start * tick);
            seq.addEvent(juce::MidiMessage::noteOff(1, n.midi), n.end * tick);
        }
        juce::MidiFile mf; mf.setTicksPerQuarterNote(960); mf.addTrack(seq);
        f.deleteFile();
        juce::FileOutputStream out(f);
        return out.openedOk() && mf.writeTo(out);
    }
    void exportTo(bool asMidi) {
        if (p.voice.empty()) return say("Primero carga una voz");
        chooser = std::make_unique<juce::FileChooser>("Elige una carpeta");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [this, asMidi](const juce::FileChooser& c) {
                const auto root = c.getResult();
                if (! root.isDirectory()) return;
                const auto dir = root.getNonexistentChildFile("VocalHarmony", "");
                bool ok = dir.createDirectory().wasOk();
                if (asMidi) ok = ok && writeMidi(dir.getChildFile("voz_detectada.mid"));
                else {
                    ok = ok && writeWav(dir.getChildFile("mezcla.wav"), -1);
                    for (int i = 0; i < 4; ++i)
                        if (! p.harm[i].empty()) ok = ok && writeWav(dir.getChildFile("armonia_" + juce::String(i + 1) + ".wav"), i + 1);
                }
                say(ok ? "Exportado en " + dir.getFullPathName() : juce::String("Error al exportar"));
            });
    }
    void paint(juce::Graphics& g) override {
        const juce::Colour purple(0xffb77bff);
        g.fillAll(juce::Colours::black);
        g.setColour(juce::Colour(0xff0a0a0a));
        g.fillRoundedRectangle(12, 66, 660, 462, 12); g.fillRoundedRectangle(684, 66, 504, 462, 12);
        g.setFont(34.f); g.setColour(juce::Colours::white);
        g.drawText(juce::String(juce::CharPointer_UTF8("ARMON\xc3\x8d" "AS")), 20, 14, 200, 40, juce::Justification::left);
        g.setColour(purple); g.drawText("VST", 225, 14, 90, 40, juce::Justification::left);
        g.setFont(18.f);
        g.drawText(juce::String(juce::CharPointer_UTF8("DL  D\xc3\x8d" "MELO LEAL")), 880, 20, 300, 28, juce::Justification::right);
        g.setFont(15.f);
        for (int c = 0; c < 5; ++c) {                          // pistas con su forma de onda
            const juce::Colour col(colours[c]);
            const int y = 76 + c * 89;
            g.setColour(col.withAlpha(.08f)); g.fillRoundedRectangle(22, (float) y, 640, 82, 8);
            g.setColour(col);
            g.drawText(c == 0 ? juce::String("VOZ PRINCIPAL") : "ARMONIA " + juce::String(c), 32, y, 120, 82, juce::Justification::left);
            const auto& b = c == 0 ? p.voice : p.harm[c - 1];
            for (int x = 0; x < 500 && ! b.empty(); ++x) {
                const size_t from = b.size() * (size_t) x / 500, to = b.size() * (size_t) (x + 1) / 500;
                float m = 0; for (size_t i = from; i < to; ++i) m = juce::jmax(m, std::abs(b[i]));
                const float h = 38 * juce::jmin(1.f, m);
                g.drawVerticalLine(155 + x, y + 41 - h, y + 42 + h);
            }
            if (c > 0) g.drawText("ARMONIA " + juce::String(c), 694 + (c - 1) * 123, 76, 116, 20, juce::Justification::centred);
        }
        g.setColour(juce::Colours::lightgrey);
        g.drawText("VOLUMEN", 694, 140, 484, 18, juce::Justification::centred);
        g.drawText("PANEO", 694, 236, 484, 18, juce::Justification::centred);
        const char* low[] = {"HUMANIZAR", "VOZ: VOLUMEN", "VOZ: PANEO"};
        for (int i = 0; i < 3; ++i) g.drawText(low[i], 694 + i * 164, 390, 156, 18, juce::Justification::centred);
    }
    void resized() override {
        for (int i = 0; i < 4; ++i) {
            const int x = 694 + i * 123;
            part[i].setBounds(x, 100, 116, 30);
            volume[i + 1].setBounds(x, 158, 116, 72);
            pan[i + 1].setBounds(x, 254, 116, 72);
        }
        key.setBounds(694, 344, 100, 30); scale.setBounds(802, 344, 180, 30); preset.setBounds(990, 344, 188, 30);
        human.setBounds(694, 412, 156, 100); volume[0].setBounds(858, 412, 156, 100); pan[0].setBounds(1022, 412, 156, 100);
        juce::Component* row[] = {&analyze, &gen, &vary, &preview, &stop, &bypass};
        for (int i = 0; i < 6; ++i) row[i]->setBounds(12 + i * 197, 540, 190, 40);
        load.setBounds(12, 590, 387, 38); audio.setBounds(406, 590, 190, 38); midi.setBounds(603, 590, 190, 38);
        status.setBounds(805, 590, 383, 38);
    }
};
juce::AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
