#include "FreezeBench.h"

#include <EGL/egl.h>
#include <GLES3/gl31.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <thread>
#include <vector>

#include "Freeze.h"
#include "capture/multiframe/frame_sr/FrameSr.h"
#include "geometry/CfaPattern.h"
#include "imaging/RawSnapshot.h"

namespace rawrcam::bench {
namespace {
using namespace rawr::mfsr;

double now() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Variant {
    unsigned flags;
    const char* name;
    bool exact;  // must match the control output bit for bit
};
constexpr unsigned kExactAll = kFreezeCfaOutput | kFreezeCompactTap | kFreezeAsyncReadback;
constexpr unsigned kMixedAll = kFreezeCfaOutput | kFreezeMixedTap | kFreezeAsyncReadback;
// One change at a time against the control, then the combinations.
constexpr Variant kVariants[] = {
    {kFreezeControl, "control", true},
    {kFreezeReuseBuffers, "reuse_buffers", true},
    {kFreezeCfaOutput, "cfa_output", true},
    {kFreezeCompactTap, "compact_tap", true},
    {kFreezeAsyncReadback, "async_readback", true},
    {kFreezeSmallTiles, "small_tiles", true},
    {kFreezeMixedTap, "mixed_tap", false},
    {kExactAll, "exact_combined", true},
    {kExactAll | kFreezeSmallTiles, "exact_small", true},
    {kMixedAll, "mixed_combined", false},
};

class Json {
    std::ostringstream s;
    bool first = true;
    Json& key(const char* k) {
        s << (first ? "{\"" : ",\"") << k << "\":";
        first = false;
        return *this;
    }
public:
    explicit Json(const char* type) { add("type", type); }
    Json& add(const char* k, const std::string& v) {
        key(k);
        s << '"';
        for (char c : v)
            if (c == '"' || c == '\\') s << '\\' << c;
            else if (static_cast<unsigned char>(c) >= 32) s << c;
        s << '"';
        return *this;
    }
    Json& add(const char* k, const char* v) { return add(k, std::string(v ? v : "")); }
    Json& add(const char* k, bool v) { key(k); s << (v ? "true" : "false"); return *this; }
    Json& add(const char* k, double v) {
        key(k);
        if (std::isfinite(v)) s << v; else s << "null";
        return *this;
    }
    Json& add(const char* k, int v) { key(k); s << v; return *this; }
    Json& add(const char* k, unsigned v) { key(k); s << v; return *this; }
    Json& add(const char* k, unsigned long v) { key(k); s << v; return *this; }
    Json& add(const char* k, unsigned long long v) { key(k); s << v; return *this; }
    Json& stats(const FreezeStats& t) {
        return add("compile_ms", t.compileMs).add("pack_ms", t.packMs).add("upload_ms", t.uploadMs)
            .add("submit_ms", t.submitMs).add("wait_ms", t.waitMs).add("readback_ms", t.readbackMs)
            .add("check_ms", t.checkMs).add("gpu_total_ms", t.totalMs).add("tiles", t.tiles)
            .add("upload_bytes", t.uploadBytes).add("tap_bytes_logical", t.tapBytes)
            .add("readback_bytes", t.readbackBytes).add("gpu_buffer_bytes_peak", t.peakBufferBytes);
    }
    std::string str() const { return s.str() + "}"; }
};

long statusKiB(const char* field) {
    FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256];
    long value = -1;
    const size_t n = std::strlen(field);
    while (std::fgets(line, sizeof line, f))
        if (!std::strncmp(line, field, n)) std::sscanf(line + n, "%ld", &value);
    std::fclose(f);
    return value;
}
long availableMiB() {
    FILE* f = std::fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[256];
    long value = -1;
    while (std::fgets(line, sizeof line, f))
        if (std::sscanf(line, "MemAvailable: %ld kB", &value) == 1) break;
    std::fclose(f);
    return value < 0 ? -1 : value / 1024;
}
// Restarts the VmHWM peak counter. Not permitted everywhere.
bool resetPeak() {
    FILE* f = std::fopen("/proc/self/clear_refs", "w");
    if (!f) return false;
    bool ok = std::fputs("5", f) >= 0;
    return std::fclose(f) == 0 && ok;
}

class Context {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
public:
    std::string failure, mode;
    bool start() {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) {
            failure = "EGL display unavailable";
            return false;
        }
        const EGLint attrs[] = {EGL_RENDERABLE_TYPE, 0x40 /* ES3 */, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
        EGLConfig config{};
        EGLint n = 0;
        if (!eglChooseConfig(display, attrs, &config, 1, &n) || n != 1) {
            failure = "no ES 3 pbuffer config";
            return false;
        }
        const EGLint version[] = {0x3098 /* major */, 3, 0x30FB /* minor */, 1, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
        if (context == EGL_NO_CONTEXT) {
            failure = "cannot create an ES 3.1 context";
            return false;
        }
        const char* extensions = eglQueryString(display, EGL_EXTENSIONS);
        if (extensions && std::strstr(extensions, "EGL_KHR_surfaceless_context") &&
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
            mode = "surfaceless";
        } else {
            const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
            surface = eglCreatePbufferSurface(display, config, size);
            if (surface == EGL_NO_SURFACE || !eglMakeCurrent(display, surface, surface, context)) {
                failure = "cannot make the context current";
                return false;
            }
            mode = "pbuffer";
        }
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (major * 10 + minor < 31) {
            failure = "GL version below ES 3.1";
            return false;
        }
        return true;
    }
    ~Context() {
        if (display == EGL_NO_DISPLAY) return;
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
        if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        eglReleaseThread();
#ifndef __ANDROID__
        eglTerminate(display);  // Android shares the display with the app's own renderer.
#endif
    }
};

// Deterministic on every platform: integer hash, then cubic value noise.
uint32_t hash(uint32_t x, uint32_t y, uint32_t z) {
    uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ z * 0xcb1ab31fu;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    return h ^ (h >> 15);
}
float lattice(float x, float y, uint32_t seed) {
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    float tx = x - ix, ty = y - iy;
    tx = tx * tx * (3 - 2 * tx);
    ty = ty * ty * (3 - 2 * ty);
    auto at = [&](int i, int j) { return float(hash(uint32_t(i), uint32_t(j), seed) >> 16) / 65535.f; };
    const float a = at(ix, iy) + tx * (at(ix + 1, iy) - at(ix, iy));
    const float b = at(ix, iy + 1) + tx * (at(ix + 1, iy + 1) - at(ix, iy + 1));
    return a + ty * (b - a);
}
float scene(float x, float y) {
    return .12f + .3f * lattice(x / 37.f, y / 37.f, 1) + .22f * lattice(x / 9.f, y / 9.f, 2) +
           .16f * lattice(x / 3.1f, y / 3.1f, 3);
}
constexpr float kShot = .0002f, kRead = 1e-6f;
// Subpixel shifts from a low-discrepancy sequence, up to one pixel. The range
// matters: it gives phase coverage above 0.75 for 12, 24 and 30 frames.
Offset shiftOf(int i) {
    auto fraction = [](double v) { return v - std::floor(v); };
    if (!i) return {};
    return {float(fraction(i * .7548776662466927) * 2 - 1), float(fraction(i * .5698402909980532) * 2 - 1)};
}
float noisy(int x, int y, int frame) {
    const Offset d = shiftOf(frame);
    const float v = scene(x + d.x + 8, y + d.y + 8);
    const float a = float(hash(uint32_t(x), uint32_t(y), 100u + frame) >> 16) / 65535.f;
    const float b = float(hash(uint32_t(x), uint32_t(y), 700u + frame) >> 16) / 65535.f;
    return v + (a + b - 1) * std::sqrt(6 * (kShot * v + kRead));
}
template <class F>
void parallel(int rows, F&& work) {
    const int threads = std::clamp(int(std::thread::hardware_concurrency()), 1, 6);
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t)
        pool.emplace_back([&, t] {
            for (int y = t; y < rows; y += threads) work(y);
        });
    for (auto& t : pool) t.join();
}

struct Burst {
    std::vector<std::vector<float>> planes;
    Alignment aligned;
};
// Small synthetic case with mesh, motion and a rejected frame, as freeze_test.
Burst smallBurst(Size s, int count) {
    Burst b;
    std::mt19937 gen(190);
    b.planes.assign(count, std::vector<float>(size_t(s.w) * s.h));
    for (int i = 0; i < count; ++i) {
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) {
                float v = .36f + .15f * std::sin(.19f * x + .08f * y) + .07f * ((x & 1) - (y & 1));
                if (y < s.h / 4) v = .12f;
                if (x > s.w * 5 / 8 + i % 7 && x < s.w * 4 / 5 + i % 7 && y > s.h * 3 / 8) v = .75f;
                b.planes[i][size_t(y) * s.w + x] = v + float(int(gen() % 201) - 100) * .00015f;
            }
        Frame f{b.planes[i]};
        if (i) {
            f.dx = float(int(gen() % 151) - 75) * .07f;
            f.dy = float(int(gen() % 151) - 75) * .05f;
            f.mesh = {3, 3, {}};
            for (int k = 0; k < 9; ++k) f.mesh.residual.push_back({.025f * k, -.017f * k});
            f.sharpness = .7f + .01f * (i % 25);
        }
        f.noise.iso = 800;
        f.noise.shot = {.0002f, .0003f, .0004f, .0005f};
        f.noise.read.fill(1.e-6f);
        if (i == 3) f.quality = 0;
        b.aligned.frames.push_back(f);
    }
    return b;
}

