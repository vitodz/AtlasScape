// AtlasScape Core - Propagation models
#include "atlasscape/propagation.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace atlasscape {

namespace {
constexpr double kSpeedOfLight = 299792458.0;

double log10c(double v) { return std::log10(std::max(v, 1e-9)); }

// Mobile antenna correction a(hm), small/medium city.
double hataMobileCorrection(double f, double hm) {
    return (1.1 * log10c(f) - 0.7) * hm - (1.56 * log10c(f) - 0.8);
}

// Interpolated destination point at fraction t along a -> b (short distances: linear in lat/lon is fine).
LatLon lerp(const LatLon& a, const LatLon& b, double t) {
    return {a.lat + (b.lat - a.lat) * t, a.lon + (b.lon - a.lon) * t};
}

// Earth bulge (m) at distance d1 from one end and d2 from the other.
double bulge(double d1, double d2, double k) { return d1 * d2 / (2.0 * k * kEarthRadiusM); }

// Recursive Deygout over points[i0..i1] with end heights h0/h1 (AMSL incl. antennas).
double deygoutRec(const std::vector<ProfilePoint>& pts, int i0, int i1, double h0, double h1, double lambda,
                  double k, int depth) {
    if (i1 - i0 < 2 || depth > 2) return 0.0;
    const double d0 = pts[i0].distanceM, dEnd = pts[i1].distanceM, dTot = dEnd - d0;
    if (dTot <= 0) return 0.0;
    double bestV = -1e9;
    int bestI = -1;
    for (int i = i0 + 1; i < i1; ++i) {
        const double d1 = pts[i].distanceM - d0, d2 = dEnd - pts[i].distanceM;
        if (d1 <= 0 || d2 <= 0) continue;
        const double los = h0 + (h1 - h0) * d1 / dTot;
        const double obstacle = pts[i].groundM + bulge(d1, d2, k);
        const double hObs = obstacle - los;
        const double v = hObs * std::sqrt(2.0 * dTot / (lambda * d1 * d2));
        if (v > bestV) { bestV = v; bestI = i; }
    }
    // Only obstacles that actually cut the line of sight are counted: the ground
    // clearance effects of an unobstructed path are already part of the empirical
    // models (Hata / SPM), counting them again would double the loss.
    if (bestI < 0 || bestV <= 0.0) return 0.0;
    const double edgeH = pts[bestI].groundM + bulge(pts[bestI].distanceM - d0, dEnd - pts[bestI].distanceM, k);
    double loss = knifeEdgeLossDb(bestV);
    loss += deygoutRec(pts, i0, bestI, h0, edgeH, lambda, k, depth + 1);
    loss += deygoutRec(pts, bestI, i1, edgeH, h1, lambda, k, depth + 1);
    return loss;
}
}  // namespace

double freeSpaceLossDb(double distanceM, double freqMhz) {
    const double dKm = std::max(distanceM, 1.0) / 1000.0;
    return 32.45 + 20.0 * log10c(dKm) + 20.0 * log10c(freqMhz);
}

double hataLossDb(double distanceM, double f, double hb, double hm, HataEnvironment env) {
    const double dKm = std::max(distanceM, 20.0) / 1000.0;
    hb = std::clamp(hb, 1.0, 1000.0);
    const double a = hataMobileCorrection(f, hm);
    double base;
    if (f <= 1500.0) {
        base = 69.55 + 26.16 * log10c(f);
    } else {
        base = 46.3 + 33.9 * log10c(f) + (env == HataEnvironment::DenseUrban ? 3.0 : 0.0);
    }
    double L = base - 13.82 * log10c(hb) - a + (44.9 - 6.55 * log10c(hb)) * log10c(dKm);
    if (f <= 1500.0 && env == HataEnvironment::DenseUrban) L += 3.0;
    const double lf = log10c(f / 28.0);
    if (env == HataEnvironment::Suburban) L -= 2.0 * lf * lf + 5.4;
    if (env == HataEnvironment::Rural) L -= 4.78 * log10c(f) * log10c(f) - 18.33 * log10c(f) + 40.94;
    return L;
}

double umaLossDb(double distanceM, double freqMhz, double hBs, double hUt, bool clear) {
    const double d2 = std::max(distanceM, 10.0), fGhz = freqMhz / 1000.0, dh = hBs - hUt;
    const double d3 = std::sqrt(d2 * d2 + dh * dh), f20 = 20.0 * log10c(fGhz);
    const double breakM = 4.0 * std::max(hBs - 1.0, 0.1) * std::max(hUt - 1.0, 0.1) * freqMhz * 1e6 / kSpeedOfLight;
    const double los = d2 <= breakM ? 28.0 + 22.0 * log10c(d3) + f20
                                    : 28.0 + 40.0 * log10c(d3) + f20 - 9.0 * log10c(breakM * breakM + dh * dh);
    const double nlos = std::max(los, 13.54 + 39.08 * log10c(d3) + f20 - 0.6 * (hUt - 1.5));
    // Probability for a receiver up to 13 m above ground.
    const double p = !clear ? 0.0 : d2 <= 18.0 ? 1.0 : 18.0 / d2 + std::exp(-d2 / 63.0) * (1.0 - 18.0 / d2);
    return p * los + (1.0 - p) * nlos;
}

