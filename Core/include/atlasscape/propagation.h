// AtlasScape Core - Propagation models
#pragma once

#include <limits>
#include <string>
#include <vector>

#include "atlasscape/geo.h"
#include "atlasscape/raster.h"

namespace atlasscape {

// ---------------------------------------------------------------- basics

// Free-space path loss (dB), distance in metres, frequency in MHz.
double freeSpaceLossDb(double distanceM, double freqMhz);

// Okumura-Hata (150-1500 MHz) / COST-231 Hata (1500-2000 MHz, used above too).
enum class HataEnvironment { DenseUrban, Urban, Suburban, Rural };
double hataLossDb(double distanceM, double freqMhz, double txHeightM, double rxHeightM, HataEnvironment env);

// 3GPP TR 38.901 outdoor models (table 7.4.1-1): urban macro and rural macro cells.
// The line-of-sight and blocked losses are averaged with the line-of-sight probability of table 7.4.2-1;
// clear = false when the terrain hides the antenna: the blocked formula alone. Distance along the ground.
double umaLossDb(double distanceM, double freqMhz, double txHeightM, double rxHeightM, bool clear);
double rmaLossDb(double distanceM, double freqMhz, double txHeightM, double rxHeightM, bool clear);

// ITU-R P.526 single knife-edge diffraction loss J(v) in dB.
double knifeEdgeLossDb(double v);

// ---------------------------------------------------------------- terrain profile

struct ProfilePoint {
    double distanceM;  // from transmitter
    double groundM;    // terrain height (AMSL), earth curvature NOT included
};

struct TerrainProfile {
    std::vector<ProfilePoint> points;
    double totalM() const { return points.empty() ? 0.0 : points.back().distanceM; }
};

// Sample the DEM along the great-circle chord between two points.
TerrainProfile extractProfile(const Raster& dem, const LatLon& a, const LatLon& b, double stepM);

// Deygout diffraction (up to 3 edges) over a profile with effective earth radius
// factor k (4/3 standard atmosphere). Antenna heights are above ground.
double deygoutLossDb(const TerrainProfile& profile, double txHeightAglM, double rxHeightAglM, double freqMhz,
                     double kFactor = 4.0 / 3.0);

// ---------------------------------------------------------------- models

// Standard Propagation Model (same form as the SPM used by Atoll):
//   L = K1 + K2 log(d) + K3 log(Heff_tx) + K4 Ldiff + K5 log(d) log(Heff_tx) + K6 Heff_rx + Kclutter Lclutter
// with d in metres. With K1 = "auto" the model reproduces Okumura-Hata/COST-231
// (urban, small city) at the requested frequency before any calibration.
struct SpmParams {
    double k1 = 0.0;
    bool k1Auto = true;
    double k2 = 44.9;
    double k3 = 5.83;
    double k4 = 1.0;
    double k5 = -6.55;
    double k6 = 0.0;
    double kClutter = 1.0;
};

enum class ModelKind { FreeSpace, Hata, Spm, UMa, RMa };

ModelKind parseModelKind(const std::string& s);
std::string modelKindName(ModelKind k);

// Models by name, for the command line and the lists of the applications.
struct ModelChoice {
    const char* id;
    const char* label;
    const char* note;      // where it applies
    ModelKind kind;
    HataEnvironment env;   // Hata only
    bool listed;           // false: not proposed in the lists (same map as another one before calibration)
};
const std::vector<ModelChoice>& modelChoices();
// Throws if the name is unknown.
const ModelChoice& findModel(const std::string& id);
const ModelChoice& findModel(ModelKind kind, HataEnvironment env);

struct LinkInput {
    double distanceM = 0;
    double freqMhz = 900;
    double txGroundM = 0;      // terrain at transmitter (AMSL)
    double txHeightAglM = 30;  // antenna height above ground
    double rxGroundM = 0;      // terrain at receiver (AMSL)
    double rxHeightAglM = 1.5;
    double diffractionDb = 0;  // from deygoutLossDb (0 if no terrain)
    double clutterLossDb = 0;  // from the clutter table at the receiver
    // Mean terrain height along the tx->rx profile (AMSL). NaN = unknown, then
    // the receiver ground height is used instead.
    double profileMeanGroundM = std::numeric_limits<double>::quiet_NaN();
};

// Mean ground height of a profile (AMSL).
double profileMeanGroundM(const TerrainProfile& profile);

double effectiveTxHeightM(const LinkInput& in);

// Terrain diffraction is added to every model. The clutter losses are relative to a built-up area:
// they only apply to the models made for one (SPM, urban Hata, UMa).
double pathLossDb(ModelKind model, const LinkInput& in, const SpmParams& spm = {},
                  HataEnvironment hataEnv = HataEnvironment::Urban);

}  // namespace atlasscape
