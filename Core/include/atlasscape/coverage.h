// AtlasScape Core - Sites, sectors and coverage predictions
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "atlasscape/antenna.h"
#include "atlasscape/propagation.h"
#include "atlasscape/raster.h"

namespace atlasscape {

struct Sector {
    std::string site;
    std::string name;            // e.g. ALG001_1
    LatLon position;
    double heightAglM = 30.0;    // antenna height above ground
    double azimuthDeg = 0.0;     // clockwise from north
    double mechTiltDeg = 0.0;    // downtilt
    double elecTiltDeg = 0.0;    // used only with the default antenna
    double pilotPowerDbm = 15.2; // reference-signal power per RE (LTE RS EPRE) or pilot power
    double freqMhz = 1800.0;
    std::string antenna = "default";  // antenna file name, or "default"
    double lossesDb = 0.0;       // feeder/connector losses
};

// CSV with header:
// site,sector,lat,lon,height_m,azimuth_deg,mech_tilt_deg,elec_tilt_deg,pilot_power_dbm,freq_mhz,antenna,losses_db
// Lines starting with '#' are ignored. Separator ',' or ';'.
std::vector<Sector> loadSectorsCsv(const std::string& path);

// Clutter class table CSV: code,name,loss_db[,height_m]
struct ClutterClass {
    int code = 0;
    std::string name;
    double lossDb = 0.0;
    double heightM = 0.0;
};
std::map<int, ClutterClass> loadClutterTable(const std::string& path);

struct CoverageSettings {
    ModelKind model = ModelKind::Spm;
    SpmParams spm;
    HataEnvironment hataEnv = HataEnvironment::Urban;
    double resolutionM = 25.0;     // output pixel size
    double maxRadiusM = 15000.0;   // computation radius per sector
    double rxHeightM = 1.5;
    double profileStepM = 0.0;     // 0 = use the output resolution
    bool diffraction = true;
    double noiseFigureDb = 7.0;
    double reBandwidthHz = 15000.0;  // LTE resource element
    double interferenceLoad = 0.5;   // fraction of neighbour cell activity
    double minRsrpDbm = -140.0;      // below this a pixel is "no service"
    int threads = 0;                 // 0 = hardware concurrency
    // Optional explicit area (UTM, in the zone below). If width/height
    // are 0 the area is the bounding box of all sectors + maxRadius.
    int utmZone = 0;                 // 0 = zone of the first sector
    double areaMinE = 0, areaMinN = 0, areaMaxE = 0, areaMaxN = 0;
};

struct CoverageResult {
    Raster bestRsrp;     // dBm (float), nodata = -999
    Raster bestServer;   // sector index (int16), -1 = none
    Raster sinr;         // dB (float), nodata = -999
    Raster pathLoss;     // dB of the best server (float), nodata = -999
    // Handover: strongest other sector on the frequency of the best server.
    Raster secondServer;     // sector index (int16), -1 = none
    Raster handoverMargin;   // dB between the two (float, >= 0), nodata = -999, kNoOtherCell if alone
    static constexpr float kNoOtherCell = 99.0f;
    // Pilot pollution: cells within kOverlapDb of the best one on its frequency, best included (int16, 0 = none,
    // kMaxOverlap = that many or more).
    Raster overlap;
    static constexpr float kOverlapDb = 6.0f;
    static constexpr int kMaxOverlap = 6;
    std::vector<Sector> sectors;
    struct SectorStats {
        double coveredKm2 = 0;       // pixels where this sector is best server
        double meanRsrpDbm = 0;
    };
    std::vector<SectorStats> stats;
};

class AntennaLibrary {
public:
    explicit AntennaLibrary(std::string directory = "") : dir_(std::move(directory)) {}
    // Returns the pattern for a sector (loads and caches files on demand).
    const AntennaPattern& get(const Sector& s);

private:
    std::string dir_;
    std::map<std::string, std::unique_ptr<AntennaPattern>> cache_;
};

// Single point evaluation (useful for tooltips / drive-test comparison).
struct PointPrediction {
    double distanceM = 0;
    double pathLossDb = 0;
    double antennaGainDbi = 0;
    double diffractionDb = 0;
    double clutterLossDb = 0;
    double rsrpDbm = -999;
};
PointPrediction predictPoint(const Sector& s, const AntennaPattern& ant, const LatLon& rx, const Raster* dem,
                             const Raster* clutter, const std::map<int, ClutterClass>* clutterTable,
                             const CoverageSettings& cfg);

CoverageResult computeCoverage(const std::vector<Sector>& sectors, AntennaLibrary& antennas, const Raster* dem,
                               const Raster* clutter, const std::map<int, ClutterClass>* clutterTable,
                               const CoverageSettings& cfg);

// Settings from "name -> value" options, with the names of the command line (res, radius, k1...).
CoverageSettings settingsFromOptions(const std::map<std::string, std::string>& options);

// Coverage that can be updated. The slow part, the terrain profiles, is kept for every sector: another model only
// applies its formula again, and turning or tilting an antenna only computes the antenna gains again.
class CoverageSession {
public:
    CoverageSession(std::vector<Sector> sectors, const std::string& antennaDir, std::unique_ptr<Raster> dem,
                    const Raster* clutter, const std::map<int, ClutterClass>* clutterTable,
                    const CoverageSettings& cfg);
    ~CoverageSession();
    const std::vector<Sector>& sectors() const;
    // The path loss is computed again only if the position, height or frequency changed.
    void update(size_t index, const Sector& s);
    // Same terrain with another propagation model (a name of modelChoices()): quick, the profiles are kept.
    void setModel(const std::string& id);
    CoverageResult result();
    // Level of one sector alone in the pixel of a UTM position (dBm). False outside its radius or the area.
    bool sectorRsrp(size_t index, double easting, double northing, double& rsrpDbm);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace atlasscape
