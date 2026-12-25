// AtlasScape Core - Coverage predictions
#include "atlasscape/coverage.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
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

namespace {

// Pixels of the result, with what does not depend on the sectors.
struct Grid {
    const Raster* dem = nullptr;
    CoverageSettings cfg;
    GeoRef ref;
    int zone = 31, cols = 0, rows = 0;
    double minE = 0, minN = 0;
    unsigned nThreads = 4;
    std::vector<double> pixDemX, pixDemY;
    std::vector<float> ground, clutterLoss;

    double xOf(int c) const { return ref.ulx + c * ref.xdim; }
    double yOf(int r) const { return ref.uly - r * ref.ydim; }

    template <typename Fn>
    void parallelRows(int r0, int r1, Fn&& fn) const {
        std::atomic<int> next{r0};
        std::vector<std::thread> pool;
        for (unsigned t = 0; t < nThreads; ++t)
            pool.emplace_back([&] {
                for (int r = next++; r < r1; r = next++) fn(r);
            });
        for (auto& th : pool) th.join();
    }
};

Grid makeGrid(const std::vector<Sector>& sectors, const Raster* dem, const Raster* clutter,
              const std::map<int, ClutterClass>* clutterTable, const CoverageSettings& cfg) {
    if (sectors.empty()) throw std::runtime_error("computeCoverage: no sectors");
    Grid g;
    g.dem = dem;
    g.cfg = cfg;
    g.zone = cfg.utmZone > 0 ? cfg.utmZone : utmZoneForLon(sectors.front().position.lon);
    const double res = cfg.resolutionM;

    // ---- computation area (UTM)
    double minE = cfg.areaMinE, minN = cfg.areaMinN, maxE = cfg.areaMaxE, maxN = cfg.areaMaxN;
    if (maxE <= minE || maxN <= minN) {
        minE = minN = std::numeric_limits<double>::max();
        maxE = maxN = std::numeric_limits<double>::lowest();
        for (const auto& s : sectors) {
            const Utm u = latLonToUtm(s.position, g.zone);
            minE = std::min(minE, u.easting - cfg.maxRadiusM);
            maxE = std::max(maxE, u.easting + cfg.maxRadiusM);
            minN = std::min(minN, u.northing - cfg.maxRadiusM);
            maxN = std::max(maxN, u.northing + cfg.maxRadiusM);
        }
    }
    g.minE = std::floor(minE / res) * res;
    g.minN = std::floor(minN / res) * res;
    g.cols = static_cast<int>(std::ceil((maxE - g.minE) / res));
    g.rows = static_cast<int>(std::ceil((maxN - g.minN) / res));
    if (g.cols <= 0 || g.rows <= 0) throw std::runtime_error("computeCoverage: empty area");
    if (static_cast<double>(g.cols) * g.rows > 64e6)
        throw std::runtime_error("computeCoverage: area too large for one run");

    g.ref.kind = CrsKind::Utm;
    g.ref.utmZone = g.zone;
    g.ref.utmNorth = sectors.front().position.lat >= 0;
    g.ref.xdim = g.ref.ydim = res;
    g.ref.ulx = g.minE + res / 2;
    g.ref.uly = g.minN + g.rows * res - res / 2;

    g.nThreads = cfg.threads > 0 ? static_cast<unsigned>(cfg.threads) : std::thread::hardware_concurrency();
    if (g.nThreads == 0) g.nThreads = 4;

    // ---- ground, clutter and position in the DEM of each pixel
    const size_t nPix = static_cast<size_t>(g.cols) * g.rows;
    g.ground.assign(nPix, 0.0f);
    g.clutterLoss.assign(nPix, 0.0f);
    if (dem) { g.pixDemX.resize(nPix); g.pixDemY.resize(nPix); }
    g.parallelRows(0, g.rows, [&](int r) {
        for (int c = 0; c < g.cols; ++c) {
            const size_t i = static_cast<size_t>(r) * g.cols + c;
            const LatLon ll = utmToLatLon(Utm{g.xOf(c), g.yOf(r), g.zone, g.ref.utmNorth});
            if (dem) {
                dem->toNative(ll, g.pixDemX[i], g.pixDemY[i]);
                const float h = dem->sampleBilinearNative(g.pixDemX[i], g.pixDemY[i]);
                g.ground[i] = std::isnan(h) ? 0.0f : h;
            }
            g.clutterLoss[i] = static_cast<float>(clutterLossAt(ll, clutter, clutterTable));
        }
    });
    return g;
}

// Path loss of one sector over the pixels within its radius (kNoData elsewhere).
struct PathLossLayer {
    int c0 = 0, c1 = 0, r0 = 0, r1 = 0;
    double txE = 0, txN = 0, txTopM = 0;   // txTopM: altitude of the antenna
    std::vector<float> loss;
    // What the terrain gives, whatever the model is. meanGround: NaN when the receiver is too near.
    double txGround = 0;
    std::vector<double> diffraction, meanGround;
    float at(int c, int r) const { return loss[static_cast<size_t>(r - r0) * (c1 - c0) + (c - c0)]; }
};

// Applies the model to one row of a layer.
void lossRow(const Grid& g, const Sector& s, PathLossLayer& l, int r) {
    const CoverageSettings& cfg = g.cfg;
    for (int c = l.c0; c < l.c1; ++c) {
        const double dx = g.xOf(c) - l.txE;
        const double dy = g.yOf(r) - l.txN;
        const double d = std::max(std::sqrt(dx * dx + dy * dy), 1.0);
        if (d > cfg.maxRadiusM) continue;
        const size_t i = static_cast<size_t>(r) * g.cols + c;
        const size_t k = static_cast<size_t>(r - l.r0) * (l.c1 - l.c0) + (c - l.c0);
        LinkInput in;
        in.distanceM = d;
        in.freqMhz = s.freqMhz;
        in.txGroundM = l.txGround;
        in.txHeightAglM = s.heightAglM;
        in.rxGroundM = g.ground[i];
        in.rxHeightAglM = cfg.rxHeightM;
        in.clutterLossDb = g.clutterLoss[i];
        in.diffractionDb = l.diffraction[k];
        in.profileMeanGroundM = l.meanGround[k];
        l.loss[k] = static_cast<float>(pathLossDb(cfg.model, in, cfg.spm, cfg.hataEnv));
    }
}

PathLossLayer computePathLoss(const Grid& g, const Sector& s) {
    const CoverageSettings& cfg = g.cfg;
    const Raster* dem = g.dem;
    const double res = cfg.resolutionM;
    const double step = cfg.profileStepM > 0 ? cfg.profileStepM : res;
    const Utm tx = latLonToUtm(s.position, g.zone);
    double txDemX = 0, txDemY = 0;
    float txGround = 0.0f;
    if (dem) {
        dem->toNative(s.position, txDemX, txDemY);
        const float h = dem->sampleBilinearNative(txDemX, txDemY);
        txGround = std::isnan(h) ? 0.0f : h;
    }
    PathLossLayer l;
    l.txE = tx.easting;
    l.txN = tx.northing;
    l.txGround = txGround;
    l.txTopM = txGround + s.heightAglM;
    const double topN = g.minN + g.rows * res;
    l.c0 = std::max(0, static_cast<int>((tx.easting - cfg.maxRadiusM - g.minE) / res));
    l.c1 = std::max(l.c0, std::min(g.cols, static_cast<int>((tx.easting + cfg.maxRadiusM - g.minE) / res) + 1));
    l.r0 = std::max(0, static_cast<int>((topN - (tx.northing + cfg.maxRadiusM)) / res));
    l.r1 = std::max(l.r0, std::min(g.rows, static_cast<int>((topN - (tx.northing - cfg.maxRadiusM)) / res) + 1));
    l.loss.assign(static_cast<size_t>(l.c1 - l.c0) * (l.r1 - l.r0), kNoData);
    l.diffraction.assign(l.loss.size(), 0.0);
    l.meanGround.assign(l.loss.size(), std::numeric_limits<double>::quiet_NaN());

    g.parallelRows(l.r0, l.r1, [&](int r) {
        TerrainProfile tp;
        for (int c = l.c0; c < l.c1; ++c) {
            const size_t i = static_cast<size_t>(r) * g.cols + c;
            const double dx = g.xOf(c) - tx.easting;
            const double dy = g.yOf(r) - tx.northing;
            const double d = std::max(std::sqrt(dx * dx + dy * dy), 1.0);
            if (d > cfg.maxRadiusM || !dem || d <= 2 * step) continue;
            const size_t k = static_cast<size_t>(r - l.r0) * (l.c1 - l.c0) + (c - l.c0);
            nativeProfile(*dem, txDemX, txDemY, g.pixDemX[i], g.pixDemY[i], d, step, tp.points);
            l.meanGround[k] = profileMeanGroundM(tp);
            if (cfg.diffraction) l.diffraction[k] = deygoutLossDb(tp, s.heightAglM, cfg.rxHeightM, s.freqMhz);
        }
        lossRow(g, s, l, r);
    });
    return l;
}

// Level of a sector in a pixel, or kNoData outside its radius.
double sectorRsrpDbm(const Grid& g, const Sector& s, const PathLossLayer& l, const AntennaPattern& ant, int c, int r) {
    const float pl = l.at(c, r);
    if (pl == kNoData) return kNoData;
    const double dx = g.xOf(c) - l.txE;
    const double dy = g.yOf(r) - l.txN;
    const double d = std::max(std::sqrt(dx * dx + dy * dy), 1.0);
    const double az = std::atan2(dx, dy) * kRadToDeg;
    const float ground = g.ground[static_cast<size_t>(r) * g.cols + c];
    const double depr = std::atan2(l.txTopM - (ground + g.cfg.rxHeightM), d) * kRadToDeg;
    const double gain = ant.gainTowardsDbi(az - s.azimuthDeg, depr, s.mechTiltDeg);
    return s.pilotPowerDbm + gain - s.lossesDb - pl;
}

// Adds the sectors one by one, then gives the best server, the SINR and the statistics.
class Accumulator {
public:
    Accumulator(const Grid& g, const std::vector<Sector>& sectors) : g_(g) {
        out_.sectors = sectors;
        for (Raster* r : {&out_.bestRsrp, &out_.pathLoss, &out_.sinr, &out_.handoverMargin}) {
            *r = Raster(g.cols, g.rows, g.ref, kNoData);
            r->setNoData(kNoData);
        }
        for (Raster* r : {&out_.bestServer, &out_.secondServer}) {
            *r = Raster(g.cols, g.rows, g.ref, -1.0f);
            r->setNoData(-1.0f);
            r->setPixelType(Raster::PixelType::Int16);
        }
        out_.overlap = Raster(g.cols, g.rows, g.ref, 0.0f);
        out_.overlap.setNoData(0.0f);
        out_.overlap.setPixelType(Raster::PixelType::Int16);
        for (const auto& s : sectors) byFreq_[s.freqMhz].resize(out_.bestRsrp.data().size());
    }

