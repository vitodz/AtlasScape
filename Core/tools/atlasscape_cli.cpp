// AtlasScape - command line tool
//
//   atlasscape coverage --sites sites.csv --out results/ [options]
//   atlasscape point    --sites sites.csv --sector NAME --lat LAT --lon LON [options]
//   atlasscape hillshade --dem dem.bil --out dem.png
//
// Common options:
//   --dem FILE            terrain (ESRI .bil/.hdr)
//   --dem-utm-zone N      UTM zone of the DEM when its header has no CRS (default 31)
//   --clutter FILE        clutter classes (.bil/.hdr)   --clutter-table FILE  code,name,loss_db
//   --antennas DIR        folder with .msi antenna files
//   --model spm|hata|fspl (default spm)
//   --res M               output resolution in metres (default 25)
//   --radius M            computation radius per sector (default 15000)
//   --rx-height M         receiver height (default 1.5)
//   --no-diffraction      disable Deygout diffraction
//   --load F              interference load factor 0..1 (default 0.5)
//   --threads N
//   --min-rsrp DBM        pixels below are "no service" (default -140)
//   --k1 .. --k6, --kclutter   SPM coefficients (K1 automatic from Hata if omitted)
//   --hata-env dense|urban|suburban|rural   (model hata only)
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <string>

#include "atlasscape/coverage.h"
#include "atlasscape/image.h"

using namespace atlasscape;
namespace fs = std::filesystem;

namespace {

struct Args {
    std::string command;
    std::map<std::string, std::string> opts;
    bool has(const std::string& k) const { return opts.count(k) > 0; }
    std::string get(const std::string& k, const std::string& def = "") const {
        auto it = opts.find(k);
        return it == opts.end() ? def : it->second;
    }
    double num(const std::string& k, double def) const { return has(k) ? std::stod(get(k)) : def; }
};

Args parse(int argc, char** argv) {
    Args a;
    if (argc > 1) a.command = argv[1];
    for (int i = 2; i < argc; ++i) {
        std::string k = argv[i];
        if (k.rfind("--", 0) != 0) throw std::runtime_error("Unexpected argument: " + k);
        k = k.substr(2);
        if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) a.opts[k] = argv[++i];
        else a.opts[k] = "1";
    }
    return a;
}

void usage() {
    std::cout << "AtlasScape - radio planning engine\n\n"
                 "  atlasscape coverage --sites sites.csv --out DIR [--dem dem.bil] [--clutter c.bil --clutter-table t.csv]\n"
                 "                      [--antennas DIR] [--model spm|hata|fspl] [--res 25] [--radius 15000]\n"
                 "  atlasscape point    --sites sites.csv --sector NAME --lat LAT --lon LON [same options]\n"
                 "  atlasscape hillshade --dem dem.bil --out dem.png\n";
}

CoverageSettings settingsFrom(const Args& a) {
    CoverageSettings cfg;
    cfg.model = parseModelKind(a.get("model", "spm"));
    cfg.resolutionM = a.num("res", 25);
    cfg.maxRadiusM = a.num("radius", 15000);
    cfg.rxHeightM = a.num("rx-height", 1.5);
    cfg.diffraction = !a.has("no-diffraction");
    cfg.interferenceLoad = a.num("load", 0.5);
    cfg.threads = static_cast<int>(a.num("threads", 0));
    cfg.profileStepM = a.num("profile-step", 0);
    cfg.minRsrpDbm = a.num("min-rsrp", cfg.minRsrpDbm);
    // SPM coefficients (calibration). K1 is automatic unless --k1 is given.
    if (a.has("k1")) { cfg.spm.k1 = a.num("k1", 0); cfg.spm.k1Auto = false; }
    cfg.spm.k2 = a.num("k2", cfg.spm.k2);
    cfg.spm.k3 = a.num("k3", cfg.spm.k3);
    cfg.spm.k4 = a.num("k4", cfg.spm.k4);
    cfg.spm.k5 = a.num("k5", cfg.spm.k5);
    cfg.spm.k6 = a.num("k6", cfg.spm.k6);
    cfg.spm.kClutter = a.num("kclutter", cfg.spm.kClutter);
    const std::string env = a.get("hata-env", "urban");
    if (env == "dense") cfg.hataEnv = HataEnvironment::DenseUrban;
    else if (env == "suburban") cfg.hataEnv = HataEnvironment::Suburban;
    else if (env == "rural") cfg.hataEnv = HataEnvironment::Rural;
    else cfg.hataEnv = HataEnvironment::Urban;
    return cfg;
}

