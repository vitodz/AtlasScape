// AtlasScape Core - simulated drive test
#include "atlasscape/drive.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <set>

namespace atlasscape {

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
double seconds(double metres, double kmh) { return metres * 3.6 / kmh; }
}  // namespace

RoutePlace Route::at(double timeS) const {
    RoutePlace p;
    if (points.empty()) return p;
    size_t i = std::upper_bound(points.begin(), points.end(), timeS,
                                [](double t, const RoutePoint& q) { return t < q.timeS; }) - points.begin();
    i = std::min(std::max<size_t>(i, 1), points.size() - 1);
    const RoutePoint& b = points[i];
    const RoutePoint& a = points[i ? i - 1 : 0];
    const double k = b.timeS > a.timeS ? std::min(1.0, std::max(0.0, (timeS - a.timeS) / (b.timeS - a.timeS))) : 0;
    p.x = a.x + (b.x - a.x) * k;
    p.y = a.y + (b.y - a.y) * k;
    p.z = b.z0 + (b.z1 - b.z0) * k;
    p.distanceM = a.distanceM + (b.distanceM - a.distanceM) * k;
    p.kmh = b.kmh;
    p.tunnel = b.tunnel;
    p.bridge = b.bridge;
    p.headingDeg = std::fmod(std::atan2(b.x - a.x, b.y - a.y) * 57.29577951308232 + 360.0, 360.0);
    return p;
}

int RoadNetwork::node(int32_t x, int32_t y) {
    const int64_t key = (static_cast<int64_t>(x) << 32) ^ static_cast<uint32_t>(y);
    const auto it = ids_.emplace(key, static_cast<int>(x_.size()));
    if (it.second) {
        x_.push_back(x / 10.0);
        y_.push_back(y / 10.0);
        at_.emplace_back();
    }
    return it.first->second;
}

void RoadNetwork::add(const Road& road) {
    const size_t n = road.xy.size() / 2;
    double total = 0;
    std::vector<double> along(n, 0);
    for (size_t i = 1; i < n; ++i)
        along[i] = total += std::hypot(road.xy[2 * i] - road.xy[2 * i - 2], road.xy[2 * i + 1] - road.xy[2 * i - 1]) / 10.0;
    if (total <= 0) return;
    for (size_t i = 1; i < n; ++i) {
        Edge e;
        e.a = node(road.xy[2 * i - 2], road.xy[2 * i - 1]);
        e.b = node(road.xy[2 * i], road.xy[2 * i + 1]);
        if (e.a == e.b) continue;
        e.length = along[i] - along[i - 1];
        e.kmh = std::max(1.0, road.kmh);
        e.oneWay = static_cast<int8_t>(road.oneWay);
        e.tunnel = road.tunnel;
        e.bridge = road.bridge;
        e.z0 = road.z0 + (road.z1 - road.z0) * along[i - 1] / total;
        e.z1 = road.z0 + (road.z1 - road.z0) * along[i] / total;
        fastest_ = std::max(fastest_, e.kmh);
        at_[e.a].push_back(static_cast<int>(edges_.size()));
        at_[e.b].push_back(static_cast<int>(edges_.size()));
        edges_.push_back(e);
    }
    ready_ = false;
}

// Small pieces without a link to the rest (car parks, cut by the edge of the map) are not used.
void RoadNetwork::prepare() {
    if (ready_) return;
    ready_ = true;
    std::vector<int> part(x_.size(), -1), todo;
    double bestLength = -1;
    int best = -1;
    for (size_t s = 0; s < x_.size(); ++s) {
        if (part[s] >= 0) continue;
        const int id = static_cast<int>(s);
        double length = 0;
        part[s] = id;
        todo.assign(1, id);
        while (!todo.empty()) {
            const int n = todo.back();
            todo.pop_back();
            for (int k : at_[n]) {
                length += edges_[k].length / 2;
                const int o = edges_[k].a == n ? edges_[k].b : edges_[k].a;
                if (part[o] < 0) {
                    part[o] = id;
                    todo.push_back(o);
                }
            }
        }
        if (length > bestLength) {
            bestLength = length;
            best = id;
        }
    }
    main_.resize(edges_.size());
    for (size_t k = 0; k < edges_.size(); ++k) main_[k] = part[edges_[k].a] == best;
}

RoadNetwork::Snap RoadNetwork::snap(double x, double y) const {
    Snap s;
    double nearest = maxSnapM * maxSnapM;
    for (size_t k = 0; k < edges_.size(); ++k) {
        if (!main_[k]) continue;
        const Edge& e = edges_[k];
        const double dx = x_[e.b] - x_[e.a], dy = y_[e.b] - y_[e.a];
        const double t = std::min(1.0, std::max(0.0, ((x - x_[e.a]) * dx + (y - y_[e.a]) * dy) / (dx * dx + dy * dy)));
        const double ex = x_[e.a] + dx * t - x, ey = y_[e.a] + dy * t - y, d = ex * ex + ey * ey;
        if (d < nearest) {
            nearest = d;
            s.edge = static_cast<int>(k);
            s.t = t;
        }
    }
    return s;
}