    void add(size_t si, const PathLossLayer& l, const AntennaPattern& ant) {
        g_.parallelRows(l.r0, l.r1, [&](int r) { addRow(r, si, l, ant); });
    }

    // All sectors in one pass: starting threads is slow inside a large application.
    void addAll(const std::vector<PathLossLayer>& layers, const std::vector<const AntennaPattern*>& ants) {
        g_.parallelRows(0, g_.rows, [&](int r) {
            for (size_t si = 0; si < layers.size(); ++si)
                if (r >= layers[si].r0 && r < layers[si].r1) addRow(r, si, layers[si], *ants[si]);
        });
    }

    CoverageResult finish() {
        const CoverageSettings& cfg = g_.cfg;
        const double noiseMw =
            std::pow(10.0, (-174.0 + 10.0 * std::log10(cfg.reBandwidthHz) + cfg.noiseFigureDb) / 10.0);
        const size_t n = out_.sectors.size();
        out_.stats.assign(n, {});
        std::vector<double> rsrpSum(n, 0.0);
        std::vector<size_t> count(n, 0);
        for (size_t i = 0; i < out_.bestRsrp.data().size(); ++i) {
            const int si = static_cast<int>(out_.bestServer.data()[i]);
            if (si < 0) continue;
            const double sMw = std::pow(10.0, out_.bestRsrp.data()[i] / 10.0);
            const Carrier& f = byFreq_[out_.sectors[si].freqMhz][i];
            const double iMw = std::max(0.0, f.sumMw - sMw) * cfg.interferenceLoad;
            out_.sinr.data()[i] = static_cast<float>(10.0 * std::log10(sMw / (iMw + noiseMw)));
            out_.secondServer.data()[i] = static_cast<float>(f.second);
            out_.handoverMargin.data()[i] =
                f.second < 0 ? CoverageResult::kNoOtherCell : out_.bestRsrp.data()[i] - f.level[1];
            out_.overlap.data()[i] = static_cast<float>(std::count_if(f.level, f.level + CoverageResult::kMaxOverlap,
                [&](float v) { return v != kNoData && f.level[0] - v <= CoverageResult::kOverlapDb; }));
            rsrpSum[si] += out_.bestRsrp.data()[i];
            ++count[si];
        }
        for (size_t si = 0; si < n; ++si) {
            out_.stats[si].coveredKm2 = count[si] * cfg.resolutionM * cfg.resolutionM / 1e6;
            out_.stats[si].meanRsrpDbm = count[si] ? rsrpSum[si] / count[si] : 0.0;
        }
        return std::move(out_);
    }

private:
    void addRow(int r, size_t si, const PathLossLayer& l, const AntennaPattern& ant) {
        const Sector& s = out_.sectors[si];
        auto& carrier = byFreq_.at(s.freqMhz);
        for (int c = l.c0; c < l.c1; ++c) {
            const float pl = l.at(c, r);
            if (pl == kNoData) continue;
            const size_t i = static_cast<size_t>(r) * g_.cols + c;
            const double rsrp = sectorRsrpDbm(g_, s, l, ant, c, r);
            if (rsrp < g_.cfg.minRsrpDbm) continue;

            Carrier& f = carrier[i];
            f.sumMw += std::pow(10.0, rsrp / 10.0);
            // Behind two antennas of a site the levels are often equal: compared with the same
            // precision, the first sector always wins instead of a random one.
            const float level = static_cast<float>(rsrp);
            if (level > f.level[0]) {
                f.second = f.first;
                f.first = static_cast<int>(si);
            } else if (level > f.level[1]) {
                f.second = static_cast<int>(si);
            }
            constexpr int kKept = CoverageResult::kMaxOverlap;
            if (level > f.level[kKept - 1]) {
                int k = kKept - 1;
                for (; k > 0 && level > f.level[k - 1]; --k) f.level[k] = f.level[k - 1];
                f.level[k] = level;
            }
            float& best = out_.bestRsrp.data()[i];
            if (best == kNoData || level > best) {
                best = level;
                out_.bestServer.data()[i] = static_cast<float>(si);
                out_.pathLoss.data()[i] = pl;
            }
        }
    }