// One value per output CFA site, whatever the layout the variant returns.
bool renderSites(Freeze& gpu, Size s, Bayer phase, Scale scale, const Alignment& a, std::vector<float>& sites,
                 FreezeStats* stats, std::vector<std::array<float, 4>>* rgba = nullptr,
                 const std::atomic<bool>* cancel = nullptr) {
    const Size out = outputSize(s, scale);
    if (gpu.variant() & kFreezeCfaOutput) return gpu.renderCfa(s, phase, scale, a, sites, cancel, stats);
    std::vector<std::array<float, 4>> full;
    if (!gpu.render(s, phase, scale, a, full, cancel, stats)) return false;
    sites.resize(size_t(out.w) * out.h);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const int k = (2 * (y & 1) + (x & 1)) ^ int(phase);
            sites[size_t(y) * out.w + x] = full[size_t(y) * out.w + x][(k >> 1) + (k & 1)];
        }
    if (rgba) rgba->swap(full);
    return true;
}
double largestDifference(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size()) return 1e9;
    double peak = 0;
    for (size_t i = 0; i < a.size(); ++i) peak = std::max(peak, std::abs(double(a[i]) - b[i]));
    return peak;
}
struct CpuError {
    double rmse{}, peak{}, support{}, ms{};
    size_t rows{};
};
// Compares with the CPU reference on evenly spread output rows.
bool cpuError(Size s, Bayer phase, Scale scale, const Alignment& a, const std::vector<float>& sites,
              const std::vector<std::array<float, 4>>* rgba, int wantedRows, CpuError& e) {
    const Size out = outputSize(s, scale);
    std::vector<Pixel> row(out.w);
    double squares = 0;
    size_t values = 0;
    const int rows = std::min(wantedRows, out.h);
    const double start = now();
    for (int r = 0; r < rows; ++r) {
        // Alternate parity so that all four CFA sites are covered.
        const int y = std::clamp(int((r + .5) * out.h / rows) / 2 * 2 + (r & 1), 0, out.h - 1);
        if (!reconstructRow(s, phase, a.frames, scale, Blend::Freeze, .004f, y, row, a.anchor)) return false;
        for (int x = 0; x < out.w; ++x) {
            const size_t i = size_t(y) * out.w + x;
            const int k = (2 * (y & 1) + (x & 1)) ^ int(phase);
            const int c = (k >> 1) + (k & 1);
            const double d = std::abs(double(sites[i]) - row[x].linear[c]);
            squares += d * d;
            e.peak = std::max(e.peak, d);
            ++values;
            if (rgba) e.support = std::max(e.support, std::abs(double((*rgba)[i][3]) - row[x].support));
        }
    }
    e.ms = now() - start;
    e.rows = rows;
    e.rmse = std::sqrt(squares / std::max<size_t>(values, 1));
    return true;
}
// The Stage 19 engineering gates, not a claim about perceived quality.
bool withinGates(const CpuError& e) { return e.rmse < 1e-4 && e.peak < .002 && e.support < .002; }

