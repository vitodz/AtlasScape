// AtlasScape Core - unit tests (no framework, run with ctest or directly)
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

#include "atlasscape/coverage.h"
#include "atlasscape/drive.h"
#include "atlasscape/los.h"
#include "atlasscape/image.h"

using namespace atlasscape;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK_NEAR(actual, expected, tol)                                                                  \
    do {                                                                                                   \
        ++g_checks;                                                                                        \
        const double a_ = (actual), e_ = (expected);                                                       \
        if (!(std::fabs(a_ - e_) <= (tol))) {                                                              \
            ++g_failures;                                                                                  \
            std::printf("FAIL %s:%d  %s = %.6f, expected %.6f (tol %g)\n", __FILE__, __LINE__, #actual, a_, \
                        e_, static_cast<double>(tol));                                                     \
        }                                                                                                  \
    } while (0)

#define CHECK(cond)                                                                \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(cond)) {                                                             \
            ++g_failures;                                                          \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);            \
        }                                                                          \
    } while (0)

static void testUtm() {
    // On the central meridian of zone 31 (3 deg E) at the equator.
    Utm u = latLonToUtm({0.0, 3.0});
    CHECK(u.zone == 31);
    CHECK_NEAR(u.easting, 500000.0, 0.01);
    CHECK_NEAR(u.northing, 0.0, 0.01);
    // 45 N on the central meridian: northing = k0 * meridian arc(45 deg) = 0.9996 * 4984944.378
    u = latLonToUtm({45.0, 3.0});
    CHECK_NEAR(u.northing, 0.9996 * 4984944.378, 0.05);
    // Round trips across Algeria (zones 29..32).
    const LatLon pts[] = {{36.7538, 3.0588}, {35.6971, -0.6308}, {22.785, 5.5228}, {27.6742, -8.1475}, {32.49, 9.6}};
    for (const auto& p : pts) {
        const Utm v = latLonToUtm(p);
        const LatLon back = utmToLatLon(v);
        CHECK_NEAR(back.lat, p.lat, 1e-7);
        CHECK_NEAR(back.lon, p.lon, 1e-7);
    }
    CHECK(utmZoneForLon(-8.6) == 29);
    CHECK(utmZoneForLon(11.9) == 32);
    CHECK_NEAR(haversineM({36.0, 3.0}, {37.0, 3.0}), 111195.0, 5.0);
}

