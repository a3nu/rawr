#pragma once
#include "Pyramid.h"
#include <memory>

namespace rawr::mfsr {
struct CaptureOptions {
    size_t target=8;
    Blend blend=Blend::Freeze;
    bool strict=false,guide=true;
    int exposureMs=125;
    float noise=.004f;
    int clockwise=0;
    bool mirror=false;
    Geometry geometry{};
    PyramidBackend* device=nullptr; // borrowed, worker-local
    bool adaptive=false; // opt-in Freeze only, target stays a hard cap
    int timeBudgetMs=0; // zero uses the normal safety deadline
};
enum class End { Running, Filled, Limit, Timeout, Stopped, Cancelled, Converged };
enum class Reject { None, Invalid, Soft, Lost, Drift, Duplicate, Stale, Closed };
enum class Signal { Hidden, Tracking, NearEdge, Recenter, Lost };
struct Guide {
    Signal signal=Signal::Hidden;
    // Normalized correction direction in display coordinates, unit circle at limit.
    float x{},y{};
};
struct Progress {
    End end=End::Running;
    size_t tried{},kept{};
    Guide guide{};
    bool mergeable() const { return end!=End::Cancelled && end!=End::Running && kept>=minFrames; }
};
using Buffer=std::shared_ptr<const std::vector<float>>;
// The returned batch owns all spans in alignment. Keep it alive until merge completes.
struct Batch {
    std::vector<Buffer> buffers;
    Alignment alignment;
};
struct Measurement { Offset shift{}; float relativeDetail=1; bool tracked=true; };
Guide guidance(Size s, CaptureOptions options, Measurement m);
class Collector {
public:
    // All methods run on a single worker. elapsedMs uses time since shutter press.
    Collector(Size s,Bayer phase,CaptureOptions options);
    bool strict() const { return options_.strict; }
    int deadlineMs() const { return deadline_; }
    size_t budget() const { return options_.target*(strict()?2:1); }
    Progress progress() const { return status_; }
    // Optional recent sharp preview at the same resolution and exposure.
    bool prime(Buffer preview);
    Reject offer(uint64_t sequence,int elapsedMs,Buffer incoming,Noise profile={});
    void tick(int elapsedMs);
    void stop();
    void cancel();
    Batch take();
private:
    Size size_;
    Bayer phase_;
    CaptureOptions options_;
    int deadline_{},lastMs_{};
    unsigned stable_{};
    uint64_t lastSequence_{};
    bool haveSequence_=false;
    Progress status_;
    Batch batch_;
    Buffer preview_;
    Pyramid anchorCache_;
    void end(End reason);
};
}