struct Runner {
    const Options& o;
    std::ostringstream summary{};
    bool passed = true;

    bool stopped() const { return o.cancel && o.cancel->load(std::memory_order_relaxed); }
    int thermal() const { return o.thermal ? o.thermal() : -1; }
    void record(const Json& j) {
        if (o.record) o.record(j.str());
    }
    void say(const std::string& line) {
        if (o.say) o.say(line);
    }
    void note(const std::string& line) {
        summary << line << '\n';
        say(line);
    }
    void fail(const std::string& line) {
        passed = false;
        note("FAIL " + line);
    }

    // Parity against the CPU and the negative cases. A variant which fails here
    // is not timed.
    std::vector<Variant> parity() {
        const Size s{90, 70};
        auto burst = smallBurst(s, 30);
        std::vector<std::vector<float>> control;
        std::vector<Variant> usable;
        say("parity and failure cases...");
        for (const auto& v : kVariants) {
            if (stopped()) break;
            Freeze gpu(v.flags);
            if (!gpu.ready()) {
                record(Json("parity").add("variant", v.name).add("available", false).add("log", gpu.error()));
                fail(std::string(v.name) + ": shader did not compile or link: " + gpu.error());
                if (!v.flags) break;
                continue;
            }
            CpuError worst{};
            double toControl = 0;
            bool ok = true;
            size_t index = 0;
            std::vector<float> sites;
            for (int n : {4, 12, 30})
                for (int k = 0; k < 3 && ok; ++k) {
                    Alignment a = burst.aligned;
                    a.frames.resize(n);
                    a.anchor = k == 1 ? 1 : 0;
                    const Bayer phase = Bayer((n / 2 + k) % 4);
                    std::vector<std::array<float, 4>> rgba;
                    CpuError e{};
                    ok = renderSites(gpu, s, phase, Scale(k), a, sites, nullptr, &rgba) &&
                         cpuError(s, phase, Scale(k), a, sites, rgba.empty() ? nullptr : &rgba, 1 << 20, e);
                    if (!ok) break;
                    if (!v.flags) control.push_back(sites);
                    toControl = std::max(toControl, largestDifference(sites, control[index++]));
                    worst.rmse = std::max(worst.rmse, e.rmse);
                    worst.peak = std::max(worst.peak, e.peak);
                    worst.support = std::max(worst.support, e.support);
                }
            ok = ok && withinGates(worst);
            const bool identical = toControl == 0;
            // A driver may not reproduce bit identity between shader layouts.
            record(Json("parity").add("variant", v.name).add("available", true).add("rmse", worst.rmse)
                       .add("peak", worst.peak).add("support_delta", worst.support).add("max_delta_control", toControl)
                       .add("expected_exact", v.exact).add("identical_to_control", identical).add("pass", ok));
            if (v.exact && ok && !identical)
                note(std::string("NOTE ") + v.name + " is within gates but not bit exact on this GPU, peak " +
                     std::to_string(toControl));
            if (!ok) {
                fail(std::string(v.name) + ": outside the CPU parity gates");
                if (!v.flags) break;
                continue;
            }

            // Declines keep the previous output, and the next call still works.
            const std::vector<float> before = sites;
            std::vector<float> target = before;
            auto declines = [&](const Alignment& a, const std::atomic<bool>* cancel) {
                return !renderSites(gpu, s, Bayer::BGGR, Scale::Double, a, target, nullptr, nullptr, cancel) &&
                       target == before;
            };
            const std::atomic<bool> stop{true};
            Alignment invalid = burst.aligned;
            invalid.frames[1].mesh.residual[0].x = 3.f;
            Alignment empty = burst.aligned;
            for (auto& f : empty.frames) {
                f.quality = 0;
                f.mesh = {};
            }
            Alignment unprofiled = burst.aligned;
            unprofiled.frames[0].noise = {};
            const bool cancelled = declines(burst.aligned, &stop), mesh = declines(invalid, nullptr),
                       support = declines(empty, nullptr), noise = declines(unprofiled, nullptr);
            const bool recovers = renderSites(gpu, s, Bayer::BGGR, Scale::Double, burst.aligned, target, nullptr);
            const bool all = cancelled && mesh && support && noise && recovers;
            record(Json("negative").add("variant", v.name).add("cancelled", cancelled).add("invalid_mesh", mesh)
                       .add("empty_support", support).add("missing_noise", noise).add("recovers", recovers)
                       .add("pass", all));
            if (!all) {
                fail(std::string(v.name) + ": a failure case published output or did not recover");
                continue;
            }
            usable.push_back(v);
        }
        note("parity: " + std::to_string(usable.size()) + "/" + std::to_string(std::size(kVariants)) +
             " variants pass CPU gates and failure cases");
        return usable;
    }