void RoadNetwork::move(Route& out, int edge, double t0, double t1) const {
    const Edge& e = edges_[edge];
    const auto x = [&](double t) { return x_[e.a] + (x_[e.b] - x_[e.a]) * t; };
    const auto y = [&](double t) { return y_[e.a] + (y_[e.b] - y_[e.a]) * t; };
    if (out.points.empty()) {
        RoutePoint p;
        p.x = x(t0);
        p.y = y(t0);
        out.points.push_back(p);
    }
    const double metres = e.length * std::fabs(t1 - t0);
    if (metres < 1e-6) return;
    RoutePoint p;
    p.x = x(t1);
    p.y = y(t1);
    p.distanceM = out.points.back().distanceM + metres;
    p.timeS = out.points.back().timeS + seconds(metres, e.kmh);
    p.kmh = e.kmh;
    p.tunnel = e.tunnel;
    p.bridge = e.bridge;
    p.z0 = e.z0 + (e.z1 - e.z0) * t0;
    p.z1 = e.z0 + (e.z1 - e.z0) * t1;
    out.points.push_back(p);
}

// A* on the driving time.
bool RoadNetwork::leg(const Snap& from, const Snap& to, bool againstOneWay, Route& out) const {
    const Edge &s = edges_[from.edge], &g = edges_[to.edge];
    const auto allowed = [&](const Edge& e, bool forward) {
        return againstOneWay || e.oneWay == 0 || (e.oneWay > 0) == forward;
    };
    if (from.edge == to.edge && (from.t == to.t || allowed(s, to.t > from.t))) {
        move(out, from.edge, from.t, to.t);
        return true;
    }
    const double gx = x_[g.a] + (x_[g.b] - x_[g.a]) * to.t, gy = y_[g.a] + (y_[g.b] - y_[g.a]) * to.t;
    const auto left = [&](int n) { return seconds(std::hypot(x_[n] - gx, y_[n] - gy), fastest_); };
    std::vector<double> cost(x_.size(), kInf);
    std::vector<int> by(x_.size(), -1);  // edge used to come; -2: from the start
    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    const auto reach = [&](int n, double c, int edge) {
        if (c < cost[n]) {
            cost[n] = c;
            by[n] = edge;
            open.push({c + left(n), n});
        }
    };
    if (allowed(s, true)) reach(s.b, seconds(s.length * (1 - from.t), s.kmh), -2);
    if (allowed(s, false)) reach(s.a, seconds(s.length * from.t, s.kmh), -2);
    double best = kInf;
    int last = -1;
    while (!open.empty()) {
        const Item it = open.top();
        open.pop();
        const int n = it.second;
        if (it.first >= best) break;
        if (it.first > cost[n] + left(n) + 1e-9) continue;
        if (n == g.a && allowed(g, true) && cost[n] + seconds(g.length * to.t, g.kmh) < best) {
            best = cost[n] + seconds(g.length * to.t, g.kmh);
            last = n;
        }
        if (n == g.b && allowed(g, false) && cost[n] + seconds(g.length * (1 - to.t), g.kmh) < best) {
            best = cost[n] + seconds(g.length * (1 - to.t), g.kmh);
            last = n;
        }
        for (int k : at_[n]) {
            const Edge& e = edges_[k];
            const bool forward = e.a == n;
            if (allowed(e, forward)) reach(forward ? e.b : e.a, cost[n] + seconds(e.length, e.kmh), k);
        }
    }
    if (last < 0) return false;
    std::vector<int> way;  // edges, from the arrival back to the start
    int n = last;
    while (by[n] >= 0) {
        way.push_back(by[n]);
        n = edges_[by[n]].a == n ? edges_[by[n]].b : edges_[by[n]].a;
    }
    move(out, from.edge, from.t, n == s.b ? 1 : 0);
    for (size_t i = way.size(); i-- > 0;) {
        const bool forward = edges_[way[i]].a == n;
        move(out, way[i], forward ? 0 : 1, forward ? 1 : 0);
        n = forward ? edges_[way[i]].b : edges_[way[i]].a;
    }
    move(out, to.edge, n == g.a ? 0 : 1, to.t);
    return true;
}

