// ichor_render: plays patches through the real engine offline.
//   --params [--json]                list every parameter id, range, default, unit (or full L0 metadata as JSON)
//   --edit patch --save out.ichor    apply L1 edits without rendering: [--expect id=val] [--set id=val] [--mod-add spec] [--mod-set spec] [--mod-remove spec]
//   --render patch out.wav [opts]    --notes 60,64,67  --hold 2.0  --tail 2.0  --bpm 120  --vel 0.8  --wheel 0.0  --macro 1=0.8 (repeatable)
//                                    --seq 36@0:0.4,48@0.5:0.4:1.0   timed notes instead of a chord: note@start:length[:velocity], in seconds
//                                    --moves file   knobs turned while it plays, one line each: seconds id value (id also bend, -1..1, wheel, 0..1, or pedal, 0 or 1)
//                                    --phrase file.json   notes, tempo, tail, macros, wheel/bend/pedal/param moves, loop from JSON
//                                    --loop 16:3    these notes are 16 beats of a song that is looped, three times: the song position goes back to 0 every time
//                                    --expect id=val  --set id=val  --mod-add spec  --mod-set spec  --mod-remove spec  --save out.ichor
//   --serve patch [the options of --render]    for programs that try many settings (tools/growl/target.py): stays open, reads one job per line, answers on stdout.
//                                    First it lists the parameters: id, position 0..1, stepped, choices, name, value; then an empty line. Jobs:
//                                    render [change<tab>change...]   change: a line of patch text, or @id 0.5 for a position. Answer: number of frames (int32), then stereo float32
//                                    text id 0.5                  the line of patch text for that position
//   --watch file-or-dir ...         renders each patch with and without the visualisation probe: must be bit-identical; prints the cost
//   --check file-or-dir ...          render each patch's category phrase, print measurements, flag problems
//   --resample in out.ichor [opts]   turns a patch or a WAV file into a wavetable inside a new patch, ready to be resampled again
//                                    in = patch: --note 29  --vel 0.8  --wheel 0  --macro 1=0.8 (repeatable)  --sub 1 (keeps the sub in)
//                                    in = WAV:   --note n   the note it plays; without it the pitch is looked for
//                                    --bpm 145  --beats 1  --skip 0   the stretch to read (WAV without --beats: all but silent ends)
//                                    --frames 64  --osc 1  --into patch.ichor (else a plain patch that sweeps the table)  --name "..."
#include "cli_lab.h"
#include "dsp/Engine.h"
#include "dsp/Resample.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

using namespace ichor;
namespace fs = std::filesystem;
constexpr double kSr = 48000;

struct Audio { std::vector<float> l, r; double seconds = 0, cpu = 0; float minLimiter = 1; bool finite = true; };
struct TimedNote { double on, off; int note; float vel; };
struct Move { double at; int param; float value; };          // a knob turned at that moment, as a host's automation would; param -1: pitch bend, -2: mod wheel, -3: sustain pedal

static bool load(const fs::path& f, Patch& p, std::string& err) {
    std::ifstream in(f, std::ios::binary); std::stringstream s; s << in.rdbuf();
    if (! in) { err = "cannot read file\n"; return false; }
    return p.fromText(s.str(), &err);
}

static Audio render(const Patch& p, const std::vector<TimedNote>& notes, double length, double bpm, float wheel = 0, bool watched = false, const std::vector<Move>& moves = {}, double loop = 0) {
    auto e = std::make_unique<Engine>();
    e->prepare(kSr); e->loadPatch(p);
    if (watched) e->watch();
    Audio a; const int total = (int) (length * kSr), block = 256;
    a.l.assign((size_t) total, 0); a.r = a.l; a.seconds = length;
    struct Ev { int t; NoteEvent e; };
    std::vector<Ev> evs { { 0, { 0, NoteEvent::ModWheel, 0, wheel } } };
    for (auto& n : notes) { evs.push_back({ (int) (n.on * kSr), { 0, NoteEvent::On, n.note, n.vel } }); evs.push_back({ (int) (n.off * kSr), { 0, NoteEvent::Off, n.note, 0 } }); }
    for (auto& m : moves) if (m.param < 0) evs.push_back({ (int) (m.at * kSr), { 0, m.param == -1 ? NoteEvent::PitchBend : (m.param == -2 ? NoteEvent::ModWheel : NoteEvent::Sustain), 0, m.value } });
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& x, const Ev& y) { return x.t != y.t ? x.t < y.t : x.e.type == NoteEvent::Off && y.e.type == NoteEvent::On; });
    size_t k = 0; auto list = std::make_unique<EventList>(); Transport t; t.bpm = bpm; t.playing = true;
    const auto t0 = std::chrono::steady_clock::now();
    size_t m = 0; int begin = 0, pass = 0; const auto passAt = [&](int k) { return loop > 0 ? (int) std::lround(k * loop * 60 / bpm * kSr) : total; };
    for (int pos = 0, n = 0; pos < total; pos += n) {
        if (loop > 0 && pos == passAt(pass + 1)) { begin = pos; ++pass; }
        for (; m < moves.size() && (int) (moves[m].at * kSr) <= pos; ++m) if (moves[m].param >= 0) e->setParamNorm(moves[m].param, toNorm(moves[m].param, moves[m].value));
        n = std::min(block, total - pos);
        if (m < moves.size()) n = std::min(n, std::max(1, (int) (moves[m].at * kSr) - pos));
        if (loop > 0) n = std::min(n, passAt(pass + 1) - pos);
        list->clear();
        while (k < evs.size() && evs[k].t < pos + n) { auto x = evs[k++]; x.e.offset = x.t - pos; list->push(x.e); }
        t.ppq = (pos - begin) / kSr * bpm / 60.0;
        e->process(a.l.data() + pos, a.r.data() + pos, n, *list, t);
        a.minLimiter = std::min(a.minLimiter, e->ui.limiterGain.load());
    }
    a.cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / length;
    for (size_t i = 0; i < a.l.size(); ++i) if (! std::isfinite(a.l[i] + a.r[i])) a.finite = false;
    return a;
}

