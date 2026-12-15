#pragma once
#include "encoding/FramingGeometry.h"
#include <array>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <optional>

namespace rawrcam::encoding::dng {
inline std::optional<std::array<double, 4>> compositionCropBounds(int factor100) {
    if (!isCompositionFactor(factor100)) return std::nullopt;
    const double margin = double(factor100 - 100) / (2.0 * factor100);
    return std::array<double, 4>{margin, margin, 1.0 - margin, 1.0 - margin};
}

// Bounds relative to DefaultCropSize, in stored RAW orientation. Both DNG
// DefaultUserCrop and the existing Camera Raw XMP crop use top,left,bottom,right.
// Keep the original factor-only path unchanged for older/native captures.
inline std::optional<std::array<double, 4>> compositionCropBounds(
        uint32_t width, uint32_t height, uint32_t num, uint32_t den, int factor100) {
    if (!width || !height) return std::nullopt;
    const bool validAspect = num > 0 && den > 0 && num <= 10000 && den <= 10000 &&
        num <= 10u * den && den <= 10u * num;
    if (!validAspect || uint64_t(width) * den == uint64_t(height) * num)
        return compositionCropBounds(factor100);
    const auto r = normalizedFramingRect(width, height, num, den, factor100);
    return std::array<double, 4>{r.top, r.left, r.bottom, r.right};
}

// The writer's existing XMP consists of camera attitude, if measured. Add crop
// attributes to that same RDF description without overwriting attitude.
inline std::string compositionCropXmp(const std::array<double, 4>& bounds, std::string existing) {
    std::ostringstream attrs;
    attrs.imbue(std::locale::classic());
    attrs << std::fixed << std::setprecision(12)
          << " xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" crs:HasCrop=\"True\""
          << " crs:CropTop=\"" << bounds[0] << "\" crs:CropLeft=\"" << bounds[1]
          << "\" crs:CropBottom=\"" << bounds[2] << "\" crs:CropRight=\"" << bounds[3]
          << "\" crs:CropAngle=\"0\"";
    if (existing.empty()) {
        existing = "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
                   "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
                   " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
                   "  <rdf:Description rdf:about=\"\"/>\n </rdf:RDF>\n</x:xmpmeta>\n<?xpacket end=\"w\"?>";
    }
    // Both packets use a single self-closing RDF description. Preserve its
    // existing attributes and add the crop to the same RDF subject.
    const auto start = existing.find("<rdf:Description ");
    const auto end = start == std::string::npos ? start : existing.find("/>", start);
    if (end != std::string::npos) existing.insert(end, attrs.str());
    return existing;
}
}  // namespace rawrcam::encoding::dng
