// AtlasScape Core - Minimal PNG writer and colour legends (no dependencies)
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "atlasscape/raster.h"

namespace atlasscape {

struct Rgba {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

// Writes an 8-bit RGBA PNG (uncompressed deflate blocks - simple and portable).
void writePng(const std::string& path, int width, int height, const std::vector<Rgba>& pixels);

// Threshold legend: a value v gets the colour of the first entry with v >= threshold
// (entries sorted from highest to lowest threshold).
struct LegendEntry {
    double threshold;
    Rgba color;
    std::string label;
};

std::vector<LegendEntry> rsrpLegend();  // Atoll-like RSRP classes (dBm)
std::vector<LegendEntry> sinrLegend();  // SINR classes (dB)

// Colourise a raster with a legend; no-data pixels become transparent.
void writeLegendPng(const std::string& path, const Raster& r, const std::vector<LegendEntry>& legend);

// Distinct colours per best server index.
void writeBestServerPng(const std::string& path, const Raster& bestServer);

// Hill-shaded grey image of a DEM (for quick visual checks).
void writeHillshadePng(const std::string& path, const Raster& dem);

}  // namespace atlasscape
