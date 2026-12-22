#include <JuceHeader.h>
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

static String noteName(int n) { return n < 0 ? String("rest") : MidiMessage::getMidiNoteName(n, true, true, 4); }
static int noteValue(const String& s) {
    for (int n = 0; n < 128; ++n) if (noteName(n).equalsIgnoreCase(s.trim())) return n;
    return -1;
}
static const StringArray instruments { "Saw", "Square", "Pulse", "Organ", "Sine", "Triangle", "Rubber Bass",
    "Wobble Reso", "Super Saw", "Sub Bass", "Acid Reso", "FM Bass", "Reese Bass", "Loaded Sample" };
struct Sample { std::vector<float> d; double cycles = 64; };

static std::array<Sample, 13> buildSamples() {
    std::array<Sample, 13> out;
    const double tau = MathConstants<double>::twoPi;
    auto saw = [](double x) { double v = 0, t = x * MathConstants<double>::twoPi; for (int h = 1; h <= 30; ++h) v += std::sin(h*t) / h; return v * 0.6; };
    for (int w = 0; w < 13; ++w) {
        auto& d = out[(size_t)w].d; d.resize(32768);
        for (int i = 0; i < 32768; ++i) {
            double c = i / 512.0, x = tau * c, m = i / 32768.0, v = 0;   // c = cycles, m = position in loop
            auto harm = [&](auto amp) { for (int h = 1; h <= 30; ++h) v += amp(h) * std::sin(h*x); };
            auto reso = [&](double peak, double q) { harm([&](int h) { return (h <= peak ? 1.0 : std::exp(peak - h)) / h + q * std::exp(-std::pow(h - peak, 2.0)); }); };
            switch (w) {
                case 0: harm([](int h) { return 1.0/h; }); break;
                case 1: harm([](int h) { return h % 2 ? 1.0/h : 0.0; }); break;
                case 2: harm([](int h) { return std::sin(h*0.785)/h; }); break;
                case 3: harm([](int h) { return h==1||h==2||h==4||h==8 ? 0.5 : 0.0; }); break;
                case 4: v = std::sin(x); break;
                case 5: v = std::asin(std::sin(x)) * 0.64; break;
                case 6: v = std::sin(x + (0.4 + 2.2 * std::pow(0.5 + 0.5*std::cos(tau*m), 3.0)) * std::sin(x)); break;
                case 7: reso(2 + 14 * (0.5 - 0.5*std::cos(tau*2*m)), 0.5); break;
                case 8: for (int k = -3; k <= 3; ++k) v += saw(c * (64 + k) / 64.0 + k*k*0.137) * 0.3; break;
                case 9: v = std::sin(x) + 0.25 * std::sin(2*x); break;
                case 10: reso(9, 0.8); break;
                case 11: v = std::sin(x + 2.5 * std::sin(2*x)); break;
                default: v = 0.6 * (saw(c) + saw(c * 65 / 64.0)); break;
            }
            d[(size_t)i] = (float)v;
        }
        float top = 0; for (auto f : d) top = jmax(top, std::abs(f));
        for (auto& f : d) f *= 0.8f / top;
    }
    return out;
}
static APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    auto F = [&](String id, String n, float lo, float hi, float d, float skew = 1.0f) {
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{id,1}, n, NormalisableRange<float>(lo,hi,0.0f,skew), d)); };
    auto I = [&](String id, String n, int lo, int hi, int d) { l.add(std::make_unique<AudioParameterInt>(ParameterID{id,1}, n, lo, hi, d)); };
    auto B = [&](String id, String n, bool d) { l.add(std::make_unique<AudioParameterBool>(ParameterID{id,1}, n, d)); };
    auto C = [&](String id, String n, StringArray c, int d) { l.add(std::make_unique<AudioParameterChoice>(ParameterID{id,1}, n, c, d)); };
    B("on","Seq on",false); B("mute","Mute synth",false); B("wrap","Keep octave",true); B("ext","MIDI out",true);
    C("rate","Step rate",{"1/16","1/8","1/4","1/2","1","1/16T","1/8T","1/4T","1/2T"},0);
    C("route","Route",{"AFM","Both","AWM"},1);
    I("len","Steps",1,32,16); I("cc","Filter CC",0,119,74);
    F("tempo","Free BPM",40,240,120); F("cvf","CV>Filter",0,4,1); F("drive","Distortion",0,1,0); F("lim","Output",0,1,0.8f);
    F("fm","AFM depth",0,4,0); F("ratio","AFM ratio",0.5f,8,2);
    for (String o : {"a","b"}) {
        String p = o == "a" ? "AFM " : "AWM ";
        C(o+"wave",p+"instrument",instruments, o=="a" ? 0 : 6); I(o+"uni",p+"unison",1,7,1); F(o+"det",p+"detune",0,50,12);
        I(o+"oct",p+"octave",-3,3,0); C(o+"type",p+"filter",{"LP","HP","BP"},0);
        F(o+"cut",p+"cutoff",30,16000,600,0.3f); F(o+"res",p+"reso",0.5f,12,3); F(o+"lvl",p+"level",0,1,0.6f);
        F(o+"A",p+"A",0.001f,2,0.003f,0.3f); F(o+"D",p+"D",0.005f,3,0.3f,0.3f); F(o+"S",p+"S",0,1,0.6f); F(o+"R",p+"R",0.005f,3,0.05f,0.3f);
        F(o+"eA",p+"env A",0.001f,2,0.002f,0.3f); F(o+"eD",p+"env D",0.005f,3,0.2f,0.3f);
        F(o+"aF",p+"ADSR>Filt",-1,1,0); F(o+"aX",p+"ADSR>Dist",0,1,0); F(o+"eF",p+"ENV>Filt",-1,1,0.5f); F(o+"eX",p+"ENV>Dist",0,1,0);
    }
    for (int i = 0; i < 32; ++i) {
        String k(i), s(i+1);
        l.add(std::make_unique<AudioParameterInt>(ParameterID{"n"+k,1}, "Note "+s, -1, 127, 36,
            AudioParameterIntAttributes().withStringFromValueFunction([](int v,int){ return noteName(v); })
                                         .withValueFromStringFunction(noteValue)));
        B("s"+k,"Slide "+s,false); B("a"+k,"Accent "+s,false); F("c"+k,"CV "+s,0,5,0);
    }
    return l;
}

