// AtlasScape Core - WGS84 <-> UTM (Snyder / USGS formulas)
#include "atlasscape/geo.h"

namespace atlasscape {

namespace {
constexpr double kA = 6378137.0;               // WGS84 semi-major axis
constexpr double kF = 1.0 / 298.257223563;     // WGS84 flattening
constexpr double kK0 = 0.9996;                 // UTM scale factor
constexpr double kE2 = kF * (2.0 - kF);        // first eccentricity squared
constexpr double kEp2 = kE2 / (1.0 - kE2);     // second eccentricity squared
constexpr double kFalseEasting = 500000.0;
constexpr double kFalseNorthingSouth = 10000000.0;

double centralMeridianDeg(int zone) { return -183.0 + 6.0 * zone; }

double meridionalArc(double phi) {
    const double e4 = kE2 * kE2, e6 = e4 * kE2;
    return kA * ((1 - kE2 / 4 - 3 * e4 / 64 - 5 * e6 / 256) * phi -
                 (3 * kE2 / 8 + 3 * e4 / 32 + 45 * e6 / 1024) * std::sin(2 * phi) +
                 (15 * e4 / 256 + 45 * e6 / 1024) * std::sin(4 * phi) -
                 (35 * e6 / 3072) * std::sin(6 * phi));
}
}  // namespace

int utmZoneForLon(double lonDeg) {
    int z = static_cast<int>(std::floor((lonDeg + 180.0) / 6.0)) + 1;
    if (z < 1) z = 1;
    if (z > 60) z = 60;
    return z;
}

Utm latLonToUtm(const LatLon& p, int forcedZone) {
    Utm u;
    u.zone = forcedZone > 0 ? forcedZone : utmZoneForLon(p.lon);
    u.north = p.lat >= 0.0;
    const double phi = p.lat * kDegToRad;
    const double lam = p.lon * kDegToRad;
    const double lam0 = centralMeridianDeg(u.zone) * kDegToRad;

    const double sinP = std::sin(phi), cosP = std::cos(phi), tanP = std::tan(phi);
    const double N = kA / std::sqrt(1 - kE2 * sinP * sinP);
    const double T = tanP * tanP;
    const double C = kEp2 * cosP * cosP;
    const double A = cosP * (lam - lam0);
    const double M = meridionalArc(phi);

    const double A2 = A * A, A3 = A2 * A, A4 = A3 * A, A5 = A4 * A, A6 = A5 * A;
    u.easting = kFalseEasting +
                kK0 * N * (A + (1 - T + C) * A3 / 6 + (5 - 18 * T + T * T + 72 * C - 58 * kEp2) * A5 / 120);
    u.northing = kK0 * (M + N * tanP * (A2 / 2 + (5 - T + 9 * C + 4 * C * C) * A4 / 24 +
                                        (61 - 58 * T + T * T + 600 * C - 330 * kEp2) * A6 / 720));
    if (!u.north) u.northing += kFalseNorthingSouth;
    return u;
}

LatLon utmToLatLon(const Utm& u) {
    const double x = u.easting - kFalseEasting;
    const double y = u.north ? u.northing : u.northing - kFalseNorthingSouth;
    const double M = y / kK0;
    const double e4 = kE2 * kE2, e6 = e4 * kE2;
    const double mu = M / (kA * (1 - kE2 / 4 - 3 * e4 / 64 - 5 * e6 / 256));
    const double e1 = (1 - std::sqrt(1 - kE2)) / (1 + std::sqrt(1 - kE2));

    const double phi1 = mu + (3 * e1 / 2 - 27 * e1 * e1 * e1 / 32) * std::sin(2 * mu) +
                        (21 * e1 * e1 / 16 - 55 * e1 * e1 * e1 * e1 / 32) * std::sin(4 * mu) +
                        (151 * e1 * e1 * e1 / 96) * std::sin(6 * mu) +
                        (1097 * e1 * e1 * e1 * e1 / 512) * std::sin(8 * mu);

    const double sin1 = std::sin(phi1), cos1 = std::cos(phi1), tan1 = std::tan(phi1);
    const double C1 = kEp2 * cos1 * cos1;
    const double T1 = tan1 * tan1;
    const double N1 = kA / std::sqrt(1 - kE2 * sin1 * sin1);
    const double R1 = kA * (1 - kE2) / std::pow(1 - kE2 * sin1 * sin1, 1.5);
    const double D = x / (N1 * kK0);
    const double D2 = D * D, D3 = D2 * D, D4 = D3 * D, D5 = D4 * D, D6 = D5 * D;

    LatLon p;
    p.lat = (phi1 - (N1 * tan1 / R1) *
                        (D2 / 2 - (5 + 3 * T1 + 10 * C1 - 4 * C1 * C1 - 9 * kEp2) * D4 / 24 +
                         (61 + 90 * T1 + 298 * C1 + 45 * T1 * T1 - 252 * kEp2 - 3 * C1 * C1) * D6 / 720)) *
            kRadToDeg;
    p.lon = centralMeridianDeg(u.zone) +
            ((D - (1 + 2 * T1 + C1) * D3 / 6 + (5 - 2 * C1 + 28 * T1 - 3 * C1 * C1 + 8 * kEp2 + 24 * T1 * T1) * D5 / 120) /
             cos1) *
                kRadToDeg;
    return p;
}

double haversineM(const LatLon& a, const LatLon& b) {
    const double dLat = (b.lat - a.lat) * kDegToRad;
    const double dLon = (b.lon - a.lon) * kDegToRad;
    const double s = std::sin(dLat / 2) * std::sin(dLat / 2) +
                     std::cos(a.lat * kDegToRad) * std::cos(b.lat * kDegToRad) * std::sin(dLon / 2) * std::sin(dLon / 2);
    return 2 * kEarthRadiusM * std::asin(std::sqrt(s));
}

}  // namespace atlasscape
