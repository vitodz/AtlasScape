// AtlasScape - simulated drive test: conversions between the engine and Unreal
#include "AtlasDrive.h"

#include "atlasscape/drive.h"

struct FAtlasRoute::FImpl { atlasscape::Route Route; };
struct FAtlasRoadNetwork::FImpl { atlasscape::RoadNetwork Net; };

FAtlasRoute::FAtlasRoute() : Impl(MakeUnique<FImpl>()) {}
FAtlasRoute::~FAtlasRoute() = default;
double FAtlasRoute::DurationS() const { return Impl->Route.durationS(); }
double FAtlasRoute::LengthM() const { return Impl->Route.lengthM(); }
bool FAtlasRoute::IsAgainstOneWay() const { return Impl->Route.againstOneWay; }

FAtlasDrivePlace FAtlasRoute::At(double TimeS) const
{
	const atlasscape::RoutePlace P = Impl->Route.at(TimeS);
	FAtlasDrivePlace Out;
	Out.At = FVector2D(P.x, P.y);
	Out.DistanceM = P.distanceM;
	Out.Kmh = P.kmh;
	Out.HeadingDeg = P.headingDeg;
	Out.DeckM = P.z;
	Out.bTunnel = P.tunnel;
	Out.bBridge = P.bridge;
	return Out;
}

FAtlasDriveResult FAtlasRoute::Simulate(TFunctionRef<FAtlasDriveLevels(const FVector2D&)> Best, TFunctionRef<bool(int32, const FVector2D&, float&)> Level,
	const TArray<FAtlasDriveCell>& Cells, const FAtlasIdleSettings& Settings) const
{
	std::vector<atlasscape::DriveCell> Places;
	for (const FAtlasDriveCell& C : Cells) { Places.push_back({C.At.X, C.At.Y, C.Site}); }
	atlasscape::DriveSettings Cfg;
	Cfg.minRsrpDbm = Settings.MinRsrpDbm;
	Cfg.hysteresisDb = Settings.HysteresisDb;
	Cfg.reselectionS = Settings.ReselectionS;
	const atlasscape::DriveResult R = atlasscape::simulateDrive(Impl->Route,
		[&Best](double X, double Y)
		{
			const FAtlasDriveLevels L = Best(FVector2D(X, Y));
			atlasscape::DriveLevels Out;
			Out.cell = L.Cell;
			Out.rsrpDbm = L.RsrpDbm;
			Out.dominanceDb = L.DominanceDb;
			Out.closeCells = L.CloseCells;
			return Out;
		},
		[&Level](int Cell, double X, double Y, double& Dbm)
		{
			float V = 0.f;
			if (!Level(Cell, FVector2D(X, Y), V)) { return false; }
			Dbm = V;
			return true;
		}, Places, Cfg);
	FAtlasDriveResult Out;
	Out.Samples.Reserve(static_cast<int32>(R.samples.size()));
	for (const atlasscape::DriveSample& S : R.samples)
	{
		FAtlasDriveSample& To = Out.Samples.AddDefaulted_GetRef();
		To.TimeS = S.timeS;
		To.Cell = S.cell;
		To.RsrpDbm = static_cast<float>(S.rsrpDbm);
		To.DominanceDb = static_cast<float>(S.dominanceDb);
		To.CloseCells = S.closeCells;
		To.SiteDistanceM = S.siteDistanceM;
		To.bTunnel = S.tunnel;
		To.bWeakDominance = S.weakDominance;
		To.bPollution = S.pollution;
		To.bOvershoot = S.overshoot;
	}
	for (const atlasscape::DriveReselection& X : R.reselections) { Out.Reselections.Add({X.timeS, X.from, X.to}); }
	Out.Cells = R.cells;
	Out.MeanRsrpDbm = static_cast<float>(R.meanRsrpDbm);
	Out.MinRsrpDbm = static_cast<float>(R.minRsrpDbm);
	Out.GoodShare = static_cast<float>(R.goodShare);
	Out.NoServiceShare = static_cast<float>(R.noServiceShare);
	Out.WeakDominanceShare = static_cast<float>(R.weakDominanceShare);
	Out.PollutionShare = static_cast<float>(R.pollutionShare);
	Out.OvershootShare = static_cast<float>(R.overshootShare);
	Out.bAnyService = R.anyService;
	return Out;
}

FAtlasRoadNetwork::FAtlasRoadNetwork() : Impl(MakeUnique<FImpl>()) {}
FAtlasRoadNetwork::~FAtlasRoadNetwork() = default;
bool FAtlasRoadNetwork::IsEmpty() const { return Impl->Net.edgeCount() == 0; }

void FAtlasRoadNetwork::Add(const TArray<int32>& Points, double Kmh, int32 OneWay, bool bTunnel, bool bBridge, double Z0, double Z1)
{
	atlasscape::RoadNetwork::Road R;
	R.xy.assign(Points.GetData(), Points.GetData() + Points.Num());
	R.kmh = Kmh;
	R.oneWay = OneWay;
	R.tunnel = bTunnel;
	R.bridge = bBridge;
	R.z0 = Z0;
	R.z1 = Z1;
	Impl->Net.add(R);
}

bool FAtlasRoadNetwork::FindRoute(const TArray<FVector2D>& Stops, FAtlasRoute& Out, FString& OutError)
{
	std::vector<atlasscape::RouteStop> S;
	for (const FVector2D& P : Stops) { S.push_back({P.X, P.Y}); }
	std::string Error;
	const bool bOk = Impl->Net.route(S, Out.Impl->Route, Error);
	OutError = UTF8_TO_TCHAR(Error.c_str());
	return bOk;
}