    const Grid& g_;
    CoverageResult out_;
    // One pixel on one frequency: total power, the strongest levels in order and the two strongest sectors.
    struct Carrier {
        double sumMw = 0;
        float level[CoverageResult::kMaxOverlap] = {kNoData, kNoData, kNoData, kNoData, kNoData, kNoData};
        int first = -1, second = -1;
    };
    std::map<double, std::vector<Carrier>> byFreq_;
};

}  // namespace

CoverageResult computeCoverage(const std::vector<Sector>& sectors, AntennaLibrary& antennas, const Raster* dem,
                               const Raster* clutter, const std::map<int, ClutterClass>* clutterTable,
                               const CoverageSettings& cfg) {
    const Grid g = makeGrid(sectors, dem, clutter, clutterTable, cfg);
    Accumulator acc(g, sectors);
    for (size_t i = 0; i < sectors.size(); ++i) acc.add(i, computePathLoss(g, sectors[i]), antennas.get(sectors[i]));
    return acc.finish();
}

// ---------------------------------------------------------------- session

struct CoverageSession::Impl {
    std::unique_ptr<Raster> dem;
    std::vector<Sector> sectors;
    AntennaLibrary antennas;
    Grid grid;
    std::vector<PathLossLayer> layers;
};

CoverageSession::CoverageSession(std::vector<Sector> sectors, const std::string& antennaDir,
                                 std::unique_ptr<Raster> dem, const Raster* clutter,
                                 const std::map<int, ClutterClass>* clutterTable, const CoverageSettings& cfg)
    : impl_(new Impl) {
    impl_->dem = std::move(dem);
    impl_->sectors = std::move(sectors);
    impl_->antennas = AntennaLibrary(antennaDir);
    impl_->grid = makeGrid(impl_->sectors, impl_->dem.get(), clutter, clutterTable, cfg);
    for (const auto& s : impl_->sectors) impl_->layers.push_back(computePathLoss(impl_->grid, s));
}

