// AtlasScape - radio engine for the 3D application
#include "AtlasRadioSession.h"

#include "HAL/PlatformTime.h"
#include "Modules/ModuleManager.h"

#include <exception>
#include <map>
#include <memory>
#include <string>

#include "atlasscape/coverage.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, AtlasScapeCore)

struct FAtlasRadioSession::FImpl
{
	std::unique_ptr<atlasscape::CoverageSession> Session;
};

FAtlasRadioSession::FAtlasRadioSession() : Impl(MakeUnique<FImpl>()) {}
FAtlasRadioSession::~FAtlasRadioSession() = default;

bool FAtlasRadioSession::Open(const TMap<FString, FString>& Options, FString& OutError)
{
	using namespace atlasscape;
	try
	{
		std::map<std::string, std::string> O;
		for (const TPair<FString, FString>& P : Options) { O[TCHAR_TO_ANSI(*P.Key)] = TCHAR_TO_ANSI(*P.Value); }
		const int Zone = O.count("dem-utm-zone") ? std::stoi(O["dem-utm-zone"]) : 31;   // same default as the command line
		std::unique_ptr<Raster> Dem;
		if (O.count("dem")) { Dem = std::make_unique<Raster>(Raster::loadBil(O["dem"], Zone)); }
		Raster Clutter;
		std::map<int, ClutterClass> Table;
		const bool bClutter = O.count("clutter") > 0;
		if (bClutter)
		{
			Clutter = Raster::loadBil(O["clutter"], Zone);
			Table = loadClutterTable(O["clutter-table"]);
		}
		// The clutter raster is only needed here: the session keeps its losses per pixel.
		Impl->Session = std::make_unique<CoverageSession>(loadSectorsCsv(O["sites"]), O["antennas"], std::move(Dem),
			bClutter ? &Clutter : nullptr, bClutter ? &Table : nullptr, settingsFromOptions(O));
		return true;
	}
	catch (const std::exception& E)
	{
		OutError = ANSI_TO_TCHAR(E.what());
		return false;
	}
}

bool FAtlasRadioSession::SectorRsrp(const FString& Sector, double Easting, double Northing, float& OutDbm)
{
	if (!Impl->Session) { return false; }
	try
	{
		const std::string Name = TCHAR_TO_UTF8(*Sector);
		const auto& All = Impl->Session->sectors();
		for (size_t i = 0; i < All.size(); ++i)
		{
			double Dbm = 0;
			if (All[i].name != Name) { continue; }
			if (!Impl->Session->sectorRsrp(i, Easting, Northing, Dbm)) { return false; }
			OutDbm = static_cast<float>(Dbm);
			return true;
		}
	}
	catch (const std::exception&) {}
	return false;
}

TArray<FAtlasRadioModel> FAtlasRadioSession::Models(const TMap<FString, FString>& Options)
{
	using namespace atlasscape;
	TArray<FAtlasRadioModel> Out;
	try
	{
		std::map<std::string, std::string> O;
		for (const TCHAR* Key : {TEXT("model"), TEXT("hata-env")})
		{
			if (const FString* V = Options.Find(Key)) { O[TCHAR_TO_ANSI(Key)] = TCHAR_TO_ANSI(*(*V)); }
		}
		const CoverageSettings Cfg = settingsFromOptions(O);
		const ModelChoice& First = findModel(Cfg.model, Cfg.hataEnv);
		auto Add = [&Out](const ModelChoice& M) { Out.Add({ANSI_TO_TCHAR(M.id), ANSI_TO_TCHAR(M.label), ANSI_TO_TCHAR(M.note)}); };
		Add(First);
		for (const ModelChoice& M : modelChoices()) { if (M.listed && &M != &First) { Add(M); } }
	}
	catch (const std::exception&) {}
	return Out;
}

FAtlasRadioResult FAtlasRadioSession::Compute(const TArray<FAtlasRadioAntenna>& Antennas, const FString& Model)
{
	using namespace atlasscape;
	FAtlasRadioResult Out;
	if (!Impl->Session) { Out.Error = TEXT("no data"); return Out; }
	try
	{
		const double Start = FPlatformTime::Seconds();
		CoverageSession& S = *Impl->Session;
		if (!Model.IsEmpty()) { S.setModel(TCHAR_TO_ANSI(*Model)); }
		for (const FAtlasRadioAntenna& A : Antennas)
		{
			const std::string Name = TCHAR_TO_UTF8(*A.Sector);
			for (size_t i = 0; i < S.sectors().size(); ++i)
			{
				if (S.sectors()[i].name != Name) { continue; }
				Sector New = S.sectors()[i];
				New.azimuthDeg = A.AzimuthDeg;
				New.mechTiltDeg = A.MechTiltDeg;
				New.elecTiltDeg = A.ElecTiltDeg;
				S.update(i, New);
			}
		}
		const CoverageResult R = S.result();
		const GeoRef& G = R.bestRsrp.geoRef();
		Out.ResM = G.xdim;
		Out.MinE = G.ulx - G.xdim / 2;
		Out.MaxN = G.uly + G.ydim / 2;
		Out.Cols = R.bestRsrp.cols();
		Out.Rows = R.bestRsrp.rows();
		const int32 Num = Out.Cols * Out.Rows;
		Out.Rsrp.Append(R.bestRsrp.data().data(), Num);
		Out.Sinr.Append(R.sinr.data().data(), Num);
		Out.Handover.Append(R.handoverMargin.data().data(), Num);
		Out.Overlap.SetNumUninitialized(Num);
		for (int32 i = 0; i < Num; ++i) { Out.Overlap[i] = R.overlap.data()[i] > 0 ? R.overlap.data()[i] : FAtlasRadioResult::NoData; }
		Out.Server.SetNumUninitialized(Num);
		for (int32 i = 0; i < Num; ++i) { Out.Server[i] = static_cast<int32>(R.bestServer.data()[i]); }
		for (const Sector& X : R.sectors) { Out.Sectors.Add(UTF8_TO_TCHAR(X.name.c_str())); }
		Out.Seconds = FPlatformTime::Seconds() - Start;
	}
	catch (const std::exception& E)
	{
		Out.Error = ANSI_TO_TCHAR(E.what());
	}
	return Out;
}