struct Osc {
    double phase[7] { 0, .13, .29, .41, .57, .71, .83 }, mod = 0;
    ADSR amp, env;
    dsp::StateVariableTPTFilter<float> filter;
    float a = 0, e = 0, gain = 1, comp = 1;
};

class Proc : public AudioProcessor {
public:
    APVTS s { *this, nullptr, "state", layout() };
    std::atomic<bool> rec { false }, rest { false };
    std::atomic<int> recPos { 0 }, playing { -1 };

    Proc() : AudioProcessor(BusesProperties().withOutput("Main", AudioChannelSet::stereo(), true)
        .withOutput("CV Pitch-Gate", AudioChannelSet::stereo(), false)
        .withOutput("CV Accent-Filter", AudioChannelSet::stereo(), false)) {
    }
    const std::array<Sample, 13> builtIn = buildSamples();
    std::unique_ptr<Sample> user[2];
    SpinLock lock;
    bool locked = false;
    std::array<std::atomic<float>, 2048> scope {};
    std::atomic<int> scopePos { 0 };

    const Sample* sampleFor(int k) const {
        int w = (int)P(k ? "bwave" : "awave");
        return w < 13 ? &builtIn[(size_t)w] : user[k].get();
    }
    bool load(int k, const File& file) {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r(fm.createReaderFor(file));
        if (r == nullptr || r->lengthInSamples < 2) return false;
        int n = (int)jmin((int64)r->lengthInSamples, (int64)(r->sampleRate * 30));
        AudioBuffer<float> b(1, n); r->read(&b, 0, n, 0, true, false);
        auto next = std::make_unique<Sample>();
        next->d.assign(b.getReadPointer(0), b.getReadPointer(0) + n);
        next->cycles = n / r->sampleRate * 65.406;   // the file is taken to be recorded at C2
        { const SpinLock::ScopedLockType l(lock); user[k].swap(next); }
        s.state.setProperty(k ? "fileb" : "filea", file.getFullPathName(), nullptr);
        return true;
    }
    float P(const String& id) const { return s.getRawParameterValue(id)->load(); }
    void set(const String& id, float v) { auto* p = s.getParameter(id); p->setValueNotifyingHost(p->convertTo0to1(v)); }

