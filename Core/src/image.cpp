// AtlasScape Core - PNG writer and legends
#include "atlasscape/image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace atlasscape {

namespace {

uint32_t crc32(const uint8_t* data, size_t n, uint32_t crc = 0xFFFFFFFFu) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

void putBe32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>(x >> 24));
    v.push_back(static_cast<uint8_t>(x >> 16));
    v.push_back(static_cast<uint8_t>(x >> 8));
    v.push_back(static_cast<uint8_t>(x));
}

void writeChunk(std::ofstream& f, const char* type, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> buf;
    putBe32(buf, static_cast<uint32_t>(data.size()));
    buf.insert(buf.end(), type, type + 4);
    buf.insert(buf.end(), data.begin(), data.end());
    const uint32_t c = crc32(buf.data() + 4, buf.size() - 4) ^ 0xFFFFFFFFu;
    putBe32(buf, c);
    f.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
}

Rgba hsv(double h, double s, double v) {
    const double c = v * s, x = c * (1 - std::fabs(std::fmod(h / 60.0, 2.0) - 1)), m = v - c;
    double r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; } else if (h < 120) { r = x; g = c; } else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; } else if (h < 300) { r = x; b = c; } else { r = c; b = x; }
    return {static_cast<uint8_t>((r + m) * 255), static_cast<uint8_t>((g + m) * 255),
            static_cast<uint8_t>((b + m) * 255), 255};
}

}  // namespace

void writePng(const std::string& path, int width, int height, const std::vector<Rgba>& pixels) {
    if (pixels.size() != static_cast<size_t>(width) * height) throw std::runtime_error("writePng: size mismatch");
    std::ofstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot write " + path);
    const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    f.write(reinterpret_cast<const char*>(sig), 8);

    std::vector<uint8_t> ihdr;
    putBe32(ihdr, static_cast<uint32_t>(width));
    putBe32(ihdr, static_cast<uint32_t>(height));
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8-bit RGBA
    writeChunk(f, "IHDR", ihdr);

    // Raw scanlines with filter byte 0.
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(height) * (width * 4 + 1));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        for (int x = 0; x < width; ++x) {
            const Rgba& p = pixels[static_cast<size_t>(y) * width + x];
            raw.insert(raw.end(), {p.r, p.g, p.b, p.a});
        }
    }
    // zlib stream made of stored (uncompressed) deflate blocks.
    std::vector<uint8_t> z = {0x78, 0x01};
    size_t pos = 0;
    do {
        const size_t n = std::min<size_t>(65535, raw.size() - pos);
        const bool last = pos + n == raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(static_cast<uint8_t>(n));
        z.push_back(static_cast<uint8_t>(n >> 8));
        z.push_back(static_cast<uint8_t>(~n));
        z.push_back(static_cast<uint8_t>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<long>(pos), raw.begin() + static_cast<long>(pos + n));
        pos += n;
    } while (pos < raw.size());
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    putBe32(z, (b << 16) | a);
    writeChunk(f, "IDAT", z);
    writeChunk(f, "IEND", {});
}

std::vector<LegendEntry> rsrpLegend() {
    return {
        {-75, {0, 97, 0, 220}, ">= -75 dBm"},
        {-85, {0, 170, 0, 220}, "-85 .. -75 dBm"},
        {-95, {170, 220, 0, 220}, "-95 .. -85 dBm"},
        {-105, {255, 200, 0, 220}, "-105 .. -95 dBm"},
        {-115, {255, 110, 0, 220}, "-115 .. -105 dBm"},
        {-125, {220, 0, 0, 220}, "-125 .. -115 dBm"},
        {-1e9, {120, 0, 60, 160}, "< -125 dBm"},
    };
}

std::vector<LegendEntry> sinrLegend() {
    return {
        {20, {0, 97, 0, 220}, ">= 20 dB"},
        {13, {0, 170, 0, 220}, "13 .. 20 dB"},
        {5, {170, 220, 0, 220}, "5 .. 13 dB"},
        {0, {255, 200, 0, 220}, "0 .. 5 dB"},
        {-3, {255, 110, 0, 220}, "-3 .. 0 dB"},
        {-1e9, {220, 0, 0, 220}, "< -3 dB"},
    };
}

void writeLegendPng(const std::string& path, const Raster& r, const std::vector<LegendEntry>& legend) {
    std::vector<Rgba> px(static_cast<size_t>(r.cols()) * r.rows(), Rgba{0, 0, 0, 0});
    for (size_t i = 0; i < px.size(); ++i) {
        const float v = r.data()[i];
        if (r.isNoData(v) || std::isnan(v)) continue;
        for (const auto& e : legend)
            if (v >= e.threshold) { px[i] = e.color; break; }
    }
    writePng(path, r.cols(), r.rows(), px);
}

void writeBestServerPng(const std::string& path, const Raster& bs) {
    std::vector<Rgba> px(static_cast<size_t>(bs.cols()) * bs.rows(), Rgba{0, 0, 0, 0});
    for (size_t i = 0; i < px.size(); ++i) {
        const int s = static_cast<int>(bs.data()[i]);
        if (s < 0) continue;
        // Golden-angle hue spread gives distinct neighbouring colours.
        Rgba c = hsv(std::fmod(s * 137.508, 360.0), 0.75, 0.95);
        c.a = 200;
        px[i] = c;
    }
    writePng(path, bs.cols(), bs.rows(), px);
}

void writeHillshadePng(const std::string& path, const Raster& dem) {
    const int w = dem.cols(), h = dem.rows();
    std::vector<Rgba> px(static_cast<size_t>(w) * h);
    // Pixel size in metres (approximate for geographic rasters).
    double sx = dem.geoRef().xdim, sy = dem.geoRef().ydim;
    if (dem.geoRef().kind == CrsKind::Geographic) {
        const double lat = dem.yOf(h / 2) * kDegToRad;
        sx *= 111320.0 * std::cos(lat);
        sy *= 110540.0;
    }
    const double az = 315 * kDegToRad, alt = 45 * kDegToRad;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto at = [&](int cx, int cy) {
                cx = std::clamp(cx, 0, w - 1);
                cy = std::clamp(cy, 0, h - 1);
                return static_cast<double>(dem.at(cx, cy));
            };
            const double dzdx = (at(x + 1, y) - at(x - 1, y)) / (2 * sx);
            const double dzdy = (at(x, y - 1) - at(x, y + 1)) / (2 * sy);
            const double slope = std::atan(std::sqrt(dzdx * dzdx + dzdy * dzdy));
            const double aspect = std::atan2(dzdy, -dzdx);
            double v = std::cos(alt) * std::cos(slope) + std::sin(alt) * std::sin(slope) * std::cos(az - aspect);
            v = std::clamp(v, 0.0, 1.0);
            const uint8_t g = static_cast<uint8_t>(40 + v * 215);
            px[static_cast<size_t>(y) * w + x] = {g, g, g, 255};
        }
    writePng(path, w, h, px);
}

}  // namespace atlasscape
