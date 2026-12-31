#pragma once
#include "Pyramid.h"
namespace rawr::mfsr {
// Internal registration of a candidate against the fixed anchor. Does not
// authorize a two-frame reconstruction.
bool registerCandidate(Size s,Bayer phase,Geometry geometry,const Frame& reference,Frame& candidate,Pyramid& cache,PyramidBackend* device);
}
