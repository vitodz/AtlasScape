// AtlasScape Core - Raster I/O and sampling
#include "atlasscape/raster.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace atlasscape {

namespace {

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string stripExt(const std::string& path) {
    const auto dot = path.find_last_of('.');
    const auto slash = path.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return path;
    return path.substr(0, dot);
}

bool hostIsLittleEndian() {
    const uint16_t v = 1;
    uint8_t b;
    std::memcpy(&b, &v, 1);
    return b == 1;
}

void swapBytes(char* p, int n) { std::reverse(p, p + n); }

int bytesPerPixel(Raster::PixelType t) {
    switch (t) {
        case Raster::PixelType::UInt8: return 1;
        case Raster::PixelType::Int16:
        case Raster::PixelType::UInt16: return 2;
        case Raster::PixelType::Int32:
        case Raster::PixelType::Float32: return 4;
    }
    return 4;
}

}  // namespace

Raster::Raster(int cols, int rows, const GeoRef& ref, float fill)
    : cols_(cols), rows_(rows), ref_(ref), data_(static_cast<size_t>(cols) * rows, fill) {}

void Raster::toNative(const LatLon& p, double& x, double& y) const {
    if (ref_.kind == CrsKind::Geographic) {
        x = p.lon;
        y = p.lat;
    } else {
        const Utm u = latLonToUtm(p, ref_.utmZone);
        x = u.easting;
        y = u.north == ref_.utmNorth ? u.northing : (ref_.utmNorth ? u.northing - 1e7 : u.northing + 1e7);
    }
}

float Raster::sampleBilinearNative(double x, double y) const {
    const double fc = (x - ref_.ulx) / ref_.xdim;
    const double fr = (ref_.uly - y) / ref_.ydim;
    if (fc < 0 || fr < 0 || fc > cols_ - 1 || fr > rows_ - 1) return std::nanf("");
    const int c0 = static_cast<int>(fc), r0 = static_cast<int>(fr);
    const int c1 = std::min(c0 + 1, cols_ - 1), r1 = std::min(r0 + 1, rows_ - 1);
    const float v00 = at(c0, r0), v10 = at(c1, r0), v01 = at(c0, r1), v11 = at(c1, r1);
    if (isNoData(v00) || isNoData(v10) || isNoData(v01) || isNoData(v11)) return sampleNearestNative(x, y);
    const double tx = fc - c0, ty = fr - r0;
    return static_cast<float>((v00 * (1 - tx) + v10 * tx) * (1 - ty) + (v01 * (1 - tx) + v11 * tx) * ty);
}

float Raster::sampleNearestNative(double x, double y) const {
    const int c = static_cast<int>(std::lround((x - ref_.ulx) / ref_.xdim));
    const int r = static_cast<int>(std::lround((ref_.uly - y) / ref_.ydim));
    if (c < 0 || r < 0 || c >= cols_ || r >= rows_) return std::nanf("");
    const float v = at(c, r);
    return isNoData(v) ? std::nanf("") : v;
}

float Raster::sampleBilinear(const LatLon& p) const {
    double x, y;
    toNative(p, x, y);
    return sampleBilinearNative(x, y);
}

float Raster::sampleNearest(const LatLon& p) const {
    double x, y;
    toNative(p, x, y);
    return sampleNearestNative(x, y);
}

