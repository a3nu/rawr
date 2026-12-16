#include "geometry/CompositionPreviewGeometry.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

using namespace rawrcam::geometry;

int main() {
    unsigned cases = 0;
    for (int rotation : {0, 90, 180, 270}) {
        for (uint32_t mirror = 0; mirror < 4; ++mirror) {
            for (int factor : {105, 150, 200}) {
                CompositionPreviewGeometry full{4000, 3000, 1080, 1920, rotation, {}, mirror, {}};
                auto cropped = full;
                cropped.crop = *compositionPreviewCrop(4000, 3000, {}, 1, 1, factor);
                assert(!currentCompositionGeometry(cropped, 4, 5));
                assert(!currentCompositionGeometry(cropped, 0, 0));
                auto geometry = currentCompositionGeometry(cropped, 5, 5);
                assert(geometry);
                const std::optional<std::array<float, 2>> af = std::array<float,2>{.54f,.46f};
                const auto saved = af;
                const auto p = projectCompositionAnchor(geometry, af);
                assert(p);
                const auto q = geometry->displayToSensor(*p);
                assert(q && std::abs(q->x - (*af)[0]) < 1e-5f && std::abs(q->y - (*af)[1]) < 1e-5f);
                assert(af == saved);
                assert(!projectCompositionAnchor(geometry, std::array<float,2>{.01f,.01f}));
                assert(!projectCompositionAnchor(std::nullopt, af));
                assert(!projectCompositionAnchor(geometry, std::nullopt));
                assert(projectCompositionAnchor(full, af));
                const auto face = projectCompositionFace(*geometry, .45f,.45f,.1f,.1f);
                assert(face && face->w > 0 && face->h > 0);
                assert(!projectCompositionFace(*geometry, 0,0,.01f,.01f));
                const auto spanning = projectCompositionFace(*geometry, 0,0,1,1);
                assert(spanning);
                // A whole-source face covers the fitted crop, never the bars.
                const auto edge = geometry->displayToSensor({spanning->x + spanning->w*.5f,
                                                             spanning->y + spanning->h*.5f});
                assert(edge);
                const auto partial = projectCompositionFace(*geometry, .1f,.35f,.4f,.3f);
                assert(partial && partial->w > 0 && partial->h > 0);
                assert(partial->x >= spanning->x - 1e-5f && partial->y >= spanning->y - 1e-5f);
                assert(partial->x + partial->w <= spanning->x + spanning->w + 1e-5f);
                assert(partial->y + partial->h <= spanning->y + spanning->h + 1e-5f);
                assert(!projectCompositionFace(*geometry, .5f,.5f,-1,.2f));
                assert(!projectCompositionFace(*geometry, std::numeric_limits<float>::quiet_NaN(),.5f,.1f,.1f));
                ++cases;
            }
        }
    }
    std::cout << "PASS: " << cases << " generation, anchor and face projection configurations\n";
}
