// AtlasScape Core - simulated drive test: a route on the roads, then what a phone would report along it
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace atlasscape {

struct RouteStop {
    double x = 0, y = 0;  // metres, same origin as the roads
};

// Point of a route. Speed, tunnel and height describe the piece of road that ends here.
struct RoutePoint {
    double x = 0, y = 0;
    double timeS = 0, distanceM = 0;
    double kmh = 0;
    bool tunnel = false;
    bool bridge = false;
    double z0 = 0, z1 = 0;  // height of the deck at the start and end of the piece, for bridges
};

struct RoutePlace {
    double x = 0, y = 0, z = 0;
    double distanceM = 0, kmh = 0;
    double headingDeg = 0;  // clockwise from north
    bool tunnel = false, bridge = false;
};

struct Route {
    std::vector<RoutePoint> points;
    bool againstOneWay = false;  // no legal way: one-way streets were ignored
    double durationS() const { return points.empty() ? 0 : points.back().timeS; }
    double lengthM() const { return points.empty() ? 0 : points.back().distanceM; }
    RoutePlace at(double timeS) const;
};

// Roads that share a point are connected.
class RoadNetwork {
public:
    struct Road {
        std::vector<int32_t> xy;  // x0, y0, x1, y1... in decimetres
        double kmh = 30;
        int oneWay = 0;           // 1 along the line, -1 against it
        bool tunnel = false, bridge = false;
        double z0 = 0, z1 = 0;    // deck height at both ends, for bridges
    };
    void add(const Road& road);
    size_t edgeCount() const { return edges_.size(); }
    // Fastest way through the stops, each one moved to the nearest road. False and a message if there is none.
    bool route(const std::vector<RouteStop>& stops, Route& out, std::string& error);
    double maxSnapM = 300;

private:
    struct Edge {
        int a = 0, b = 0;
        double length = 0, kmh = 30, z0 = 0, z1 = 0;
        int8_t oneWay = 0;
        bool tunnel = false, bridge = false;
    };
    struct Snap {
        int edge = -1;
        double t = 0;  // 0 at a, 1 at b
    };
    int node(int32_t x, int32_t y);
    void prepare();
    Snap snap(double x, double y) const;
    bool leg(const Snap& from, const Snap& to, bool againstOneWay, Route& out) const;
    void move(Route& out, int edge, double t0, double t1) const;

    std::unordered_map<int64_t, int> ids_;
    std::vector<double> x_, y_;
    std::vector<Edge> edges_;
    std::vector<std::vector<int>> at_;  // node -> edges
    std::vector<char> main_;            // edge in the largest connected part
    double fastest_ = 30;
    bool ready_ = false;
};

// Best cell at a place. cell = -1: nothing received.
struct DriveLevels {
    int cell = -1;
    double rsrpDbm = -140;
    double dominanceDb = 99;  // above the next cell, 99 = no other cell
    int closeCells = 0;       // cells within 6 dB of the best one, best included; 0 = not known
};

// Where the antenna of a cell stands, on the same plane as the route. Cells of one mast share the site number.
struct DriveCell {
    double x = 0, y = 0;
    int site = -1;
};

// A phone in idle mode (LTE, 3GPP TS 36.304): it camps on a cell and chooses another one by itself.
struct DriveSettings {
    double measureS = 0.2;          // time between two measurements of the phone
    double recordS = 1.0;           // time between two lines of the log
    double minRsrpDbm = -120;       // Qrxlevmin: a cell must be above it (criterion S)
    double hysteresisDb = 4.0;      // Qhyst: another cell must be better by this (criterion R)...
    double reselectionS = 1.0;      // Treselection: ...for this long
    double goodRsrpDbm = -105;
    double weakDominanceDb = 3.0;   // no clear best cell below this
    int pollutionCells = 4;         // pilot pollution from this number of close cells
    int overshootSites = 3;         // overshooting: this many other sites are nearer than the serving one
};

struct DriveSample {
    double timeS = 0;
    int cell = -1;           // cell the phone camps on, -1 = no service
    double rsrpDbm = 0;
    double dominanceDb = 99; // of the best cell, see DriveLevels
    int closeCells = 0;
    double siteDistanceM = 0;
    bool tunnel = false;     // no prediction there
    bool weakDominance = false, pollution = false, overshoot = false;
};

struct DriveReselection {
    double timeS = 0;
    int from = -1, to = -1;
};

struct DriveResult {
    std::vector<DriveSample> samples;
    std::vector<DriveReselection> reselections;
    int cells = 0;
    double meanRsrpDbm = 0, minRsrpDbm = 0;
    // Of the time outside tunnels, 0..1.
    double goodShare = 0, noServiceShare = 0, weakDominanceShare = 0, pollutionShare = 0, overshootShare = 0;
    bool anyService = false;
};

// best: best cell at a place. level: RSRP of one given cell there, false if it is not received.
// cells: place of every cell, by number; without it the distance and the overshooting are not known.
DriveResult simulateDrive(const Route& route, const std::function<DriveLevels(double x, double y)>& best,
                          const std::function<bool(int cell, double x, double y, double& rsrpDbm)>& level,
                          const std::vector<DriveCell>& cells = {}, const DriveSettings& cfg = {});

}  // namespace atlasscape