double rmaLossDb(double distanceM, double freqMhz, double hBs, double hUt, bool clear) {
    constexpr double h = 5.0, w = 20.0;   // default building height and street width (m)
    hBs = std::clamp(hBs, 10.0, 150.0);
    hUt = std::clamp(hUt, 1.0, 10.0);
    const double d2 = std::max(distanceM, 10.0), fGhz = freqMhz / 1000.0, dh = hBs - hUt;
    const double h172 = std::pow(h, 1.72);
    auto near = [&](double d) {
        return 20.0 * log10c(40.0 * kPi * d * fGhz / 3.0) + std::min(0.03 * h172, 10.0) * log10c(d) -
               std::min(0.044 * h172, 14.77) + 0.002 * log10c(h) * d;
    };
    const double d3 = std::sqrt(d2 * d2 + dh * dh);
    const double breakM = 2.0 * kPi * hBs * hUt * freqMhz * 1e6 / kSpeedOfLight;
    const double los = d2 <= breakM ? near(d3) : near(breakM) + 40.0 * log10c(d3 / breakM);
    const double lu = log10c(11.75 * hUt);
    const double blocked = 161.04 - 7.1 * log10c(w) + 7.5 * log10c(h) -
                           (24.37 - 3.7 * (h / hBs) * (h / hBs)) * log10c(hBs) +
                           (43.42 - 3.1 * log10c(hBs)) * (log10c(d3) - 3.0) + 20.0 * log10c(fGhz) - (3.2 * lu * lu - 4.97);
    const double nlos = std::max(los, blocked);
    const double p = !clear ? 0.0 : d2 <= 10.0 ? 1.0 : std::exp(-(d2 - 10.0) / 1000.0);
    return p * los + (1.0 - p) * nlos;
}

double knifeEdgeLossDb(double v) {
    if (v <= -0.78) return 0.0;
    return 6.9 + 20.0 * std::log10(std::sqrt((v - 0.1) * (v - 0.1) + 1.0) + v - 0.1);
}

TerrainProfile extractProfile(const Raster& dem, const LatLon& a, const LatLon& b, double stepM) {
    TerrainProfile p;
    const double total = haversineM(a, b);
    const int n = std::max(2, static_cast<int>(std::ceil(total / std::max(stepM, 1.0))) + 1);
    p.points.reserve(n);
    float last = 0.0f;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / (n - 1);
        float h = dem.sampleBilinear(lerp(a, b, t));
        if (std::isnan(h)) h = last;  // outside the DEM: hold the last valid value
        last = h;
        p.points.push_back({total * t, h});
    }
    return p;
}

double deygoutLossDb(const TerrainProfile& profile, double txHeightAglM, double rxHeightAglM, double freqMhz,
                     double kFactor) {
    const auto& pts = profile.points;
    if (pts.size() < 3) return 0.0;
    const double lambda = kSpeedOfLight / (freqMhz * 1e6);
    const double h0 = pts.front().groundM + txHeightAglM;
    const double h1 = pts.back().groundM + rxHeightAglM;
    return deygoutRec(pts, 0, static_cast<int>(pts.size()) - 1, h0, h1, lambda, kFactor, 0);
}

ModelKind parseModelKind(const std::string& s) {
    std::string l;
    for (char c : s) l += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return findModel(l).kind;
}

const std::vector<ModelChoice>& modelChoices() {
    using K = ModelKind;
    using E = HataEnvironment;
    static const std::vector<ModelChoice> all = {
        {"spm", "SPM", "Standard model with land cover, 150-2000 MHz", K::Spm, E::Urban, true},
        {"uma", "3GPP UMa", "Towns, masts above the roofs, 4G and 5G", K::UMa, E::Urban, true},
        {"rma", "3GPP RMa", "Countryside, 4G and 5G", K::RMa, E::Rural, true},
        {"hata-suburban", "Hata suburban", "Edge of towns, 150-2000 MHz", K::Hata, E::Suburban, true},
        {"hata-rural", "Hata rural", "Open country, 150-2000 MHz", K::Hata, E::Rural, true},
        {"fspl", "Free space", "Terrain only: the best possible case", K::FreeSpace, E::Urban, true},
        {"hata", "Hata urban", "Towns, 150-2000 MHz", K::Hata, E::Urban, false},
        {"hata-dense", "Hata dense urban", "Large cities, 150-2000 MHz", K::Hata, E::DenseUrban, false},
    };
    return all;
}