    void prepareToPlay(double rate, int block) override {
        sr = rate;
        for (auto& o : osc) { o.amp.setSampleRate(sr); o.env.setSampleRate(sr); o.filter.prepare({sr,(uint32)block,1}); o.filter.reset(); }
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        if (b.getMainOutputChannelSet() != AudioChannelSet::stereo()) return false;
        for (int i = 1; i < b.outputBuses.size(); ++i)
            if (!b.outputBuses[i].isDisabled() && b.outputBuses[i] != AudioChannelSet::stereo()) return false;
        return true;
    }

    void processBlock(AudioBuffer<float>& buf, MidiBuffer& midi) override {
        ScopedNoDenormals nd;
        const SpinLock::ScopedTryLockType tl(lock); locked = tl.isLocked();
        MidiBuffer out; buf.clear();
        const int N = buf.getNumSamples();
        double bpm = P("tempo"), ppq = 0; bool host = false;
        if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) {
            if (auto b = p->getBpm()) bpm = *b;
            if (p->getIsPlaying()) if (auto q = p->getPpqPosition()) { ppq = *q; host = true; }
        }
        const double beats[] = {0.25,0.5,1,2,4,1.0/6,1.0/3,2.0/3,4.0/3};
        const double len = beats[(int)P("rate")], inc = bpm / 60.0 / sr;
        const bool ext = P("ext") > 0.5f;
        for (int k = 0; k < 2; ++k) {
            auto& o = osc[k]; String x = k ? "b" : "a";
            o.amp.setParameters({P(x+"A"), P(x+"D"), P(x+"S"), P(x+"R")});
            o.env.setParameters({P(x+"eA"), P(x+"eD"), 0.0f, P(x+"eD")});
            int t = (int)P(x+"type");
            o.filter.setType(t == 0 ? dsp::StateVariableTPTFilterType::lowpass : t == 1 ? dsp::StateVariableTPTFilterType::highpass
                                                                             : dsp::StateVariableTPTFilterType::bandpass);
            o.filter.setResonance(P(x+"res"));
        }
        auto send = [&](MidiMessage m, int i) { if (ext) out.addEvent(m, jmin(i, N-1)); };
        auto off = [&](int i) {
            gate = false;
            for (auto& o : osc) { o.amp.noteOff(); o.env.noteOff(); }
            if (sent >= 0) out.addEvent(MidiMessage::noteOff(1, sent), i);
            sent = -1;
        };
        auto on = [&](int note, bool slide, bool acc, int i) {
            target = MidiMessage::getMidiNoteInHertz(note);
            glide = slide ? 1.0 - std::exp(-1.0 / (0.025 * sr)) : 1.0;
            accent = acc; gate = true;
            if (!slide) for (int k = 0; k < 2; ++k) {
                if ((int)P(k ? "bwave" : "awave") == 13) for (auto& ph : osc[k].phase) ph = 0;
                osc[k].amp.noteOn(); osc[k].env.noteOn(); }
            if (sent != note) {
                int old = sent;
                if (!slide && old >= 0) out.addEvent(MidiMessage::noteOff(1, old), i);
                send(MidiMessage::noteOn(1, note, (uint8)(acc ? 127 : 80)), i);
                if (slide && old >= 0) out.addEvent(MidiMessage::noteOff(1, old), jmin(i+1, N-1));
                sent = ext ? note : -1;
            }
        };
        auto it = midi.begin();
        for (int i = 0; i < N; ++i) {
            while (it != midi.end() && (*it).samplePosition <= i) {
                auto m = (*it).getMessage(); ++it;
                if (!m.isNoteOnOrOff()) continue;
                int n = m.getNoteNumber(); held[n] = m.isNoteOn();
                if (rec && m.isNoteOn()) { record(n); on(n, false, false, i); }
                else if (!rec && P("on") < 0.5f) { if (m.isNoteOn()) on(n, false, m.getVelocity() > 100, i); else if (n == live) off(i); }
                if (m.isNoteOn()) live = n; else if (rec && n == live) off(i);
                if (!rec) for (int j = 0; j < 128; ++j) if (held[j]) { key = j % 12; break; }
            }
            if (rec && rest.exchange(false)) record(-1);
            const bool run = !rec && P("on") > 0.5f;
            if (!run) { if (wasRunning) off(i); wasRunning = false; last = -1000000; free = 0; playing = -1; }
            else {
                wasRunning = true;
                double pos = host ? ppq + i*inc : free;
                free += inc;
                auto idx = (int64)std::floor(pos / len);
                if (idx != last) {
                    last = idx;
                    int count = (int)P("len"), k = (int)(((idx % count) + count) % count);
                    String id(k); playing = k;
                    int n = (int)P("n"+id); cv = P("c"+id);
                    send(MidiMessage::controllerEvent(1, (int)P("cc"), roundToInt(cv / 5 * 127)), i);
                    if (n < 0) off(i);
                    else {
                        n = P("wrap") > 0.5f ? n - n % 12 + (n % 12 + key) % 12 : n + key;
                        bool slide = slidePending && gate;
                        send(MidiMessage::controllerEvent(1, 65, slide ? 127 : 0), i);
                        on(jlimit(0, 127, n), slide, P("a"+id) > 0.5f, i);
                    }
                    slidePending = P("s"+id) > 0.5f;
                }
                if (gate && !slidePending && pos / len - (double)idx > 0.55) off(i);
            }
            freq += (target - freq) * glide;
            render(buf, i);
        }
        midi.swapWith(out);
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "StepSeq 303"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 3; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& d) override { if (auto x = s.copyState().createXml()) copyXmlToBinary(*x, d); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) { s.replaceState(ValueTree::fromXml(*x));
        for (int k = 0; k < 2; ++k) { File f(s.state.getProperty(k ? "fileb" : "filea").toString()); if (f.existsAsFile()) load(k, f); } } }

