#include "atlasscape/los.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace atlasscape {
namespace {
constexpr double kEffectiveEarthM = 6371000.0 * 4.0 / 3.0;
constexpr double kStepM = 5.0, kSkipGroundM = 2.0, kSkipMastM = 15.0, kSkipPlaceM = 0.3;
constexpr double kFreeShare = 0.6;
}  // namespace

LosPath::LosPath(const Point3& antenna, const Point3& place, double freqMhz)
    : a_(antenna), b_(place), length_(std::hypot(place.x - antenna.x, place.y - antenna.y)),
      lambda_(299.792458 / std::max(freqMhz, 1.0)) {
    if (length_ < 1.0) return;
    ux_ = (b_.x - a_.x) / length_;
    uy_ = (b_.y - a_.y) / length_;
}

void LosPath::test(double t, double z, bool building) {
    const double d2 = length_ - t;
    const double over = z + t * d2 / (2.0 * kEffectiveEarthM) - (a_.z + (b_.z - a_.z) * t / length_);
    const double fresnel = -over / std::sqrt(lambda_ * t * d2 / length_);
    const LosResult r{LosState::Clear, true, building, t, over, fresnel};
    if (!worst_.found || fresnel < worst_.fresnel) worst_ = r;
    if (over > 0 && (!cut_.found || over > cut_.overM)) cut_ = r;
}

void LosPath::addGround(const std::function<bool(double, double, double&)>& ground) {
    for (double t = kSkipGroundM; t < length_ - kSkipGroundM; t += kStepM) {
        double z = 0;
        if (ground(a_.x + ux_ * t, a_.y + uy_ * t, z)) test(t, z, false);
    }
}

void LosPath::addEdge(double t0, double z0, double t1, double z1) {
    if (t0 > t1) { std::swap(t0, t1); std::swap(z0, z1); }
    const double end = length_ - kSkipPlaceM;
    if (t1 < kSkipMastM || t0 > end) return;
    const double p = std::max(t0, kSkipMastM), q = std::min(t1, end);
    const int n = std::max(1, static_cast<int>(std::ceil((q - p) / kStepM)));
    for (int i = 0; i <= n; ++i) {
        const double t = p + (q - p) * i / n;
        test(t, t1 - t0 < 1e-9 ? std::max(z0, z1) : z0 + (z1 - z0) * (t - t0) / (t1 - t0), true);
    }
}

void LosPath::addTriangle(const Point3& a, const Point3& b, const Point3& c) {
    if (length_ < 1.0) return;
    const Point3* p[3] = {&a, &b, &c};
    double t[3], side[3];
    for (int i = 0; i < 3; ++i) {
        const double x = p[i]->x - a_.x, y = p[i]->y - a_.y;
        t[i] = x * ux_ + y * uy_;
        side[i] = x * uy_ - y * ux_;
    }
    double ct[2], cz[2];
    int n = 0;
    for (int i = 0; i < 3 && n < 2; ++i) {
        const int j = (i + 1) % 3;
        if ((side[i] >= 0) == (side[j] >= 0)) continue;
        const double f = side[i] / (side[i] - side[j]);
        ct[n] = t[i] + (t[j] - t[i]) * f;
        cz[n++] = p[i]->z + (p[j]->z - p[i]->z) * f;
    }
    if (n == 2) addEdge(ct[0], cz[0], ct[1], cz[1]);
}

LosResult LosPath::result() const {
    LosResult r = cut_.found ? cut_ : worst_;
    r.state = cut_.found ? LosState::Blocked : r.found && r.fresnel < kFreeShare ? LosState::Partial : LosState::Clear;
    return r;
}

}  // namespace atlasscape
