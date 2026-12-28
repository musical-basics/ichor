// ichor_render: plays patches through the real engine offline.
//   --params                         list every parameter id, range, default, unit
//   --render patch out.wav [opts]    --notes 60,64,67  --hold 2.0  --tail 2.0  --bpm 120  --vel 0.8  --wheel 0.0  --macro 1=0.8 (repeatable)
//                                    --seq 36@0:0.4,48@0.5:0.4:1.0   timed notes instead of a chord: note@start:length[:velocity], in seconds
//   --watch file-or-dir ...         renders each patch with and without the visualisation probe: must be bit-identical; prints the cost
//   --check file-or-dir ...          render each patch's category phrase, print measurements, flag problems
#include "dsp/Engine.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

using namespace ichor;
namespace fs = std::filesystem;
constexpr double kSr = 48000;

struct Audio { std::vector<float> l, r; double seconds = 0, cpu = 0; float minLimiter = 1; bool finite = true; };
struct TimedNote { double on, off; int note; float vel; };

static bool load(const fs::path& f, Patch& p, std::string& err) {
    std::ifstream in(f, std::ios::binary); std::stringstream s; s << in.rdbuf();
    if (! in) { err = "cannot read file\n"; return false; }
    return p.fromText(s.str(), &err);
}

static Audio render(const Patch& p, const std::vector<TimedNote>& notes, double length, double bpm, float wheel = 0, bool watched = false) {
    auto e = std::make_unique<Engine>();
    e->prepare(kSr); e->loadPatch(p);
    if (watched) e->watch();
    Audio a; const int total = (int) (length * kSr), block = 256;
    a.l.assign((size_t) total, 0); a.r = a.l; a.seconds = length;
    struct Ev { int t; NoteEvent e; };
    std::vector<Ev> evs { { 0, { 0, NoteEvent::ModWheel, 0, wheel } } };
    for (auto& n : notes) { evs.push_back({ (int) (n.on * kSr), { 0, NoteEvent::On, n.note, n.vel } }); evs.push_back({ (int) (n.off * kSr), { 0, NoteEvent::Off, n.note, 0 } }); }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& x, const Ev& y) { return x.t != y.t ? x.t < y.t : x.e.type == NoteEvent::Off && y.e.type == NoteEvent::On; });
    size_t k = 0; auto list = std::make_unique<EventList>(); Transport t; t.bpm = bpm; t.playing = true;
    const auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < total; pos += block) {
        const int n = std::min(block, total - pos);
        list->clear();
        while (k < evs.size() && evs[k].t < pos + n) { auto x = evs[k++]; x.e.offset = x.t - pos; list->push(x.e); }
        t.ppq = pos / kSr * bpm / 60.0;
        e->process(a.l.data() + pos, a.r.data() + pos, n, *list, t);
        a.minLimiter = std::min(a.minLimiter, e->ui.limiterGain.load());
    }
    a.cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / length;
    for (size_t i = 0; i < a.l.size(); ++i) if (! std::isfinite(a.l[i] + a.r[i])) a.finite = false;
    return a;
}

static void writeWav(const fs::path& f, const Audio& a) {
    std::ofstream o(f, std::ios::binary);
    auto u32 = [&](uint32_t v) { o.write((char*) &v, 4); }; auto u16 = [&](uint16_t v) { o.write((char*) &v, 2); };
    const uint32_t bytes = (uint32_t) a.l.size() * 6;
    o << "RIFF"; u32(36 + bytes); o << "WAVEfmt "; u32(16); u16(1); u16(2); u32((uint32_t) kSr); u32((uint32_t) kSr * 6); u16(6); u16(24); o << "data"; u32(bytes);
    for (size_t i = 0; i < a.l.size(); ++i) for (float s : { a.l[i], a.r[i] }) { const int v = (int) std::lround(std::clamp(s, -1.f, 1.f) * 8388607.f); o.write((const char*) &v, 3); }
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

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) { std::puts("usage: ichor_render --params | --render patch out.wav [--notes 60,64] [--hold s] [--tail s] [--bpm n] [--vel v] [--wheel v] [--macro n=v] [--seq note@start:length[:vel],...] | --check paths... | --watch paths..."); return 2; }
    if (args[0] == "--params") {
        for (int i = 0; i < kNumParams; ++i) { const auto& d = paramDef(i);
            std::printf("%-22s %-26s %s..%s  default %s%s", d.id.c_str(), d.name.c_str(), d.choices ? "" : formatValue(i, d.min).c_str(), d.choices ? "" : formatValue(i, d.max).c_str(), formatValue(i, d.def).c_str(), d.modulatable ? "" : "  [no mod]");
            if (d.choices) { std::printf("  {"); for (size_t k = 0; k < d.choices->size(); ++k) std::printf("%s%s", k ? ", " : "", (*d.choices)[k].c_str()); std::printf("}"); }
            std::puts(""); }
        return 0;
    }
    if (args[0] == "--render" && args.size() >= 3) {
        Patch p; std::string err; if (! load(args[1], p, err)) { std::fprintf(stderr, "%s", err.c_str()); return 1; }
        std::vector<int> notes { 60 }; std::vector<TimedNote> n; double hold = 2, tail = 2, bpm = 120; float vel = 0.8f, wheel = 0;
        for (size_t i = 3; i + 1 < args.size(); i += 2) { const auto& k = args[i]; const auto& v = args[i + 1];
            if (k == "--notes") { notes.clear(); std::stringstream s(v); for (std::string t; std::getline(s, t, ',');) notes.push_back(std::atoi(t.c_str())); }
            else if (k == "--macro") { const int m = std::atoi(v.c_str()); const auto eq = v.find('='); if (m < 1 || m > kNumMacro || eq == std::string::npos) { std::fputs("--macro wants n=value, n from 1 to 8\n", stderr); return 2; } p.values[(size_t) P::macro(m - 1)] = std::clamp((float) std::atof(v.c_str() + eq + 1), 0.f, 1.f); }
            else if (k == "--seq") { std::stringstream s(v); for (std::string t; std::getline(s, t, ',');) { int note; double on, len; float vv = -1; if (std::sscanf(t.c_str(), "%d@%lf:%lf:%f", &note, &on, &len, &vv) < 3) { std::fprintf(stderr, "bad --seq entry '%s'\n", t.c_str()); return 2; } n.push_back({ on, on + len, note, vv }); } }
            else if (k == "--hold") hold = std::atof(v.c_str()); else if (k == "--tail") tail = std::atof(v.c_str()); else if (k == "--bpm") bpm = std::atof(v.c_str());
            else if (k == "--vel") vel = (float) std::atof(v.c_str()); else if (k == "--wheel") wheel = (float) std::atof(v.c_str()); }
        if (n.empty()) for (int x : notes) n.push_back({ 0, hold, x, vel });
        double end = 0; for (auto& x : n) { end = std::max(end, x.off); if (x.vel < 0) x.vel = vel; }
        const auto a = render(p, n, end + tail, bpm, wheel); writeWav(args[2], a);
        std::printf("%s: %.1f%% of realtime, limiter %.1f dB\n", args[2].c_str(), a.cpu * 100, gainToDb(a.minLimiter));
        return 0;
    }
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