private:
    void record(int n) {
        int p = recPos;
        set("n"+String(p), (float)n);
        if (++p >= (int)P("len")) { rec = false; key = 0; set("on", 1); }
        recPos = p;
    }
    void render(AudioBuffer<float>& buf, int i) {
        const int route = (int)P("route");
        float mix = 0;
        for (int k = 0; k < 2; ++k) {
            auto& o = osc[k]; String x = k ? "b" : "a";
            o.a = o.amp.getNextSample(); o.e = o.env.getNextSample();
            double inc = freq * std::pow(2.0, (int)P(x+"oct")) / sr, fm = 0;
            if (k == 0) { o.mod += inc * P("ratio"); o.mod -= std::floor(o.mod); fm = P("fm") * std::sin(MathConstants<double>::twoPi * o.mod) / 6.28; }
            float v = 0;
            const int w = (int)P(x+"wave");
            const Sample* smp = w < 13 ? &builtIn[(size_t)w] : locked ? user[k].get() : nullptr;
            if (smp != nullptr) {
                const int voices = (int)P(x+"uni"), size = (int)smp->d.size();
                for (int u = 0; u < voices; ++u) {
                    double cents = voices > 1 ? (2.0 * u / (voices - 1) - 1) * P(x+"det") : 0.0;
                    o.phase[u] = std::fmod(o.phase[u] + inc * std::pow(2.0, cents / 1200), smp->cycles);
                    double ph = o.phase[u] + fm; ph -= std::floor(ph / smp->cycles) * smp->cycles;
                    double at = ph / smp->cycles * size; int a = (int)at % size;
                    v += smp->d[(size_t)a] + (float)(at - std::floor(at)) * (smp->d[(size_t)((a+1) % size)] - smp->d[(size_t)a]);
                }
                v /= std::sqrt((float)voices);
            }
            if ((i & 15) == 0) {
                double mod = 5 * (o.a * P(x+"aF") + o.e * P(x+"eF")) + cv / 5 * P("cvf") + (accent ? 1.5 * o.e : 0);
                o.filter.setCutoffFrequency((float)jlimit(20.0, sr * 0.45, P(x+"cut") * std::pow(2.0, mod)));
                float d = jlimit(0.0f, 1.0f, P("drive") + o.a * P(x+"aX") + o.e * P(x+"eX"));
                o.gain = 0.2f + d * d * 30;
                float dry = 0, wet = 0; // match RMS so distortion keeps the same loudness
                for (int j = 0; j < 8; ++j) { float t = 0.5f * std::sin((j + 0.5f) * 0.196f), w = std::tanh(o.gain * t); dry += t*t; wet += w*w; }
                o.comp = std::sqrt(dry / wet);
            }
            v = std::tanh(o.gain * o.filter.processSample(0, v)) * o.comp;
            bool routed = route == 1 || route == k * 2;
            if (routed) mix += v * o.a * P(x+"lvl") * (accent ? 1.4f : 1.0f);
        }
        peak = jmax(std::abs(mix), peak * (float)std::exp(-1.0 / (0.1 * sr)));
        if (peak > 0.9f) mix *= 0.9f / peak;
        if (P("mute") < 0.5f) for (int c = 0; c < 2; ++c) buf.setSample(c, i, mix * P("lim"));
        const int sp = scopePos; scope[(size_t)sp] = P("mute") < 0.5f ? mix * P("lim") : 0.0f; scopePos = (sp + 1) & 2047;
        const float volts[] = { (float)std::log2(freq / 65.406) / 10, gate ? 0.5f : 0, gate && accent ? 0.5f : 0, cv / 10 };
        for (int b = 1; b < 3; ++b)
            if (getBus(false, b)->isEnabled()) {
                auto a = getBusBuffer(buf, false, b);
                for (int c = 0; c < 2; ++c) a.setSample(c, i, volts[(b-1)*2 + c]);
            }
    }
    Osc osc[2];
    float cv = 0, peak = 0;
    double sr = 44100, freq = 65.4, target = 65.4, glide = 1, free = 0;
    bool held[128] {}, gate = false, accent = false, slidePending = false, wasRunning = false;
    int key = 0, sent = -1, live = -1;
    int64 last = -1000000;
};