struct Inputs {
    std::optional<Raster> dem, clutter;
    std::map<int, ClutterClass> clutterTable;
    std::vector<Sector> sectors;
};

Inputs loadInputs(const Args& a) {
    Inputs in;
    const int zone = static_cast<int>(a.num("dem-utm-zone", 31));
    if (a.has("dem")) {
        in.dem = Raster::loadBil(a.get("dem"), zone);
        std::cout << "DEM      : " << in.dem->cols() << " x " << in.dem->rows() << "\n";
    }
    if (a.has("clutter")) {
        in.clutter = Raster::loadBil(a.get("clutter"), zone);
        if (!a.has("clutter-table")) throw std::runtime_error("--clutter needs --clutter-table");
        in.clutterTable = loadClutterTable(a.get("clutter-table"));
        std::cout << "Clutter  : " << in.clutter->cols() << " x " << in.clutter->rows() << ", "
                  << in.clutterTable.size() << " classes\n";
    }
    if (!a.has("sites")) throw std::runtime_error("--sites is required");
    in.sectors = loadSectorsCsv(a.get("sites"));
    std::cout << "Sectors  : " << in.sectors.size() << "\n";
    return in;
}

int cmdCoverage(const Args& a) {
    if (!a.has("out")) throw std::runtime_error("--out is required");
    Inputs in = loadInputs(a);
    CoverageSettings cfg = settingsFrom(a);
    AntennaLibrary lib(a.get("antennas"));
    const fs::path out = a.get("out");
    fs::create_directories(out);

    std::cout << "Model    : " << modelKindName(cfg.model) << ", res " << cfg.resolutionM << " m, radius "
              << cfg.maxRadiusM << " m, diffraction " << (cfg.diffraction ? "on" : "off") << "\n";
    const auto t0 = std::chrono::steady_clock::now();
    CoverageResult r = computeCoverage(in.sectors, lib, in.dem ? &*in.dem : nullptr,
                                       in.clutter ? &*in.clutter : nullptr,
                                       in.clutter ? &in.clutterTable : nullptr, cfg);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "Computed : " << r.bestRsrp.cols() << " x " << r.bestRsrp.rows() << " pixels in " << secs << " s\n";

    r.bestRsrp.saveBil((out / "rsrp.bil").string());
    r.bestServer.saveBil((out / "best_server.bil").string());
    r.sinr.saveBil((out / "sinr.bil").string());
    r.pathLoss.saveBil((out / "path_loss.bil").string());
    writeLegendPng((out / "rsrp.png").string(), r.bestRsrp, rsrpLegend());
    writeLegendPng((out / "sinr.png").string(), r.sinr, sinrLegend());
    writeBestServerPng((out / "best_server.png").string(), r.bestServer);

    std::ofstream rep(out / "sectors_report.csv");
    rep << "index,sector,site,freq_mhz,best_server_km2,mean_rsrp_dbm\n";
    for (size_t i = 0; i < r.sectors.size(); ++i)
        rep << i << "," << r.sectors[i].name << "," << r.sectors[i].site << "," << r.sectors[i].freqMhz << ","
            << r.stats[i].coveredKm2 << "," << r.stats[i].meanRsrpDbm << "\n";

    // Corner coordinates (WGS84) so viewers can drape the PNGs.
    const auto& g = r.bestRsrp.geoRef();
    std::ofstream b(out / "bounds.json");
    b.precision(10);
    const double minE = g.ulx - g.xdim / 2, maxN = g.uly + g.ydim / 2;
    const double maxE = minE + r.bestRsrp.cols() * g.xdim, minN = maxN - r.bestRsrp.rows() * g.ydim;
    auto ll = [&](double e, double n) { return utmToLatLon({e, n, g.utmZone, g.utmNorth}); };
    const LatLon ul = ll(minE, maxN), ur = ll(maxE, maxN), lr = ll(maxE, minN), lo = ll(minE, minN);
    b << "{\n  \"crs\": \"UTM " << g.utmZone << (g.utmNorth ? "N" : "S") << " (WGS84)\",\n"
      << "  \"utm\": {\"min_e\": " << minE << ", \"min_n\": " << minN << ", \"max_e\": " << maxE
      << ", \"max_n\": " << maxN << "},\n"
      << "  \"resolution_m\": " << g.xdim << ",\n"
      << "  \"cols\": " << r.bestRsrp.cols() << ", \"rows\": " << r.bestRsrp.rows() << ",\n"
      << "  \"corners_wgs84\": {\n"
      << "    \"upper_left\":  [" << ul.lat << ", " << ul.lon << "],\n"
      << "    \"upper_right\": [" << ur.lat << ", " << ur.lon << "],\n"
      << "    \"lower_right\": [" << lr.lat << ", " << lr.lon << "],\n"
      << "    \"lower_left\":  [" << lo.lat << ", " << lo.lon << "]\n  }\n}\n";

    std::cout << "\nSector               km2(best)  mean RSRP\n";
    for (size_t i = 0; i < r.sectors.size(); ++i) {
        std::printf("%-20s %9.2f  %8.1f dBm\n", r.sectors[i].name.c_str(), r.stats[i].coveredKm2,
                    r.stats[i].meanRsrpDbm);
    }
    std::cout << "\nResults written to " << out.string() << "\n";
    return 0;
}