    // Cancel while tiles are in flight, then render again with the same object.
    void cancellation(const Burst& burst, Size s, const std::vector<Variant>& usable) {
        for (const auto& v : usable) {
            if (v.flags != kFreezeControl && v.flags != kExactAll) continue;
            Freeze gpu(v.flags);
            std::vector<float> sites;
            FreezeStats stats{};
            if (!renderSites(gpu, s, Bayer::BGGR, Scale::Double, burst.aligned, sites, &stats)) continue;
            const std::vector<float> before = sites;
            std::atomic<bool> flag{false};
            double requested = 0;
            std::thread trigger([&] {
                std::this_thread::sleep_for(std::chrono::microseconds(int64_t(stats.totalMs * 300)));
                requested = now();
                flag = true;
            });
            const bool done = renderSites(gpu, s, Bayer::BGGR, Scale::Double, burst.aligned, sites, nullptr, nullptr, &flag);
            const double returned = now();
            trigger.join();
            const bool clean = done || sites == before;
            const bool recovers = renderSites(gpu, s, Bayer::BGGR, Scale::Double, burst.aligned, sites, nullptr) &&
                                  sites == before;
            record(Json("cancel").add("variant", v.name).add("finished_before_cancel", done)
                       .add("latency_ms", done ? -1. : returned - requested).add("no_partial_output", clean)
                       .add("recovers", recovers));
            if (!clean || !recovers) fail(std::string(v.name) + ": mid-run cancellation");
        }
    }