Raster Raster::loadBil(const std::string& path, int defaultUtmZone) {
    const std::string base = stripExt(path);
    std::ifstream hdr(base + ".hdr");
    if (!hdr) hdr.open(base + ".HDR");
    if (!hdr) throw std::runtime_error("BIL header not found: " + base + ".hdr");

    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(hdr, line)) {
        std::istringstream ls(line);
        std::string k, v;
        if (ls >> k >> v) kv[upper(k)] = v;
    }
    auto num = [&](const char* k, double def) { return kv.count(k) ? std::stod(kv[k]) : def; };

    const int cols = static_cast<int>(num("NCOLS", 0));
    const int rows = static_cast<int>(num("NROWS", 0));
    if (cols <= 0 || rows <= 0) throw std::runtime_error("BIL header missing NCOLS/NROWS: " + path);
    if (num("NBANDS", 1) != 1) throw std::runtime_error("Only single-band BIL is supported: " + path);
    const int nbits = static_cast<int>(num("NBITS", 8));
    const std::string ptype = kv.count("PIXELTYPE") ? upper(kv["PIXELTYPE"]) : "";
    const std::string border = kv.count("BYTEORDER") ? upper(kv["BYTEORDER"]) : "I";

    PixelType t;
    if (ptype == "FLOAT" && nbits == 32) t = PixelType::Float32;
    else if (nbits == 8) t = PixelType::UInt8;
    else if (nbits == 16) t = ptype == "SIGNEDINT" ? PixelType::Int16 : PixelType::UInt16;
    else if (nbits == 32) t = PixelType::Int32;
    else throw std::runtime_error("Unsupported BIL pixel format in " + path);
    // Most DEM BILs with 16 bits are signed even when PIXELTYPE is omitted.
    if (nbits == 16 && ptype.empty()) t = PixelType::Int16;

    GeoRef ref;
    ref.xdim = num("XDIM", 1.0);
    ref.ydim = num("YDIM", 1.0);
    ref.ulx = num("ULXMAP", 0.0);
    ref.uly = num("ULYMAP", rows - 1.0);
    if (kv.count("ATLASSCAPE_CRS")) {
        ref.kind = upper(kv["ATLASSCAPE_CRS"]) == "UTM" ? CrsKind::Utm : CrsKind::Geographic;
    } else {
        ref.kind = std::fabs(ref.ulx) <= 180.0 && std::fabs(ref.uly) <= 90.0 ? CrsKind::Geographic : CrsKind::Utm;
    }
    ref.utmZone = static_cast<int>(num("ATLASSCAPE_UTM_ZONE", defaultUtmZone));
    ref.utmNorth = !(kv.count("ATLASSCAPE_UTM_HEMISPHERE") && upper(kv["ATLASSCAPE_UTM_HEMISPHERE"]) == "S");

    Raster r(cols, rows, ref);
    r.pixelType_ = t;
    if (kv.count("NODATA")) r.setNoData(static_cast<float>(std::stod(kv["NODATA"])));

    std::ifstream bin(base + ".bil", std::ios::binary);
    if (!bin) bin.open(base + ".BIL", std::ios::binary);
    if (!bin) throw std::runtime_error("BIL data not found: " + base + ".bil");

    const int bpp = bytesPerPixel(t);
    const bool fileLittle = border != "M";
    const bool swap = fileLittle != hostIsLittleEndian();
    std::vector<char> rowBuf(static_cast<size_t>(cols) * bpp);
    for (int y = 0; y < rows; ++y) {
        if (!bin.read(rowBuf.data(), static_cast<std::streamsize>(rowBuf.size())))
            throw std::runtime_error("BIL data truncated: " + path);
        for (int x = 0; x < cols; ++x) {
            char* p = rowBuf.data() + static_cast<size_t>(x) * bpp;
            if (swap && bpp > 1) swapBytes(p, bpp);
            float v = 0;
            switch (t) {
                case PixelType::UInt8: v = static_cast<uint8_t>(*p); break;
                case PixelType::Int16: { int16_t s; std::memcpy(&s, p, 2); v = s; break; }
                case PixelType::UInt16: { uint16_t s; std::memcpy(&s, p, 2); v = s; break; }
                case PixelType::Int32: { int32_t s; std::memcpy(&s, p, 4); v = static_cast<float>(s); break; }
                case PixelType::Float32: std::memcpy(&v, p, 4); break;
            }
            r.at(x, y) = v;
        }
    }
    return r;
}

void Raster::saveBil(const std::string& path) const {
    const std::string base = stripExt(path);
    std::ofstream hdr(base + ".hdr");
    if (!hdr) throw std::runtime_error("Cannot write " + base + ".hdr");
    const int bpp = bytesPerPixel(pixelType_);
    hdr.precision(12);
    hdr << "BYTEORDER I\nLAYOUT BIL\n"
        << "NROWS " << rows_ << "\nNCOLS " << cols_ << "\nNBANDS 1\n"
        << "NBITS " << bpp * 8 << "\n";
    if (pixelType_ == PixelType::Float32) hdr << "PIXELTYPE FLOAT\n";
    else if (pixelType_ == PixelType::Int16 || pixelType_ == PixelType::Int32) hdr << "PIXELTYPE SIGNEDINT\n";
    else hdr << "PIXELTYPE UNSIGNEDINT\n";
    hdr << "ULXMAP " << ref_.ulx << "\nULYMAP " << ref_.uly << "\n"
        << "XDIM " << ref_.xdim << "\nYDIM " << ref_.ydim << "\n";
    if (hasNoData_) hdr << "NODATA " << noData_ << "\n";
    hdr << "ATLASSCAPE_CRS " << (ref_.kind == CrsKind::Utm ? "UTM" : "GEOGRAPHIC") << "\n";
    if (ref_.kind == CrsKind::Utm)
        hdr << "ATLASSCAPE_UTM_ZONE " << ref_.utmZone << "\nATLASSCAPE_UTM_HEMISPHERE " << (ref_.utmNorth ? "N" : "S") << "\n";

    std::ofstream bin(base + ".bil", std::ios::binary);
    if (!bin) throw std::runtime_error("Cannot write " + base + ".bil");
    const bool swap = !hostIsLittleEndian();
    std::vector<char> rowBuf(static_cast<size_t>(cols_) * bpp);
    for (int y = 0; y < rows_; ++y) {
        for (int x = 0; x < cols_; ++x) {
            char* p = rowBuf.data() + static_cast<size_t>(x) * bpp;
            const float v = at(x, y);
            switch (pixelType_) {
                case PixelType::UInt8: { uint8_t s = static_cast<uint8_t>(std::clamp(v, 0.f, 255.f)); *p = static_cast<char>(s); break; }
                case PixelType::Int16: { int16_t s = static_cast<int16_t>(std::clamp(std::round(v), -32768.f, 32767.f)); std::memcpy(p, &s, 2); break; }
                case PixelType::UInt16: { uint16_t s = static_cast<uint16_t>(std::clamp(std::round(v), 0.f, 65535.f)); std::memcpy(p, &s, 2); break; }
                case PixelType::Int32: { int32_t s = static_cast<int32_t>(std::round(v)); std::memcpy(p, &s, 4); break; }
                case PixelType::Float32: std::memcpy(p, &v, 4); break;
            }
            if (swap && bpp > 1) swapBytes(p, bpp);
        }
        bin.write(rowBuf.data(), static_cast<std::streamsize>(rowBuf.size()));
    }
}

}  // namespace atlasscape