static void testPropagation() {
    CHECK_NEAR(freeSpaceLossDb(1000.0, 900.0), 91.53, 0.01);
    CHECK_NEAR(hataLossDb(1000.0, 900.0, 30.0, 1.5, HataEnvironment::Urban), 126.40, 0.02);
    CHECK_NEAR(knifeEdgeLossDb(0.0), 6.03, 0.01);
    CHECK_NEAR(knifeEdgeLossDb(-1.0), 0.0, 1e-9);

    // SPM with automatic K1 equals Hata (flat ground, no diffraction / clutter).
    LinkInput in;
    in.freqMhz = 900;
    in.txHeightAglM = 30;
    in.rxHeightAglM = 1.5;
    for (double d : {500.0, 2000.0, 8000.0}) {
        in.distanceM = d;
        CHECK_NEAR(pathLossDb(ModelKind::Spm, in), hataLossDb(d, 900, 30, 1.5, HataEnvironment::Urban), 1e-6);
    }

    // 3GPP TR 38.901, against values computed separately from the tables.
    CHECK_NEAR(umaLossDb(15, 1800, 25, 1.5, true), 64.902, 1e-3);
    CHECK_NEAR(umaLossDb(100, 1800, 25, 1.5, true), 90.343, 1e-3);
    CHECK_NEAR(umaLossDb(1000, 3500, 25, 1.5, true), 141.085, 1e-3);
    CHECK_NEAR(umaLossDb(3000, 1800, 30, 1.5, false), 154.532, 1e-3);
    CHECK_NEAR(rmaLossDb(100, 800, 35, 1.5, true), 72.108, 1e-3);
    CHECK_NEAR(rmaLossDb(2000, 1800, 35, 1.5, true), 132.311, 1e-3);
    CHECK_NEAR(rmaLossDb(5000, 1800, 30, 1.5, true), 153.255, 1e-3);
    CHECK_NEAR(rmaLossDb(5000, 800, 30, 1.5, false), 146.411, 1e-3);
    // Every model grows with the distance and stays above free space; land cover only counts for the urban ones.
    for (const auto& m : modelChoices()) {
        LinkInput k;
        k.freqMhz = 1800;
        k.txHeightAglM = 30;
        double last = 0;
        for (double d = 30; d < 12000; d *= 1.3) {
            k.distanceM = d;
            const double loss = pathLossDb(m.kind, k, {}, m.env);
            CHECK(loss > last && loss >= freeSpaceLossDb(d, 1800) - 1e-9);
            last = loss;
        }
        const double open = pathLossDb(m.kind, k, {}, m.env);
        k.clutterLossDb = 5;
        const std::string id = m.id;
        const bool urban = id == "spm" || id == "uma" || id == "hata" || id == "hata-dense";
        CHECK_NEAR(pathLossDb(m.kind, k, {}, m.env) - open, urban ? 5.0 : 0.0, 1e-9);
        CHECK(std::string(findModel(m.kind, m.env).id) == id);
        const CoverageSettings byName = settingsFromOptions({{"model", id}});
        CHECK(byName.model == m.kind && byName.hataEnv == m.env);
    }
    CHECK(settingsFromOptions({{"model", "hata"}, {"hata-env", "rural"}}).hataEnv == HataEnvironment::Rural);

    // Flat profile: no diffraction. A ridge in the middle: positive loss.
    TerrainProfile flat;
    for (int i = 0; i <= 100; ++i) flat.points.push_back({i * 100.0, 0.0});
    CHECK_NEAR(deygoutLossDb(flat, 30, 1.5, 1800, 1e9), 0.0, 1e-9);
    TerrainProfile ridge = flat;
    ridge.points[50].groundM = 150.0;
    const double l = deygoutLossDb(ridge, 30, 1.5, 1800);
    CHECK(l > 20.0 && l < 60.0);
}

static void testAntenna() {
    const AntennaPattern a = AntennaPattern::makeDefault(17.0, 65.0, 10.0, 0.0);
    CHECK_NEAR(a.attenuationDb(0, 0, 0), 0.0, 1e-9);
    CHECK_NEAR(a.attenuationDb(32.5, 0, 0), 3.0, 0.05);
    CHECK_NEAR(a.attenuationDb(-32.5, 0, 0), 3.0, 0.05);
    CHECK_NEAR(a.attenuationDb(180, 0, 0), a.maxAttenuationDb(), 1e-9);
    // 6 deg mechanical downtilt: maximum moves to 6 deg below the horizon.
    CHECK_NEAR(a.attenuationDb(0, 6, 6), 0.0, 1e-9);
    CHECK(a.attenuationDb(0, 0, 6) > 4.0);

    // MSI file round trip.
    {
        std::ofstream f("test_antenna.msi");
        f << "NAME TEST_ANT_1800\nFREQUENCY 1800\nGAIN 15.85 dBd\nTILT ELECTRICAL 4\nHORIZONTAL 360\n";
        for (int i = 0; i < 360; ++i) f << i << " " << a.horizontal[i] << "\n";
        f << "VERTICAL 360\n";
        for (int i = 0; i < 360; ++i) f << i << " " << a.vertical[i] << "\n";
    }
    const AntennaPattern m = AntennaPattern::loadMsi("test_antenna.msi");
    CHECK(m.name == "TEST_ANT_1800");
    CHECK_NEAR(m.gainDbi, 18.0, 1e-9);
    CHECK_NEAR(m.electricalTiltDeg, 4.0, 1e-9);
    CHECK_NEAR(m.attenuationDb(32.5, 0, 0), 3.0, 0.05);
}

