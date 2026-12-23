// AtlasScape Core - Coverage predictions
#include "atlasscape/coverage.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace atlasscape {

namespace {

constexpr float kNoData = -999.0f;

std::vector<std::string> splitCsv(const std::string& line) {
    const char sep = line.find(';') != std::string::npos ? ';' : ',';
    std::vector<std::string> out;
    std::string cur;
    std::istringstream ls(line);
    while (std::getline(ls, cur, sep)) {
        const auto b = cur.find_first_not_of(" \t\r");
        const auto e = cur.find_last_not_of(" \t\r");
        out.push_back(b == std::string::npos ? "" : cur.substr(b, e - b + 1));
    }
    return out;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

double toD(const std::string& s, double def) {
    if (s.empty()) return def;
    std::string t = s;
    std::replace(t.begin(), t.end(), ',', '.');
    return std::stod(t);
}

// Profile sampled in the DEM's native CRS (avoids a projection per sample).
void nativeProfile(const Raster& dem, double x0, double y0, double x1, double y1, double totalM, double stepM,
                   std::vector<ProfilePoint>& out) {
    const int n = std::max(3, static_cast<int>(std::ceil(totalM / std::max(stepM, 1.0))) + 1);
    out.resize(n);
    float last = 0.0f;
    bool haveLast = false;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / (n - 1);
        float h = dem.sampleBilinearNative(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
        if (std::isnan(h)) h = haveLast ? last : 0.0f;
        last = h;
        haveLast = true;
        out[i] = {totalM * t, h};
    }
}

double clutterLossAt(const LatLon& p, const Raster* clutter, const std::map<int, ClutterClass>* table) {
    if (!clutter || !table) return 0.0;
    const float c = clutter->sampleNearest(p);
    if (std::isnan(c)) return 0.0;
    const auto it = table->find(static_cast<int>(c));
    return it == table->end() ? 0.0 : it->second.lossDb;
}

}  // namespace

std::vector<Sector> loadSectorsCsv(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Cannot open sectors file: " + path);
    std::string line;
    std::vector<std::string> header;
    std::vector<Sector> out;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto f = splitCsv(line);
        if (header.empty()) {
            for (auto& h : f) h = lower(h);
            header = f;
            continue;
        }
        auto get = [&](const char* name) -> std::string {
            for (size_t i = 0; i < header.size(); ++i)
                if (header[i] == name) return i < f.size() ? f[i] : "";
            return "";
        };
        Sector s;
        s.site = get("site");
        s.name = get("sector");
        if (s.name.empty()) s.name = s.site;
        s.position = {toD(get("lat"), 0), toD(get("lon"), 0)};
        s.heightAglM = toD(get("height_m"), s.heightAglM);
        s.azimuthDeg = toD(get("azimuth_deg"), s.azimuthDeg);
        s.mechTiltDeg = toD(get("mech_tilt_deg"), s.mechTiltDeg);
        s.elecTiltDeg = toD(get("elec_tilt_deg"), s.elecTiltDeg);
        s.pilotPowerDbm = toD(get("pilot_power_dbm"), s.pilotPowerDbm);
        s.freqMhz = toD(get("freq_mhz"), s.freqMhz);
        const std::string ant = get("antenna");
        if (!ant.empty()) s.antenna = ant;
        s.lossesDb = toD(get("losses_db"), s.lossesDb);
        out.push_back(s);
    }
    if (out.empty()) throw std::runtime_error("No sector found in " + path);
    return out;
}

std::map<int, ClutterClass> loadClutterTable(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Cannot open clutter table: " + path);
    std::map<int, ClutterClass> t;
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto f = splitCsv(line);
        if (first) { first = false; if (!f.empty() && lower(f[0]) == "code") continue; }
        if (f.size() < 3) continue;
        ClutterClass c;
        c.code = static_cast<int>(toD(f[0], 0));
        c.name = f[1];
        c.lossDb = toD(f[2], 0);
        if (f.size() > 3) c.heightM = toD(f[3], 0);
        t[c.code] = c;
    }
    return t;
}

