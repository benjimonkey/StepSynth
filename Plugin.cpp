#include <JuceHeader.h>
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

static String noteName(int n) { return n < 0 ? String("rest") : MidiMessage::getMidiNoteName(n, true, true, 4); }
static int noteValue(const String& s) {
    for (int n = 0; n < 128; ++n) if (noteName(n).equalsIgnoreCase(s.trim())) return n;
    return -1;
}
static const StringArray instruments { "Basic Shapes", "Pulse Width", "Organ Drawbars", "Rubber Bass", "Wobble Reso",
    "Super Saw", "Reese Bass", "Sub Bass", "Acid Reso", "FM Bass", "Formant Vowels", "Sync Sweep", "Growl", "Digital Steps", "Loaded Sample" };
struct Sample { std::vector<float> d; double cycles = 1; int frames = 32, len = 2048; float hz = 0; };

static float detectHz(const float* d, int n, double rate) {
    float peak = 0; for (int i = 0; i < n; ++i) peak = jmax(peak, std::abs(d[i]));
    const int maxLag = jmin((int)(rate / 30), n / 2), minLag = jmax(2, (int)(rate / 2000)), W = jmin(8192, n - maxLag);
    if (peak <= 0 || maxLag <= minLag + 2) return 0;
    int start = 0; while (start < n - 1 && std::abs(d[start]) < 0.1f * peak) ++start;
    start = jmin(start + (int)(rate * 0.02), n - W - maxLag);
    std::vector<double> c((size_t)maxLag + 1, 1.0); double sum = 0;
    for (int lag = 1; lag <= maxLag; ++lag) {
        double diff = 0;
        for (int i = 0; i < W; ++i) { const double e = d[start+i] - d[start+i+lag]; diff += e*e; }
        sum += diff; c[(size_t)lag] = sum > 0 ? diff * lag / sum : 1.0;
    }
    for (int lag = minLag; lag < maxLag; ++lag)
        if (c[(size_t)lag] < 0.15) {
            while (lag + 1 < maxLag && c[(size_t)lag+1] < c[(size_t)lag]) ++lag;
            const double a = c[(size_t)lag-1], b = c[(size_t)lag], e = c[(size_t)lag+1], den = a - 2*b + e;
            return (float)(rate / (lag + (den != 0 ? 0.5 * (a - e) / den : 0.0)));
        }
    return 0;
}