CoverageSession::~CoverageSession() = default;

const std::vector<Sector>& CoverageSession::sectors() const { return impl_->sectors; }

void CoverageSession::update(size_t index, const Sector& s) {
    const Sector old = impl_->sectors.at(index);
    impl_->antennas.get(s);   // throws here if the antenna file is wrong, before anything changes
    impl_->sectors[index] = s;
    if (s.position.lat != old.position.lat || s.position.lon != old.position.lon || s.heightAglM != old.heightAglM ||
        s.freqMhz != old.freqMhz)
        impl_->layers[index] = computePathLoss(impl_->grid, s);
}

void CoverageSession::setModel(const std::string& id) {
    const ModelChoice& m = findModel(id);
    Grid& g = impl_->grid;
    if (&m == &findModel(g.cfg.model, g.cfg.hataEnv)) return;
    g.cfg.model = m.kind;
    g.cfg.hataEnv = m.env;
    g.parallelRows(0, g.rows, [&](int r) {
        for (size_t i = 0; i < impl_->layers.size(); ++i)
            if (r >= impl_->layers[i].r0 && r < impl_->layers[i].r1) lossRow(g, impl_->sectors[i], impl_->layers[i], r);
    });
}

CoverageResult CoverageSession::result() {
    Accumulator acc(impl_->grid, impl_->sectors);
    std::vector<const AntennaPattern*> ants;
    for (const auto& s : impl_->sectors) ants.push_back(&impl_->antennas.get(s));
    acc.addAll(impl_->layers, ants);
    return acc.finish();
}