    // A real registration, then a limited output region with every variant.
    void region(const std::vector<Variant>& usable) {
        const Size s{1024, 768};
        Burst burst;
        constexpr int maxCount = 30;
        burst.planes.assign(maxCount, std::vector<float>(size_t(s.w) * s.h));
        parallel(maxCount, [&](int i) {
            for (int y = 0; y < s.h; ++y)
                for (int x = 0; x < s.w; ++x) burst.planes[i][size_t(y) * s.w + x] = noisy(x, y, i);
        });
        for (int count : {12, 30}) {
            if (stopped()) return;
            std::vector<Frame> frames;
            for (int i = 0; i < count; ++i) {
                Frame f{burst.planes[i]};
                f.noise.iso = 800;
                f.noise.shot.fill(kShot);
                f.noise.read.fill(kRead);
                frames.push_back(f);
            }
            double start = now();
            if (!alignBurst(s, Bayer::BGGR, frames, burst.aligned, 0, {53, 1, {4080, 3060}})) {
                fail("region: registration failed");
                return;
            }
            const double alignMs = now() - start;
            const Decision d = assess(burst.aligned, Scale::Double);
            record(Json("align").add("width", s.w).add("height", s.h).add("frames", count).add("usable", d.usable)
                       .add("effective", d.effective).add("coverage", d.coverage).add("align_ms", alignMs));
            say("region 1024x768 to 2048x1536, " + std::to_string(count) + " frames...");

            std::map<unsigned, std::unique_ptr<Freeze>> devices;
            std::map<unsigned, std::vector<double>> times;
            std::map<unsigned, FreezeStats> last;
            std::map<unsigned, double> toControl, cpuPeak, cpuRmse;
            std::vector<float> control;
            // Round robin spreads thermal drift over the variants. Round 0 is cold.
            for (int sample = 0; sample <= o.samples && !stopped(); ++sample)
                for (const auto& v : usable) {
                    if (stopped()) break;
                    auto& gpu = devices[v.flags];
                    if (!gpu) gpu = std::make_unique<Freeze>(v.flags);
                    std::vector<float> sites;
                    std::vector<std::array<float, 4>> rgba;
                    FreezeStats stats{};
                    const bool ok = renderSites(*gpu, s, Bayer::BGGR, Scale::Double, burst.aligned, sites, &stats, &rgba);
                    if (!ok) {
                        fail(std::string(v.name) + ": region render failed");
                        continue;
                    }
                    if (!v.flags && control.empty()) control = sites;
                    const double delta = largestDifference(sites, control);
                    toControl[v.flags] = std::max(toControl[v.flags], delta);
                    Json j("region");
                    j.add("variant", v.name).add("frames", count).add("sample", sample).add("cold", sample == 0)
                        .add("max_delta_control", delta).add("thermal", thermal()).stats(stats);
                    if (!sample) {
                        CpuError e{};
                        if (cpuError(s, Bayer::BGGR, Scale::Double, burst.aligned, sites,
                                     rgba.empty() ? nullptr : &rgba, 24, e)) {
                            j.add("cpu_rows", e.rows).add("cpu_rows_ms", e.ms).add("cpu_rmse", e.rmse)
                                .add("cpu_peak", e.peak).add("cpu_support_delta", e.support);
                            cpuPeak[v.flags] = e.peak;
                            cpuRmse[v.flags] = e.rmse;
                            if (!withinGates(e)) fail(std::string(v.name) + ": region outside the CPU parity gates");
                        }
                    } else {
                        times[v.flags].push_back(stats.totalMs);
                        last[v.flags] = stats;
                    }
                    record(j);
                }
            note("region " + std::to_string(count) + " frames (" + std::to_string(d.usable) + " usable), GPU ms:");
            note("  variant          median    min     max  pack+upload  wait  read  peakMiB  dControl  cpuRMS");
            for (const auto& v : usable) {
                auto t = times[v.flags];
                if (t.empty()) continue;
                std::sort(t.begin(), t.end());
                const auto& st = last[v.flags];
                char line[200];
                std::snprintf(line, sizeof line, "  %-15s %7.0f %6.0f %7.0f %12.0f %5.0f %5.0f %8.1f %9.2g %7.2g",
                              v.name, t[t.size() / 2], t.front(), t.back(), st.packMs + st.uploadMs, st.waitMs,
                              st.readbackMs, st.peakBufferBytes / 1048576., toControl[v.flags], cpuRmse[v.flags]);
                note(line);
            }
            if (count == 30) cancellation(burst, s, usable);
        }
    }

