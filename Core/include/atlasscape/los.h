// AtlasScape Core - line of sight between an antenna and a place, past the terrain and the 3D buildings
#pragma once

#include <functional>

namespace atlasscape {

struct Point3 {
    double x = 0, y = 0, z = 0;  // metres: east, north, altitude
};

enum class LosState {
    Clear,    // at least 60 % of the first Fresnel zone is free
    Partial,  // the line passes, but something is inside that zone
    Blocked,  // something cuts the line
};

struct LosResult {
    LosState state = LosState::Clear;
    // Obstacle that decides: the highest above the line if it is cut, else the one nearest to it.
    bool found = false;
    bool building = false;    // else the terrain
    double distanceM = 0;     // from the antenna
    double overM = 0;         // above the line; negative: below
    double fresnel = 0;       // free height in radii of the first Fresnel zone
};

// Give it the ground and the triangles of the buildings, then read the result.
class LosPath {
public:
    LosPath(const Point3& antenna, const Point3& place, double freqMhz);
    // Altitude at (x, y); false outside the map.
    void addGround(const std::function<bool(double x, double y, double& z)>& ground);
    // Any triangle; only those that cross the vertical plane of the line count.
    // The first 15 m are left out: the mast may stand on a roof.
    void addTriangle(const Point3& a, const Point3& b, const Point3& c);
    LosResult result() const;
    double lengthM() const { return length_; }

private:
    void test(double t, double z, bool building);
    void addEdge(double t0, double z0, double t1, double z1);
    Point3 a_, b_;
    double length_ = 0, ux_ = 0, uy_ = 0, lambda_ = 0;
    LosResult worst_, cut_;
};

}  // namespace atlasscape