const ModelChoice& findModel(const std::string& id) {
    const std::string name = id == "freespace" ? "fspl" : id == "cost231" ? "hata" : id;
    std::string known;
    for (const auto& m : modelChoices()) {
        if (name == m.id) return m;
        known += (known.empty() ? "" : " | ") + std::string(m.id);
    }
    throw std::runtime_error("Unknown propagation model: " + id + " (" + known + ")");
}

const ModelChoice& findModel(ModelKind kind, HataEnvironment env) {
    for (const auto& m : modelChoices())
        if (m.kind == kind && (kind != ModelKind::Hata || m.env == env)) return m;
    return modelChoices().front();
}

std::string modelKindName(ModelKind k) {
    switch (k) {
        case ModelKind::FreeSpace: return "fspl";
        case ModelKind::Hata: return "hata";
        case ModelKind::Spm: return "spm";
        case ModelKind::UMa: return "uma";
        case ModelKind::RMa: return "rma";
    }
    return "?";
}

double profileMeanGroundM(const TerrainProfile& profile) {
    if (profile.points.empty()) return 0.0;
    double s = 0.0;
    for (const auto& p : profile.points) s += p.groundM;
    return s / static_cast<double>(profile.points.size());
}

double effectiveTxHeightM(const LinkInput& in) {
    // Antenna height above the mean terrain between tx and rx ("average profile"
    // method), or above the receiver ground when no profile is known.
    // Floored to min(20 m, mast height): empirical models are not valid for
    // very low effective heights, and a receiver above the antenna on a slope
    // is usually in line of sight anyway (handled by the diffraction term).
    const double ref = std::isnan(in.profileMeanGroundM) ? in.rxGroundM : in.profileMeanGroundM;
    const double floorM = std::max(1.0, std::min(20.0, in.txHeightAglM));
    return std::max(floorM, in.txGroundM + in.txHeightAglM - ref);
}

double pathLossDb(ModelKind model, const LinkInput& in, const SpmParams& spm, HataEnvironment hataEnv) {
    const double d = std::max(in.distanceM, 1.0);
    switch (model) {
        case ModelKind::FreeSpace:
            return freeSpaceLossDb(d, in.freqMhz) + in.diffractionDb;
        case ModelKind::Hata: {
            const double base = hataLossDb(d, in.freqMhz, effectiveTxHeightM(in), in.rxHeightAglM, hataEnv);
            const bool urban = hataEnv == HataEnvironment::Urban || hataEnv == HataEnvironment::DenseUrban;
            return std::max(base, freeSpaceLossDb(d, in.freqMhz)) + in.diffractionDb + (urban ? in.clutterLossDb : 0.0);
        }
        case ModelKind::UMa: {
            const double base = umaLossDb(d, in.freqMhz, in.txHeightAglM, in.rxHeightAglM, in.diffractionDb <= 0.0);
            // Open land lowers the loss, but never below free space.
            return std::max(base + in.clutterLossDb, freeSpaceLossDb(d, in.freqMhz)) + in.diffractionDb;
        }
        case ModelKind::RMa: {
            const double base = rmaLossDb(d, in.freqMhz, in.txHeightAglM, in.rxHeightAglM, in.diffractionDb <= 0.0);
            return std::max(base, freeSpaceLossDb(d, in.freqMhz)) + in.diffractionDb;
        }
        case ModelKind::Spm: {
            const double heff = effectiveTxHeightM(in);
            double k1 = spm.k1;
            if (spm.k1Auto) {
                // Hata at 1 m reference: K1 = A(f) - a(hm) - 3*44.9 (d in m instead of km)
                const double f = in.freqMhz;
                const double A = f <= 1500.0 ? 69.55 + 26.16 * log10c(f) : 46.3 + 33.9 * log10c(f);
                k1 = A - hataMobileCorrection(f, in.rxHeightAglM) - 3.0 * 44.9;
            }
            const double ld = log10c(std::max(d, 20.0)), lh = log10c(heff);
            const double base = k1 + spm.k2 * ld + spm.k3 * lh + spm.k5 * ld * lh + spm.k6 * in.rxHeightAglM;
            return std::max(base, freeSpaceLossDb(d, in.freqMhz)) + spm.k4 * in.diffractionDb +
                   spm.kClutter * in.clutterLossDb;
        }
    }
    return 0.0;
}

}  // namespace atlasscape
