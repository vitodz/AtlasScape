// AtlasScape Core - Antenna patterns
#include "atlasscape/antenna.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "atlasscape/geo.h"

namespace atlasscape {

namespace {

double wrap360(double a) {
    a = std::fmod(a, 360.0);
    return a < 0 ? a + 360.0 : a;
}

double wrap180(double a) {
    a = wrap360(a);
    return a > 180.0 ? a - 360.0 : a;
}

// Linear interpolation in a 1-degree table, angle wrapped to [0,360).
double interp(const std::array<double, 360>& t, double angleDeg) {
    const double a = wrap360(angleDeg);
    const int i0 = static_cast<int>(std::floor(a)) % 360;
    const int i1 = (i0 + 1) % 360;
    const double f = a - std::floor(a);
    return t[i0] * (1 - f) + t[i1] * f;
}

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

AntennaPattern AntennaPattern::makeDefault(double gainDbi, double hBeamwidth, double vBeamwidth,
                                           double electricalTiltDeg) {
    AntennaPattern p;
    p.gainDbi = gainDbi;
    p.electricalTiltDeg = electricalTiltDeg;
    std::ostringstream n;
    n << "Default " << hBeamwidth << "deg " << gainDbi << "dBi T" << electricalTiltDeg;
    p.name = n.str();
    constexpr double kAm = 30.0;    // front-to-back ratio
    constexpr double kSla = 30.0;   // side-lobe level limit
    for (int i = 0; i < 360; ++i) {
        const double h = wrap180(i);
        p.horizontal[i] = std::min(12.0 * (h / hBeamwidth) * (h / hBeamwidth), kAm);
        // Vertical index i = depression angle (0 horizon, 90 down, 270 up).
        const double depr = wrap180(i);
        const double d = depr - electricalTiltDeg;
        p.vertical[i] = std::min(12.0 * (d / vBeamwidth) * (d / vBeamwidth), kSla);
    }
    return p;
}

AntennaPattern AntennaPattern::loadMsi(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Cannot open antenna file: " + path);
    AntennaPattern p;
    p.name = path;
    p.horizontal.fill(0.0);
    p.vertical.fill(0.0);

    std::string line;
    enum { None, Horizontal, Vertical } section = None;
    int remaining = 0;
    bool gotH = false, gotV = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ls(line);
        if (section != None && remaining > 0) {
            double ang, att;
            if (ls >> ang >> att) {
                const int idx = static_cast<int>(std::lround(wrap360(ang))) % 360;
                (section == Horizontal ? p.horizontal : p.vertical)[idx] = att;
                if (--remaining == 0) section = None;
                continue;
            }
            section = None;  // malformed block: fall through to keyword parsing
        }
        std::string key;
        if (!(ls >> key)) continue;
        const std::string k = upper(key);
        if (k == "NAME") {
            std::string rest;
            std::getline(ls, rest);
            const auto b = rest.find_first_not_of(" \t");
            if (b != std::string::npos) p.name = rest.substr(b);
        } else if (k == "FREQUENCY") {
            ls >> p.frequencyMhz;
        } else if (k == "GAIN") {
            double g = 0;
            std::string unit;
            ls >> g >> unit;
            // MSI gain is in dBd unless explicitly dBi.
            p.gainDbi = upper(unit) == "DBI" ? g : g + 2.15;
        } else if (k == "ELECTRICAL_TILT" || k == "TILT") {
            std::string maybe;
            if (ls >> maybe) {
                if (upper(maybe) == "ELECTRICAL") ls >> p.electricalTiltDeg;
                else { try { p.electricalTiltDeg = std::stod(maybe); } catch (...) {} }
            }
        } else if (k == "HORIZONTAL") {
            ls >> remaining;
            section = Horizontal;
            gotH = true;
        } else if (k == "VERTICAL") {
            ls >> remaining;
            section = Vertical;
            gotV = true;
        }
    }
    if (!gotH || !gotV) throw std::runtime_error("Antenna file lacks HORIZONTAL/VERTICAL sections: " + path);
    return p;
}

double AntennaPattern::maxAttenuationDb() const {
    double m = 0;
    for (double v : horizontal) m = std::max(m, v);
    return std::max(m, 20.0);
}

double AntennaPattern::attenuationDb(double azimuthOffsetDeg, double depressionDeg, double mechanicalTiltDeg) const {
    // Mechanical tilt rotates the pattern around the horizontal axis; its effect
    // fades to zero at +/-90 deg and reverses behind the antenna.
    const double phi = wrap180(azimuthOffsetDeg);
    const double effDepression = depressionDeg - mechanicalTiltDeg * std::cos(phi * kDegToRad);
    // Behind the antenna the vertical cut is mirrored (180 - theta).
    double vAngle = effDepression;
    if (std::fabs(phi) > 90.0) vAngle = 180.0 - effDepression;
    const double att = interp(horizontal, phi) + interp(vertical, vAngle);
    return std::min(att, maxAttenuationDb());
}

}  // namespace atlasscape