static std::array<Sample, 14> buildSamples() {
    std::array<Sample, 14> out;
    const double tau = MathConstants<double>::twoPi;
    std::vector<double> sine(2048), saw(2048);
    for (int i = 0; i < 2048; ++i) sine[i] = std::sin(tau * i / 2048);
    for (int i = 0; i < 2048; ++i) for (int h = 1; h <= 30; ++h) saw[i] += 0.6 * sine[(h*i) & 2047] / h;
    for (int w = 0; w < 14; ++w) {
        auto& t = out[(size_t)w];
        if (w == 5 || w == 6) { t.cycles = 64; t.len = 16384; }
        t.d.resize((size_t)(t.frames * t.len));
        for (int f = 0; f < t.frames; ++f) {
            const double m = f / 31.0;
            double amp[41] {};
            for (int h = 1; h <= 40; ++h) {
                const double saws = 1.0 / h, odd = h % 2 ? 1.0 / h : 0, tri = h % 2 ? (h % 4 == 1 ? 1.0 : -1.0) / (h*h) : 0;
                auto reso = [&](double peak, double q) { return (h <= peak ? 1.0 : std::exp(peak - h)) / h + q * std::exp(-std::pow(h - peak, 2.0)); };
                if (w == 0) { const double sh[4] { h == 1 ? 1.0 : 0.0, tri, saws, odd }; int a = jmin(2, (int)(m*3)); amp[h] = sh[a] + (m*3 - a) * (sh[a+1] - sh[a]); }
                if (w == 1) amp[h] = std::sin(h * tau * 0.5 * (0.5 - 0.45*m)) / h;
                if (w == 2) amp[h] = (h==1||h==2||h==3||h==4||h==6||h==8||h==10||h==12) ? 0.25 + 0.25 * std::cos(tau*m + h) : 0;
                if (w == 4) amp[h] = reso(2 + 16*m, 0.5);
                if (w == 8) amp[h] = reso(3 + 24*m, 1.2);
                if (w == 10) {
                    const double f1[5] {8,5,3,4,3}, f2[5] {13,22,27,9,7}; int a = jmin(3, (int)(m*4)); double r = m*4 - a;
                    double p1 = f1[a] + r*(f1[a+1]-f1[a]), p2 = f2[a] + r*(f2[a+1]-f2[a]);
                    amp[h] = std::exp(-std::pow(h-p1, 2.0)/3) + 0.7*std::exp(-std::pow(h-p2, 2.0)/6) + 0.15/h;
                }
            }
            float* d = t.d.data() + f * t.len; float top = 0;
            for (int i = 0; i < t.len; ++i) {
                const double c = i * t.cycles / t.len, x = tau * c; double v = 0;
                auto look = [&](double cy) { return saw[(size_t)((int)(cy * 2048) & 2047)]; };
                switch (w) {
                    case 3: v = std::sin(x + (0.4 + 2.6*m) * std::sin(x)); break;
                    case 5: for (int k = -3; k <= 3; ++k) v += look(c*(64+k)/64.0 + k*k*0.137) * (k ? m : 1.0); break;
                    case 6: v = look(c) + look(c*65/64.0) * (0.3 + 0.7*m) + m * std::sin(x * 0.5); break;
                    case 7: v = std::sin(x) + 0.5*m*std::sin(2*x) + 0.3*m*m*std::sin(3*x); break;
                    case 9: v = std::sin(x + 5*m*std::sin(2*x)); break;
                    case 11: v = std::sin(x * (1 + 5*m)) * (1 - c); break;
                    case 12: v = std::sin(x + 3*m*std::sin(3*x) + 2*m*std::sin(x)); break;
                    case 13: { double n = 8 - 6*m; v = std::round(std::sin(x + 2*m*std::sin(2*x)) * n) / n; } break;
                    default: for (int h = 1; h <= 40; ++h) v += amp[h] * sine[(size_t)((h*i) & 2047)];
                }
                d[i] = (float)v; top = jmax(top, std::abs(d[i]));
            }
            for (int i = 0; i < t.len; ++i) d[i] *= 0.8f / jmax(0.001f, top);
        }
    }
    return out;
}
static String patKey(const String& base, int pat) { return pat ? base + "_" + String(pat) : base; }
// Moves note n by the distance from -> to. With a scale selected, distance is counted in scale steps.
static int scaleShift(int n, int from, int to, int root, int scale) {
    if (scale == 0) return n + to - from;
    static const int masks[] { 0, 0xAB5, 0x5AD, 0x9AD, 0x6AD, 0x5AB, 0x6B5, 0x295, 0x4A9, 0x4E9 };
    auto in = [&](int x) { return ((masks[scale] >> (((x - root) % 12 + 12) % 12)) & 1) != 0; };
    auto snap = [&](int x) { while (!in(x)) --x; return x; };
    const int a = snap(from), b = snap(to); int steps = 0, r = snap(n);
    for (int x = a; x < b;) if (in(++x)) ++steps;
    for (int x = a; x > b;) if (in(--x)) --steps;
    while (steps > 0) if (in(++r)) --steps;
    while (steps < 0) if (in(--r)) ++steps;
    return r;
}
static APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    auto F = [&](String id, String n, float lo, float hi, float d, float skew = 1.0f) {
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{id,1}, n, NormalisableRange<float>(lo,hi,0.0f,skew), d)); };
    auto I = [&](String id, String n, int lo, int hi, int d) { l.add(std::make_unique<AudioParameterInt>(ParameterID{id,1}, n, lo, hi, d)); };
    auto B = [&](String id, String n, bool d) { l.add(std::make_unique<AudioParameterBool>(ParameterID{id,1}, n, d)); };
    auto C = [&](String id, String n, StringArray c, int d) { l.add(std::make_unique<AudioParameterChoice>(ParameterID{id,1}, n, c, d)); };
    B("on","Seq on",true); B("follow","DAW sync",true); B("mute","Mute synth",false); B("wrap","Keep octave",true); B("ext","MIDI out",true);
    C("rate","Step rate",{"1/16","1/8","1/4","1/2","1","1/16T","1/8T","1/4T","1/2T"},0);
    C("route","Route",{"Osc A","Both","Osc B"},1);
    I("len","Steps",1,32,16); I("cc","Filter CC",0,119,74);
    F("tempo","Free BPM",40,240,120); F("cvf","CV>Filter",0,4,1); F("glide","Slide amt",2,250,25,0.5f); C("pat","Pattern",{"1","2","3","4"},0); F("width","Width",0,1,0);
    C("root","Key",{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"},0);
    C("scale","Scale",{"Off (chromatic)","Major","Minor","Harmonic minor","Dorian","Phrygian","Mixolydian","Major pentatonic","Minor pentatonic","Blues"},0); F("drive","Distortion",0,1,0); F("lim","Output",0,1,0.8f);
    F("crate","Chorus rate",0.05f,5,0.8f,0.5f); F("cdep","Chorus depth",0,1,0.5f); F("cmix","Chorus mix",0,1,0);
    C("dtime","Delay time",{"1/16","1/8","1/8D","1/4","1/4D","1/2"},2); F("dfb","Delay feedback",0,0.9f,0.35f); F("dmix","Delay mix",0,1,0);
    
    for (String o : {"a","b"}) {
        String p = o == "a" ? "A " : "B ";
        C(o+"wave",p+"instrument",instruments, o=="a" ? 0 : 3);
        C(o+"mode",p+"mode",{"Wavetable","AFM"}, o=="a" ? 1 : 0); F(o+"fm",p+"FM depth",0,4,1); F(o+"ratio",p+"FM ratio",0.5f,8,2);
        F(o+"wt",p+"WT pos",0,1,0); F(o+"wtA",p+"ADSR>WT",-1,1,0); F(o+"wtE",p+"ENV>WT",-1,1,0.5f);
        F(o+"wtL",p+"LFO>WT",0,1,0); F(o+"lfo",p+"LFO Hz",0.05f,20,2,0.4f); F(o+"wtC",p+"CV>WT",-1,1,0);
        B(o+"sync",p+"sync",false); B(o+"sub",p+"sub osc",false); C(o+"div",p+"LFO div",{"4/1","2/1","1/1","1/2","1/4","1/8","1/16","1/32"},4);
        F(o+"start",p+"start",0,1,0); F(o+"end",p+"end",0,1,1); F(o+"pitch",p+"pitch",-24,24,0); I(o+"uni",p+"unison",1,7,1); F(o+"det",p+"detune",0,50,12);
        I(o+"oct",p+"octave",-3,3,0); C(o+"type",p+"filter",{"LP6","LP12","HP6","HP12","BP","Comb","LP24","HP24"},1);
        F(o+"cut",p+"cutoff",30,16000,600,0.3f); F(o+"res",p+"reso",0.5f,12,3); F(o+"lvl",p+"level",0,1,0.6f);
        F(o+"A",p+"A",0.001f,2,0.003f,0.3f); F(o+"D",p+"D",0.005f,3,0.3f,0.3f); F(o+"S",p+"S",0,1,0.6f); F(o+"R",p+"R",0.005f,3,0.05f,0.3f);
        F(o+"eA",p+"env A",0.001f,2,0.002f,0.3f); F(o+"eD",p+"env D",0.005f,3,0.2f,0.3f);
        F(o+"aF",p+"ADSR>Filt",-1,1,0); F(o+"aX",p+"ADSR>Dist",0,1,0); F(o+"eF",p+"ENV>Filt",-1,1,0.5f); F(o+"eX",p+"ENV>Dist",0,1,0);
    }
    for (int pat = 0; pat < 4; ++pat) for (int i = 0; i < 32; ++i) {
        String k = patKey(String(i), pat), s = String(i+1) + (pat ? " P" + String(pat+1) : String());
        if (pat && i == 0) I(patKey("len", pat), "Steps P" + String(pat+1), 1, 32, 16);
        l.add(std::make_unique<AudioParameterInt>(ParameterID{"n"+k,1}, "Note "+s, -1, 127, 36,
            AudioParameterIntAttributes().withStringFromValueFunction([](int v,int){ return noteName(v); })
                                         .withValueFromStringFunction(noteValue)));
        B("s"+k,"Slide "+s,false); B("a"+k,"Accent "+s,false); F("c"+k,"CV "+s,0,5,0);
    }
    return l;
}

struct Osc {
    double phase[7] { 0, .13, .29, .41, .57, .71, .83 }, mod = 0, lfo = 0;
    float wt = 0, up[64] {}, down[64] {};
    int fp = 0, ui = 0;
    bool fresh = true;
    dsp::StateVariableTPTFilter<float> filter2;
    double subPhase = 0;
    float z1 = 0, g1 = 0, delay = 100, delayAim = 100;
    std::array<float, 16384> comb {};
    int cp = 0;
    double tune = 1, ratio[7] { 1, 1, 1, 1, 1, 1, 1 };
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
        const char* on_[] { "A", "D", "R", "S", "aF", "aX", "cut", "det", "div", "eA", "eD", "eF", "eX", "end", "fm", "lfo", "lvl", "mode", "oct", "pitch", "ratio", "res", "start", "sync", "type", "uni", "wave", "wt", "wtA", "wtC", "wtE", "wtL", "sub" };
        const char* gn_[] { "cc", "cdep", "cmix", "crate", "cvf", "dfb", "dmix", "drive", "dtime", "ext", "len", "lim", "mute", "on", "rate", "route", "tempo", "wrap", "glide", "follow", "pat", "width", "root", "scale" };
        for (int i = 0; i < oCount; ++i) for (int k = 0; k < 2; ++k) op[k][i] = s.getRawParameterValue(String(k ? "b" : "a") + on_[i]);
        for (int i = 0; i < gCount; ++i) gp[i] = s.getRawParameterValue(gn_[i]);
        double sum = 0;   // 63-tap low-pass used on both sides of the 2x distortion
        for (int t = 0; t < 63; ++t) {
            const double x = t - 31, pi = MathConstants<double>::pi;
            const double v = (x == 0 ? 0.45 : std::sin(0.45*pi*x) / (pi*x)) * (0.42 - 0.5*std::cos(2*pi*t/62) + 0.08*std::cos(4*pi*t/62));
            fir[t] = (float)v; sum += v;
        }
        for (auto& v : fir) v /= (float)sum;
    }
    const std::array<Sample, 14> builtIn = buildSamples();
    std::unique_ptr<Sample> user[2];
    SpinLock lock;
    CriticalSection uiLock;
    bool locked = false;
    std::array<std::atomic<float>, 2048> scope {}, scopeR {};
    std::atomic<int> scopePos { 0 };
    std::atomic<float> wtShown[2] {};

    const Sample* sampleFor(int k) const {
        int w = (int)P(k ? "bwave" : "awave");
        return w < 14 ? &builtIn[(size_t)w] : user[k].get();
    }
    bool load(int k, const File& file) {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r(fm.createReaderFor(file));
        if (r == nullptr || r->lengthInSamples < 2) return false;
        int n = (int)jmin((int64)r->lengthInSamples, (int64)(r->sampleRate * 30));
        AudioBuffer<float> b(1, n); r->read(&b, 0, n, 0, true, false);
        auto next = std::make_unique<Sample>();
        next->d.assign(b.getReadPointer(0), b.getReadPointer(0) + n);
        const bool table = n % 2048 == 0 && n <= 256 * 2048;   // Serum-style wavetable file
        next->frames = table ? n / 2048 : 1; next->len = table ? 2048 : n;
        next->hz = table ? 0.0f : detectHz(b.getReadPointer(0), n, r->sampleRate);
        next->cycles = table ? 1.0 : n / r->sampleRate * (next->hz > 0 ? next->hz : 65.406);   // the file is taken to be recorded at C2
        { const ScopedLock u(uiLock); const SpinLock::ScopedLockType l(lock); user[k].swap(next); }
        s.state.setProperty(k ? "fileb" : "filea", file.getFullPathName(), nullptr);
        return true;
    }
    float P(const String& id) const { return s.getRawParameterValue(id)->load(); }
    void set(const String& id, float v) { auto* p = s.getParameter(id); p->setValueNotifyingHost(p->convertTo0to1(v)); }

    void prepareToPlay(double rate, int block) override {
        sr = rate; setLatencySamples(31); release = (float)std::exp(-1.0 / (0.1 * sr));
        for (auto& d : dl) d.assign((size_t)(sr * 4) + 1, 0.0f); dw = 0;
        for (auto& o : osc) { o.amp.setSampleRate(sr); o.env.setSampleRate(sr); o.filter.prepare({sr,(uint32)block,1}); o.filter.reset(); o.filter2.prepare({sr,(uint32)block,1}); o.filter2.reset(); }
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
        double bpm = G(g_tempo), ppq = 0; bool host = false;
        if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) {
            if (auto b = p->getBpm()) bpm = *b;
            if (p->getIsPlaying()) if (auto q = p->getPpqPosition()) { ppq = *q; host = true; }
        }
        const double beats[] = {0.25,0.5,1,2,4,1.0/6,1.0/3,2.0/3,4.0/3};
        const double len = beats[(int)G(g_rate)], inc = bpm / 60.0 / sr;
        beatInc = inc;
        const bool ext = G(g_ext) > 0.5f;
        for (int k = 0; k < 2; ++k) {
            auto& o = osc[k]; String x = k ? "b" : "a";
            o.amp.setParameters({Q(k, o_A), Q(k, o_D), Q(k, o_S), Q(k, o_R)});
            o.env.setParameters({Q(k, o_eA), Q(k, o_eD), 0.0f, Q(k, o_eD)});
            int t = (int)Q(k, o_type);
            o.filter.setType((t == 3 || t == 7) ? dsp::StateVariableTPTFilterType::highpass : t == 4 ? dsp::StateVariableTPTFilterType::bandpass
                                                                              : dsp::StateVariableTPTFilterType::lowpass);
            o.filter.setResonance(Q(k, o_res)); o.filter2.setType(o.filter.getType()); o.filter2.setResonance(0.7071f);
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
            glide = slide ? 1.0 - std::exp(-1.0 / (0.001 * G(g_glide) * sr)) : 1.0;
            accent = acc; gate = true;
            if (!slide) for (int k = 0; k < 2; ++k) {
                if ((int)Q(k, o_wave) == 14) { for (auto& ph : osc[k].phase) ph = 0; osc[k].subPhase = 0; }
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
            const bool active = G(g_on) > 0.5f && (G(g_follow) < 0.5f || host);
            while (it != midi.end() && (*it).samplePosition <= i) {
                auto m = (*it).getMessage(); ++it;
                if (!m.isNoteOnOrOff()) continue;
                int n = m.getNoteNumber(); held[n] = m.isNoteOn();
                if (rec && m.isNoteOn()) { record(n); on(n, false, false, i); }
                else if (!rec && !active) { if (m.isNoteOn()) on(n, false, m.getVelocity() > 100, i); else if (n == live) off(i); }
                if (m.isNoteOn()) live = n; else if (rec && n == live) off(i);
                if (!rec) for (int j = 0; j < 128; ++j) if (held[j]) { key = j % 12; break; }
            }
            if (rec && rest.exchange(false)) record(-1);
            const bool run = !rec && active;
            if (!run) { if (wasRunning) off(i); wasRunning = false; slidePending = false; last = -1000000; free = 0; playing = -1; }
            else {
                wasRunning = true;
                double pos = host ? ppq + i*inc : free;
                free += inc;
                auto idx = (int64)std::floor(pos / len);
                if (idx != last) {
                    last = idx;
                    const int pat = (int)G(g_pat); int count = (int)P(patKey("len", pat)), k = (int)(((idx % count) + count) % count);
                    String id = patKey(String(k), pat); playing = k;
                    int n = (int)P("n"+id); cv = P("c"+id);
                    send(MidiMessage::controllerEvent(1, (int)G(g_cc), roundToInt(cv / 5 * 127)), i);
                    if (n < 0) off(i);
                    else {
                        const int root = (int)G(g_root), to = key < 0 ? root : root + (key - root + 12) % 12;
                        const int moved = scaleShift(n, root, to, root, (int)G(g_scale));
                        n = G(g_wrap) > 0.5f ? n - n % 12 + ((moved % 12) + 12) % 12 : moved;
                        bool slide = slidePending && gate;
                        send(MidiMessage::controllerEvent(1, 5, roundToInt(G(g_glide) / 250 * 127)), i);
                        send(MidiMessage::controllerEvent(1, 65, slide ? 127 : 0), i);
                        on(jlimit(0, 127, n), slide, P("a"+id) > 0.5f, i);
                    }
                    slidePending = P("s"+id) > 0.5f;
                }
                if (gate && !slidePending && pos / len - (double)idx > 0.55) off(i);
            }
            freq += (target - freq) * glide;
            beat = host ? ppq + i * inc : -1.0;
            render(buf, i);
        }
        midi.swapWith(out);
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "StepSeq 303"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 10; }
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
        const int pat = (int)G(g_pat); set(patKey("n"+String(p), pat), (float)n);
        if (++p >= (int)P(patKey("len", pat))) { rec = false; key = -1; set("on", 1); }
        recPos = p;
    }
    void render(AudioBuffer<float>& buf, int i) {
        const int route = (int)G(g_route);
        float mix = 0;
        for (int k = 0; k < 2; ++k) {
            auto& o = osc[k];
            o.a = o.amp.getNextSample(); o.e = o.env.getNextSample();
            if (!(route == 1 || route == k * 2) || !o.amp.isActive()) { o.fresh = true; continue; }   // idle: skip all the work
            if (o.fresh) { o.comb.fill(0); o.z1 = 0; }
            const bool tick = (i & 15) == 0 || o.fresh; o.fresh = false;
            if (tick) {
                o.tune = std::pow(2.0, (int)Q(k, o_oct) + Q(k, o_pitch) / 12.0);
                const int n = (int)Q(k, o_uni);
                for (int u = 0; u < n; ++u) o.ratio[u] = std::pow(2.0, (n > 1 ? (2.0 * u / (n - 1) - 1) * Q(k, o_det) : 0.0) / 1200);
            }
            const double inc = freq * o.tune / sr, tau = MathConstants<double>::twoPi;
            double fm = 0;
            if ((int)Q(k, o_mode) == 1) { o.mod += inc * Q(k, o_ratio); o.mod -= std::floor(o.mod); fm = Q(k, o_fm) * fsin(o.mod) / tau; }
            if (Q(k, o_sync) > 0.5f) { const double b = 16.0 / (1 << (int)Q(k, o_div)); o.lfo = beat >= 0 ? beat / b : o.lfo + beatInc / b; }
            else o.lfo += Q(k, o_lfo) / sr;
            o.lfo -= std::floor(o.lfo);
            const float aim = jlimit(0.0f, 1.0f, Q(k, o_wt) + o.a * Q(k, o_wtA) + o.e * Q(k, o_wtE)
                                     + fsin(o.lfo) * Q(k, o_wtL) + cv / 5 * Q(k, o_wtC));
            o.wt += 0.01f * (aim - o.wt); wtShown[k] = o.wt;
            float v = 0;
            const int w = (int)Q(k, o_wave);
            const Sample* smp = w < 14 ? &builtIn[(size_t)w] : locked ? user[k].get() : nullptr;
            if (smp != nullptr) {
                const int voices = (int)Q(k, o_uni), size = smp->len;
                const float fr = o.wt * (smp->frames - 1); const int f0 = (int)fr, f1 = jmin(f0 + 1, smp->frames - 1);
                const float* lo = smp->d.data() + (size_t)f0 * size; const float* hi = smp->d.data() + (size_t)f1 * size;
                const bool one = smp->frames == 1;
                const double from = one ? Q(k, o_start) * smp->cycles : 0.0;
                const double span = one ? jmax(jmin(1.0, smp->cycles), Q(k, o_end) * smp->cycles - from) : smp->cycles;
                for (int u = 0; u < voices; ++u) {
                    o.phase[u] = std::fmod(o.phase[u] + inc * o.ratio[u], span);
                    double ph = o.phase[u] + fm + (one ? o.wt * span : 0.0);   // one-frame sample: WT moves the start
                    ph -= std::floor(ph / span) * span;
                    const double at = (from + ph) / smp->cycles * size; const int a = (int)at % size, b = (a + 1) % size;
                    const float r = (float)(at - std::floor(at)), y0 = lo[a] + r * (lo[b] - lo[a]), y1 = hi[a] + r * (hi[b] - hi[a]);
                    v += y0 + (fr - f0) * (y1 - y0);
                }
                v /= std::sqrt((float)voices);
                if (Q(k, o_sub) > 0.5f) {
                    o.subPhase = std::fmod(o.subPhase + inc * 0.5, span);
                    double ph = o.subPhase + (one ? o.wt * span : 0.0); ph -= std::floor(ph / span) * span;
                    const double at = (from + ph) / smp->cycles * size; const int a = (int)at % size, b = (a + 1) % size;
                    const float r = (float)(at - std::floor(at)), y0 = lo[a] + r * (lo[b] - lo[a]), y1 = hi[a] + r * (hi[b] - hi[a]);
                    v = (v + y0 + (fr - f0) * (y1 - y0)) * 0.75f;
                }
            }
            if (tick) {
                double mod = 5 * (o.a * Q(k, o_aF) + o.e * Q(k, o_eF)) + cv / 5 * G(g_cvf) + (accent ? 1.5 * o.e : 0);
                const float hz = (float)jlimit(20.0, sr * 0.45, Q(k, o_cut) * std::pow(2.0, mod));
                o.filter.setCutoffFrequency(hz); o.filter2.setCutoffFrequency(hz);
                const float tg = (float)std::tan(MathConstants<double>::pi * hz / sr); o.g1 = tg / (1 + tg);
                o.delayAim = jlimit(2.0f, 16000.0f, (float)sr / hz);
                float d = jlimit(0.0f, 1.0f, G(g_drive) + o.a * Q(k, o_aX) + o.e * Q(k, o_eX));
                o.gain = 0.2f + d * d * 30;
                float dry = 0, wet = 0; // match RMS so distortion keeps the same loudness
                for (int j = 0; j < 8; ++j) { float t = 0.5f * std::sin((j + 0.5f) * 0.196f), w = std::tanh(o.gain * t); dry += t*t; wet += w*w; }
                o.comp = std::sqrt(dry / wet);
            }
            float in = 0;
            const int type = (int)Q(k, o_type);
            if (type == 0 || type == 2) {   // 6 dB one-pole
                const float d1 = (v - o.z1) * o.g1, low = d1 + o.z1; o.z1 = low + d1;
                in = type == 0 ? low : v - low;
            } else if (type == 5) {   // feedback comb, tuned by cutoff; reso sets feedback
                o.delay += 0.05f * (o.delayAim - o.delay);
                const int whole = (int)o.delay; const float r = o.delay - whole, fb = (Q(k, o_res) - 0.5f) / 11.5f * 0.97f;
                const float y = v + fb * (o.comb[(size_t)((o.cp - whole) & 16383)] * (1 - r) + o.comb[(size_t)((o.cp - whole - 1) & 16383)] * r);
                o.comb[(size_t)o.cp] = y; o.cp = (o.cp + 1) & 16383;
                in = y * (1 - 0.6f * fb);
            } else { in = o.filter.processSample(0, v); if (type >= 6) in = o.filter2.processSample(0, in); }
            // 2x distortion: polyphase upsample, clip, folded low-pass, keep every other sample
            o.ui = (o.ui + 1) & 31; o.up[o.ui] = 2 * in;
            float a0 = 0, a1 = 0;
            for (int t = 0; t < 32; ++t) a0 += fir[2*t] * o.up[(o.ui - t) & 31];
            for (int t = 0; t < 31; ++t) a1 += fir[2*t+1] * o.up[(o.ui - t) & 31];
            auto shape = [&](float z) { return dsp::FastMathApproximations::tanh(jlimit(-4.9f, 4.9f, o.gain * z)) * o.comp; };
            o.down[o.fp] = shape(a0);
            v = fir[31] * o.down[(o.fp - 31) & 63];
            for (int t = 0; t < 31; ++t) v += fir[t] * (o.down[(o.fp - t) & 63] + o.down[(o.fp - 62 + t) & 63]);
            o.down[(o.fp + 1) & 63] = shape(a1);
            o.fp = (o.fp + 2) & 63;
            mix += v * o.a * Q(k, o_lvl) * (accent ? 1.4f : 1.0f);
        }
        chorus[(size_t)cw] = mix;
        chPhase += G(g_crate) / sr; chPhase -= std::floor(chPhase);
        const double spb[] = {0.25,0.5,0.75,1,1.5,2};
        const int size = (int)dl[0].size(), time = jlimit(1, size - 1, (int)(spb[(int)G(g_dtime)] / beatInc));
        float y[2];
        for (int c = 0; c < 2; ++c) {
            const double back = sr * (0.012 + 0.006 * G(g_cdep) * fsin(chPhase + c * 0.25));
            const int whole = (int)back; const float r = (float)(back - whole);
            const float wet = chorus[(size_t)((cw - whole) & 8191)] * (1 - r) + chorus[(size_t)((cw - whole - 1) & 8191)] * r;
            y[c] = mix * (1 - 0.5f * G(g_cmix)) + wet * 0.7f * G(g_cmix);
            const float echo = dl[c][(size_t)((dw - time + size) % size)];
            dl[c][(size_t)dw] = y[c] + echo * G(g_dfb);
            y[c] += echo * G(g_dmix);
        }
        cw = (cw + 1) & 8191; dw = (dw + 1) % size;
        const float mid = 0.5f * (y[0] + y[1]); lowMid += 0.03f * (mid - lowMid);
        wide[(size_t)wp] = mid - lowMid;
        const float wd = G(g_width), side = 0.5f * (y[0] - y[1]) * (1 + wd) + 0.6f * wd * wide[(size_t)((wp - (int)(0.012 * sr)) & 4095)];
        wp = (wp + 1) & 4095; y[0] = mid + side; y[1] = mid - side;
        peak = jmax(std::abs(y[0]), std::abs(y[1]), peak * release);
        const float gain = (peak > 0.9f ? 0.9f / peak : 1.0f) * (G(g_mute) < 0.5f ? G(g_lim) : 0.0f);
        for (int c = 0; c < 2; ++c) buf.setSample(c, i, y[c] * gain);
        const int sp = scopePos; scope[(size_t)sp] = y[0] * gain; scopeR[(size_t)sp] = y[1] * gain; scopePos = (sp + 1) & 2047;
        const float volts[] = { (float)std::log2(freq / 65.406) / 10, gate ? 0.5f : 0, gate && accent ? 0.5f : 0, cv / 10 };
        for (int b = 1; b < 3; ++b)
            if (getBus(false, b)->isEnabled()) {
                auto a = getBusBuffer(buf, false, b);
                for (int c = 0; c < 2; ++c) a.setSample(c, i, volts[(b-1)*2 + c]);
            }
    }
    float fir[63] {};
    std::array<float, 8192> chorus {};
    std::vector<float> dl[2];
    int cw = 0, dw = 0, wp = 0;
    std::array<float, 4096> wide {};
    float lowMid = 0;
    double chPhase = 0, beat = -1, beatInc = 0;
    enum { o_A, o_D, o_R, o_S, o_aF, o_aX, o_cut, o_det, o_div, o_eA, o_eD, o_eF, o_eX, o_end, o_fm, o_lfo, o_lvl, o_mode, o_oct, o_pitch, o_ratio, o_res, o_start, o_sync, o_type, o_uni, o_wave, o_wt, o_wtA, o_wtC, o_wtE, o_wtL, o_sub, oCount };
    enum { g_cc, g_cdep, g_cmix, g_crate, g_cvf, g_dfb, g_dmix, g_drive, g_dtime, g_ext, g_len, g_lim, g_mute, g_on, g_rate, g_route, g_tempo, g_wrap, g_glide, g_follow, g_pat, g_width, g_root, g_scale, gCount };
    std::atomic<float>* op[2][oCount] {};
    std::atomic<float>* gp[gCount] {};
    float Q(int k, int i) const { return op[k][i]->load(std::memory_order_relaxed); }
    float G(int i) const { return gp[i]->load(std::memory_order_relaxed); }
    static float fsin(double p) { p -= std::floor(p); return -dsp::FastMathApproximations::sin((float)(MathConstants<double>::twoPi * p - MathConstants<double>::pi)); }
    float release = 0.999f;
    Osc osc[2];
    float cv = 0, peak = 0;
    double sr = 44100, freq = 65.4, target = 65.4, glide = 1, free = 0;
    bool held[128] {}, gate = false, accent = false, slidePending = false, wasRunning = false;
    int key = -1, sent = -1, live = -1;
    int64 last = -1000000;
};