static void testRasterIo() {
    GeoRef ref;
    ref.kind = CrsKind::Geographic;
    ref.ulx = 3.0;
    ref.uly = 37.0;
    ref.xdim = ref.ydim = 0.01;
    Raster r(10, 8, ref);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 10; ++x) r.at(x, y) = static_cast<float>(x * 10 + y);
    r.setPixelType(Raster::PixelType::Int16);
    r.saveBil("test_raster.bil");
    const Raster b = Raster::loadBil("test_raster.hdr");
    CHECK(b.cols() == 10 && b.rows() == 8);
    CHECK(b.geoRef().kind == CrsKind::Geographic);
    CHECK_NEAR(b.at(7, 5), 75.0, 1e-6);
    // Bilinear sample halfway between pixel centres (2,3) and (3,3).
    CHECK_NEAR(b.sampleBilinear({37.0 - 0.03, 3.025}), 25 + 3, 1e-3);
    CHECK(std::isnan(b.sampleBilinear({10.0, 10.0})));
}

static void testCoverage() {
    // Flat 0 m DEM around Algiers, two sectors on one site.
    GeoRef ref;
    ref.kind = CrsKind::Geographic;
    ref.ulx = 2.9;
    ref.uly = 36.9;
    ref.xdim = ref.ydim = 0.002;
    Raster dem(150, 150, ref, 0.0f);

    Sector s1;
    s1.site = "ALG_TEST";
    s1.name = "ALG_TEST_1";
    s1.position = {36.75, 3.05};
    s1.azimuthDeg = 0;
    s1.mechTiltDeg = 2;
    Sector s2 = s1;
    s2.name = "ALG_TEST_2";
    s2.azimuthDeg = 180;

    CoverageSettings cfg;
    cfg.resolutionM = 100;
    cfg.maxRadiusM = 5000;
    AntennaLibrary lib;
    const CoverageResult r = computeCoverage({s1, s2}, lib, &dem, nullptr, nullptr, cfg);
    CHECK(r.bestRsrp.cols() >= 100 && r.bestRsrp.cols() <= 101);
    CHECK(r.bestRsrp.rows() >= 100 && r.bestRsrp.rows() <= 101);

    // North of the site -> sector 1 serves, south -> sector 2.
    const Utm site = latLonToUtm(s1.position);
    auto pix = [&](double dE, double dN, const Raster& ras) {
        double x, y;
        ras.toNative(utmToLatLon({site.easting + dE, site.northing + dN, site.zone, true}), x, y);
        return ras.sampleNearestNative(x, y);
    };
    CHECK_NEAR(pix(0, 2000, r.bestServer), 0.0, 1e-9);
    CHECK_NEAR(pix(0, -2000, r.bestServer), 1.0, 1e-9);
    // RSRP decreases with distance along the boresight.
    CHECK(pix(0, 1000, r.bestRsrp) > pix(0, 3000, r.bestRsrp));
    // Outside the computation radius: no data.
    CHECK(std::isnan(pix(4900, 4900, r.bestRsrp)));
    // Two co-channel sectors: SINR is lower near the side lobes than on boresight.
    CHECK(pix(0, 2000, r.sinr) > pix(2000, 0, r.sinr));

    // Explicit area, in a neighbour UTM zone: same service at the same place.
    const Utm site30 = latLonToUtm(s1.position, 30);
    cfg.utmZone = 30;
    cfg.areaMinE = site30.easting - 1000; cfg.areaMaxE = site30.easting + 1000;
    cfg.areaMinN = site30.northing + 1000; cfg.areaMaxN = site30.northing + 3000;
    // Session: same result as a full computation, before and after turning / tilting / raising an antenna.
    {
        CoverageSettings sc = cfg;
        CoverageSession session({s1, s2}, "", std::make_unique<Raster>(dem), nullptr, nullptr, sc);
        auto same = [&](const Sector& a, const Sector& b) {
            const CoverageResult full = computeCoverage({a, b}, lib, &dem, nullptr, nullptr, sc);
            const CoverageResult fast = session.result();
            return full.bestRsrp.data() == fast.bestRsrp.data() && full.sinr.data() == fast.sinr.data() &&
                   full.bestServer.data() == fast.bestServer.data() && full.pathLoss.data() == fast.pathLoss.data() &&
                   full.secondServer.data() == fast.secondServer.data() &&
                   full.handoverMargin.data() == fast.handoverMargin.data() &&
                   full.overlap.data() == fast.overlap.data();
        };
        CHECK(same(s1, s2));
        const CoverageResult before = session.result();
        Sector t = s1;
        t.azimuthDeg += 40;
        t.elecTiltDeg += 3;
        session.update(0, t);
        CHECK(same(t, s2));
        CHECK(before.bestRsrp.data() != session.result().bestRsrp.data());
        t.heightAglM += 10;
        session.update(0, t);
        CHECK(same(t, s2));
        session.update(0, s1);
        CHECK(same(s1, s2));
        // Another model: same result as a full computation with it, also after an antenna has changed.
        for (const char* id : {"uma", "rma", "hata-rural", "fspl", "spm"}) {
            sc.model = findModel(id).kind;
            sc.hataEnv = findModel(id).env;
            session.setModel(id);
            CHECK(same(s1, s2));
            session.update(0, t);
            CHECK(same(t, s2));
            session.update(0, s1);
        }
        CHECK(before.bestRsrp.data() == session.result().bestRsrp.data());
        // One sector alone: the strongest one is the level of the map, in every pixel.
        const CoverageResult map = session.result();
        const GeoRef& mg = map.bestRsrp.geoRef();
        int wrong = 0, seen = 0;
        for (int r = 0; r < map.bestRsrp.rows(); ++r)
            for (int c = 0; c < map.bestRsrp.cols(); ++c) {
                const float want = map.bestRsrp.at(c, r);
                if (want == -999.0f) continue;
                double best = -999, v = 0;
                for (size_t k = 0; k < 2; ++k)
                    if (session.sectorRsrp(k, mg.ulx + c * mg.xdim, mg.uly - r * mg.ydim, v)) best = std::max(best, v);
                ++seen;
                wrong += std::fabs(best - want) > 1e-4;
            }
        CHECK(seen > 0 && wrong == 0);
        double none = 0;
        CHECK(!session.sectorRsrp(0, mg.ulx - 1e6, mg.uly, none));
    }
    // Handover: second cell and margin against every sector computed alone, with two frequencies and a tie.
    {
        Sector s3 = s1, s4 = s1, s5 = s1;
        s3.name = "ALG_TEST_3"; s3.position.lat += 0.02; s3.azimuthDeg = 200;
        s4.name = "ALG_TEST_4"; s4.freqMhz = 800; s4.pilotPowerDbm = 0;
        s5.name = "ALG_TEST_5";   // same antenna as s1: margin 0
        const std::vector<Sector> all = {s1, s2, s3, s4, s5};
        CoverageSettings hc;
        hc.resolutionM = 100;
        hc.maxRadiusM = 4000;
        CoverageSession session(all, "", std::make_unique<Raster>(dem), nullptr, nullptr, hc);
        const CoverageResult map = session.result();
        const GeoRef& mg = map.bestRsrp.geoRef();
        int wrong = 0, pairs = 0, ties = 0, alone = 0;
        for (int r = 0; r < map.bestRsrp.rows(); ++r)
            for (int c = 0; c < map.bestRsrp.cols(); ++c) {
                const int si = static_cast<int>(map.bestServer.at(c, r)), so = static_cast<int>(map.secondServer.at(c, r));
                const float margin = map.handoverMargin.at(c, r);
                if (si < 0) { wrong += so != -1 || margin != -999.0f || map.overlap.at(c, r) != 0; continue; }
                double other = -999, v = 0;
                int close = 1;
                for (size_t k = 0; k < all.size(); ++k)
                    if (static_cast<int>(k) != si && all[k].freqMhz == all[si].freqMhz &&
                        session.sectorRsrp(k, mg.ulx + c * mg.xdim, mg.uly - r * mg.ydim, v) && v >= hc.minRsrpDbm) {
                        other = std::max(other, v);
                        close += map.bestRsrp.at(c, r) - static_cast<float>(v) <= CoverageResult::kOverlapDb;
                    }
                wrong += static_cast<int>(map.overlap.at(c, r)) != close;
                if (other == -999) { ++alone; wrong += so != -1 || margin != CoverageResult::kNoOtherCell; continue; }
                ++pairs;
                ties += margin == 0;
                wrong += so < 0 || so == si || all[so].freqMhz != all[si].freqMhz || margin < 0 ||
                         std::fabs(map.bestRsrp.at(c, r) - other - margin) > 1e-3 ||
                         !session.sectorRsrp(so, mg.ulx + c * mg.xdim, mg.uly - r * mg.ydim, v) || std::fabs(v - other) > 1e-3;
            }
        CHECK(wrong == 0);
        CHECK(pairs > 1000 && ties > 0 && alone > 0);
    }
    CHECK(settingsFromOptions({{"res", "50"}, {"radius", "12000"}, {"area", "0,0,10,20"}}).areaMaxN == 20);

    const CoverageResult w = computeCoverage({s1, s2}, lib, &dem, nullptr, nullptr, cfg);
    CHECK(w.bestRsrp.geoRef().utmZone == 30);
    CHECK(w.bestRsrp.cols() >= 20 && w.bestRsrp.cols() <= 21);
    const LatLon north = utmToLatLon({site.easting, site.northing + 2000, site.zone, true});
    double wx, wy;
    w.bestRsrp.toNative(north, wx, wy);
    CHECK_NEAR(w.bestRsrp.sampleNearestNative(wx, wy), pix(0, 2000, r.bestRsrp), 1.0);

    writeLegendPng("test_rsrp.png", r.bestRsrp, rsrpLegend());
    std::ifstream png("test_rsrp.png", std::ios::binary);
    char sig[4] = {};
    png.read(sig, 4);
    CHECK(sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G');
}

static void testDrive() {
    // A square of 1 km: bottom and right at 50 km/h, left and top at 30 km/h; a road apart; a one-way short cut.
    RoadNetwork net;
    const auto road = [&](std::vector<int32_t> xy, double kmh, int oneWay = 0) {
        RoadNetwork::Road r;
        r.xy = std::move(xy);
        r.kmh = kmh;
        r.oneWay = oneWay;
        net.add(r);
    };
    road({0, 0, 5000, 0, 10000, 0}, 50);
    road({10000, 0, 10000, 10000}, 50);
    road({0, 0, 0, 10000}, 30);
    road({0, 10000, 10000, 10000}, 30);
    road({20000, 0, 21000, 0}, 50);
    Route r;
    std::string error;
    CHECK(net.route({{0, -20}, {1010, 1000}}, r, error));
    CHECK_NEAR(r.lengthM(), 2000, 1e-6);
    CHECK_NEAR(r.durationS(), 2000 * 3.6 / 50, 1e-6);
    CHECK_NEAR(r.at(36).x, 500, 1e-6);
    CHECK_NEAR(r.at(36).headingDeg, 90, 1e-6);
    CHECK_NEAR(r.at(108).y, 500, 1e-6);
    CHECK_NEAR(r.at(108).headingDeg, 0, 1e-6);
    CHECK_NEAR(r.at(1e6).y, 1000, 1e-6);
    CHECK(net.route({{200, 0}, {700, 0}}, r, error) && std::fabs(r.lengthM() - 500) < 1e-6);
    CHECK(net.route({{700, 0}, {200, 0}, {700, 0}}, r, error) && std::fabs(r.lengthM() - 1000) < 1e-6);
    CHECK(!net.route({{500, 500}, {0, 0}}, r, error) && error == "No road near this place");
    CHECK(!net.route({{100, 0}, {100, 0}}, r, error) && error == "Choose two different places");
    CHECK(!net.route({{2050, 0}, {0, 0}}, r, error));  // not linked to the rest
    road({0, 0, 10000, 10000}, 50, 1);                // the diagonal, one way
    CHECK(net.route({{0, 0}, {1000, 1000}}, r, error) && std::fabs(r.lengthM() - std::sqrt(2e6)) < 1e-6);
    CHECK(net.route({{1000, 1000}, {0, 0}}, r, error) && std::fabs(r.lengthM() - 2000) < 1e-6 && !r.againstOneWay);
    road({0, 0, 0, -5000}, 50, 1);                    // a one-way dead end: no legal way back
    CHECK(net.route({{0, -400}, {500, 0}}, r, error) && r.againstOneWay);

    // Two cells along a straight road: 0 falls, 1 rises, equal at 1000 m, 1 dB every 25 m of difference.
    RoadNetwork line;
    RoadNetwork::Road way;
    way.xy = {0, 0, 20000, 0};
    way.kmh = 36;  // 10 m/s
    line.add(way);
    CHECK(line.route({{0, 0}, {2000, 0}}, r, error));
    const auto rsrp = [](int cell, double x) { return -90 + (cell ? 1 : -1) * (x - 1000) / 50; };
    const auto best = [&](double x, double) {
        DriveLevels b;
        b.cell = x > 1000;
        b.rsrpDbm = rsrp(b.cell, x);
        b.dominanceDb = std::fabs(x - 1000) / 25;
        b.closeCells = b.dominanceDb <= 6 ? 2 : 1;
        return b;
    };
    const auto level = [&](int cell, double x, double, double& v) {
        v = rsrp(cell, x);
        return true;
    };
    DriveResult d = simulateDrive(r, best, level);
    CHECK(d.samples.size() == 201);
    CHECK(d.reselections.size() == 1 && d.reselections[0].from == 0 && d.reselections[0].to == 1);
    CHECK_NEAR(d.reselections[0].timeS, 111.2, 0.21);   // 4 dB better at 1100 m, then 1 s
    CHECK_NEAR(d.samples[105].rsrpDbm, -91, 1e-6);      // still on the first cell after the crossing
    CHECK(d.samples[105].cell == 0 && d.samples[112].cell == 1);
    CHECK_NEAR(d.goodShare, 1, 1e-9);
    CHECK(d.cells == 2 && d.noServiceShare == 0 && d.pollutionShare == 0 && d.overshootShare == 0);
    CHECK_NEAR(d.weakDominanceShare, 149.0 / 2010, 0.005);   // less than 3 dB between 925 and 1075 m
    {
        DriveSettings slow;
        slow.hysteresisDb = 2;
        slow.reselectionS = 5;
        const DriveResult e = simulateDrive(r, best, level, {}, slow);
        CHECK(e.reselections.size() == 1);
        CHECK_NEAR(e.reselections[0].timeS, 110.2, 0.21);
        // Criterion S: above -75 dBm only, near both ends (250 m from each).
        DriveSettings deaf;
        deaf.minRsrpDbm = -75;
        const DriveResult f = simulateDrive(r, best, level, {}, deaf);
        CHECK(f.samples[10].cell == 0 && f.samples[30].cell == -1 && f.samples[190].cell == 1 && f.reselections.empty());
        CHECK_NEAR(f.noServiceShare, 0.75, 0.01);
        deaf.minRsrpDbm = -91;   // the first cell is lost at 1050 m, before the other one is 4 dB better
        const DriveResult g = simulateDrive(r, best, level, {}, deaf);
        CHECK(g.reselections.size() == 1);
        CHECK_NEAR(g.reselections[0].timeS, 105, 0.21);
    }
    // A gap in the service: the phone camps again, this is not a reselection.
    d = simulateDrive(r, [&](double x, double y) { return x > 400 && x < 600 ? DriveLevels() : best(x, y); }, level);
    CHECK(d.reselections.size() == 1);
    CHECK_NEAR(d.noServiceShare, 0.1, 0.01);
    // A third cell, strong for less than a second, is ignored; for 2 s it is chosen, then left.
    const auto island = [&](double until) {
        return [&best, until](double x, double y) {
            DriveLevels b = best(x, y);
            if (x > 500 && x < until) { b.cell = 2; b.rsrpDbm = -60; b.closeCells = 4; }
            return b;
        };
    };
    const auto third = [&](int cell, double x, double y, double& v) { return cell != 2 && level(cell, x, y, v); };
    CHECK(simulateDrive(r, island(508), third).reselections.size() == 1);
    d = simulateDrive(r, island(520), third);
    CHECK(d.reselections.size() == 3 && d.samples[51].pollution);
    CHECK_NEAR(d.reselections[1].timeS, 52, 0.21);   // not received any more: at once
    // Overshooting: three sites nearer than the serving one. Two cells of one mast count once.
    std::vector<DriveCell> cells = {{0, 300, 0}, {2000, 0, 1}, {900, 0, 2}, {900, 0, 2}, {900, 10, 3}, {900, -10, 4}};
    d = simulateDrive(r, best, level, cells);
    CHECK(d.samples[90].overshoot && !d.samples[10].overshoot);
    CHECK_NEAR(d.samples[90].siteDistanceM, std::hypot(900.0, 300.0), 1e-6);
    cells.pop_back();
    CHECK(!simulateDrive(r, best, level, cells).samples[90].overshoot);
    // Tunnel: no figures, the cell is kept.
    for (RoutePoint& p : r.points) p.tunnel = true;
    d = simulateDrive(r, best, level);
    CHECK(d.samples[10].tunnel && d.reselections.empty() && !d.anyService && d.noServiceShare == 0);
}

static void testLos() {
    const auto flat = [](double, double, double& z) { z = 100; return true; };
    // A box of the given height (m) between two distances along the x axis.
    const auto box = [](LosPath& path, double x0, double x1, double y0, double y1, double top) {
        const Point3 v[8] = {{x0, y0, 100}, {x1, y0, 100}, {x1, y1, 100}, {x0, y1, 100},
                             {x0, y0, top}, {x1, y0, top}, {x1, y1, top}, {x0, y1, top}};
        const int f[10][3] = {{4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
        for (const auto& t : f) path.addTriangle(v[t[0]], v[t[1]], v[t[2]]);
    };
    const Point3 antenna{0, 0, 130}, place{1000, 0, 101.5};
    // Flat ground.
    LosPath open(antenna, place, 1800);
    open.addGround(flat);
    CHECK(open.result().state == LosState::Clear && open.result().fresnel > 0.6);
    // The line is 115.75 m high half way: 14 m less the Earth bulge (0.0147 m) and a Fresnel radius of 6.45 m.
    LosPath low(antenna, place, 1800);
    low.addGround(flat);
    box(low, 490, 510, -10, 10, 109);
    CHECK(low.result().state == LosState::Clear);
    LosPath close(antenna, place, 1800);
    close.addGround(flat);
    box(close, 490, 510, -10, 10, 114);
    LosResult r = close.result();
    CHECK(r.state == LosState::Partial && r.building);
    CHECK_NEAR(r.distanceM, 510, 1e-6);
    CHECK_NEAR(r.overM, 114 - (130 - 28.5 * 0.51) + 510.0 * 490.0 / (2 * 6371000.0 * 4 / 3), 1e-6);
    CHECK_NEAR(r.fresnel, -r.overM / std::sqrt(299.792458 / 1800 * 510 * 490 / 1000), 1e-6);
    // Taller: cut. A low frequency needs more room than a high one.
    LosPath tall(antenna, place, 1800);
    tall.addGround(flat);
    box(tall, 490, 510, -10, 10, 120);
    r = tall.result();
    CHECK(r.state == LosState::Blocked && r.building && r.overM > 4 && r.overM < 5);
    for (const double f : {800.0, 3500.0}) {
        LosPath p(antenna, place, f);
        box(p, 490, 510, -10, 10, 112);
        CHECK((p.result().state == LosState::Partial) == (f < 1000));
    }
    // Beside the line, behind the place, or under the mast: no effect.
    LosPath beside(antenna, place, 1800);
    box(beside, 490, 510, 5, 25, 150);
    box(beside, 1005, 1030, -10, 10, 150);
    box(beside, -10, 10, -10, 10, 150);
    CHECK(beside.result().state == LosState::Clear && !beside.result().found);
    // A hill.
    LosPath hill(antenna, place, 1800);
    hill.addGround([](double x, double, double& z) { z = 100 + 40 * std::exp(-std::pow((x - 300) / 60, 2)); return true; });
    r = hill.result();
    CHECK(r.state == LosState::Blocked && !r.building);
    CHECK_NEAR(r.distanceM, 302, 6);
    // Same place seen from the other side of a diagonal line, and a place under the mast.
    LosPath diagonal({700, 700, 130}, {0, 0, 101.5}, 1800);
    box(diagonal, 340, 360, 340, 360, 140);
    CHECK(diagonal.result().state == LosState::Blocked);
    LosPath under(antenna, {0.2, 0, 101.5}, 1800);
    under.addGround(flat);
    box(under, -5, 5, -5, 5, 150);
    CHECK(under.result().state == LosState::Clear);
}

int main() {
    testUtm();
    testPropagation();
    testAntenna();
    testRasterIo();
    testCoverage();
    testDrive();
    testLos();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