struct View : Component {
    std::function<void(Graphics&, Rectangle<float>)> draw;
    void paint(Graphics& g) override { if (draw) draw(g, getLocalBounds().toFloat()); }
};
struct Knobs : LookAndFeel_V4 {
    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider&) override {
        auto c = Rectangle<int>(x, y, w, h).toFloat().getCentre(); float r = jmin(w, h) * 0.5f - 4, a = a0 + pos * (a1 - a0);
        Path arc; arc.addCentredArc(c.x, c.y, r + 2, r + 2, 0, a0, a, true);
        g.setColour(Colour(0xffff9a2e)); g.strokePath(arc, PathStrokeType(2.5f));
        g.setGradientFill(ColourGradient(Colour(0xffe4e7e9), c.x, c.y - r, Colour(0xff4a5055), c.x, c.y + r, false));
        g.fillEllipse(c.x - r, c.y - r, 2*r, 2*r);
        g.setColour(Colours::black); g.drawLine({ c, c.getPointOnCircumference(r - 1, a) }, 2.5f);
    }
};
static void screen(Graphics& g, Rectangle<float> r, const String& title) {
    g.setColour(Colour(0xff07140f)); g.fillRoundedRectangle(r, 4);
    g.setColour(Colour(0xff8fb3a3)); g.setFont(FontOptions(11.0f)); g.drawText(title, r.reduced(5, 2), Justification::topLeft);
}

