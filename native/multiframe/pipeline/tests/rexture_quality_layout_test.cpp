#include <rawr/raw_gpu_pipeline/RextureRecorder.h>

#include <algorithm>
#include <cassert>

using namespace rawr::raw_gpu_pipeline;

int main() {
    const auto geometry = makeMultiframeGeometry(4000, 3000, 1.0f);
    const auto find = [](const ScratchLayout& layout, const std::string& name) -> const ImageSpec& {
        const auto it = std::find_if(layout.images.begin(), layout.images.end(),
                                     [&](const auto& image) { return image.name == name; });
        assert(it != layout.images.end());
        return *it;
    };
    const auto quality = makeRextureScratchLayout(geometry);
    const auto half = makeRextureScratchLayout(geometry, false, true, false, true);
    const auto noMotion = makeRextureScratchLayout(geometry, false, true, false, false, false);
    const auto both = makeRextureScratchLayout(geometry, false, true, false, true, false);
    const auto verify = makeRextureScratchLayout(geometry, true, true, false, true);
    for (const std::string who : {"rx_base_", "rx_alt_"}) {
        for (int i = 0; i < 4; ++i) {
            const auto name = who + "l" + std::to_string(i);
            assert(find(quality, name).storage == PixelStorage::R32Float);
            assert(find(half, name).storage == PixelStorage::R16Float);
            assert(find(noMotion, name).storage == PixelStorage::R32Float);
            assert(find(both, name).storage == PixelStorage::R16Float);
            assert(find(verify, name).storage == PixelStorage::R32Float);
        }
    }
    for (const char* name : {"rx_fit_w", "rx_fit_w_b"}) {
        assert(find(quality, name).extent.width == geometry.guide.width);
        assert(find(half, name).extent.height == geometry.guide.height);
        assert(find(noMotion, name).extent.width == 1 && find(noMotion, name).extent.height == 1);
        assert(find(both, name).extent.width == 1 && find(both, name).extent.height == 1);
    }
    assert(aliasedImageBytes(half) < aliasedImageBytes(quality));
    assert(aliasedImageBytes(noMotion) < aliasedImageBytes(quality));
    assert(aliasedImageBytes(both) < aliasedImageBytes(half));
    const rawr::raw_merge_rexture_gpu::Config defaults{};
    assert(!defaults.narrowAlignmentSearch && defaults.fitMotionCheck);
}
