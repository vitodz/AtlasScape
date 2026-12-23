// AtlasScape Core - Geodesy helpers (WGS84 <-> UTM)
#pragma once

#include <cmath>

namespace atlasscape {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;
constexpr double kEarthRadiusM = 6371000.0;

struct LatLon {
    double lat = 0.0;  // degrees, WGS84
    double lon = 0.0;  // degrees, WGS84
};

struct Utm {
    double easting = 0.0;   // metres
    double northing = 0.0;  // metres
    int zone = 31;          // 1..60
    bool north = true;
};

// UTM zone for a longitude (Algeria spans zones 29..32 North).
int utmZoneForLon(double lonDeg);

// Forward / inverse transverse Mercator on WGS84 (accuracy well below 1 m).
Utm latLonToUtm(const LatLon& p, int forcedZone = 0);
LatLon utmToLatLon(const Utm& u);

// Great-circle distance in metres.
double haversineM(const LatLon& a, const LatLon& b);

}  // namespace atlasscape