    // The whole adapter on a 12 MP RAW16 burst: registration to output mosaic.
    void full(const std::vector<Variant>& usable) {
        constexpr unsigned w = 4080, h = 3060, cfa = 3;
        constexpr float black = 64, white = 4095;
        auto has = [&](unsigned flags) {
            return std::any_of(usable.begin(), usable.end(), [&](const Variant& v) { return v.flags == flags; });
        };
        std::vector<Variant> chosen;
        for (const auto& v : usable)
            if (!v.flags || v.flags == kExactAll || v.flags == kMixedAll) chosen.push_back(v);
        if (!has(kFreezeControl)) return;

        std::vector<std::unique_ptr<imaging::RawSnapshot>> burst;
        auto extend = [&](size_t count) {
            while (burst.size() < count && !stopped()) {
                const int i = int(burst.size());
                auto raw = std::make_unique<imaging::RawSnapshot>();
                raw->width = w;
                raw->height = h;
                raw->packedRowStrideBytes = w * 2;
                raw->raw16.resize(size_t(w) * h * 2);
                auto& m = raw->metadata;
                m.exposureTimeNs = 8000000;
                m.sensitivity = 800;
                m.blackLevelPhysicalRggb = {black, black, black, black};
                m.effectiveWhiteLevel = white;
                for (int c = 0; c < 4; ++c) {
                    m.sensorNoiseProfile.push_back(kShot);
                    m.sensorNoiseProfile.push_back(kRead);
                }
                parallel(int(h), [&](int y) {
                    for (unsigned x = 0; x < w; ++x) {
                        const int code = int(std::clamp(black + (white - black) * noisy(int(x), y, i), 0.f, white) + .5f);
                        const size_t p = 2 * (size_t(y) * w + x);
                        raw->raw16[p] = uint8_t(code);
                        raw->raw16[p + 1] = uint8_t(code >> 8);
                    }
                });
                burst.push_back(std::move(raw));
            }
        };
        auto merge = [&](int count, unsigned scaleX2, bool gpu, unsigned flags, frame_sr::Result& out, FreezeStats* stats) {
            frame_sr::Request r;
            for (int i = 0; i < count; ++i) r.frames.push_back(burst[i].get());
            r.cfa = cfa;
            r.scaleX2 = scaleX2;
            r.equivalentMm = 53;
            r.ordinaryBayer = true;
            r.useGles = gpu;
            r.glesVariant = flags;
            r.glesStats = stats;
            r.cancel = o.cancel;
            return frame_sr::merge(r, out);
        };
        for (int count : {12, 24, 30}) {
            for (unsigned scaleX2 : {4u, 3u}) {
                if (stopped()) return;
                const std::string label = std::to_string(count) + " frames " + (scaleX2 == 4 ? "2x" : "1.5x");
                // Sensor codes, the adapter's float planes, candidate and margin.
                const long needMiB = count * 24 + count * (scaleX2 == 4 ? 12 : 22) + 1200;
                const long free = availableMiB() + statusKiB("VmRSS:") / 1024;
                if (free > 0 && free < needMiB) {
                    record(Json("skipped").add("case", label).add("need_mib", double(needMiB)).add("free_mib", double(free)));
                    note("skip " + label + ": not enough free memory");
                    continue;
                }
                say("full size " + label + ": preparing frames...");
                extend(count);
                if (stopped()) return;
                std::vector<uint8_t> control;
                std::map<unsigned, std::vector<double>> totals;
                std::map<unsigned, std::string> lines;
                // 12 frames 2x gets repeated samples, the larger cases a single pass.
                const int rounds = count == 12 && scaleX2 == 4 ? std::max(o.samples, 1) + 1 : 1;
                for (int sample = 0; sample < rounds && !stopped(); ++sample)
                    for (const auto& v : chosen) {
                        if (stopped()) break;
                        say("full size " + label + " " + v.name + "...");
                        const bool peakReset = resetPeak();
                        frame_sr::Result out;
                        FreezeStats stats{};
                        const double start = now();
                        const auto status = merge(count, scaleX2, true, v.flags, out, &stats);
                        const double total = now() - start;
                        const long peak = statusKiB("VmHWM:") / 1024;
                        Json j("full");
                        j.add("variant", v.name).add("frames", count).add("scale", scaleX2 / 2.).add("sample", sample)
                            .add("status", int(status)).add("total_ms", total).add("thermal", thermal())
                            .add("peak_rss_mib", double(peak)).add("peak_rss_reset", peakReset);
                        if (status == frame_sr::Status::Ok) {
                            size_t changed = 0;
                            int largest = 0;
                            if (!v.flags && control.empty()) control = out.pixels;
                            if (control.size() == out.pixels.size())
                                for (size_t p = 0; p < out.pixels.size(); p += 2) {
                                    const int d = std::abs(int(out.pixels[p] | out.pixels[p + 1] << 8) -
                                                           int(control[p] | control[p + 1] << 8));
                                    changed += d != 0;
                                    largest = std::max(largest, d);
                                }
                            j.add("width", out.width).add("height", out.height).add("usable", out.usable)
                                .add("coverage", out.coverage).add("prepare_ms", out.prepareMs).add("align_ms", out.alignMs)
                                .add("render_ms", out.renderMs).add("convert_ms", out.convertMs)
                                .add("codes_changed_vs_control", changed).add("max_code_delta_control", largest).stats(stats);
                            totals[v.flags].push_back(total);
                            char line[220];
                            std::snprintf(line, sizeof line,
                                          "  %-15s total %6.0f  align %5.0f  gpu %6.0f  convert %4.0f ms  peakRSS %ld MiB  "
                                          "codes!=control %zu (max %d)",
                                          v.name, total, out.alignMs, out.renderMs, out.convertMs, peak, changed, largest);
                            lines[v.flags] = line;
                            if (v.exact ? largest > 0 : largest > 1)
                                note("NOTE " + std::string(v.name) + " " + label + ": output differs from control by up to " +
                                     std::to_string(largest) + " codes");
                        }
                        record(j);
                        if (status != frame_sr::Status::Ok) {
                            const char* names[] = {"ok", "invalid", "low support", "cancelled", "failed"};
                            if (status != frame_sr::Status::Cancelled)
                                note("  " + std::string(v.name) + " " + label + ": declined, " + names[int(status)]);
                            // The fixture is built to qualify, so the control must produce output.
                            if (status == frame_sr::Status::Failed ||
                                (!v.flags && status != frame_sr::Status::Cancelled))
                                fail(label + ": " + v.name + " produced no output");
                        }
                    }
                note("full " + label + " (last sample; median total of " + std::to_string(rounds) + "):");
                for (const auto& v : chosen) {
                    auto t = totals[v.flags];
                    if (t.empty()) continue;
                    std::sort(t.begin(), t.end());
                    note(lines[v.flags] + "  median " + std::to_string(int(t[t.size() / 2])));
                }
                if (o.cpu && count == 12 && scaleX2 == 4 && !control.empty() && !stopped()) {
                    say("full size CPU reference, this takes a while...");
                    frame_sr::Result out;
                    const double start = now();
                    const auto status = merge(count, scaleX2, false, 0, out, nullptr);
                    const double total = now() - start;
                    size_t changed = 0;
                    int largest = 0;
                    if (status == frame_sr::Status::Ok && out.pixels.size() == control.size())
                        for (size_t p = 0; p < control.size(); p += 2) {
                            const int d = std::abs(int(out.pixels[p] | out.pixels[p + 1] << 8) -
                                                   int(control[p] | control[p + 1] << 8));
                            changed += d != 0;
                            largest = std::max(largest, d);
                        }
                    record(Json("full_cpu").add("status", int(status)).add("total_ms", total).add("render_ms", out.renderMs)
                               .add("codes_gpu_vs_cpu", changed).add("max_code_delta", largest).add("thermal", thermal()));
                    char line[200];
                    std::snprintf(line, sizeof line, "  CPU reference  total %6.0f  render %6.0f ms  codes!=GPU control %zu (max %d)",
                                  total, out.renderMs, changed, largest);
                    note(line);
                    if (status == frame_sr::Status::Ok && largest > 1) fail("full size GPU differs from CPU by more than one code");
                }
            }
        }
    }
};
}  // namespace