class Editor : public AudioProcessorEditor, Timer {
    Proc& p;
    Knobs lf;
    View canvas, wave[2], ampView[2], envView[2], vu, spectrum;
    OwnedArray<Component> items; OwnedArray<Label> labels;
    OwnedArray<APVTS::SliderAttachment> sa; OwnedArray<APVTS::ButtonAttachment> ba; OwnedArray<APVTS::ComboBoxAttachment> ca;
    TextButton rec { "STEP REC" }, rest { "REST" }, loadA { "Load sample..." }, loadB { "Load sample..." };
    std::unique_ptr<FileChooser> chooser;
    dsp::FFT fft { 11 };
    float level = 0;
    void place(Component& c, Rectangle<int> r) { canvas.addAndMakeVisible(c); c.setBounds(r); }
    void add(const String& id, Rectangle<int> r, const String& title = {}) {
        auto* param = p.s.getParameter(id);
        if (title.isNotEmpty()) {
            auto* l = labels.add(new Label({}, title)); place(*l, r.removeFromTop(16));
            l->setJustificationType(Justification::centred); l->setFont(FontOptions(12.0f));
        }
        Component* c;
        if (auto* ch = dynamic_cast<AudioParameterChoice*>(param); ch && id != "route") {
            auto* box = new ComboBox(); box->addItemList(ch->choices, 1); c = box;
            ca.add(new APVTS::ComboBoxAttachment(p.s, id, *box)); r = r.withSizeKeepingCentre(r.getWidth(), 24);
        } else if (dynamic_cast<AudioParameterBool*>(param)) {
            auto* b = new TextButton(id[0] == 's' ? "SLD" : id[0] == 'a' && id.length() < 4 ? "ACC" : param->getName(20));
            b->setClickingTogglesState(true); b->setColour(TextButton::buttonOnColourId, Colour(0xffd4512c)); c = b;
            ba.add(new APVTS::ButtonAttachment(p.s, id, *b));
        } else {
            const bool bar = id[0] == 'n' || (id[0] == 'c' && id != "cc" && id != "cvf");
            auto* sl = new Slider(bar ? Slider::LinearBar : Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow);
            sl->setTextBoxStyle(Slider::TextBoxBelow, false, 56, 15); c = sl;
            sa.add(new APVTS::SliderAttachment(p.s, id, *sl));
            sl->setNumDecimalPlacesToDisplay(2);
        }
        items.add(c); place(*c, r.reduced(1));
    }
    void knob(const String& id, Rectangle<int> r) { add(id, r, p.s.getParameter(id)->getName(20).replace("AFM ", "").replace("AWM ", "")); }
    void envelope(View& v, const String& x, bool amp) {
        v.draw = [this, x, amp](Graphics& g, Rectangle<float> r) {
            screen(g, r, amp ? "Amp ADSR" : "Mod ENV");
            auto a = r.reduced(6); a.removeFromTop(12);
            float A = p.P(x + (amp ? "A" : "eA")), D = p.P(x + (amp ? "D" : "eD")), S = amp ? p.P(x+"S") : 0.0f, R = amp ? p.P(x+"R") : 0.0f;
            auto t = [&](float sec) { return std::sqrt(sec) * a.getWidth() / 6.0f; };  // square-root time axis
            Path path; float px = a.getX(), y = a.getBottom() - S * a.getHeight();
            path.startNewSubPath(px, a.getBottom()); path.lineTo(px += t(A), a.getY()); path.lineTo(px += t(D), y);
            if (amp) { path.lineTo(px += a.getWidth() * 0.15f, y); path.lineTo(px + t(R), a.getBottom()); }
            g.setColour(Colour(0xff55f0a0)); g.strokePath(path, PathStrokeType(2));
        };
    }
    void choose(int k) {
        chooser = std::make_unique<FileChooser>("Load a sample (recorded at C2)", File(), "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, k](const FileChooser& fc) {
            if (p.load(k, fc.getResult())) p.set(k ? "bwave" : "awave", 13); });
    }
