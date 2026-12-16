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
    // Revision is stable across fresh frames with identical geometry. A -> B -> A
    // must never accept a gesture from the original A, even though its crop matches.
    unsigned transitions = 0;
    for (int rotation : {0,90,180,270}) for (uint32_t mirror=0; mirror<4; ++mirror) {
        const CompositionPreviewGeometry full{4000,3000,1080,1920,rotation,{},mirror,{}};
        CompositionGeometryPublication publication;
        assert(!publication.snapshot());
        publication.publish(full, 7, 100);
        const auto a = publication.snapshot(); assert(a && a->revision > 0);
        publication.publish(full, 7, 200);
        assert(publication.snapshot()->revision == a->revision);
        assert(publication.snapshot()->timestamp == 200);
        assert(matchesCompositionRevision(publication.snapshot(),7,a->revision));
        assert(!matchesCompositionRevision(publication.snapshot(),8,a->revision));
        assert(!matchesCompositionRevision(publication.snapshot(),7,0));
        assert(!matchesCompositionRevision(publication.snapshot(),7,kVideoGeometryRevision));
        for (const auto& req : {CompositionPreviewRequest{true,16,9,100},
                                CompositionPreviewRequest{true,0,0,150},
                                CompositionPreviewRequest{true,1,1,200}}) {
            auto cropped = full;
            cropped.crop = resolveCompositionPreviewCrop(full.sourceWidth,full.sourceHeight,full.crop,req,true);
            cropped.compositionEvf = true;
            const auto old = publication.snapshot()->revision;
            publication.publish(cropped,7,300);
            const auto b = publication.snapshot(); assert(b && b->revision != old);
            assert(!matchesCompositionRevision(b,7,old));
            assert(matchesCompositionRevision(b,7,b->revision));
            publication.publish(cropped,7,400);
            assert(publication.snapshot()->revision == b->revision);
            publication.publish(full,7,500);
            assert(!matchesCompositionRevision(publication.snapshot(),7,a->revision));
            assert(!matchesCompositionRevision(publication.snapshot(),7,b->revision));
            assert(publication.snapshot()->revision != b->revision);
            ++transitions;
        }
        // Every transform field relevant to mapping invalidates stale gestures.
        auto verify = [&](CompositionPreviewGeometry changed) {
            const auto old = publication.snapshot()->revision;
            publication.publish(changed,7,600);
            assert(publication.snapshot() && publication.snapshot()->revision != old);
            assert(!matchesCompositionRevision(publication.snapshot(),7,old));
            publication.publish(full,7,700);
            ++transitions;
        };
        auto changed = full; changed.surfaceWidth += 20; verify(changed);
        changed = full; changed.surfaceHeight += 20; verify(changed);
        changed = full; changed.sourceWidth += 20; verify(changed);
        changed = full; changed.sourceHeight += 20; verify(changed);
        changed = full; changed.rotationDegrees = (rotation+90)%360; verify(changed);
        changed = full; changed.mirror ^= 1u; verify(changed);
        changed = full; changed.compositionEvf = true; verify(changed);
        changed = full; changed.warp = LensDistortionModel{4000,3000,2500,2500,1999.5,1499.5,{-.12,.025,0,0,0,0,0,0},1.04};
        verify(changed);
        publication.publish(changed,7,800);
        const auto warped = publication.snapshot()->revision;
        changed.warp->outputScale += .01;
        publication.publish(changed,7,900);
        assert(publication.snapshot()->revision != warped);
        ++transitions;
        publication.publish(full,7,1000);
        auto old = publication.snapshot()->revision;
        publication.publish(full,8,1100);
        assert(!matchesCompositionRevision(publication.snapshot(),7,old));
        assert(!matchesCompositionRevision(publication.snapshot(),8,old));
        old = publication.snapshot()->revision;
        publication.invalidate();
        assert(!publication.snapshot());
        publication.publish(full,8,1200);
        assert(publication.snapshot()->revision != old);
        changed = full; changed.surfaceWidth = 0;
        publication.publish(changed,8,1300);
        assert(!publication.snapshot());
        transitions += 3;
    }
    unsigned modeChecks = 0;
    // All combinations, including idle Open Gate video with no crop/recording.
    for (unsigned mask=0; mask<64; ++mask) {
        const auto live = compositionPreviewIsLivePhoto(mask&1, mask&2, mask&4, mask&8, mask&16, mask&32);
        assert(live == (mask == 0));
        ++modeChecks;
    }
    std::cout << "PASS: " << cases << " generation, anchor and face projection configurations\n";
    std::cout << "PASS: " << transitions << " geometry revision transitions and " << modeChecks << " photo/video gate combinations\n";
}