const AntennaPattern& AntennaLibrary::get(const Sector& s) {
    std::string key = s.antenna;
    const bool isDefault = key.empty() || lower(key) == "default";
    if (isDefault) {
        std::ostringstream k;
        k << "default@" << s.elecTiltDeg;
        key = k.str();
    }
    auto it = cache_.find(key);
    if (it != cache_.end()) return *it->second;
    std::unique_ptr<AntennaPattern> p;
    if (isDefault) {
        p = std::make_unique<AntennaPattern>(AntennaPattern::makeDefault(17.0, 65.0, 10.0, s.elecTiltDeg));
    } else {
        std::string path = s.antenna;
        if (!dir_.empty() && path.find_first_of("/\\") == std::string::npos) path = dir_ + "/" + path;
        p = std::make_unique<AntennaPattern>(AntennaPattern::loadMsi(path));
    }
    return *cache_.emplace(key, std::move(p)).first->second;
}

PointPrediction predictPoint(const Sector& s, const AntennaPattern& ant, const LatLon& rx, const Raster* dem,
                             const Raster* clutter, const std::map<int, ClutterClass>* clutterTable,
                             const CoverageSettings& cfg) {
    PointPrediction r;
    LinkInput in;
    in.freqMhz = s.freqMhz;
    in.txHeightAglM = s.heightAglM;
    in.rxHeightAglM = cfg.rxHeightM;
    r.distanceM = std::max(haversineM(s.position, rx), 1.0);
    in.distanceM = r.distanceM;
    if (dem) {
        const float gt = dem->sampleBilinear(s.position), gr = dem->sampleBilinear(rx);
        in.txGroundM = std::isnan(gt) ? 0 : gt;
        in.rxGroundM = std::isnan(gr) ? 0 : gr;
        const double step = cfg.profileStepM > 0 ? cfg.profileStepM : cfg.resolutionM;
        const TerrainProfile prof = extractProfile(*dem, s.position, rx, step);
        in.profileMeanGroundM = profileMeanGroundM(prof);
        if (cfg.diffraction) in.diffractionDb = deygoutLossDb(prof, s.heightAglM, cfg.rxHeightM, s.freqMhz);
    }
    in.clutterLossDb = clutterLossAt(rx, clutter, clutterTable);

    const Utm a = latLonToUtm(s.position), b = latLonToUtm(rx, a.zone);
    const double az = std::atan2(b.easting - a.easting, b.northing - a.northing) * kRadToDeg;
    const double depr = std::atan2((in.txGroundM + in.txHeightAglM) - (in.rxGroundM + in.rxHeightAglM), r.distanceM) *
                        kRadToDeg;
    r.antennaGainDbi = ant.gainTowardsDbi(az - s.azimuthDeg, depr, s.mechTiltDeg);
    r.diffractionDb = in.diffractionDb;
    r.clutterLossDb = in.clutterLossDb;
    r.pathLossDb = pathLossDb(cfg.model, in, cfg.spm, cfg.hataEnv);
    r.rsrpDbm = s.pilotPowerDbm + r.antennaGainDbi - s.lossesDb - r.pathLossDb;
    return r;
}

