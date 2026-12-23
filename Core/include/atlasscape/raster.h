// AtlasScape Core - Georeferenced rasters (DEM, clutter, coverage results)
#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "atlasscape/geo.h"

namespace atlasscape {

enum class CrsKind { Geographic, Utm };

struct GeoRef {
    CrsKind kind = CrsKind::Geographic;
    int utmZone = 31;      // used when kind == Utm
    bool utmNorth = true;
    // Centre of the upper-left pixel (ESRI BIL convention: ULXMAP / ULYMAP).
    double ulx = 0.0;      // lon (deg) or easting (m)
    double uly = 0.0;      // lat (deg) or northing (m)
    double xdim = 1.0;     // pixel size along x (deg or m)
    double ydim = 1.0;     // pixel size along y (deg or m), positive
};

// Single-band raster stored as float in memory.
// The on-disk type is preserved for writing (8/16/32-bit int or float32).
class Raster {
public:
    enum class PixelType { UInt8, Int16, UInt16, Int32, Float32 };

    Raster() = default;
    Raster(int cols, int rows, const GeoRef& ref, float fill = 0.0f);

    int cols() const { return cols_; }
    int rows() const { return rows_; }
    const GeoRef& geoRef() const { return ref_; }
    GeoRef& geoRef() { return ref_; }
    bool empty() const { return data_.empty(); }

    float noData() const { return noData_; }
    void setNoData(float v) { noData_ = v; hasNoData_ = true; }
    bool hasNoData() const { return hasNoData_; }
    bool isNoData(float v) const { return hasNoData_ && v == noData_; }

    PixelType pixelType() const { return pixelType_; }
    void setPixelType(PixelType t) { pixelType_ = t; }

    float at(int col, int row) const { return data_[static_cast<size_t>(row) * cols_ + col]; }
    float& at(int col, int row) { return data_[static_cast<size_t>(row) * cols_ + col]; }
    std::vector<float>& data() { return data_; }
    const std::vector<float>& data() const { return data_; }

    // Map coordinates of a pixel centre (in the raster's own CRS).
    double xOf(int col) const { return ref_.ulx + col * ref_.xdim; }
    double yOf(int row) const { return ref_.uly - row * ref_.ydim; }

    // Bilinear sample at a WGS84 position. Returns NaN outside / on no-data.
    float sampleBilinear(const LatLon& p) const;
    // Nearest-neighbour sample (for categorical rasters such as clutter).
    float sampleNearest(const LatLon& p) const;
    // Same, with coordinates already expressed in the raster CRS.
    float sampleBilinearNative(double x, double y) const;
    float sampleNearestNative(double x, double y) const;

    // Convert a WGS84 position to the raster CRS.
    void toNative(const LatLon& p, double& x, double& y) const;

    // ESRI BIL (.bil + .hdr). Path may be the .bil or the .hdr.
    // Extra optional header keys understood: ATLASSCAPE_CRS (GEOGRAPHIC|UTM),
    // ATLASSCAPE_UTM_ZONE, ATLASSCAPE_UTM_HEMISPHERE (N|S).
    // If the header has no CRS key, coordinates with |x|<=180 are treated as
    // geographic, otherwise as UTM in `defaultUtmZone`.
    static Raster loadBil(const std::string& path, int defaultUtmZone = 31);
    void saveBil(const std::string& path) const;

private:
    int cols_ = 0;
    int rows_ = 0;
    GeoRef ref_;
    std::vector<float> data_;
    float noData_ = std::numeric_limits<float>::lowest();
    bool hasNoData_ = false;
    PixelType pixelType_ = PixelType::Float32;
};

}  // namespace atlasscape
