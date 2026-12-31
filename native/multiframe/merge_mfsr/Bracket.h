#pragma once
#include "Reference.h"
namespace rawr::mfsr {
// Fixed gain, relative to the primary duration. Inputs already divided
// by the measured exposure ratio, before white balance and lens shading.
struct Companion { Frame frame; float ratio{}; };
bool alignCompanion(Size,Bayer,Geometry,const Frame&,Companion&);
struct Corrections { int highlights{},shadows{}; };
// Opt-in experiment on a reconstructed Freeze row. Keeps the main stack's
// motion decisions and leaves its detail estimator unchanged.
bool supplement(Size,Bayer,Scale,Blend,int y,std::span<Pixel> row,
                std::span<const Companion>,Corrections&);
}
