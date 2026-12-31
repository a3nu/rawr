#include "develop/HotPixelCalibration.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace rawrcam::develop::calibration {
namespace {
bool dimensions(uint32_t w, uint32_t h) {
    return w >= 5 && h >= 5 && uint64_t(w) * h <= kMaxPixels;
}
bool validPlane(const BayerDefectPlane& p, const std::vector<uint8_t>& raw) {
    if (!dimensions(p.width, p.height) || p.cfaBlock != 1 || p.rowStrideBytes != uint64_t(p.width) * 2 ||
        raw.size() != uint64_t(p.width) * p.height * 2 || !std::isfinite(p.white) || p.white > 65535) return false;
    for (float b : p.blackByPhase)
        if (!std::isfinite(b) || b < 0 || p.white - b < 1) return false;
    return true;
}
uint16_t sample(const std::vector<uint8_t>& raw, uint32_t w, uint32_t x, uint32_t y) {
    const auto i = (uint64_t(y) * w + x) * 2;
    return uint16_t(raw[i] | uint16_t(raw[i + 1]) << 8);
}
// Validate every spatial tile, not just an overall average. Include all
// phases and check signed mean (reject invalid black/blank data) plus the
// bright tail. This is a light-leak guard, not proof of an opaque cover.
bool covered(const BayerDefectPlane& p, const std::vector<uint8_t>& raw) {
    constexpr uint32_t tiles = 12, samples = 12;
    for (uint32_t ty = 0; ty < tiles; ++ty) for (uint32_t tx = 0; tx < tiles; ++tx) {
        const uint32_t y0 = p.height * ty / tiles, y1 = p.height * (ty + 1) / tiles;
        const uint32_t x0 = p.width * tx / tiles, x1 = p.width * (tx + 1) / tiles;
        if (y1 <= y0 || x1 <= x0) continue;
        for (uint32_t phase = 0; phase < 4; ++phase) {
            double sum = 0;
            unsigned n = 0, bright = 0;
            for (uint32_t sy = 0; sy < samples; ++sy) for (uint32_t sx = 0; sx < samples; ++sx) {
                uint32_t y = y0 + (y1-y0) * (2*sy+1) / (2*samples);
                uint32_t x = x0 + (x1-x0) * (2*sx+1) / (2*samples);
                x = (x & ~1u) | (phase & 1u); y = (y & ~1u) | (phase >> 1u);
                if (x >= p.width || y >= p.height) continue;
                const double v = (sample(raw,p.width,x,y) - p.blackByPhase[phase]) /
                                 (p.white - p.blackByPhase[phase]);
                sum += v; ++n; bright += v > .035;
            }
            if (!n || std::abs(sum / n) > .012 || bright * 100 > n * 2) return false;
        }
    }
    return true;
}
std::string pathFor(const std::string& dir) { return dir + "/hot_pixel_calibration_v1.bin"; }
constexpr uint8_t magic[] = {'R','A','W','R','H','P','M',1};
void put32(std::vector<uint8_t>& b, uint32_t n) {
    for (unsigned i=0;i<4;++i) b.push_back(uint8_t(n >> (i*8)));
}
void put64(std::vector<uint8_t>& b, uint64_t n) {
    for (unsigned i=0;i<8;++i) b.push_back(uint8_t(n >> (i*8)));
}
void putString(std::vector<uint8_t>& b, const std::string& s) {
    put32(b, uint32_t(s.size())); b.insert(b.end(),s.begin(),s.end());
}
// Integrity for accidental damage, not a signature/authentication mechanism.
uint64_t checksum(const uint8_t* data, std::size_t size) {
    uint64_t h=14695981039346656037ull;
    for (std::size_t i=0;i<size;++i) { h ^= data[i]; h *= 1099511628211ull; }
    return h;
}
struct Reader {
    const std::vector<uint8_t>& b; std::size_t at=0, end=0;
    uint64_t number(unsigned n) {
        if (at>end || n>end-at) throw std::runtime_error("truncated");
        uint64_t v=0;
        for(unsigned i=0;i<n;++i) v |= uint64_t(b[at++]) << (i*8);
        return v;
    }
    std::string str(std::size_t max) {
        const auto n=number(4);
        if (n>max || n>end-at) throw std::runtime_error("bad_string");
        std::string s(reinterpret_cast<const char*>(b.data()+at),std::size_t(n)); at+=n; return s;
    }
};
bool textOk(const std::string& s,std::size_t max) {
    return !s.empty() && s.size()<=max && s.find('\0')==std::string::npos;
}
bool unique(const Bundle& b) {
    for (std::size_t i=0;i<b.maps.size();++i)
        for (std::size_t j=0;j<i;++j)
            if(b.maps[i].key==b.maps[j].key) return false;
    return true;
}
std::vector<uint8_t> readBytes(const std::string& path) {
    const auto size=std::filesystem::file_size(path);
    if(size>kMaxBundleBytes) throw std::runtime_error("bundle_too_large");
    std::vector<uint8_t> b(static_cast<std::size_t>(size));
    std::ifstream f(path,std::ios::binary);
    if(!f || !f.read(reinterpret_cast<char*>(b.data()),std::streamsize(b.size())))
        throw std::runtime_error("read_failed");
    return b;
}
bool atomicWrite(const std::string& path,const std::vector<uint8_t>& b) {
    auto tmp=path+".tmp.XXXXXX";
    const int fd=mkstemp(tmp.data());
    if(fd<0) return false;
    bool ok=true;
    std::size_t written=0;
    while(written<b.size()) {
        const auto n=::write(fd,b.data()+written,b.size()-written);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) { ok=false; break; }
        written+=std::size_t(n);
    }
    if(ok && fsync(fd)!=0) ok=false;
    if(close(fd)!=0) ok=false;
    if(ok && rename(tmp.c_str(),path.c_str())!=0) ok=false;
    if(!ok) unlink(tmp.c_str());
    else {
        const auto dir=std::filesystem::path(path).parent_path().string();
        const int d=open(dir.c_str(), O_RDONLY | O_DIRECTORY);
        if(d>=0) { (void)fsync(d); close(d); }
    }
    return ok;
}
Bundle load(const std::string& dir,const std::string& device) {
    if(!validDevice(device)) throw std::runtime_error("device_identity_unavailable");
    Bundle out{device,{}};
    const auto p=pathFor(dir);
    if(std::filesystem::exists(p) && !decode(readBytes(p),device,out))
        throw std::runtime_error("invalid_or_different_device_bundle");
    return out;
}
std::mutex guard;
struct State {
    std::string nonce,dir,device,message="Not armed";
    std::string token,targetLens;
    std::chrono::steady_clock::time_point deadline;
    bool running=false, acquisitionClaimed=false;
} state;
void expire() {
    if(!state.running && !state.nonce.empty() && std::chrono::steady_clock::now()>state.deadline) {
        state.nonce.clear(); state.message="Calibration expired; arm again";
    }
}
void logResult(const std::string& nonce,const std::string& message) {
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO,"RawrCamNative","HOT_PIXEL_CALIBRATION nonce=%s %s",nonce.c_str(),message.c_str());
#else
    (void)nonce; (void)message;