bool run(const Options& options, std::string& summary) {
    Runner r{options};
    try {
        Context egl;
        if (!egl.start()) {
            r.record(Json("env").add("gpu_available", false).add("reason", egl.failure));
            r.fail("GPU backend unavailable: " + egl.failure);
        } else {
            const std::string renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
            const std::string version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
            const bool software = renderer.find("llvmpipe") != std::string::npos ||
                                  renderer.find("SwiftShader") != std::string::npos ||
                                  renderer.find("softpipe") != std::string::npos;
            GLint64 block = 0;
            GLint invocations = 0;
            glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &block);
            glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &invocations);
            r.record(Json("env").add("gpu_available", true).add("renderer", renderer).add("version", version)
                         .add("software", software).add("surface", egl.mode)
                         .add("max_ssbo_bytes", static_cast<unsigned long long>(block))
                         .add("max_invocations", invocations).add("cpu_threads", std::thread::hardware_concurrency())
                         .add("preset", options.full ? "full" : "quick").add("samples", options.samples)
                         .add("thermal", r.thermal()));
            r.note(std::string(software ? "SOFTWARE renderer: " : "renderer: ") + renderer);
            r.note(version);
            const auto usable = r.parity();
            if (!usable.empty() && !usable.front().flags && !r.stopped()) r.region(usable);
            if (options.full && !usable.empty() && !r.stopped()) r.full(usable);
        }
    } catch (const std::exception& e) {
        r.fail(std::string("exception: ") + e.what());
    }
    if (r.stopped()) r.note("CANCELLED before completion");
    r.record(Json("end").add("pass", r.passed).add("cancelled", r.stopped()).add("thermal", r.thermal()));
    r.note(r.passed ? "RESULT: all correctness checks passed" : "RESULT: a check FAILED");
    summary = r.summary.str();
    return r.passed;
}
}  // namespace rawrcam::bench
