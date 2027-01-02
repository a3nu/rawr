#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
c=app/src/main/cpp
m=native/multiframe/merge_mfsr
mkdir -p tmp/s17
export d=$PWD/tmp/s17 TMPDIR=$PWD/tmp
mkdir -p "$d/vulkan"
cp native/raw_demosaic/dual/tests/vulkan_stub/vulkan/vulkan.h "$d/vulkan/vulkan.h"
cat >> "$d/vulkan/vulkan.h" <<'EOF'

#define VK_FORMAT_R8G8B8A8_UNORM 37
struct VkSubmitInfo;
using VkCommandPool=struct VkCommandPool_T*;
using VkFence=struct VkFence_T*;
using VkQueue=struct VkQueue_T*;
using VkSemaphore=struct VkSemaphore_T*;
EOF
flags=(-DFRAME_SR_HOST_REPORT -std=c++20 -O3 -pthread -I"$c" -I"$m" -Inative/tinydng -I"$d")
for f in native/*/include native/multiframe/*/include; do flags+=(-I"$f"); done
printf '%s\n' "${flags[@]}" > "$d/args"
files=("$c"/capture/persistence/CaptureJob.cpp "$c"/develop/{HotPixelCalibration,BayerDefectCorrection}.cpp "$c"/color/{DcpProfile,ColorMath}.cpp "$c"/geometry/LensDistortion.cpp "$c"/encoding/dng/{DngExif,DngGainMapOpcode,DngMetadataAdapter,DngNoiseMeasure,DngPixelPayload,DngProvenance}.cpp "$c"/capture/multiframe/frame_sr/FrameSr.cpp "$m"/{Alignment,Reference,Coverage,Deblur,Tint,Shoulder,Fringe,Draw}.cpp)
printf '%s\n' "${files[@]}" | xargs -P4 -n1 bash -c 'g++ @"$d/args" -c "$1" -o "$d/$(basename "$1").o"' _
for f in native/tinydng/*.c; do
    gcc -O2 -w -DTINYDNG_NO_PSD -DTINYDNG_NO_ZIP -DTINYDNG_NO_BASELINE_JPEG -c "$f" -o "$d/$(basename "$f").o"
done
g++ @"$d/args" tools/frame_sr/replay.cpp "$d"/*.o -o "$d/replay"
