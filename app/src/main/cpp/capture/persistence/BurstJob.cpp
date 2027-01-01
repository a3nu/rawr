#include "capture/multiframe/CpuFlowAligner.h"
#include "capture/multiframe/BurstDefectMetadata.h"
#include "capture/multiframe/TemporalBurstDefects.h"
#include "capture/multiframe/MergeExposure.h"
#include "capture/multiframe/MultiframeReadbackPolicy.h"
#include "diagnostics/timing/CaptureStageTimer.h"
#include <android/log.h>
#include <fcntl.h>
#include <unistd.h>
#include <rawr/raw_multiframe_output/MultiframeOutputAdapter.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

#include "capture/multiframe/RawBurstUpload.h"
#include "capture/persistence/AcquiredRawJournal.h"
#include "capture/persistence/CaptureJob.h"
#include "capture/persistence/ProcessingRecipe.h"
#include "vulkan/VulkanContext.h"

namespace rawrcam::capture::persistence {

namespace {
void check(VkResult r) {
    if (r != VK_SUCCESS) throw std::runtime_error("capture_job_vulkan_" + std::to_string(r));
}
}  // namespace
CaptureJob makeBurstJob(multiframe::MultiframeWorkItem& work) {
    // Sharpest-reference selection already ran on the GPU in the spool thread
    // before this call (MfsrCaptureService::spoolLoop), so the persisted
    // reference is final here. Each frame is synchronously read back before
    // its bytes are written; this is not one batched GPU transfer.
    auto& burst = *work.capture;
    CaptureJob job;
    job.multiframe = true;
    job.frame.width = burst.frames.front().raw.ref.width;
    job.frame.height = burst.frames.front().raw.ref.height;
    job.frame.packedRowStrideBytes = job.frame.width * 2;
    job.frame.metadata = burst.referenceMetadata;
    job.frame.colorState = burst.referenceColor;
    job.frame.requestId = work.requestId;
    work.baseDng.resolvedRecipe = resolvedRecipe(work.frozenTonemap, work.frozenTonemap.aePostGain,
                                                work.filmEnabled, work.filmLook);
    work.mergedDng.resolvedRecipe = work.baseDng.resolvedRecipe;
    job.dng = work.baseDng;
    job.mergedDng = work.mergedDng;
    job.jpeg = work.mergedJpeg;
    // Reject incompatible live coordinates before serialization: the journal
    // intentionally omits transient sensor layout/route and seamless-mode
    // metadata. Recovery must never enable correction that the live burst
    // could not establish as safe. Ladder/dump routes likewise stay unchanged.
    if (burst.ladder || work.dumpRzslRequested ||
        (job.jpeg.singleJpegHotPixelCorrection != develop::BayerDefectSensitivity::Off &&
         (burst.metadata.size() != burst.frames.size() ||
          !multiframe::compatibleBurstDefectMetadata(burst.metadata, burst.referenceIndex,
                                                     job.frame.width, job.frame.height)))) {
        job.jpeg.singleJpegHotPixelCorrection = develop::BayerDefectSensitivity::Off;
        job.jpeg.calibratedSites.clear();
        job.jpeg.correctCalibratedBaseDng = false;
    }
    job.jpegRequested = work.jpegRequested;
    job.tone = work.frozenTonemap;
    job.filmEnabled = work.filmEnabled;
    job.film = work.filmLook;
    job.tuning = work.tuning;
    // What the frames are belongs to the burst, not the settings.
    job.tuning.quadMerge = burst.quadMerge ? 1u : 0u;
    job.baseFrameMode = work.baseFrameMode;
    // Never persist a score vector that disagrees with the burst; a size
    // mismatch means a bug upstream, and readers treat empty as "unmeasured".
    job.sharpnessScores =
        (work.sharpnessScores.size() == burst.frames.size()) ? work.sharpnessScores : std::vector<float>{};
    job.sharpnessMs = work.sharpnessMs;
    job.referenceIndex = burst.referenceIndex;
    job.metadata = burst.metadata;
    for (auto& f : burst.frames) job.parameters.push_back(f.parameters);
    return job;
}
multiframe::JournalTimings saveBurstFrames(const std::string& path, CaptureJob& job, multiframe::FrozenBurst& burst,
                                           std::uint64_t requestId, const vulkan::VulkanContext& vk, std::mutex& mutex,
                                           multiframe::CpuFlowAligner* cpuFlow) {
    const auto started = std::chrono::steady_clock::now();
    double readbackMs = 0.0;
    if (burst.acquiredJournal) {
        burst.acquiredJournal->commit(path, job);
        const double totalMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        __android_log_print(
            ANDROID_LOG_INFO, "RawrCamNative",
            "BURST_SAVE requestId=%llu frames=%zu source=acquisition_journal payloadRewrittenBytes=0 totalMs=%.1f",
            static_cast<unsigned long long>(requestId), burst.frames.size(), totalMs);
        return {true, totalMs, 0.0, false, false};
    }
    // CPU-held frames are journaled straight from their source (no GPU readback).
    if (burst.cpuFrame) {
        double readMs = 0.0;
        save(path, job, std::function<void(size_t, std::vector<uint8_t>&)>([&](size_t i, std::vector<uint8_t>& pixels) {
            const auto begin = std::chrono::steady_clock::now();
            burst.cpuFrame(i, pixels);
            readMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        }));
        const double totalMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
            "BURST_SAVE requestId=%llu frames=%zu source=cpu totalMs=%.1f readMs=%.1f",
            static_cast<unsigned long long>(requestId), burst.frames.size(), totalMs, readMs);
        return {true, totalMs, readMs, false, false};
    }
    rawr::raw_multiframe_output::MultiframeOutputAdapter adapter;
    adapter.setPreferCachedReadback(multiframe::multiframeCopyFixes());
    adapter.initialize(
        vk.physicalDevice(), vk.device(), vk.queueFamily(),
        [&](const VkSubmitInfo& info, VkFence fence) {
            std::lock_guard<std::mutex> lock(mutex);
            check(vkQueueSubmit(vk.queue(), 1, &info, fence));
        },
        job.frame.width, job.frame.height);
    // CPU alignment (trial): the reference first, out of journal order, so that companions can be aligned as they come.
    if (cpuFlow) {
        std::vector<uint8_t> reference;
        adapter.readBaseInto(burst.frames[burst.referenceIndex].raw.image, reference);
        cpuFlow->offerReference(reference);
    }
    // Frame i+1 is read back while frame i is written: the journal has to be durable before the merge's outputs.
    // The writer stores each frame straight from the adapter's mapped readback (two slots); the CPU-alignment trial
    // needs its own copy, so it keeps the vector path (as does debug.rawr.mf_copy_fixes=0, for A/B).
    if (!cpuFlow && multiframe::multiframeCopyFixes()) {
        saveOverlappedSlots(path, job, [&](size_t i, unsigned slot) {
            const auto begin = std::chrono::steady_clock::now();
            const uint8_t* pixels = adapter.readBaseToSlot(burst.frames[i].raw.image, slot);
            readbackMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
            return pixels;
        });
    } else {
        saveOverlapped(path, job, [&](size_t i, std::vector<uint8_t>& pixels) {
            const auto begin = std::chrono::steady_clock::now();
            adapter.readBaseInto(burst.frames[i].raw.image, pixels);
            readbackMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
            if (cpuFlow) cpuFlow->offer(i, pixels);
        });
    }
    const double totalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
        "BURST_SAVE requestId=%llu frames=%zu bytes=%llu totalMs=%.1f readbackMs=%.1f storageAndSetupMs=%.1f "
        "cachedReadback=%d",
        static_cast<unsigned long long>(requestId), burst.frames.size(),
        static_cast<unsigned long long>(uint64_t(job.frame.width) * job.frame.height * 2 * burst.frames.size()),
        totalMs, readbackMs, totalMs - readbackMs, adapter.readbackCached() ? 1 : 0);
    return {true, totalMs, readbackMs, true, adapter.readbackCached()};
}
void saveBurst(const std::string& path, multiframe::MultiframeWorkItem& work, const vulkan::VulkanContext& vk,
               std::mutex& mutex) {
    auto job = makeBurstJob(work);
    saveBurstFrames(path, job, *work.capture, work.requestId, vk, mutex);
}
namespace {
// Frames read from the journal on demand (lazy loadBurst).
// Frames handed to the kernel's read-ahead past the one just loaded (~100 MB each at 50 MP, page cache only).
constexpr size_t kJournalReadAheadFrames = 3;
struct JournalFrames {
    std::ifstream file;
    uint64_t offset = 0;
    size_t bytes = 0;
    uint32_t windowY0 = 0, windowRows = 0;  // 0 rows: whole frames
    std::vector<uint8_t> buffer;
    multiframe::BurstDefectPlan defects;
    std::vector<uint32_t> calibratedSites;
    std::vector<develop::BayerDefectPlane> defectPlanes;
    develop::BayerDefectSensitivity defectSensitivity = develop::BayerDefectSensitivity::Off;
    void repairUpload(std::size_t i, uint8_t* writable, std::size_t size, uint32_t rows, uint64_t requestId) const noexcept {
        if ((defects.sites.empty() && calibratedSites.empty()) || i >= defectPlanes.size()) return;
        const auto begin = std::chrono::steady_clock::now();
        std::size_t mappedRechecked = 0;
        const auto result = multiframe::repairBurstDefects(writable, size, defectPlanes[i], windowY0, rows,
                                                           defects, defectSensitivity, calibratedSites, &mappedRechecked);
        __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
            "HOT_PIXEL_MERGE_FRAME requestId=%llu frame=%zu y0=%u rows=%u status=%d fixed=%zu skipped=%zu mappedRechecked=%zu ms=%.1f",
            static_cast<unsigned long long>(requestId), i, windowY0, rows, static_cast<int>(result.status),
            result.replaced, result.skipped, mappedRechecked,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
    }
    // One byte per frame (not vector<bool>): the prefetch thread loads one frame while the merge releases another.
    std::vector<uint8_t> loaded;
    double readMs = 0.0;  // file reads into `buffer` (the copy-saving path reads inside the upload's fill instead)
    unsigned loads = 0;
    bool direct = false;  // last load read the file straight into the upload's staging memory
    unsigned advised = 0;  // frames handed to the kernel's read-ahead
    int adviceFd = -1;    // read-ahead hints only (the frames are read through `file`)
    JournalFrames() = default;
    JournalFrames(const JournalFrames&) = delete;
    JournalFrames& operator=(const JournalFrames&) = delete;
    ~JournalFrames() {
        if (adviceFd >= 0) ::close(adviceFd);
    }
    // Starts the storage reads of the next `count` frames not yet loaded after `from` (the merge loads in index
    // order), so they land in the page cache while the GPU merges.
    void readAhead(size_t from, size_t count, size_t frameCount) {
        if (adviceFd < 0 || !multiframe::multiframeJournalReadahead()) return;
        for (size_t i = from, hinted = 0; i < frameCount && hinted < count; ++i) {
            if (loaded[i]) continue;
            // Strip merges read only their window's rows of each frame.
            const uint64_t start = offset + i * bytes + uint64_t(windowY0) * rowBytes;
            const uint64_t length = windowRows ? uint64_t(windowRows) * rowBytes : bytes;
            (void)::posix_fadvise(adviceFd, off_t(start), off_t(length), POSIX_FADV_WILLNEED);
            ++hinted;
            ++advised;
        }
    }
    uint64_t rowBytes = 0;  // one row of a frame
};
}  // namespace
std::unique_ptr<multiframe::MultiframeWorkItem> loadBurst(const std::string& path, const vulkan::VulkanContext& vk,
                                                          std::mutex& mutex, bool lazy) {
    const auto started = std::chrono::steady_clock::now();
    double uploadMs = 0.0;
    auto work = std::make_unique<multiframe::MultiframeWorkItem>();
    work->capture = std::make_unique<multiframe::PendingMultiframeCapture>();
    auto uploaded = std::make_shared<multiframe::RawBurstUpload>();
    CaptureJob job;
    if (lazy) {
        auto source = std::make_shared<JournalFrames>();
        job = loadHeader(path, source->offset);
        if (!job.multiframe) throw std::runtime_error("capture_job_not_burst");
        const uint32_t width = job.frame.width, height = job.frame.height;
        source->bytes = size_t(width) * height * sizeof(uint16_t);
        source->file.open(path, std::ios::binary);
        if (!source->file) throw std::runtime_error("capture_job_open_failed");
        source->loaded.assign(job.metadata.size(), uint8_t{0});
        source->rowBytes = uint64_t(width) * sizeof(uint16_t);
        source->adviceFd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);  // -1: no hints, loads still work
        auto* burst = work->capture.get();
        // Discover defects in the unaligned temporal mean of ALL actual
        // compatible normal frames. Independent positional reads permit a
        // bounded banded CPU pass without retaining full RAW frames. The
        // durable original is unchanged; repair happens only on upload.
        using develop::BayerDefectSensitivity;
        const auto sensitivity = job.jpeg.singleJpegHotPixelCorrection;
        if (sensitivity != BayerDefectSensitivity::Off) {
            const auto started = std::chrono::steady_clock::now();
            const char* reason = "ok";
            const bool supportedAlgorithm = job.tuning.mergeAlgorithm == multiframe::kMergeAlgorithmRexture ||
                                            job.tuning.mergeAlgorithm == multiframe::kMergeAlgorithmHdrPlusQuality;
            const bool compatible = supportedAlgorithm && !job.tuning.quadMerge &&
                multiframe::compatibleBurstDefectMetadata(job.metadata, job.referenceIndex, width, height);
            const bool automatic = compatible && multiframe::burstDefectEligible(
                width, height, job.metadata.size(), false, sensitivity);
            const bool mapped = compatible && !job.jpeg.calibratedSites.empty() &&
                develop::calibration::validSites(width, height, job.jpeg.calibratedSites);
            if (!supportedAlgorithm) reason = "algorithm";
            else if (!compatible) reason = job.tuning.quadMerge ? "quad" : "incompatible_metadata";
            else if (!automatic) reason = "geometry_or_frame_count";
            if (automatic || mapped) {
                try {
                    source->defectSensitivity = sensitivity;
                    source->defectPlanes.reserve(job.parameters.size());
                    for (const auto& params : job.parameters) {
                        const auto& norm = params.normalization;
                        source->defectPlanes.push_back({width, height, width * 2u, 1u, norm.blackByPhase, norm.whiteLevel});
                    }
                    if (mapped) source->calibratedSites = job.jpeg.calibratedSites;
                    if (automatic) {
                        multiframe::TemporalDefectNoise noise;
                        // Match the app's Camera2 S/O -> normalized noise conversion.
                        // Use the worst valid phase/frame model rather than assume
                        // the reference represents every frame. The detector also
                        // estimates a robust dark-noise floor from actual samples.
                        for (std::size_t i = 0; i < job.metadata.size(); ++i)
                            multiframe::accumulateTemporalDefectNoise(noise, source->defectPlanes.at(i),
                                                                       job.metadata[i].sensorNoiseProfile);
                        const uint32_t cfa = job.metadata[job.referenceIndex].cameraContext->rawPreviewCfa;
                        const auto readWindow = [source](std::size_t i, uint32_t y0, uint32_t rows,
                                                         std::vector<uint8_t>& data) {
                            if (source->adviceFd < 0) throw std::runtime_error("temporal_journal_open_failed");
                            data.resize(std::size_t(source->rowBytes) * rows);
                            const uint64_t start = source->offset + i * source->bytes + uint64_t(y0) * source->rowBytes;
                            std::size_t done = 0;
                            while (done < data.size()) {
                                const auto n = ::pread(source->adviceFd, data.data() + done, data.size() - done,
                                                       off_t(start + done));
                                if (n < 0 && errno == EINTR) continue;
                                if (n <= 0) throw std::runtime_error("temporal_journal_read_failed");
                                done += std::size_t(n);
                            }
                        };
                        source->defects = multiframe::discoverTemporalBurstDefects(source->defectPlanes, job.referenceIndex,
                                                                                   sensitivity, cfa, noise, readWindow);
                        if (source->defects.status != develop::BayerDefectStatus::Ok) reason = "scan_failed";
                        __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
                            "HOT_PIXEL_MERGE_NOISE requestId=%llu profiled=%d alpha=%.8g beta=%.8g",
                            static_cast<unsigned long long>(job.frame.requestId), noise.profiled ? 1 : 0,
                            double(noise.alpha), double(noise.beta));
                    }
                } catch (...) {
                    source->defects = {};
                    source->defects.status = develop::BayerDefectStatus::ResourceFailure;
                    reason = "scan_failed";
                }
            }
            // If a malformed/unsupported replay could not establish eligibility,
            // do not let the base writer use the persisted coordinate list.
            if (source->calibratedSites.empty()) job.jpeg.calibratedSites.clear();
            burst->mergeDefectsPlanned = !source->defects.sites.empty() || !source->calibratedSites.empty();
            __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
                "HOT_PIXEL_MAP_MERGE requestId=%llu mapped=%zu base=%d",
                static_cast<unsigned long long>(job.frame.requestId), source->calibratedSites.size(),
                job.jpeg.correctCalibratedBaseDng ? 1 : 0);
            __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
                "HOT_PIXEL_MERGE requestId=%llu sensitivity=%u reason=%s status=%d scanned=%zu fullScans=%zu candidates=%zu confirmed=%zu ms=%.1f method=temporal_trimmed_mean",
                static_cast<unsigned long long>(job.frame.requestId), static_cast<unsigned>(sensitivity), reason,
                static_cast<int>(source->defects.status), source->defects.framesScanned, source->defects.fullScans, source->defects.candidates,
                source->defects.sites.size(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
        }
        // The discovery array is gone before allocating the GPU staging buffer.
        uploaded->initialize(vk, source->bytes);
        for (size_t i = 0; i < job.metadata.size(); ++i) {
            rawr::raw_gpu_pipeline::BurstFrame frame;
            frame.raw.ref = {i + 1, job.metadata[i].timestampNs, width, height};
            frame.parameters = job.parameters[i];
            burst->frames.push_back(frame);
            burst->refs.push_back(frame.raw.ref);
        }
        const auto* vulkan = &vk;
        auto* queueMutex = &mutex;
        burst->loadFrame = [source, uploaded, burst, vulkan, queueMutex, width, height, requestId = job.frame.requestId](std::size_t i) {
            if (i >= source->loaded.size() || source->loaded[i]) return;
            diagnostics::CaptureStageTimer frameTiming("burst_lazy_frame", requestId, i + 1);
            const uint32_t rows = source->windowRows ? source->windowRows : height;
            CAPTURE_TIMING_LOG("BURST_LAZY_FRAME requestId=%llu frame=%zu y0=%u rows=%u",
                static_cast<unsigned long long>(requestId), i + 1, source->windowY0, rows);
            const size_t rowBytes = size_t(width) * sizeof(uint16_t), bytes = rowBytes * rows;
            const auto position = std::streamoff(source->offset + i * source->bytes + source->windowY0 * rowBytes);
            auto& frame = burst->frames[i];
            ++source->loads;
            source->direct = multiframe::multiframeCopyFixes();
            if (source->direct) {
                // The file goes straight into the upload's staging memory: no intermediate copy of the frame.
                diagnostics::CaptureStageTimer uploadTiming("burst_frame_read_and_upload", requestId, i + 1);
                frame.raw = uploaded->addFilled(*vulkan, *queueMutex, width, rows, frame.raw.ref.timestampNs,
                                                [&](uint8_t* staging) {
                                                    source->file.seekg(position);
                                                    source->file.read(reinterpret_cast<char*>(staging),
                                                                      std::streamsize(bytes));
                                                    if (!source->file)
                                                        throw std::runtime_error("capture_job_frame_read_failed");
                                                    source->repairUpload(i, staging, bytes, rows, requestId);
                                                });
            } else {
                diagnostics::CaptureStageTimer readTiming("burst_frame_storage_read", requestId, i + 1);
                const auto readBegin = std::chrono::steady_clock::now();
                source->buffer.resize(bytes);
                source->file.seekg(position);
                source->file.read(reinterpret_cast<char*>(source->buffer.data()), std::streamsize(bytes));
                if (!source->file) throw std::runtime_error("capture_job_frame_read_failed");
                source->repairUpload(i, source->buffer.data(), bytes, rows, requestId);
                source->readMs +=
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readBegin).count();
                readTiming.finish();
                diagnostics::CaptureStageTimer uploadTiming("burst_frame_gpu_upload", requestId, i + 1);
                frame.raw = uploaded->add(*vulkan, *queueMutex, width, rows, frame.raw.ref.timestampNs,
                                          source->buffer.data(), bytes);
            }
            source->loaded[i] = 1;
            source->readAhead(i + 1, kJournalReadAheadFrames, source->loaded.size());
        };
        burst->releaseFrame = [source, uploaded, burst](std::size_t i) {
            if (i >= source->loaded.size() || !source->loaded[i]) return;
            auto& raw = burst->frames[i].raw;
            uploaded->release(raw);
            raw.image = VK_NULL_HANDLE;
            raw.view = VK_NULL_HANDLE;
            source->loaded[i] = 0;
        };
        burst->setRowWindow = [source, burst, height](uint32_t y0, uint32_t rows) {
            if (rows && (y0 + rows > height || (y0 & 1u))) throw std::runtime_error("capture_job_row_window_invalid");
            for (size_t i = 0; i < source->loaded.size(); ++i) burst->releaseFrame(i);
            source->windowY0 = rows ? y0 : 0;
            source->windowRows = rows;
            // The merge checks each frame's size before it loads it.
            for (auto& frame : burst->frames) frame.raw.ref.height = rows ? rows : height;
            source->buffer = {};  // whole-frame capacity no longer needed
        };
        burst->readJournalFrame = journalFrameReader(path);
        burst->repairFrame = [source, height, requestId = job.frame.requestId](std::size_t i, uint8_t* data,
                                                                              std::size_t size) {
            source->repairUpload(i, data, size, height, requestId);
        };
        burst->loadSummary = [source, uploaded]() -> std::string {
            if (source->loads == 0) return {};
            double fillMs = 0.0, gpuMs = 0.0;
            {
                std::lock_guard<std::mutex> lock(uploaded->imagesMutex);
                fillMs = uploaded->fillMs;
                gpuMs = uploaded->gpuMs;
            }
            char line[320];
            if (source->direct)
                std::snprintf(line, sizeof line,
                              "- Frame loads from the journal: %u, %.1f ms (file read into the upload buffer %.1f, "
                              "GPU copy incl. queue wait %.1f; read-ahead %s; not in the total)\n",
                              source->loads, fillMs + gpuMs, fillMs, gpuMs, source->advised ? "on" : "off");
            else
                std::snprintf(line, sizeof line,
                              "- Frame loads from the journal: %u, %.1f ms (file read %.1f, copy to the upload buffer "
                              "%.1f, GPU copy incl. queue wait %.1f; read-ahead %s; not in the total)\n",
                              source->loads, source->readMs + fillMs + gpuMs, source->readMs, fillMs, gpuMs,
                              source->advised ? "on" : "off");
            return line;
        };
        // The reference stays resident: the base DNG and the clip map read it.
        const auto begin = std::chrono::steady_clock::now();
        burst->loadFrame(job.referenceIndex);
        source->readAhead(0, kJournalReadAheadFrames, source->loaded.size());  // the first companions
        uploadMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    } else job = load(path, [&](CaptureJob& j, size_t i, const std::vector<uint8_t>& raw) {
        if (!j.multiframe) throw std::runtime_error("capture_job_not_burst");
        const auto begin = std::chrono::steady_clock::now();
        if (i == 0) uploaded->initialize(vk, raw.size());
        rawr::raw_gpu_pipeline::BurstFrame frame;
        frame.raw = uploaded->add(vk, mutex, j.frame.width, j.frame.height, j.metadata[i].timestampNs, raw);
        frame.parameters = j.parameters[i];
        work->capture->frames.push_back(frame);
        work->capture->refs.push_back(frame.raw.ref);
        uploadMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    });
    if (!lazy) job.jpeg.calibratedSites.clear();
    auto& b = *work->capture;
    b.recoveryImages = uploaded;
    // A quad merge builds its Bayer base from the journal's reference, loaded whole or not; MFSR reads every frame there.
    if (!lazy && (job.tuning.quadMerge || job.tuning.mfsr)) b.readJournalFrame = journalFrameReader(path);
    b.metadata = job.metadata;
    b.referenceIndex = job.referenceIndex;
    // Upstream #267 (4bd0dd49): restore the actual quad flag on journal replay.
    b.quadMerge = job.tuning.quadMerge != 0;
    b.referenceMetadata = job.frame.metadata;
    b.referenceColor = job.frame.colorState;
    work->requestId = job.frame.requestId;
    work->baseDng = job.dng;
    work->mergedDng = job.mergedDng;
    work->mergedJpeg = job.jpeg;
    work->jpegRequested = job.jpegRequested;
    work->frozenTonemap = job.tone;
    work->filmEnabled = job.filmEnabled;
    work->filmLook = job.film;
    work->tuning = job.tuning;
    work->baseFrameMode = job.baseFrameMode;
    work->sharpnessScores = job.sharpnessScores;
    work->sharpnessMs = job.sharpnessMs;
    const double totalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
        "BURST_LOAD requestId=%llu frames=%zu lazy=%d totalMs=%.1f uploadMs=%.1f storageAndSetupMs=%.1f",
        static_cast<unsigned long long>(work->requestId), b.frames.size(), lazy ? 1 : 0, totalMs, uploadMs,
        totalMs - uploadMs);
    return work;
}
}  // namespace rawrcam::capture::persistence