bool RoadNetwork::route(const std::vector<RouteStop>& stops, Route& out, std::string& error) {
    out = Route();
    prepare();
    std::vector<Snap> at;
    for (const RouteStop& s : stops) {
        at.push_back(snap(s.x, s.y));
        if (at.back().edge < 0) {
            error = "No road near this place";
            return false;
        }
    }
    for (size_t i = 1; i < at.size(); ++i) {
        if (leg(at[i - 1], at[i], false, out)) continue;
        if (!leg(at[i - 1], at[i], true, out)) {
            error = "No way between these places";
            return false;
        }
        out.againstOneWay = true;
    }
    if (out.points.size() < 2) {
        error = "Choose two different places";
        return false;
    }
    return true;
}

namespace {

// Number of other sites nearer than the site of this cell.
int nearerSites(const std::vector<DriveCell>& cells, int cell, double x, double y, double& distanceM) {
    distanceM = std::hypot(cells[cell].x - x, cells[cell].y - y);
    std::set<int> sites;
    for (const DriveCell& c : cells)
        if (c.site != cells[cell].site && std::hypot(c.x - x, c.y - y) < distanceM) sites.insert(c.site);
    return static_cast<int>(sites.size());
}

}  // namespace

DriveResult simulateDrive(const Route& route, const std::function<DriveLevels(double, double)>& best,
                          const std::function<bool(int, double, double, double&)>& level,
                          const std::vector<DriveCell>& cells, const DriveSettings& cfg) {
    DriveResult r;
    if (route.points.size() < 2) return r;
    const double end = route.durationS();
    const int every = std::max(1, static_cast<int>(std::lround(cfg.recordS / cfg.measureS)));
    int serving = -1, wanted = -1;
    double since = 0;
    std::set<int> used;
    int served = 0, measured = 0, good = 0, weak = 0, polluted = 0, overshot = 0;
    double sumRsrp = 0;
    const auto change = [&](double t, int to) {
        r.reselections.push_back({t, serving, to});
        serving = to;
        wanted = -1;
    };
    for (int i = 0;; ++i) {
        const double t = std::min(end, i * cfg.measureS);
        const RoutePlace p = route.at(t);
        DriveSample s;
        s.timeS = t;
        s.tunnel = p.tunnel;
        if (p.tunnel) {
            wanted = -1;  // the model says nothing about tunnels: the phone keeps its cell
        } else {
            const DriveLevels b = best(p.x, p.y);
            const bool suitable = b.cell >= 0 && b.rsrpDbm > cfg.minRsrpDbm;
            double own = b.rsrpDbm;
            if (!suitable) {
                serving = wanted = -1;  // even the best cell is too weak
            } else if (serving < 0) {
                serving = b.cell;
                wanted = -1;
            } else if (b.cell == serving) {
                wanted = -1;
            } else if (!level(serving, p.x, p.y, own) || own <= cfg.minRsrpDbm) {
                change(t, b.cell);  // its cell is lost: a new one at once
                own = b.rsrpDbm;
            } else if (b.rsrpDbm - own <= cfg.hysteresisDb) {
                wanted = -1;
            } else {
                if (wanted != b.cell) {
                    wanted = b.cell;
                    since = t;
                }
                if (t - since >= cfg.reselectionS - 1e-9) {
                    change(t, b.cell);
                    own = b.rsrpDbm;
                }
            }
            s.cell = serving;
            if (serving >= 0) {
                s.rsrpDbm = own;
                s.dominanceDb = b.dominanceDb;
                s.closeCells = b.closeCells;
                s.weakDominance = b.dominanceDb < cfg.weakDominanceDb;
                s.pollution = b.closeCells >= cfg.pollutionCells;
                if (serving < static_cast<int>(cells.size()))
                    s.overshoot = nearerSites(cells, serving, p.x, p.y, s.siteDistanceM) >= cfg.overshootSites;
            }
        }
        if (i % every == 0 || t >= end) {
            r.samples.push_back(s);
            if (!s.tunnel) {
                ++measured;
                if (s.cell >= 0) {
                    used.insert(s.cell);
                    r.minRsrpDbm = served ? std::min(r.minRsrpDbm, s.rsrpDbm) : s.rsrpDbm;
                    ++served;
                    sumRsrp += s.rsrpDbm;
                    good += s.rsrpDbm >= cfg.goodRsrpDbm;
                    weak += s.weakDominance;
                    polluted += s.pollution;
                    overshot += s.overshoot;
                }
            }
        }
        if (t >= end) break;
    }
    r.cells = static_cast<int>(used.size());
    r.anyService = served > 0;
    if (served) r.meanRsrpDbm = sumRsrp / served;
    if (measured) {
        const double n = measured;
        r.goodShare = good / n;
        r.noServiceShare = 1.0 - served / n;
        r.weakDominanceShare = weak / n;
        r.pollutionShare = polluted / n;
        r.overshootShare = overshot / n;
    }
    return r;
}

}  // namespace atlasscape