#endif
}
// The v1 maps include a human-readable label generated from the actual lens
// ID. Group by that ID only for management; never use it for correction.
std::string lensOf(const Map& m) {
    const auto end=m.label.rfind(" (camera ");
    return end==std::string::npos ? std::string{} : m.label.substr(0,end);
}
std::string displayLabel(const std::string& s) {
    std::string out=s;
    for(char& c:out) if(c<32 || c>126) c='?';
    return out;
}
} // namespace

Measurement measure(const std::vector<BayerDefectPlane>& planes, const ReadFrame& read) noexcept {
    Measurement out{};
    if(planes.size()<kMinFrames || !read) { out.reason="need_at_least_four_frames"; return out; }
    try {
        const auto n=std::min(planes.size(),kMaxFrames);
        std::vector<uint32_t> votes;
        std::vector<uint8_t> raw;
        BayerDefectOptions opt; opt.sensitivity=BayerDefectSensitivity::High; opt.detectDead=false;
        for(std::size_t k=0;k<n;++k) {
            const auto i=k*(planes.size()-1)/(n-1);
            const auto& p=planes[i];
            read(i,raw);
            if(p.width!=planes.front().width || p.height!=planes.front().height || !validPlane(p,raw)) {
                out.reason="invalid_plane"; return out;
            }
            if(!covered(p,raw)) { out.reason="lens_not_dark_or_levels_invalid"; return out; }
            auto scan=detectBayerDefects(raw,p,opt);
            ++out.scanned;
            if(scan.status!=BayerDefectStatus::Ok) { out.reason="scan_failed"; return out; }
            out.votes+=scan.sites.size();
            votes.insert(votes.end(),scan.sites.begin(),scan.sites.end());
        }
        std::sort(votes.begin(),votes.end());
        const auto need=std::max<std::size_t>(4,(3*n+3)/4);
        for(auto it=votes.begin();it!=votes.end();) {
            const auto end=std::upper_bound(it,votes.end(),*it);
            if(std::size_t(end-it)>=need) {
                if(out.sites.size()>=kMaxSites) { out.sites.clear(); out.reason="map_limit"; return out; }
                out.sites.push_back(*it);
            }
            it=end;
        }
        out.reason="ok"; return out;
    } catch(...) { out.sites.clear(); out.reason="resource_or_read_failure"; return out; }
}
bool validDevice(const std::string& s) noexcept {
    return s.size()==64 && std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
bool validMap(const Map& m) noexcept {
    return textOk(m.key,kMaxKeyBytes) && textOk(m.label,128) && m.iso && m.exposureNs &&
           validSites(m.width,m.height,m.sites);
}
bool validSites(uint32_t width,uint32_t height,const std::vector<uint32_t>& sites) noexcept {
    if(!dimensions(width,height) || sites.size()>kMaxSites || !std::is_sorted(sites.begin(),sites.end()) ||
       std::adjacent_find(sites.begin(),sites.end())!=sites.end()) return false;
    for(uint32_t site:sites) {
        const auto y=site/width,x=site%width;
        if(x<2||y<2||x+2>=width||y+2>=height) return false;
    }
    return true;
}
std::shared_ptr<const Bundle> captureMaps(const std::string& dir,const std::string& device) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);
        auto bundle=load(dir,device);
        if(bundle.maps.empty()) return {};
        return std::make_shared<const Bundle>(std::move(bundle));
    } catch(...) { return {}; }
}
const Map* findMap(const Bundle& bundle,const Map& route) noexcept {
    for(const auto& map:bundle.maps)
        if(map.key==route.key && map.width==route.width && map.height==route.height &&
           validMap(map)) return &map;
    return nullptr;
}
bool encode(const Bundle& b,std::vector<uint8_t>& bytes) noexcept {
    try {
        if(!validDevice(b.device)||b.maps.size()>kMaxMaps||!unique(b)) return false;
        std::vector<uint8_t> tmp(std::begin(magic),std::end(magic));
        putString(tmp,b.device); put32(tmp,uint32_t(b.maps.size()));
        for(const auto& m:b.maps) {
            if(!validMap(m)) return false;
            putString(tmp,m.key); putString(tmp,m.label);
            put32(tmp,m.width);put32(tmp,m.height);put32(tmp,m.iso);put64(tmp,m.exposureNs);
            put32(tmp,uint32_t(m.sites.size()));
            for(auto s:m.sites) put32(tmp,s);
        }
        if(tmp.size()+8>kMaxBundleBytes) return false;
        put64(tmp,checksum(tmp.data(),tmp.size())); bytes=std::move(tmp); return true;
    } catch(...) { return false; }
}
bool decode(const std::vector<uint8_t>& bytes,const std::string& device,Bundle& b) noexcept {
    try {
        if(!validDevice(device)||bytes.size()<sizeof(magic)+8||bytes.size()>kMaxBundleBytes||
           !std::equal(std::begin(magic),std::end(magic),bytes.begin())) return false;
        Reader tail{bytes,bytes.size()-8,bytes.size()};
        if(tail.number(8)!=checksum(bytes.data(),bytes.size()-8)) return false;
        Reader r{bytes,sizeof(magic),bytes.size()-8};
        Bundle tmp{r.str(64),{}};
        if(tmp.device!=device) return false;
        const auto n=r.number(4); if(n>kMaxMaps) return false;
        for(uint64_t i=0;i<n;++i) {
            Map m; m.key=r.str(kMaxKeyBytes); m.label=r.str(128);
            m.width=uint32_t(r.number(4)); m.height=uint32_t(r.number(4)); m.iso=uint32_t(r.number(4)); m.exposureNs=r.number(8);
            const auto count=r.number(4);
            if(count>kMaxSites||count>(r.end-r.at)/4) return false;
            m.sites.reserve(std::size_t(count));
            for(uint64_t j=0;j<count;++j) m.sites.push_back(uint32_t(r.number(4)));
            if(!validMap(m)) return false;
            tmp.maps.push_back(std::move(m));
        }
        if(r.at!=r.end||!unique(tmp)) return false;
        b=std::move(tmp); return true;
    } catch(...) { return false; }
}
bool arm(const std::string& dir,const std::string& device,const std::string& nonce,const std::string& targetLens) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);expire();
        if(state.running||!state.nonce.empty()||!validDevice(device)||!textOk(nonce,80)||
           !textOk(targetLens,128)) return false;
        state={nonce,dir,device,"Armed: cover lens and press shutter once for six RAW samples",
               nonce,targetLens,std::chrono::steady_clock::now()+std::chrono::minutes(3),false};
        return true;
    } catch(...) { return false; }
}
bool claimAcquisition(const std::string& nonce) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);expire();
        if (nonce.empty() || state.nonce != nonce || state.running || state.acquisitionClaimed) return false;
        state.acquisitionClaimed = true;
        return true;
    } catch (...) { return false; }
}
bool isArmed(const std::string& nonce) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);expire();
        return !nonce.empty() && state.nonce == nonce && !state.running;
    } catch (...) { return false; }
}
bool matchesTargetLens(const std::string& nonce, const std::string& lens) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);expire();
        return !nonce.empty() && state.nonce == nonce && !state.running && state.targetLens == lens;
    } catch (...) { return false; }
}
void reject(const std::string& nonce,const std::string& reason) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);
        if(!nonce.empty()&&state.nonce==nonce&&!state.running) {
            state.nonce.clear(); state.message="Rejected: "+reason; logResult(nonce,state.message);
        }
    } catch(...) {}
}
void cancel() noexcept {
    try { std::lock_guard<std::mutex> lock(guard); if(!state.running&&!state.nonce.empty()) {state.nonce.clear();state.message="Cancelled";} }
    catch(...) {}
}
std::string status(const std::string& dir,const std::string& device) {
    std::lock_guard<std::mutex> lock(guard);expire();
    std::string s=state.message+"\n";
    try {
        const auto b=load(dir,device);
        s+=std::to_string(b.maps.size())+" saved calibration maps";
        for(const auto& m:b.maps) s+="\n"+displayLabel(m.label)+" "+std::to_string(m.width)+"x"+std::to_string(m.height)+
            ": "+std::to_string(m.sites.size())+" sites, ISO "+std::to_string(m.iso);
    } catch(...) { s+="Saved maps unavailable (invalid file or different firmware/device)"; }
    return s;
}
std::string progress(const std::string& nonce) {
    std::lock_guard<std::mutex> lock(guard);expire();
    return !nonce.empty()&&nonce==state.token ? state.message : "Calibration expired; arm again";
}
std::vector<Summary> summaries(const std::string& dir,const std::string& device) {
    std::lock_guard<std::mutex> lock(guard);
    std::vector<Summary> out;
    for(const auto& m:load(dir,device).maps)
        out.push_back({lensOf(m),m.label,m.width,m.height,m.sites.size()});
    return out;
}
bool clearLens(const std::string& dir,const std::string& device,const std::string& lens) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);expire();
        if(state.running||!state.nonce.empty()||!textOk(lens,128)) return false;
        auto b=load(dir,device);
        const auto end=std::remove_if(b.maps.begin(),b.maps.end(),[&](const auto& m){return lensOf(m)==lens;});
        if(end==b.maps.end()) return true;
        b.maps.erase(end,b.maps.end());
        std::vector<uint8_t> bytes;
        return encode(b,bytes)&&atomicWrite(pathFor(dir),bytes);
    } catch(...) { return false; }
}
std::vector<uint8_t> exportBundle(const std::string& dir,const std::string& device) {
    std::lock_guard<std::mutex> lock(guard);
    std::vector<uint8_t> bytes;
    if(!encode(load(dir,device),bytes)) throw std::runtime_error("export_failed");
    return bytes;
}
bool importBundle(const std::string& dir,const std::string& device,const std::vector<uint8_t>& bytes) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);expire();
        Bundle b;
        if(state.running||!state.nonce.empty()||!decode(bytes,device,b)) return false;
        if(!atomicWrite(pathFor(dir),bytes)) return false;
        return true;
    } catch(...) {return false;}
}
bool clearBundle(const std::string& dir,const std::string& device) noexcept {
    try {
        std::lock_guard<std::mutex> lock(guard);expire();
        if(state.running||!state.nonce.empty()||!validDevice(device)) return false;
        std::vector<uint8_t> bytes;
        if(!encode(Bundle{device,{}},bytes)||!atomicWrite(pathFor(dir),bytes)) return false;
        return true;
    } catch(...) {return false;}
}
void calibrate(const std::string& dir,const std::string& nonce,Map map,
               const std::vector<BayerDefectPlane>& planes,const ReadFrame& read) noexcept {
    std::string device;
    try {
        {
            std::lock_guard<std::mutex> lock(guard);expire();
            if(nonce.empty()||nonce!=state.nonce||state.dir!=dir||state.running) return;
            if(lensOf(map)!=state.targetLens) {
                state.nonce.clear();state.message="result=rejected reason=wrong_lens";
                logResult(nonce,state.message);return;
            }
            device=state.device; state.running=true; state.message="Measuring dark frames";
        }
        auto result=measure(planes,read);
        std::lock_guard<std::mutex> lock(guard);
        state.running=false;state.nonce.clear();
        if(result.reason=="ok") {
            map.sites=std::move(result.sites);
            auto b=load(dir,device);
            const auto found=std::find_if(b.maps.begin(),b.maps.end(),[&](const auto& m){return m.key==map.key;});
            const auto count=map.sites.size();
            if(found==b.maps.end()) b.maps.push_back(std::move(map)); else *found=std::move(map);
            std::vector<uint8_t> bytes;
            if(encode(b,bytes)&&atomicWrite(pathFor(dir),bytes))
                state.message="result=ok frames="+std::to_string(result.scanned)+" votes="+std::to_string(result.votes)+
                              " sites="+std::to_string(count);
            else state.message="result=save_failed (previous map retained)";
        } else state.message="result=rejected reason="+result.reason;
        logResult(nonce,state.message);
    } catch(...) {
        try { std::lock_guard<std::mutex> lock(guard);state.running=false;state.nonce.clear();
            state.message="result=failed (previous map retained)";logResult(nonce,state.message); } catch(...) {}
    }
}
} // namespace rawrcam::develop::calibration