public:
    Editor(Proc& pr) : AudioProcessorEditor(pr), p(pr) {
        canvas.setLookAndFeel(&lf); addAndMakeVisible(canvas); canvas.setBounds(0, 0, 1100, 880);
        place(rec, {14, 22, 90, 34}); place(rest, {108, 22, 60, 34});
        rec.onClick = [this] { if (p.rec) p.rec = false; else { p.set("on", 0); p.recPos = 0; p.rest = false; p.rec = true; } };
        rest.onClick = [this] { if (p.rec) p.rest = true; };
        int x = 180;
        for (String id : {"on","mute","wrap","ext"}) { add(id, {x, 22, 86, 34}); x += 90; }
        for (String id : {"route","rate","len","tempo","cc","cvf"}) { add(id, {x, 4, 90, 78}, p.s.getParameter(id)->getName(20)); x += 92; }
        for (int i = 0; i < 32; ++i) {
            int cx = 14 + (i % 16) * 67, y = 88 + (i / 16) * 122; String k(i);
            add("n"+k, {cx, y, 65, 40}, String(i+1));
            add("s"+k, {cx, y+42, 65, 24}); add("a"+k, {cx, y+68, 65, 24}); add("c"+k, {cx, y+94, 65, 20});
        }
        for (int k = 0; k < 2; ++k) {
            const String o = k ? "b" : "a"; const int y = 362 + k * 184;
            add(o+"wave", {34, y, 204, 26});
            place(k ? loadB : loadA, {34, y + 30, 204, 24});
            place(wave[k], {34, y + 58, 204, 104});
            StringArray top { "oct","type","cut","res","lvl","uni","det" }, low { "A","D","S","R","eA","eD","aF","aX","eF","eX" };
            for (int i = 0; i < top.size(); ++i) knob(o + top[i], {248 + i * 60, y, 60, 80});
            for (int i = 0; i < low.size(); ++i) knob(o + low[i], {248 + i * 60, y + 84, 60, 80});
            if (k == 0) { knob("fm", {668, y, 60, 80}); knob("ratio", {728, y, 60, 80}); }
            place(ampView[k], {856, y, 214, 79}); envelope(ampView[k], o, true);
            place(envView[k], {856, y + 83, 214, 79}); envelope(envView[k], o, false);
            wave[k].draw = [this, k](Graphics& g, Rectangle<float> r) {
                const int w = (int)p.P(k ? "bwave" : "awave");
                const bool whole = w == 13 || (w >= 6 && w <= 8) || w == 12;
                screen(g, r, instruments[w] + (whole ? " (whole loop)" : " (4 cycles)"));
                const SpinLock::ScopedTryLockType tl(p.lock);
                const Sample* s = tl.isLocked() ? p.sampleFor(k) : nullptr;
                if (s == nullptr) return;
                const int n = whole ? (int)s->d.size() : 2048, width = (int)r.getWidth() - 8;
                g.setColour(Colour(0xff55f0a0));
                for (int px = 0; px < width; ++px) {
                    int from = (int)((int64)px * n / width), to = jmax(from + 2, (int)((int64)(px+1) * n / width));
                    auto range = FloatVectorOperations::findMinAndMax(s->d.data() + from, jmin(to, (int)s->d.size()) - from);
                    g.drawVerticalLine(px + 4, r.getCentreY() + 6 - range.getEnd() * 38, r.getCentreY() + 7 - range.getStart() * 38);
                }
            };
        }
        loadA.onClick = [this] { choose(0); }; loadB.onClick = [this] { choose(1); };
        knob("drive", {40, 756, 90, 100}); knob("lim", {134, 756, 90, 100});
        place(vu, {240, 752, 240, 112}); place(spectrum, {494, 752, 576, 112});
        vu.draw = [this](Graphics& g, Rectangle<float> r) {
            g.setColour(Colour(0xfff2e6c4)); g.fillRoundedRectangle(r, 6);
            Point<float> c(r.getCentreX(), r.getBottom() - 12);
            auto angle = [](float db) { return jmap(jlimit(-20.0f, 3.0f, db), -20.0f, 3.0f, -0.85f, 0.85f); };
            g.setFont(FontOptions(11.0f));
            for (int db : { -20, -10, -7, -5, -3, 0, 3 }) {
                auto at = c.getPointOnCircumference(82, angle((float)db));
                g.setColour(db > 0 ? Colours::red : Colours::black); g.drawText(String(db), Rectangle<float>(24, 12).withCentre(at), Justification::centred);
            }
            g.setColour(Colours::black); g.drawText("VU", r.reduced(6), Justification::bottomLeft);
            g.drawLine({ c, c.getPointOnCircumference(72, angle(level)) }, 2);
        };
        spectrum.draw = [this](Graphics& g, Rectangle<float> r) {
            screen(g, r, "Output spectrum, 30 Hz to 20 kHz");
            float d[4096] {}; const int start = p.scopePos;
            for (int i = 0; i < 2048; ++i) d[i] = p.scope[(size_t)((start + i) & 2047)] * (0.5f - 0.5f * std::cos(i * MathConstants<float>::twoPi / 2047));
            fft.performFrequencyOnlyForwardTransform(d);
            const double sr = jmax(8000.0, p.getSampleRate());
            g.setColour(Colour(0xff55f0a0));
            for (int px = 0; px < (int)r.getWidth() - 8; px += 3) {
                double f = 30 * std::pow(20000.0 / 30, px / (r.getWidth() - 8.0));
                float db = Decibels::gainToDecibels(d[jmin(1023, (int)(f * 2048 / sr))] / 512.0f, -84.0f);
                float h = jmax(0.0f, (db + 84) / 84) * (r.getHeight() - 20);
                g.fillRect(px + 4.0f, r.getBottom() - 4 - h, 2.0f, h);
            }
        };
        canvas.draw = [this](Graphics& g, Rectangle<float>) {
            g.fillAll(Colour(0xff1b1d20));
            auto unit = [&](int y, int h, const String& name, Colour face) {
                Rectangle<float> r(4, (float)y, 1092, (float)h);
                g.setGradientFill(ColourGradient(face.brighter(0.25f), 0, r.getY(), face.darker(0.4f), 0, r.getBottom(), false));
                g.fillRoundedRectangle(r, 5);
                for (float x : { 6.0f, 1076.0f }) {
                    g.setColour(Colour(0xff8d9399)); g.fillRect(x, r.getY() + 2, 18.0f, r.getHeight() - 4);
                    for (float sy : { r.getY() + 8, r.getBottom() - 18 }) {
                        g.setColour(Colour(0xff33373b)); g.fillEllipse(x + 4, sy, 10, 10);
                        g.setColour(Colours::white); g.drawLine(x + 6, sy + 5, x + 12, sy + 5);
                    }
                }
                g.setColour(Colours::white); g.setFont(FontOptions(14.0f, Font::bold));
                g.drawText(name, 34, y + 3, 500, 16, Justification::centredLeft);
            };
            unit(342, 184, "Synth rack: AFM oscillator", Colour(0xff31465a));
            unit(528, 184, "Synth rack: AWM oscillator", Colour(0xff4a3b52));
            unit(730, 146, "Effects rack: distortion and limiter", Colour(0xff5a3a2a));
            int k = p.rec ? p.recPos.load() : p.playing.load();
            if (k >= 0) { g.setColour(Colour(0xffe8b33c)); g.fillRect(14 + (k % 16) * 67, 86 + (k / 16) * 122, 65, 18); }
        };
        setResizable(true, true); setResizeLimits(770, 616, 1650, 1320);
        getConstrainer()->setFixedAspectRatio(1.25);
        setSize(990, 792); startTimerHz(30);
    }
    ~Editor() override { canvas.setLookAndFeel(nullptr); }
    void resized() override { canvas.setTransform(AffineTransform::scale(getWidth() / 1100.0f)); }
    void timerCallback() override {
        rec.setButtonText(p.rec ? "REC " + String(p.recPos + 1) : String("STEP REC"));
        rec.setColour(TextButton::buttonColourId, p.rec ? Colours::red : Colours::darkred);
        float sum = 0; for (auto& v : p.scope) sum += v.load() * v.load();
        float db = Decibels::gainToDecibels(std::sqrt(sum / 2048), -60.0f) + 18;   // 0 VU = -18 dBFS
        level += 0.25f * (db - level);
        canvas.repaint();
    }
};
AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