CoverageResult computeCoverage(const std::vector<Sector>& sectors, AntennaLibrary& antennas, const Raster* dem,
                               const Raster* clutter, const std::map<int, ClutterClass>* clutterTable,
                               const CoverageSettings& cfg) {
    if (sectors.empty()) throw std::runtime_error("computeCoverage: no sectors");
    const int zone = utmZoneForLon(sectors.front().position.lon);
    const double res = cfg.resolutionM;

    // ---- computation area (UTM)
    double minE = cfg.areaMinE, minN = cfg.areaMinN, maxE = cfg.areaMaxE, maxN = cfg.areaMaxN;
    if (maxE <= minE || maxN <= minN) {
        minE = minN = std::numeric_limits<double>::max();
        maxE = maxN = std::numeric_limits<double>::lowest();
        for (const auto& s : sectors) {
            const Utm u = latLonToUtm(s.position, zone);
            minE = std::min(minE, u.easting - cfg.maxRadiusM);
            maxE = std::max(maxE, u.easting + cfg.maxRadiusM);
            minN = std::min(minN, u.northing - cfg.maxRadiusM);
            maxN = std::max(maxN, u.northing + cfg.maxRadiusM);
        }
    }
    minE = std::floor(minE / res) * res;
    minN = std::floor(minN / res) * res;
    const int cols = static_cast<int>(std::ceil((maxE - minE) / res));
    const int rows = static_cast<int>(std::ceil((maxN - minN) / res));
    if (cols <= 0 || rows <= 0) throw std::runtime_error("computeCoverage: empty area");
    if (static_cast<double>(cols) * rows > 64e6) throw std::runtime_error("computeCoverage: area too large for one run");

    GeoRef ref;
    ref.kind = CrsKind::Utm;
    ref.utmZone = zone;
    ref.utmNorth = sectors.front().position.lat >= 0;
    ref.xdim = ref.ydim = res;
    ref.ulx = minE + res / 2;
    ref.uly = minN + rows * res - res / 2;

    CoverageResult out;
    out.sectors = sectors;
    out.bestRsrp = Raster(cols, rows, ref, kNoData);
    out.bestRsrp.setNoData(kNoData);
    out.pathLoss = Raster(cols, rows, ref, kNoData);
    out.pathLoss.setNoData(kNoData);
    out.sinr = Raster(cols, rows, ref, kNoData);
    out.sinr.setNoData(kNoData);
    out.bestServer = Raster(cols, rows, ref, -1.0f);
    out.bestServer.setNoData(-1.0f);
    out.bestServer.setPixelType(Raster::PixelType::Int16);

    const size_t nPix = static_cast<size_t>(cols) * rows;

    // ---- pixel positions in WGS84 and DEM native CRS (computed once)
    std::vector<LatLon> pixLL(nPix);
    std::vector<double> pixDemX, pixDemY;
    std::vector<float> pixGround(nPix, 0.0f), pixClutterLoss(nPix, 0.0f);
    if (dem) { pixDemX.resize(nPix); pixDemY.resize(nPix); }

    unsigned nThreads = cfg.threads > 0 ? static_cast<unsigned>(cfg.threads) : std::thread::hardware_concurrency();
    if (nThreads == 0) nThreads = 4;

    auto parallelRows = [&](int r0, int r1, auto&& fn) {
        std::atomic<int> next{r0};
        std::vector<std::thread> pool;
        for (unsigned t = 0; t < nThreads; ++t)
            pool.emplace_back([&] {
                for (int r = next++; r < r1; r = next++) fn(r);
            });
        for (auto& th : pool) th.join();
    };

    parallelRows(0, rows, [&](int r) {
        for (int c = 0; c < cols; ++c) {
            const size_t i = static_cast<size_t>(r) * cols + c;
            Utm u{out.bestRsrp.xOf(c), out.bestRsrp.yOf(r), zone, ref.utmNorth};
            pixLL[i] = utmToLatLon(u);
            if (dem) {
                dem->toNative(pixLL[i], pixDemX[i], pixDemY[i]);
                const float g = dem->sampleBilinearNative(pixDemX[i], pixDemY[i]);
                pixGround[i] = std::isnan(g) ? 0.0f : g;
            }
            pixClutterLoss[i] = static_cast<float>(clutterLossAt(pixLL[i], clutter, clutterTable));
        }
    });

    // ---- accumulators
    std::map<double, std::vector<double>> sumByFreq;  // linear mW per frequency
    for (const auto& s : sectors)
        if (!sumByFreq.count(s.freqMhz)) sumByFreq[s.freqMhz].assign(nPix, 0.0);
    std::vector<float> bestPl(nPix, kNoData);

    const double step = cfg.profileStepM > 0 ? cfg.profileStepM : res;

    for (size_t si = 0; si < sectors.size(); ++si) {
        const Sector& s = sectors[si];
        const AntennaPattern& ant = antennas.get(s);
        const Utm tx = latLonToUtm(s.position, zone);
        double txDemX = 0, txDemY = 0;
        float txGround = 0.0f;
        if (dem) {
            dem->toNative(s.position, txDemX, txDemY);
            const float g = dem->sampleBilinearNative(txDemX, txDemY);
            txGround = std::isnan(g) ? 0.0f : g;
        }
        auto& sum = sumByFreq[s.freqMhz];

        const int c0 = std::max(0, static_cast<int>((tx.easting - cfg.maxRadiusM - minE) / res));
        const int c1 = std::min(cols, static_cast<int>((tx.easting + cfg.maxRadiusM - minE) / res) + 1);
        const double topN = minN + rows * res;
        const int r0 = std::max(0, static_cast<int>((topN - (tx.northing + cfg.maxRadiusM)) / res));
        const int r1 = std::min(rows, static_cast<int>((topN - (tx.northing - cfg.maxRadiusM)) / res) + 1);

        parallelRows(r0, r1, [&](int r) {
            TerrainProfile tp;
            for (int c = c0; c < c1; ++c) {
                const size_t i = static_cast<size_t>(r) * cols + c;
                const double dx = out.bestRsrp.xOf(c) - tx.easting;
                const double dy = out.bestRsrp.yOf(r) - tx.northing;
                const double d = std::max(std::sqrt(dx * dx + dy * dy), 1.0);
                if (d > cfg.maxRadiusM) continue;

                LinkInput in;
                in.distanceM = d;
                in.freqMhz = s.freqMhz;
                in.txGroundM = txGround;
                in.txHeightAglM = s.heightAglM;
                in.rxGroundM = pixGround[i];
                in.rxHeightAglM = cfg.rxHeightM;
                in.clutterLossDb = pixClutterLoss[i];
                if (dem && d > 2 * step) {
                    nativeProfile(*dem, txDemX, txDemY, pixDemX[i], pixDemY[i], d, step, tp.points);
                    in.profileMeanGroundM = profileMeanGroundM(tp);
                    if (cfg.diffraction) in.diffractionDb = deygoutLossDb(tp, s.heightAglM, cfg.rxHeightM, s.freqMhz);
                }
                const double az = std::atan2(dx, dy) * kRadToDeg;
                const double depr =
                    std::atan2((txGround + s.heightAglM) - (pixGround[i] + cfg.rxHeightM), d) * kRadToDeg;
                const double gain = ant.gainTowardsDbi(az - s.azimuthDeg, depr, s.mechTiltDeg);
                const double pl = pathLossDb(cfg.model, in, cfg.spm, cfg.hataEnv);
                const double rsrp = s.pilotPowerDbm + gain - s.lossesDb - pl;
                if (rsrp < cfg.minRsrpDbm) continue;

                sum[i] += std::pow(10.0, rsrp / 10.0);
                float& best = out.bestRsrp.data()[i];
                if (best == kNoData || rsrp > best) {
                    best = static_cast<float>(rsrp);
                    out.bestServer.data()[i] = static_cast<float>(si);
                    bestPl[i] = static_cast<float>(pl);
                }
            }
        });
    }

    // ---- SINR and statistics
    const double noiseMw = std::pow(10.0, (-174.0 + 10.0 * std::log10(cfg.reBandwidthHz) + cfg.noiseFigureDb) / 10.0);
    out.stats.assign(sectors.size(), {});
    std::vector<double> rsrpSum(sectors.size(), 0.0);
    std::vector<size_t> count(sectors.size(), 0);
    for (size_t i = 0; i < nPix; ++i) {
        const int si = static_cast<int>(out.bestServer.data()[i]);
        if (si < 0) continue;
        const double sMw = std::pow(10.0, out.bestRsrp.data()[i] / 10.0);
        const double iMw = std::max(0.0, sumByFreq[sectors[si].freqMhz][i] - sMw) * cfg.interferenceLoad;
        out.sinr.data()[i] = static_cast<float>(10.0 * std::log10(sMw / (iMw + noiseMw)));
        out.pathLoss.data()[i] = bestPl[i];
        rsrpSum[si] += out.bestRsrp.data()[i];
        ++count[si];
    }
    for (size_t si = 0; si < sectors.size(); ++si) {
        out.stats[si].coveredKm2 = count[si] * res * res / 1e6;
        out.stats[si].meanRsrpDbm = count[si] ? rsrpSum[si] / count[si] : 0.0;
    }
    return out;
}

}  // namespace atlasscape