static bool writeWav(const fs::path& f, const Audio& a) {
    std::ofstream o(f, std::ios::binary);
    if (! o) return false;
    auto u32 = [&](uint32_t v) { o.write((char*) &v, 4); }; auto u16 = [&](uint16_t v) { o.write((char*) &v, 2); };
    const uint32_t bytes = (uint32_t) a.l.size() * 6;
    o << "RIFF"; u32(36 + bytes); o << "WAVEfmt "; u32(16); u16(1); u16(2); u32((uint32_t) kSr); u32((uint32_t) kSr * 6); u16(6); u16(24); o << "data"; u32(bytes);
    for (size_t i = 0; i < a.l.size(); ++i) for (float s : { a.l[i], a.r[i] }) { const int v = (int) std::lround(std::clamp(s, -1.f, 1.f) * 8388607.f); o.write((const char*) &v, 3); }
    o.close();
    return (bool) o;
}

// ---- analysis ----
static void fft(std::vector<std::complex<float>>& x) {
    const size_t n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(x[i], x[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        const auto w = std::polar(1.f, -kTwoPi / (float) len);
        for (size_t i = 0; i < n; i += len) { std::complex<float> c = 1; for (size_t k = 0; k < len / 2; ++k, c *= w) { const auto u = x[i + k], v = x[i + k + len / 2] * c; x[i + k] = u + v; x[i + k + len / 2] = u - v; } }
    }
}
struct Biquad { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0; double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
static double lufs(const Audio& a) {                      // BS.1770, 48 kHz coefficients, gated
    std::vector<double> z; const int hop = 4800, win = 19200;
    std::vector<double> e(a.l.size());
    for (auto* ch : { &a.l, &a.r }) {
        Biquad s { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 }, h { 1, -2, 1, -1.99004745483398, 0.99007225036621 };
        for (size_t i = 0; i < ch->size(); ++i) { const double y = h.run(s.run((*ch)[i])); e[i] += y * y; }
    }
    for (size_t p = 0; p + win <= e.size(); p += hop) { double q = 0; for (int i = 0; i < win; ++i) q += e[p + (size_t) i]; z.push_back(q / win); }
    auto mean = [&](double gate) { double s = 0; int c = 0; for (double q : z) if (-0.691 + 10 * std::log10(q + 1e-20) > gate) { s += q; ++c; } return c ? -0.691 + 10 * std::log10(s / c) : -120.; };
    return mean(mean(-70) - 10);
}
constexpr int kBands = 30, kSegs = 4;
struct Report { std::string name, cat, file, flags; double peak, loud, centroid, low, tail, corr, lowCorr, cpu, limit; std::array<float, kBands * kSegs> print {}; bool bad = false; };

static std::vector<TimedNote> phrase(const std::string& cat, double& len, double& bpm) {
    bpm = 125; const double b = 60 / bpm; std::vector<TimedNote> n;
    auto add = [&](double on, double dur, int note, float v = 0.8f) { n.push_back({ on * b, (on + dur) * b, note, v }); };
    if (cat == "Bass") { const int s[] { 36, 36, 39, 34, 31, 43, 36, 24 }; for (int i = 0; i < 8; ++i) add(i, i == 7 ? 1.9 : 0.8, s[i]); len = 10; }
    else if (cat == "Lead") { const int s[] { 72, 75, 79, 77, 75, 72, 70, 60 }; for (int i = 0; i < 8; ++i) add(i, i == 7 ? 1.9 : 0.95, s[i]); len = 10; }
    else if (cat == "Synth") { for (int i = 0; i < 4; ++i) for (int k : { 48, 60, 63, 67, 70 }) add(i * 2, 1.2, k + (i & 1 ? -2 : 0)); len = 9; }
    else if (cat == "Pad") { for (int k : { 48, 55, 63, 67, 70 }) add(0, 10, k); for (int k : { 46, 53, 62, 65, 69 }) add(10, 6, k); len = 16; }
    else if (cat == "Arp") { for (int k : { 48, 60, 63, 67 }) add(0, 8, k); for (int k : { 44, 60, 63, 68 }) add(8, 8, k); len = 16; }
    else { add(0, 8, 60); len = 8; }
    len *= b;
    return n;
}

static Report analyse(const fs::path& f) {
    Report r; Patch p; std::string err;
    r.file = f.string();
    auto flag = [&](const std::string& s, bool bad = true) { r.flags += (r.flags.empty() ? "" : "; ") + s; r.bad |= bad; };
    if (! load(f, p, err)) { std::replace(err.begin(), err.end(), '\n', ' '); flag("PARSE " + err); }
    r.name = p.name; r.cat = p.category;
    double len, bpm; const auto notes = phrase(p.category, len, bpm);
    const auto a = render(p, notes, len + 12, bpm);
    const size_t body = (size_t) (len * kSr);
    Audio bodyOnly; bodyOnly.l.assign(a.l.begin(), a.l.begin() + (long) body); bodyOnly.r.assign(a.r.begin(), a.r.begin() + (long) body);
    double pk = 0, sl = 0, sr = 0, x = 0; for (size_t i = 0; i < body; ++i) { pk = std::max({ pk, (double) std::abs(a.l[i]), (double) std::abs(a.r[i]) }); sl += a.l[i] * a.l[i]; sr += a.r[i] * a.r[i]; x += a.l[i] * a.r[i]; }
    r.peak = gainToDb((float) pk); r.loud = lufs(bodyOnly); r.corr = x / (std::sqrt(sl * sr) + 1e-12); r.cpu = a.cpu * 100; r.limit = gainToDb(a.minLimiter);

    constexpr size_t N = 8192; std::vector<double> mag(N / 2), segE(kBands * kSegs); double lx = 0, ll = 0, lr = 0;
    std::vector<std::complex<float>> L(N), R(N);
    for (size_t q = 0; q + N <= body; q += N / 2) {
        for (size_t i = 0; i < N; ++i) { const float w = 0.5f - 0.5f * std::cos(kTwoPi * (float) i / N); L[i] = a.l[q + i] * w; R[i] = a.r[q + i] * w; }
        fft(L); fft(R);
        const size_t seg = std::min((size_t) kSegs - 1, q * kSegs / body);
        for (size_t i = 1; i < N / 2; ++i) {
            const double hz = (double) i * kSr / N, e = std::norm(L[i]) + std::norm(R[i]);
            mag[i] += e;
            if (hz < 130) { lx += (L[i] * std::conj(R[i])).real(); ll += std::norm(L[i]); lr += std::norm(R[i]); }
            const int band = std::clamp((int) (std::log2(hz / 30.0) * 3.2), 0, kBands - 1);
            segE[seg * kBands + (size_t) band] += e;
        }
    }
    double tot = 0, cen = 0, lowE = 0; for (size_t i = 1; i < N / 2; ++i) { const double hz = (double) i * kSr / N; tot += mag[i]; cen += mag[i] * std::log2(hz); if (hz < 150) lowE += mag[i]; }
    r.centroid = tot > 0 ? std::exp2(cen / tot) : 0; r.low = tot > 0 ? lowE / tot * 100 : 0; r.lowCorr = lx / (std::sqrt(ll * lr) + 1e-12);
    double m = 0; for (size_t i = 0; i < segE.size(); ++i) { r.print[i] = (float) std::max(-60.0, 10 * std::log10(segE[i] / (tot + 1e-12) + 1e-9)); m += r.print[i]; }
    (void) m;
    size_t last = 0; for (size_t i = 0; i < a.l.size(); ++i) if (std::abs(a.l[i]) + std::abs(a.r[i]) > 0.002f) last = i;
    double lastOff = 0; for (auto& n : notes) lastOff = std::max(lastOff, n.off);
    r.tail = std::max(0.0, (double) last / kSr - lastOff);

    if (! a.finite) flag("NON-FINITE OUTPUT");
    if (r.loud < -50) flag("SILENT");
    else if (r.loud < -21 || r.loud > -13) flag("loudness " + std::to_string((int) std::lround(r.loud)) + " LUFS, want -21..-13");
    if (r.limit < -1.5) flag("limiter working " + std::to_string(r.limit).substr(0, 5) + " dB");
    if (r.tail > 11.5) flag("never decays");
    if (r.cat == "Bass" && r.lowCorr < 0.6 && r.low > 10) flag("low end is not mono");
    if (r.cpu > 45) flag("heavy CPU");
    if (std::find(categoryNames().begin(), categoryNames().end(), r.cat) == categoryNames().end()) flag("unknown category");
    int routes = 0; for (auto& q : p.routes) routes += q.active();
    if (routes == 0) flag("no modulation", false);
    bool named = false; for (int i = 0; i < kNumMacro; ++i) named |= p.macroNames[(size_t) i] != "Macro " + std::to_string(i + 1);
    if (! named) flag("no named macros", false);
    for (int i = 0; i < kNumMacro; ++i) { bool used = false; for (int s = 0; s < kNumModSlots; ++s) { const auto& q = p.routes[(size_t) s]; used |= q.active() && (q.source == SrcMacro1 + i || q.aux == SrcMacro1 + i); }
        if (! used && p.macroNames[(size_t) i] != "Macro " + std::to_string(i + 1)) flag("macro " + std::to_string(i + 1) + " is named but not routed"); }
    return r;
}

// ---- resampling ----
static bool readWav(const fs::path& f, std::vector<float>& mono, double& rate) {
    std::ifstream in(f, std::ios::binary); std::stringstream all; all << in.rdbuf();
    const std::string b = all.str();
    auto u = [&](size_t at, int bytes) { uint32_t v = 0; for (int i = 0; i < bytes; ++i) v |= (uint32_t) (uint8_t) b[at + (size_t) i] << 8 * i; return v; };
    if (b.size() < 12 || b.compare(0, 4, "RIFF") != 0 || b.compare(8, 4, "WAVE") != 0) return false;
    uint32_t kind = 0, channels = 0, bits = 0; rate = 0;
    for (size_t p = 12; p + 8 <= b.size();) {
        const size_t size = std::min((size_t) u(p + 4, 4), b.size() - p - 8), at = p + 8;
        if (b.compare(p, 4, "fmt ") == 0 && size >= 16) {
            kind = u(at, 2); channels = u(at + 2, 2); rate = u(at + 4, 4); bits = u(at + 14, 2);
            if (kind == 0xFFFE && size >= 26) kind = u(at + 24, 2);                       // extensible: the real format follows
        }
        if (b.compare(p, 4, "data") == 0) {
            const size_t bytes = bits / 8, frame = bytes * channels;
            if (channels < 1 || channels > 64 || ! (rate >= 8000 && rate <= 400000) || ! ((kind == 1 && (bits == 16 || bits == 24 || bits == 32)) || (kind == 3 && bits == 32))) return false;
            mono.assign(size / frame, 0);
            for (size_t i = 0; i < mono.size(); ++i) for (size_t c = 0; c < channels; ++c) {
                const uint32_t raw = u(at + i * frame + c * bytes, (int) bytes);
                float v;
                if (kind == 3) std::memcpy(&v, &raw, 4); else v = (float) (int32_t) (raw << (32 - bits)) / 2147483648.f;
                mono[i] += (std::isfinite(v) ? v : 0.f) / (float) channels;
            }
            return ! mono.empty();
        }
        p = at + size + (size & 1);
    }
    return false;
}

// "Growl" -> "Growl r2" -> "Growl r3": the generation
static std::string nextName(const std::string& n) {
    const auto r = n.rfind(" r"); int k = 0;
    if (r != n.npos && r + 2 < n.size() && n.size() - r < 6 && std::all_of(n.begin() + (long) r + 2, n.end(), [](char c) { return c >= '0' && c <= '9'; })) k = std::atoi(n.c_str() + r + 2);
    return k >= 2 ? n.substr(0, r) + " r" + std::to_string(k + 1) : n + " r2";
}

static int resample(const std::vector<std::string>& args) {
    BounceSettings b; int osc = 1, note = -1; bool beatsGiven = false; std::string into, name; std::vector<std::pair<int, float>> macros;
    for (size_t i = 3; i < args.size(); i += 2) {
        const auto& k = args[i];
        if (i + 1 == args.size()) { std::fprintf(stderr, "%s wants a value\n", k.c_str()); return 2; }
        const auto& v = args[i + 1]; const double x = std::atof(v.c_str());
        if (k == "--osc") osc = (int) x; else if (k == "--note") b.note = note = (int) x; else if (k == "--bpm") b.bpm = x; else if (k == "--beats") { b.beats = x; beatsGiven = true; }
        else if (k == "--skip") b.skip = x; else if (k == "--frames") b.frames = (int) x; else if (k == "--wheel") b.wheel = (float) x; else if (k == "--vel") b.velocity = (float) x;
        else if (k == "--sub") b.withSub = x != 0; else if (k == "--into") into = v; else if (k == "--name") name = v;
        else if (k == "--macro") { const int m = std::atoi(v.c_str()); const auto eq = v.find('='); if (m < 1 || m > kNumMacro || eq == v.npos) { std::fputs("--macro wants n=value, n from 1 to 8\n", stderr); return 2; } macros.push_back({ m - 1, std::clamp((float) std::atof(v.c_str() + eq + 1), 0.f, 1.f) }); }
        else { std::fprintf(stderr, "unknown option %s\n", k.c_str()); return 2; }
    }
    if (osc < 1 || osc > kNumOsc || b.frames < 1 || b.frames > 64 || ! (b.beats > 0) || ! (b.skip >= 0) || ! (b.bpm >= 20 && b.bpm <= 999) || b.note < 0 || b.note > 127) { std::fputs("out of range: --osc 1..3, --frames 1..64, --beats above 0, --skip from 0, --bpm 20..999, --note 0..127\n", stderr); return 2; }

    const fs::path in(args[1]);
    TableData t; std::string source, err; int octave = 0; double seconds = b.beats * 60 / b.bpm, hz = 0;
    if (in.extension() == ".wav" || in.extension() == ".WAV") {
        std::vector<float> mono; SliceSettings s;
        if (! readWav(in, mono, s.sampleRate)) { std::fprintf(stderr, "%s: not a WAV file I can read (16, 24 or 32 bit, or 32 bit float)\n", args[1].c_str()); return 1; }
        source = in.stem().string();
        const double beat = 60 / b.bpm; const int block = std::max(1, (int) (0.003 * s.sampleRate)), n = (int) mono.size();
        s.from = b.skip * beat; s.to = beatsGiven ? s.from + seconds : 0;
        if (! beatsGiven) {                                                       // silent ends would only waste frames
            float peak = 0; for (float v : mono) peak = std::max(peak, std::abs(v));
            auto loud = [&](int i) { for (int k = i; k < std::min(n, i + block); ++k) if (std::abs(mono[(size_t) k]) > 0.003f * peak) return true; return false; };
            int first = (int) (s.from * s.sampleRate), last = n;
            while (first + block < n && ! loud(first)) first += block;
            while (last - block > first && ! loud(last - block)) last -= block;
            s.from = first / s.sampleRate; s.to = last / s.sampleRate;
        }
        const int from = std::clamp((int) (s.from * s.sampleRate), 0, n), to = std::clamp((int) (s.to * s.sampleRate), from, n);
        hz = findPitch(mono.data() + from, to - from, s.sampleRate, note >= 0 ? noteToHz((float) note) : 0);
        const bool found = hz > 0;
        if (! found && note >= 0) hz = noteToHz((float) note);
        if (hz <= 0) { std::fputs("no clear pitch found; say which note it is with --note\n", stderr); return 1; }
        std::printf("pitch %.2f Hz, %s\n", hz, found ? "found in the sound" : "taken from --note (none stands out in the sound)");
        s.hz = hz; s.frames = b.frames; seconds = std::max((to - from) / s.sampleRate, 1 / hz);
        t = sliceTable(mono.data(), n, s);
    }
    else {
        Patch p; if (! load(in, p, err)) { std::fprintf(stderr, "%s: %s", args[1].c_str(), err.c_str()); return 1; }
        for (auto& [m, v] : macros) p.values[(size_t) P::macro(m)] = v;
        source = p.name;
        t = bounceTable(p, b, &octave);
        hz = noteToHz((float) (b.note + 12 * octave));
    }
    if (! t.valid()) { std::fputs("nothing to resample: the sound is silent there (the sub alone does not count, see --sub)\n", stderr); return 1; }

    Patch out;
    auto set = [&](int i, float v) { out.values[(size_t) i] = v; };
    if (! into.empty()) { if (! load(into, out, err)) { std::fprintf(stderr, "%s: %s", into.c_str(), err.c_str()); return 1; } }
    else {                                                                        // plays the table once through in the time it was made of
        out.category = "Bass";
        for (int i = 0; i < kNumOsc; ++i) set(P::osc(i, P::OscOn), 0);
        set(P::osc(osc - 1, P::OscPos), 0); set(P::osc(osc - 1, P::OscLevel), 1); set(P::glo(P::GloVolume), 0);
        out.lfoShapes[0] = LfoShape::named("sawup");
        const double beats = seconds * b.bpm / 60; int div = -1;
        for (int i = 0; i < (int) divisionNames().size(); ++i) if (std::abs(divisionBeats(i) / beats - 1) < 0.002) div = i;
        set(P::lfo(0, P::LfoSync), div >= 0); if (div >= 0) set(P::lfo(0, P::LfoDiv), (float) div); else set(P::lfo(0, P::LfoRate), (float) (1 / seconds));
        out.routes[0] = { SrcLfo1, P::osc(osc - 1, P::OscPos), SrcNone, false }; set(P::amt(0), 1);
    }
    out.name = ! name.empty() ? name : nextName(source);
    t.name = out.name;
    set(P::osc(osc - 1, P::OscPhase), 0); set(P::osc(osc - 1, P::OscPhaseRand), 0);         // waveform and movement in step, as they were recorded
    set(P::osc(osc - 1, P::OscOn), 1); set(P::osc(osc - 1, P::OscOctave), (float) octave); set(P::oscMore(osc - 1, P::OmOwn), 1);
    set(P::glo(P::GloVoiceMode), VmMono);
    const int frames = t.frames, harmonics = t.harmonics;
    out.tables[(size_t) osc - 1] = std::make_shared<const TableData>(std::move(t));
    const std::string text = out.toText();
    std::ofstream o(args[2], std::ios::binary); o << text; o.close();
    if (! o) { std::fprintf(stderr, "cannot write %s\n", args[2].c_str()); return 1; }
    std::printf("%s: %d frames x %d harmonics (up to %.1f kHz) from %.0f ms, oscillator %d, octave %d, %zu KB\n", args[2].c_str(), frames, harmonics, harmonics * hz / 1000, seconds * 1000, osc, octave, text.size() / 1024);
    return 0;
}

static std::string line(int i, float norm) {               // as it would stand in a patch
    const auto& d = paramDef(i); const float v = toPlain(i, norm); char b[64];
    if (d.choices) return d.id + " = " + (*d.choices)[(size_t) std::clamp((int) std::lround(v), 0, (int) d.choices->size() - 1)];
    if (d.curve == Curve::Bool) return d.id + (v >= 0.5f ? " = On" : " = Off");
    std::snprintf(b, sizeof b, "%.6g", (double) v); return d.id + " = " + b;
}

static int serve(const Patch& base, const std::string& text, const std::vector<TimedNote>& notes, double length, double bpm, float wheel, const std::vector<Move>& moves) {
    std::string err;
    for (int i = 0; i < kNumParams; ++i) { const auto& d = paramDef(i); const float n = toNorm(i, base.values[(size_t) i]);
        std::printf("%s\t%.7f\t%d\t%d\t%s\t%s\n", d.id.c_str(), (double) n, d.stepped() ? 1 : 0, d.choices ? (int) d.choices->size() : 0, d.name.c_str(), formatValue(i, base.values[(size_t) i]).c_str()); }
    std::puts(""); std::fflush(stdout);
    for (std::string job; std::getline(std::cin, job);) {
        std::stringstream j(job); std::string what; j >> what;
        if (what == "text") { std::string id; float n = 0; j >> id >> n; const int i = paramIndex(id); std::puts(i < 0 ? "?" : line(i, n).c_str()); std::fflush(stdout); continue; }
        if (what != "render") { std::fprintf(stderr, "unknown job '%s'\n", job.c_str()); return 2; }
        std::string rest, change, more; std::getline(j, rest); std::vector<std::pair<int, float>> at; std::stringstream c(rest);
        while (std::getline(c, change, '\t')) {
            const auto from = change.find_first_not_of(' '); if (from == std::string::npos) continue; change.erase(0, from);
            if (change[0] != '@') { more += "\n" + change; continue; }
            std::stringstream q(change.substr(1)); std::string id; float n = 0; q >> id >> n; const int i = paramIndex(id); if (i < 0) { std::fprintf(stderr, "unknown parameter '%s'\n", id.c_str()); return 2; } at.push_back({ i, n });
        }
        Patch p = base; if (! more.empty() && ! p.fromText(text + more, &err)) { std::fprintf(stderr, "%s", err.c_str()); return 2; }
        for (const auto& [i, n] : at) p.values[(size_t) i] = toPlain(i, std::clamp(n, 0.f, 1.f));
        const auto a = render(p, notes, length, bpm, wheel, false, moves); const auto n = (int32_t) a.l.size(); std::vector<float> o; o.reserve(a.l.size() * 2); for (size_t i = 0; i < a.l.size(); ++i) { o.push_back(a.l[i]); o.push_back(a.r[i]); }
        std::fwrite(&n, 4, 1, stdout); std::fwrite(o.data(), 4, o.size(), stdout); std::fflush(stdout);
    }
    return 0;
}

static bool savePatchFile(const std::string& path, const Patch& p, std::string& err) {
    const std::string text = lab::canonicalPatchText(p);
    std::ofstream o(path, std::ios::binary);
    o << text;
    o.close();
    if (! o) { err = "cannot write patch file '" + path + "'."; return false; }
    return true;
}

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) { std::puts("usage: ichor_render --params [--json] | --edit patch --save out.ichor [--expect id=v] [--set id=v] [--mod-add spec] [--mod-set spec] [--mod-remove spec] | --render patch out.wav [--notes 60,64] [--hold s] [--tail s] [--bpm n] [--vel v] [--wheel v] [--macro n=v] [--seq note@start:length[:vel],...] [--moves file] [--phrase file.json] [--loop beats:times] [--expect id=v] [--set id=v] [--mod-add spec] [--mod-set spec] [--mod-remove spec] [--save out.ichor] | --serve patch [the same options] | --check paths... | --watch paths... | --resample in.ichor|in.wav out.ichor [--osc n] [--note n] [--bpm n] [--beats x] [--skip x] [--frames n] [--vel v] [--wheel v] [--macro n=v] [--sub 1] [--into patch.ichor] [--name \"...\"]"); return 2; }
    if (args[0] == "--params") {
        if (args.size() == 2 && args[1] == "--json") {
            const std::string json = lab::paramsToJson();
            std::fwrite(json.data(), 1, json.size(), stdout);
            return 0;
        }
        if (args.size() > 1) { std::fprintf(stderr, "unknown option '%s' for --params (expected --json or no arguments).\n", args[1].c_str()); return 2; }
        for (int i = 0; i < kNumParams; ++i) { const auto& d = paramDef(i);
            std::printf("%-22s %-26s %s..%s  default %s%s", d.id.c_str(), d.name.c_str(), d.choices ? "" : formatValue(i, d.min).c_str(), d.choices ? "" : formatValue(i, d.max).c_str(), formatValue(i, d.def).c_str(), d.modulatable ? "" : "  [no mod]");
            if (d.choices) { std::printf("  {"); for (size_t k = 0; k < d.choices->size(); ++k) std::printf("%s%s", k ? ", " : "", (*d.choices)[k].c_str()); std::printf("}"); }
            std::puts(""); }
        return 0;
    }
    const bool editing = args[0] == "--edit" && args.size() >= 2;
    const bool serving = args[0] == "--serve" && args.size() >= 2;
    if (editing || serving) args.insert(args.begin() + 2, "-");
    if (editing || serving || (args[0] == "--render" && args.size() >= 3)) {
        std::ifstream rawIn(args[1], std::ios::binary);
        std::stringstream rawStream; rawStream << rawIn.rdbuf();
        if (! rawIn) { std::fprintf(stderr, "cannot read file '%s'.\n", args[1].c_str()); return 1; }
        const std::string rawText = rawStream.str();
        Patch loaded; std::string err;
        if (! loaded.fromText(rawText, &err)) { std::fprintf(stderr, "%s", err.c_str()); return 1; }

        std::vector<int> notes { 60 }; std::vector<TimedNote> n; std::vector<Move> moves;
        double hold = 2, tail = 2, bpm = 120; float vel = 0.8f, wheel = 0; double loop = 0; int passes = 1;
        std::vector<lab::ExpectOp> expects;
        std::vector<lab::EditOp> edits;
        std::vector<std::pair<int, float>> macroOverrides;
        std::string savePath;

        for (size_t i = 3; i < args.size(); i += 2) {
            const auto& k = args[i];
            if (i + 1 >= args.size()) { std::fprintf(stderr, "option '%s' requires a value.\n", k.c_str()); return 2; }
            const auto& v = args[i + 1];
            if (k == "--expect") {
                std::string id, val;
                if (! lab::splitKeyValue(v, id, val, err, "--expect")) { std::fprintf(stderr, "%s\n", err.c_str()); return 2; }
                expects.push_back({ std::move(id), std::move(val) });
            } else if (k == "--set") {
                std::string id, val;
                if (! lab::splitKeyValue(v, id, val, err, "--set")) { std::fprintf(stderr, "%s\n", err.c_str()); return 2; }
                edits.push_back({ lab::EditOp::Kind::Set, std::move(id), std::move(val) });
            } else if (k == "--mod-add") {
                edits.push_back({ lab::EditOp::Kind::ModAdd, {}, v });
            } else if (k == "--mod-set") {
                edits.push_back({ lab::EditOp::Kind::ModSet, {}, v });
            } else if (k == "--mod-remove") {
                edits.push_back({ lab::EditOp::Kind::ModRemove, {}, v });
            } else if (k == "--save") {
                savePath = v;
            } else if (editing) {
                std::fprintf(stderr, "option '%s' is not valid for --edit.\n", k.c_str()); return 2;
            } else if (k == "--notes") {
                notes.clear(); std::stringstream s(v); for (std::string t; std::getline(s, t, ',');) notes.push_back(std::atoi(t.c_str()));
            } else if (k == "--macro") {
                const int m = std::atoi(v.c_str()); const auto eq = v.find('=');
                if (m < 1 || m > kNumMacro || eq == std::string::npos) { std::fputs("--macro wants n=value, n from 1 to 8.\n", stderr); return 2; }
                macroOverrides.push_back({ m - 1, std::clamp((float) std::atof(v.c_str() + eq + 1), 0.f, 1.f) });
            } else if (k == "--seq") {
                std::stringstream s(v);
                for (std::string t; std::getline(s, t, ',');) {
                    int note; double on, len; float vv = -1;
                    if (std::sscanf(t.c_str(), "%d@%lf:%lf:%f", &note, &on, &len, &vv) < 3) { std::fprintf(stderr, "bad --seq entry '%s'.\n", t.c_str()); return 2; }
                    n.push_back({ on, on + len, note, vv });
                }
            } else if (k == "--moves") {
                std::ifstream in(v); if (! in) { std::fprintf(stderr, "cannot read '%s'.\n", v.c_str()); return 1; }
                for (std::string ln; std::getline(in, ln);) {
                    std::stringstream s(ln); double at; std::string id, value;
                    if (! (s >> at >> id) || ! std::getline(s >> std::ws, value)) {
                        if (ln.empty()) continue;
                        std::fprintf(stderr, "--moves wants lines of: seconds id value; not '%s'.\n", ln.c_str()); return 2;
                    }
                    const int idx = id == "bend" ? -1 : (id == "wheel" ? -2 : (id == "pedal" ? -3 : paramIndex(id)));
                    const auto x = idx >= 0 ? parseValue(idx, value) : std::optional<float>((float) std::atof(value.c_str()));
                    if ((idx == -1 && id != "bend") || ! x) { std::fprintf(stderr, "--moves: unknown id or value in '%s'.\n", ln.c_str()); return 2; }
                    moves.push_back({ at, idx, *x });
                }
            } else if (k == "--phrase") {
                std::ifstream in(v, std::ios::binary);
                if (! in) { std::fprintf(stderr, "cannot read phrase file '%s'.\n", v.c_str()); return 1; }
                std::stringstream ps; ps << in.rdbuf();
                lab::PhraseData ph;
                if (! lab::parsePhraseJson(ps.str(), ph, err)) { std::fprintf(stderr, "%s: %s\n", v.c_str(), err.c_str()); return 2; }
                if (ph.hasBpm) bpm = ph.bpm;
                if (ph.hasTail) tail = ph.tail;
                if (ph.hasVel) vel = ph.vel;
                if (ph.hasWheel) wheel = ph.wheel;
                if (ph.hasLoop) { loop = ph.loopBeats; passes = ph.loopPasses; }
                for (const auto& [m, mv] : ph.macros) macroOverrides.push_back({ m, mv });
                for (const auto& pn : ph.notes) n.push_back({ pn.on, pn.off, pn.note, pn.vel });
                for (const auto& pm : ph.moves) moves.push_back({ pm.at, pm.param, pm.value });
            } else if (k == "--loop") {
                if (std::sscanf(v.c_str(), "%lf:%d", &loop, &passes) != 2 || loop <= 0 || passes < 1) { std::fputs("--loop wants beats:times.\n", stderr); return 2; }
            } else if (k == "--hold") { hold = std::atof(v.c_str()); }
            else if (k == "--tail") { tail = std::atof(v.c_str()); }
            else if (k == "--bpm") { bpm = std::atof(v.c_str()); }
            else if (k == "--vel") { vel = (float) std::atof(v.c_str()); }
            else if (k == "--wheel") { wheel = (float) std::atof(v.c_str()); }
            else { std::fprintf(stderr, "unknown option '%s'.\n", k.c_str()); return 2; }
        }

        if (editing && savePath.empty()) { std::fputs("--edit requires --save FILE.\n", stderr); return 2; }

        Patch edited;
        if (! lab::applyEdits(loaded, edited, expects, edits, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }

        if (! savePath.empty()) {
            if (! savePatchFile(savePath, edited, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        }
        if (editing) return 0;

        Patch p = edited;
        for (const auto& [m, mv] : macroOverrides) p.values[(size_t) P::macro(m)] = mv;
        std::stable_sort(moves.begin(), moves.end(), [](const Move& a, const Move& b) { return a.at < b.at; });

        if (n.empty()) for (int x : notes) n.push_back({ 0, hold, x, vel });
        if (loop > 0) { const auto once = n; for (int q = 1; q < passes; ++q) for (auto x : once) { const double by = std::lround(q * loop * 60 / bpm * kSr) / kSr; x.on += by; x.off += by; n.push_back(x); } }
        double end = 0; for (auto& x : n) { end = std::max(end, x.off); if (x.vel < 0) x.vel = vel; }
        if (serving) {
            const bool modified = ! edits.empty() || ! macroOverrides.empty();
            return serve(p, modified ? lab::canonicalPatchText(p) : rawText, n, end + tail, bpm, wheel, moves);
        }
        const auto a = render(p, n, end + tail, bpm, wheel, false, moves, loop);
        if (! writeWav(args[2], a)) { std::fprintf(stderr, "cannot write '%s'.\n", args[2].c_str()); return 1; }
        std::printf("%s: %.1f%% of realtime, limiter %.1f dB\n", args[2].c_str(), a.cpu * 100, gainToDb(a.minLimiter));
        return 0;
    }
    if (args[0] == "--resample" && args.size() >= 3) return resample(args);
    std::vector<fs::path> files;
    if (args[0] == "--check" || args[0] == "--watch") {
        for (size_t i = 1; i < args.size(); ++i) { if (fs::is_directory(args[i])) { for (auto& e : fs::recursive_directory_iterator(args[i])) if (e.path().extension() == ".ichor") files.push_back(e.path()); } else files.push_back(args[i]); }
        std::sort(files.begin(), files.end());
    }
    if (args[0] == "--watch") {
        int differ = 0; double off = 0, on = 0;
        for (auto& f : files) {
            Patch p; std::string err; if (! load(f, p, err)) { std::fprintf(stderr, "%s", err.c_str()); return 1; }
            const std::vector<TimedNote> n { { 0, 1.0, 48, 0.8f }, { 0.25, 1.2, 55, 0.6f }, { 0.5, 1.4, 63, 1.f } };
            double best[2] { 1e9, 1e9 }; Audio a[2];
            for (int k = 0; k < 6; ++k) { a[k % 2] = render(p, n, 2.4, 120, 0.3f, k % 2 == 1); best[k % 2] = std::min(best[k % 2], a[k % 2].cpu); }
            const bool same = a[0].l == a[1].l && a[0].r == a[1].r;
            differ += ! same; off += best[0]; on += best[1];
            if (! same || files.size() < 10) std::printf("%-28s %5.2f%% -> %5.2f%%  %s\n", p.name.c_str(), best[0] * 100, best[1] * 100, same ? "identical" : "DIFFERENT");
        }
        std::printf("%zu patches, %d differ; cpu without %.3f%%, with probe %.3f%%\n", files.size(), differ, 100 * off / (double) files.size(), 100 * on / (double) files.size());
        return differ != 0;
    }
    if (args[0] == "--check") {
        std::vector<Report> r(files.size()); std::atomic<size_t> next { 0 }; std::vector<std::thread> pool;
        for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() / 2); ++i) pool.emplace_back([&] { for (size_t k; (k = next++) < files.size();) r[k] = analyse(files[k]); });
        for (auto& t : pool) t.join();
        std::printf("%-6s %-24s %6s %6s %8s %5s %5s %6s %5s  %-28s %s\n", "cat", "name", "peak", "LUFS", "centroid", "low%", "tail", "stereo", "cpu%", "nearest (dB rms)", "flags");
        int bad = 0;
        for (size_t i = 0; i < r.size(); ++i) {
            double best = 1e9; size_t who = i;
            for (size_t j = 0; j < r.size(); ++j) if (j != i) { double d = 0; for (size_t k = 0; k < r[i].print.size(); ++k) d += std::pow((double) r[i].print[k] - (double) r[j].print[k], 2.0); d = std::sqrt(d / (double) r[i].print.size()); if (d < best) { best = d; who = j; } }
            if (who != i && best < 2.0) { r[i].flags += (r[i].flags.empty() ? "" : "; ") + std::string("near-duplicate"); r[i].bad = true; }
            for (size_t j = 0; j < i; ++j) if (r[j].name == r[i].name) { r[i].flags += "; duplicate name"; r[i].bad = true; }
            bad += r[i].bad;
            std::printf("%-6s %-24s %6.1f %6.1f %8.0f %5.0f %5.1f %6.2f %5.1f  %-28s %s%s\n", r[i].cat.c_str(), r[i].name.c_str(), r[i].peak, r[i].loud, r[i].centroid, r[i].low, r[i].tail, r[i].corr, r[i].cpu,
                        who == i ? "-" : (r[who].name.substr(0, 20) + " " + std::to_string(best).substr(0, 4)).c_str(), r[i].bad ? "!! " : "", r[i].flags.c_str());
        }
        std::printf("%zu patches, %d with problems\n", r.size(), bad);
        return bad != 0;
    }
    std::fputs("unknown arguments\n", stderr);
    return 2;
}