bool CoverageSession::sectorRsrp(size_t index, double easting, double northing, double& rsrpDbm) {
    const Grid& g = impl_->grid;
    const double res = g.cfg.resolutionM;
    const int c = static_cast<int>(std::floor((easting - g.minE) / res));
    const int r = static_cast<int>(std::floor((g.minN + g.rows * res - northing) / res));
    if (index >= impl_->sectors.size()) return false;
    const PathLossLayer& l = impl_->layers[index];
    if (c < l.c0 || c >= l.c1 || r < l.r0 || r >= l.r1) return false;
    const Sector& s = impl_->sectors[index];
    const double v = sectorRsrpDbm(g, s, l, impl_->antennas.get(s), c, r);
    if (v == kNoData) return false;
    rsrpDbm = v;
    return true;
}

// ---------------------------------------------------------------- options

CoverageSettings settingsFromOptions(const std::map<std::string, std::string>& options) {
    struct {
        const std::map<std::string, std::string>& o;
        bool has(const char* k) const { return o.count(k) > 0; }
        std::string get(const char* k, const char* def = "") const { return has(k) ? o.at(k) : std::string(def); }
        double num(const char* k, double def) const { return has(k) ? std::stod(o.at(k)) : def; }
    } a{options};
    CoverageSettings cfg;
    const ModelChoice& model = findModel(lower(a.get("model", "spm")));
    cfg.model = model.kind;
    cfg.resolutionM = a.num("res", 25);
    cfg.maxRadiusM = a.num("radius", 15000);
    cfg.rxHeightM = a.num("rx-height", 1.5);
    cfg.diffraction = !a.has("no-diffraction");
    cfg.interferenceLoad = a.num("load", 0.5);
    cfg.threads = static_cast<int>(a.num("threads", 0));
    cfg.profileStepM = a.num("profile-step", 0);
    cfg.minRsrpDbm = a.num("min-rsrp", cfg.minRsrpDbm);
    cfg.utmZone = static_cast<int>(a.num("utm-zone", 0));
    if (a.has("area")) {
        char tail = 0;
        if (std::sscanf(a.get("area").c_str(), "%lf,%lf,%lf,%lf%c", &cfg.areaMinE, &cfg.areaMinN, &cfg.areaMaxE,
                        &cfg.areaMaxN, &tail) != 4 || cfg.areaMaxE <= cfg.areaMinE || cfg.areaMaxN <= cfg.areaMinN)
            throw std::runtime_error("--area must be MINE,MINN,MAXE,MAXN in UTM metres");
    }
    // SPM coefficients (calibration). K1 is automatic unless --k1 is given.
    if (a.has("k1")) { cfg.spm.k1 = a.num("k1", 0); cfg.spm.k1Auto = false; }
    cfg.spm.k2 = a.num("k2", cfg.spm.k2);
    cfg.spm.k3 = a.num("k3", cfg.spm.k3);
    cfg.spm.k4 = a.num("k4", cfg.spm.k4);
    cfg.spm.k5 = a.num("k5", cfg.spm.k5);
    cfg.spm.k6 = a.num("k6", cfg.spm.k6);
    cfg.spm.kClutter = a.num("kclutter", cfg.spm.kClutter);
    const std::string env = a.get("hata-env");
    if (env == "dense") cfg.hataEnv = HataEnvironment::DenseUrban;
    else if (env == "suburban") cfg.hataEnv = HataEnvironment::Suburban;
    else if (env == "rural") cfg.hataEnv = HataEnvironment::Rural;
    else if (env == "urban") cfg.hataEnv = HataEnvironment::Urban;
    else cfg.hataEnv = model.env;
    return cfg;
}

}  // namespace atlasscape