int cmdPoint(const Args& a) {
    Inputs in = loadInputs(a);
    CoverageSettings cfg = settingsFrom(a);
    AntennaLibrary lib(a.get("antennas"));
    const LatLon rx{a.num("lat", 0), a.num("lon", 0)};
    const std::string want = a.get("sector");
    for (const auto& s : in.sectors) {
        if (!want.empty() && s.name != want) continue;
        const PointPrediction p =
            predictPoint(s, lib.get(s), rx, in.dem ? &*in.dem : nullptr, in.clutter ? &*in.clutter : nullptr,
                         in.clutter ? &in.clutterTable : nullptr, cfg);
        std::printf("%-16s d=%8.0f m  PL=%6.1f dB (diff %5.1f, clutter %4.1f)  G=%5.1f dBi  RSRP=%7.1f dBm\n",
                    s.name.c_str(), p.distanceM, p.pathLossDb, p.diffractionDb, p.clutterLossDb, p.antennaGainDbi,
                    p.rsrpDbm);
    }
    return 0;
}

int cmdHillshade(const Args& a) {
    if (!a.has("dem") || !a.has("out")) throw std::runtime_error("hillshade needs --dem and --out");
    const Raster dem = Raster::loadBil(a.get("dem"), static_cast<int>(a.num("dem-utm-zone", 31)));
    writeHillshadePng(a.get("out"), dem);
    std::cout << "Written " << a.get("out") << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Args a = parse(argc, argv);
        if (a.command == "coverage") return cmdCoverage(a);
        if (a.command == "point") return cmdPoint(a);
        if (a.command == "hillshade") return cmdHillshade(a);
        usage();
        return a.command.empty() || a.command == "help" || a.command == "--help" ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 2;
    }
}
