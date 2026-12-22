#include <JuceHeader.h>
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

static String noteName(int n) { return n < 0 ? String("rest") : MidiMessage::getMidiNoteName(n, true, true, 4); }
static int noteValue(const String& s) {
    for (int n = 0; n < 128; ++n) if (noteName(n).equalsIgnoreCase(s.trim())) return n;
    return -1;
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
        C(o+"wave",p+"wave",{"Saw","Square","Pulse","Organ"}, o=="a" ? 0 : 1);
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
    double phase = 0, mod = 0;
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
        for (int w = 0; w < 4; ++w)
            for (int i = 0; i < 2048; ++i) {
                float v = 0, x = MathConstants<float>::twoPi * i / 2048.0f;
                for (int h = 1; h <= 40; ++h) {
                    float amp = w == 0 ? 1.0f/h : w == 1 ? (h % 2 ? 1.0f/h : 0) : w == 2 ? std::sin(h*0.785f)/h
                              : (h==1||h==2||h==4||h==8 ? 0.5f : 0);
                    v += amp * std::sin(h*x);
                }
                table[w][i] = v * 0.55f;
            }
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
            if (!slide) for (auto& o : osc) { o.amp.noteOn(); o.env.noteOn(); }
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
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) s.replaceState(ValueTree::fromXml(*x)); }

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
            o.phase += inc; o.phase -= std::floor(o.phase);
            double ph = o.phase + fm; ph -= std::floor(ph);
            float v = table[(int)P(x+"wave")][(int)(ph * 2048) & 2047];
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
        const float volts[] = { (float)std::log2(freq / 65.406) / 10, gate ? 0.5f : 0, gate && accent ? 0.5f : 0, cv / 10 };
        for (int b = 1; b < 3; ++b)
            if (getBus(false, b)->isEnabled()) {
                auto a = getBusBuffer(buf, false, b);
                for (int c = 0; c < 2; ++c) a.setSample(c, i, volts[(b-1)*2 + c]);
            }
    }
    Osc osc[2];
    float table[4][2048], cv = 0, peak = 0;
    double sr = 44100, freq = 65.4, target = 65.4, glide = 1, free = 0;
    bool held[128] {}, gate = false, accent = false, slidePending = false, wasRunning = false;
    int key = 0, sent = -1, live = -1;
    int64 last = -1000000;
};

class Editor : public AudioProcessorEditor, Timer {
    Proc& p;
    OwnedArray<Component> items; OwnedArray<Label> labels;
    OwnedArray<APVTS::SliderAttachment> sa; OwnedArray<APVTS::ButtonAttachment> ba; OwnedArray<APVTS::ComboBoxAttachment> ca;
    TextButton rec { "STEP REC" }, rest { "REST" };
    void add(const String& id, Rectangle<int> r, const String& title = {}) {
        auto* param = p.s.getParameter(id);
        if (title.isNotEmpty()) {
            auto* l = labels.add(new Label({}, title)); addAndMakeVisible(l);
            l->setBounds(r.removeFromTop(16)); l->setJustificationType(Justification::centred); l->setFont(FontOptions(12.0f));
        }
        Component* c;
        if (auto* ch = dynamic_cast<AudioParameterChoice*>(param); ch && id != "route") {
            auto* box = new ComboBox(); box->addItemList(ch->choices, 1); c = box;
            ca.add(new APVTS::ComboBoxAttachment(p.s, id, *box)); r = r.withSizeKeepingCentre(r.getWidth() - 4, 24);
        } else if (dynamic_cast<AudioParameterBool*>(param)) {
            auto* b = new TextButton(id[0] == 's' ? "SLD" : id[0] == 'a' && id.length() < 4 ? "ACC" : param->getName(20));
            b->setClickingTogglesState(true); b->setColour(TextButton::buttonOnColourId, Colour(0xffd4512c)); c = b;
            ba.add(new APVTS::ButtonAttachment(p.s, id, *b));
        } else {
            auto* sl = new Slider(id[0] == 'n' ? Slider::LinearBar : id[0] == 'c' && id != "cc" && id != "cvf" ? Slider::LinearBar
                                  : Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow);
            sl->setTextBoxStyle(Slider::TextBoxBelow, false, 56, 15); c = sl;
            sa.add(new APVTS::SliderAttachment(p.s, id, *sl));
            sl->setNumDecimalPlacesToDisplay(2);
        }
        items.add(c); addAndMakeVisible(c); c->setBounds(r.reduced(1));
    }
public:
    Editor(Proc& pr) : AudioProcessorEditor(pr), p(pr) {
        addAndMakeVisible(rec); addAndMakeVisible(rest);
        rec.setBounds(8, 20, 90, 34); rest.setBounds(102, 20, 60, 34);
        rec.onClick = [this] { if (p.rec) p.rec = false; else { p.set("on", 0); p.recPos = 0; p.rest = false; p.rec = true; } };
        rest.onClick = [this] { if (p.rec) p.rest = true; };
        int x = 170;
        for (String id : {"on","mute","wrap","ext"}) { add(id, {x, 20, 80, 34}); x += 82; }
        for (String id : {"route","rate","len","tempo","cc","cvf"}) { add(id, {x, 4, 82, 76}, p.s.getParameter(id)->getName(20)); x += 83; }
        for (int i = 0; i < 32; ++i) {
            int cx = 8 + (i % 16) * 62, y = 88 + (i / 16) * 122; String k(i);
            add("n"+k, {cx, y, 60, 40}, String(i+1));
            add("s"+k, {cx, y+42, 60, 24}); add("a"+k, {cx, y+68, 60, 24}); add("c"+k, {cx, y+94, 60, 20});
        }
        const StringArray rows[] = {
            {"awave","aoct","atype","acut","ares","alvl","aA","aD","aS","aR","aeA","aeD","aaF","aaX","aeF","aeX"},
            {"bwave","boct","btype","bcut","bres","blvl","bA","bD","bS","bR","beA","beD","baF","baX","beF","beX"},
            {"fm","ratio","drive","lim"} };
        for (int r = 0; r < 3; ++r)
            for (int i = 0; i < rows[r].size(); ++i)
                add(rows[r][i], {8 + i * 62, 340 + r * 100, 62, 94}, p.s.getParameter(rows[r][i])->getName(20).replace("AFM ", "A ").replace("AWM ", "W "));
        setSize(1008, 640); startTimerHz(30);
    }
    void timerCallback() override {
        rec.setButtonText(p.rec ? "REC " + String(p.recPos + 1) : String("STEP REC"));
        rec.setColour(TextButton::buttonColourId, p.rec ? Colours::red : Colours::darkred);
        repaint(0, 84, getWidth(), 250);
    }
    void paint(Graphics& g) override {
        g.fillAll(Colour(0xff26333a));
        int k = p.rec ? p.recPos.load() : p.playing.load();
        if (k >= 0) { g.setColour(Colour(0xffe8b33c)); g.fillRect(8 + (k % 16) * 62, 86 + (k / 16) * 122, 60, 18); }
    }
};
AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