struct View : Component {
    std::function<void(Graphics&, Rectangle<float>)> draw;
    void paint(Graphics& g) override { if (draw) draw(g, getLocalBounds().toFloat()); }
};
static void grid(Graphics& g, Rectangle<float> r, int cols, int rows) {
    g.setColour(Colour(0x3055f0a0));
    for (int i = 0; i <= cols; ++i) g.fillRect(r.getX() + i * r.getWidth() / cols, r.getY(), 1.0f, r.getHeight());
    for (int i = 0; i <= rows; ++i) g.fillRect(r.getX(), r.getY() + i * r.getHeight() / rows, r.getWidth(), 1.0f);
}
struct Knobs : LookAndFeel_V4 {
    void drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float lo, float hi, Slider::SliderStyle st, Slider& sl) override {
        if (!sl.getProperties().contains("note")) { LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, lo, hi, st, sl); return; }
        g.fillAll(Colours::black);
    }
    void drawButtonBackground(Graphics& g, Button& b, const Colour& col, bool over, bool down) override {
        if (b.getY() >= 360) { LookAndFeel_V4::drawButtonBackground(g, b, col, over, down); return; }
        const bool in = down || b.getToggleState();
        auto r = b.getLocalBounds().toFloat().reduced(1);
        g.setColour(Colour(0xff0b0c0e)); g.fillRoundedRectangle(r, 5);
        auto cap = r.withTrimmedTop(in ? 3.0f : 0.0f).withTrimmedBottom(in ? 1.0f : 4.0f);
        const Colour c = over ? col.brighter(0.15f) : col;
        g.setGradientFill(ColourGradient(c.brighter(in ? 0.1f : 0.7f), 0, cap.getY(), c.darker(in ? 0.0f : 0.3f), 0, cap.getBottom(), false));
        g.fillRoundedRectangle(cap, 4);
        g.setColour(Colours::white.withAlpha(in ? 0.15f : 0.45f)); g.fillRect(cap.getX() + 3, cap.getY() + 1, cap.getWidth() - 6, 1.0f);
    }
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
    float level[2] {}, hold[2] { -60, -60 }, mags[1024] {};
    int view = 0, lastStep = -2, shown = -1;
    TextButton patButton[4];
    ComboBox startBox;
    int firstNote() const {
        const int pat = (int)p.P("pat");
        for (int i = 0; i < 32; ++i) { const int v = (int)p.P(patKey("n" + String(i), pat)); if (v >= 0) return v; }
        return -1;
    }
    void restart(int pitchClass) {
        const int first = firstNote(), pat = (int)p.P("pat"), root = (int)p.P("root"), scale = (int)p.P("scale");
        if (first < 0 || pitchClass < 0) return;
        int delta = (pitchClass - first % 12 + 12) % 12; if (delta > 6) delta -= 12;
        for (int i = 0; i < 32; ++i) {
            const String id = patKey("n" + String(i), pat); const int v = (int)p.P(id);
            if (v >= 0) p.set(id, (float)jlimit(0, 127, scaleShift(v, first, first + delta, root, scale)));
        }
    }
    Array<Component*> patParts[4];
    void showPattern(int now) {
        if (now == shown) return;
        shown = now;
        for (int i = 0; i < 4; ++i) { patButton[i].setToggleState(i == now, dontSendNotification); for (auto* c : patParts[i]) c->setVisible(i == now); }
    }
    Component* resKnob[2] {};
    Label* resLabel[2] {};
    std::array<float, 8> seen[2] {};
    const Sample* seenSample[2] {};
    TextButton tabs[2];
    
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
            auto* b = new TextButton(id[0] == 's' ? "SLD" : id[0] == 'a' && CharacterFunctions::isDigit(id[1]) ? "ACC" : param->getName(20));
            b->setClickingTogglesState(true); b->setColour(TextButton::buttonOnColourId, Colour(0xffd4512c)); c = b;
            ba.add(new APVTS::ButtonAttachment(p.s, id, *b));
        } else {
            const bool bar = id[0] == 'n' || (id[0] == 'c' && id.substring(1).containsOnly("0123456789_"));
            auto* sl = new Slider(bar ? Slider::LinearBar : Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow);
            sl->setTextBoxStyle(Slider::TextBoxBelow, false, 56, 15); c = sl;
            sa.add(new APVTS::SliderAttachment(p.s, id, *sl));
            sl->setNumDecimalPlacesToDisplay(2);
            if (id[0] == 'n') { sl->getProperties().set("note", true); sl->setColour(Slider::textBoxTextColourId, Colours::white); }
        }
        items.add(c); place(*c, r.reduced(1));
        if (id == "ares" || id == "bres") { const int k = id[0] == 'b'; resKnob[k] = c; resLabel[k] = labels.getLast(); }
    }
    void knob(const String& id, Rectangle<int> r) { add(id, r, p.s.getParameter(id)->getName(20).substring(2)); }
    void envelope(View& v, const String& x, bool amp) {
        v.draw = [this, x, amp](Graphics& g, Rectangle<float> r) {
            screen(g, r, amp ? "Amp ADSR" : "Mod ENV");
            auto a = r.reduced(6); a.removeFromTop(12);
            grid(g, a, 8, 4);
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
    float binAt(float frac) const {
        const double f = 30 * std::pow(20000.0 / 30, frac);
        return Decibels::gainToDecibels(mags[jmin(1023, (int)(f * 2048 / jmax(8000.0, p.getSampleRate())))] / 512.0f, -84.0f);
    }
public:
    Editor(Proc& pr) : AudioProcessorEditor(pr), p(pr) {
        canvas.setOpaque(true); canvas.setLookAndFeel(&lf); addAndMakeVisible(canvas); canvas.setBounds(0, 0, 1100, 1034);
        place(rec, {30, 42, 90, 34}); place(rest, {122, 42, 56, 34});
        rec.onClick = [this] { if (p.rec) p.rec = false; else { p.set("on", 0); p.recPos = 0; p.rest = false; p.rec = true; } };
        rest.onClick = [this] { if (p.rec) p.rest = true; };
        int x = 182;
        for (String id : {"on","follow","mute","wrap","ext"}) { add(id, {x, 42, 62, 34}); x += 64; }
        x = 504;
        for (String id : {"route","rate","len","tempo","cc","cvf","glide"}) { if (id != "len") add(id, {x, 24, 80, 78}, p.s.getParameter(id)->getName(20)); x += 80; }
        for (int pat = 0; pat < 4; ++pat) for (int i = 0; i < 32; ++i) {
            int cx = 30 + (i % 16) * 65, y = 112 + (i / 16) * 122; const String k = patKey(String(i), pat);
            add("n"+k, {cx, y, 63, 40}, String(i+1)); patParts[pat].add(items.getLast()); patParts[pat].add(labels.getLast());
            add("s"+k, {cx, y+42, 63, 24}); patParts[pat].add(items.getLast());
            add("a"+k, {cx, y+68, 63, 24}); patParts[pat].add(items.getLast());
            add("c"+k, {cx, y+94, 63, 20}); patParts[pat].add(items.getLast());
        }
        for (int i = 0; i < 4; ++i) {
            add(patKey("len", i), {664, 24, 80, 78}, "Steps"); patParts[i].add(items.getLast()); patParts[i].add(labels.getLast());
            patButton[i].setButtonText("PATTERN " + String(i + 1));
            patButton[i].setColour(TextButton::buttonOnColourId, Colour(0xffd4512c));
            patButton[i].onClick = [this, i] { p.rec = false; p.set("pat", (float)i); showPattern(i); };
            place(patButton[i], {182 + i * 92, 4, 90, 20});
        }
        showPattern((int)p.P("pat"));
        add("root", {598, 4, 70, 20}); add("scale", {716, 4, 154, 20});
        for (int i = 0; i < 12; ++i) startBox.addItem(MidiMessage::getMidiNoteName(i, true, false, 4), i + 1);
        startBox.onChange = [this] { restart(startBox.getSelectedId() - 1); };
        place(startBox, {944, 3, 90, 22});
        for (int k = 0; k < 2; ++k) {
            const String o = k ? "b" : "a"; const int y = 362 + k * 200;
            add(o+"mode", {30, y+22, 194, 26}); add(o+"wave", {30, y+48, 194, 26});
            place(k ? loadB : loadA, {30, y+75, 118, 22});
            add(o+"sub", {151, y+74, 73, 24});
            static_cast<TextButton*>(items.getLast())->setButtonText("SUB OSC");
            place(wave[k], {30, y+100, 194, 90});
            const StringArray rows[] { {"oct","type","cut","res","lvl","uni","det","fm","ratio","start"},
                {"A","D","S","R","eA","eD","aF","aX","eF","end"}, {"eX","wt","wtA","wtE","wtC","wtL","lfo","sync","div","pitch"} };
            for (int r = 0; r < 3; ++r)
                for (int i = 0; i < rows[r].size(); ++i) knob(o + rows[r][i], {230 + i * 59, y + 20 + r * 58, 59, 58});
            place(ampView[k], {830, y+22, 240, 82}); envelope(ampView[k], o, true);
            place(envView[k], {830, y+108, 240, 82}); envelope(envView[k], o, false);
            wave[k].draw = [this, k](Graphics& g, Rectangle<float> r) {
                const ScopedLock sl(p.uiLock);
                const Sample* s = p.sampleFor(k);
                if (s == nullptr) { screen(g, r, "No sample loaded"); return; }
                if (s->frames == 1) {   // loaded sample: waveform with start and end markers
                    screen(g, r, s->hz > 0 ? "Root " + String(s->hz, 1) + " Hz, " + noteName(roundToInt(69 + 12 * std::log2(s->hz / 440.0f))) : String("No clear pitch, using C2"));
                    const int width = (int)r.getWidth() - 8;
                    g.setColour(Colour(0xff55f0a0));
                    for (int px = 0; px < width; ++px) {
                        const int from = (int)((int64)px * s->len / width), to = jmin(s->len, jmax(from + 1, (int)((int64)(px+1) * s->len / width)));
                        const auto range = FloatVectorOperations::findMinAndMax(s->d.data() + from, to - from);
                        g.drawVerticalLine(px + 4, 52 - range.getEnd() * 32, 53 - range.getStart() * 32);
                    }
                    const String o = k ? "b" : "a";
                    g.setColour(Colours::orange);
                    for (auto id : { "start", "end" }) g.fillRect(4 + p.P(o + id) * width, 16.0f, 2.0f, r.getHeight() - 20);
                    return;
                }
                screen(g, r, "3D wavetable");
                const int n = s->frames == 1 ? s->len : s->cycles > 1 ? s->len / 16 : s->len;
                auto trace = [&](float depth, Colour c) {   // depth 0 = front frame, 1 = back
                    const float* d = s->d.data() + (size_t)roundToInt(depth * (s->frames - 1)) * s->len;
                    Path path;
                    for (int i = 0; i < 80; ++i) {
                        const float px = 6 + depth * 40 + i * 1.8f, py = r.getBottom() - 22 - depth * 38 - d[i * (n - 1) / 79] * 18;
                        if (i == 0) path.startNewSubPath(px, py); else path.lineTo(px, py);
                    }
                    g.setColour(c); g.strokePath(path, PathStrokeType(c == Colours::orange ? 2.0f : 1.0f));
                };
                for (int j = s->frames > 1 ? 11 : 0; j >= 0; --j) trace(j / 11.0f, Colour(0xff55f0a0).withAlpha(0.45f));
                trace(s->frames > 1 ? p.wtShown[k].load() : 0.0f, Colours::orange);
            };
        }
        loadA.onClick = [this] { choose(0); }; loadB.onClick = [this] { choose(1); };
        add("drive", {30, 790, 94, 110}, "Distortion 2x"); add("lim", {126, 790, 94, 110}, "Output");
        add("width", {750, 928, 100, 96}, "Stereo width");
        int fx = 30;
        for (String id : {"crate","cdep","cmix","dtime","dfb","dmix"}) {
            add(id, {fx, 928, 100, 96}, p.s.getParameter(id)->getName(20));
            fx += id == "cmix" ? 140 : 104;
        }
        place(vu, {228, 800, 244, 90});
        const char* names[] { "Spectrum", "Oscilloscope" };
        for (int i = 0; i < 2; ++i) {
            tabs[i].setButtonText(names[i]); tabs[i].setRadioGroupId(1); tabs[i].setClickingTogglesState(true);
            tabs[i].setColour(TextButton::buttonOnColourId, Colour(0xffd4512c));
            tabs[i].onClick = [this, i] { view = i; };
            place(tabs[i], {490 + i * 112, 782, 110, 22});
        }
        tabs[0].setToggleState(true, dontSendNotification);
        place(spectrum, {490, 808, 580, 112});
        vu.draw = [this](Graphics& g, Rectangle<float> r) {
            screen(g, r, "LED VU  L / R");
            g.setFont(FontOptions(10.0f));
            for (int c = 0; c < 2; ++c) {
                g.setColour(Colours::white); g.drawText(c ? "R" : "L", 3, 20 + c * 26, 10, 22, Justification::centred);
                for (int i = 0; i < 24; ++i) {
                    const float db = i - 20.0f;
                    const Colour col = db >= 0 ? Colours::red : db >= -5 ? Colours::yellow : Colours::lime;
                    g.setColour(col.withAlpha(level[c] >= db || roundToInt(hold[c]) == (int)db ? 1.0f : 0.15f));
                    g.fillRoundedRectangle(14 + i * 9.4f, 20.0f + c * 26, 7, 22, 2);
                }
            }
            g.setColour(Colours::white);
            for (int i : { 0, 10, 17, 20, 23 }) g.drawText(String(i - 20), Rectangle<float>(6 + i * 9.4f, 74, 24, 12), Justification::centred);
        };
        spectrum.draw = [this](Graphics& g, Rectangle<float> r) {
            
            screen(g, r, view ? "Output, last 1024 samples" : "30 Hz to 20 kHz");
            if (view == 0) {
                g.setFont(FontOptions(10.0f));
                for (int f : { 100, 1000, 10000 }) {
                    const float x = 4 + 572 * (float)(std::log(f / 30.0) / std::log(20000.0 / 30));
                    g.setColour(Colour(0x5055f0a0)); g.fillRect(x, 16.0f, 1.0f, 92.0f);
                    g.drawText(f < 1000 ? String(f) : String(f / 1000) + "k", (int)x + 3, 16, 30, 10, Justification::left);
                }
                g.setColour(Colour(0x3055f0a0));
                for (int db = -84; db <= 0; db += 21) g.fillRect(4.0f, 108 - (db + 84) / 84.0f * 92, 572.0f, 1.0f);
            } else grid(g, { 4, 17, 572, 90 }, 10, 4);
            g.setColour(Colour(0xff55f0a0));
            if (view == 0) {
                for (int px = 0; px < 572; px += 3) {
                    const float h = jmax(0.0f, (binAt(px / 572.0f) + 84) / 84) * 94;
                    g.fillRect(px + 4.0f, 108 - h, 2.0f, h);
                }
                return;
            }
            const int end = p.scopePos; int start = 1;   // trigger on a rising zero crossing
            auto at = [&](int i) { const auto n = (size_t)((end + i) & 2047); return 0.5f * (p.scope[n].load() + p.scopeR[n].load()); };
            while (start < 1023 && !(at(start - 1) <= 0 && at(start) > 0)) ++start;
            Path path;
            for (int px = 0; px < 572; ++px) {
                const float y = 62 - at(start + px * 1023 / 572) * 45;
                if (px == 0) path.startNewSubPath(4, y); else path.lineTo(px + 4.0f, y);
            }
            g.strokePath(path, PathStrokeType(1.5f));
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
                g.drawText(name, 30, y + 3, 500, 16, Justification::centredLeft);
            };
            unit(4, 354, "Sequencer rack", Colour(0xff2f4a44));
            unit(362, 196, "Synth rack: oscillator A", Colour(0xff31465a));
            unit(562, 196, "Synth rack: oscillator B", Colour(0xff4a3b52));
            unit(762, 268, "Effects rack", Colour(0xff5a3a2a));
            g.setColour(Colours::white); g.setFont(FontOptions(13.0f));
            g.drawText("Key", 562, 4, 34, 20, Justification::centredRight);
            g.drawText("Scale", 672, 4, 42, 20, Justification::centredRight);
            g.drawText("Start note", 874, 4, 68, 20, Justification::centredRight);
            int k = p.rec ? p.recPos.load() : p.playing.load();
            if (k >= 0) { g.setColour(Colour(0xffe8b33c)); g.fillRect(30 + (k % 16) * 65, 110 + (k / 16) * 122, 63, 18); }
        };
        setResizable(true, true); setResizeLimits(660, 620, 1650, 1551);
        getConstrainer()->setFixedAspectRatio(1100.0 / 1034);
        setSize(880, 827); startTimerHz(30);
    }
    ~Editor() override { canvas.setLookAndFeel(nullptr); }
    void resized() override { canvas.setTransform(AffineTransform::scale(getWidth() / 1100.0f)); }
    void timerCallback() override {
        rec.setButtonText(p.rec ? "REC " + String(p.recPos + 1) : String("STEP REC"));
        rec.setColour(TextButton::buttonColourId, p.rec ? Colours::red : Colours::darkred);
        showPattern((int)p.P("pat"));
        if (!startBox.isPopupActive()) {
            const int first = firstNote(), root = (int)p.P("root"), scale = (int)p.P("scale");
            for (int i = 0; i < 12; ++i) startBox.setItemEnabled(i + 1, scale == 0 || scaleShift(60 + i, 0, 0, root, scale) == 60 + i);
            startBox.setSelectedId(first < 0 ? 0 : first % 12 + 1, dontSendNotification);
        }
        float sum[2] {}, d[4096] {}; const int start = p.scopePos;
        for (int i = 0; i < 2048; ++i) {
            const auto n = (size_t)((start + i) & 2047);
            const float a = p.scope[n], b = p.scopeR[n];
            sum[0] += a * a; sum[1] += b * b;
            d[i] = 0.5f * (a + b) * (0.5f - 0.5f * std::cos(i * MathConstants<float>::twoPi / 2047));
        }
        for (int c = 0; c < 2; ++c) {
            const float db = Decibels::gainToDecibels(std::sqrt(sum[c] / 2048), -60.0f) + 18;   // 0 VU = -18 dBFS
            level[c] += 0.35f * (db - level[c]); hold[c] = jmax(level[c], hold[c] - 0.4f);
        }
        vu.repaint();
        if (view != 1) { fft.performFrequencyOnlyForwardTransform(d); std::copy(d, d + 1024, mags); }
        spectrum.repaint();
        for (int k = 0; k < 2; ++k) {
            const String o = k ? "b" : "a";
            const ScopedLock sl(p.uiLock);
            const std::array<float, 8> env { p.P(o+"A"), p.P(o+"D"), p.P(o+"S"), p.P(o+"R"), p.P(o+"eA"), p.P(o+"eD"), 0, 0 };
            const std::array<float, 8> now { p.P(o+"A"), p.P(o+"D"), p.P(o+"S"), p.P(o+"R"), p.P(o+"eA"), p.P(o+"eD"),
                p.wtShown[k].load(), p.P(o+"wave") + p.P(o+"start") * 100 + p.P(o+"end") * 10000 };
            if (!std::equal(env.begin(), env.begin() + 6, seen[k].begin())) { ampView[k].repaint(); envView[k].repaint(); }
            if (now != seen[k] || p.sampleFor(k) != seenSample[k]) wave[k].repaint();
            seen[k] = now; seenSample[k] = p.sampleFor(k);
        }
        for (int k = 0; k < 2; ++k) {
            const int type = (int)p.P(k ? "btype" : "atype");
            const bool used = type != 0 && type != 2;
            resKnob[k]->setEnabled(used);
            resKnob[k]->setAlpha(used ? 1.0f : 0.25f); resLabel[k]->setAlpha(used ? 1.0f : 0.25f);
            resLabel[k]->setText(type == 5 ? "feedback" : "reso", dontSendNotification);
        }
        const int step = p.rec ? p.recPos.load() : p.playing.load();
        if (step != lastStep) { lastStep = step; canvas.repaint(30, 108, 1042, 142); }
    }
};
AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
