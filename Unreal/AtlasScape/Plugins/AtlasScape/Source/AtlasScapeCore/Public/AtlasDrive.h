// AtlasScape - simulated drive test (Core/drive.h) with Unreal types. Positions: metres east and north of the map origin.
#pragma once

#include "CoreMinimal.h"

struct FAtlasDrivePlace
{
	FVector2D At = FVector2D::ZeroVector;
	double DistanceM = 0, Kmh = 0, HeadingDeg = 0, DeckM = 0;
	bool bTunnel = false, bBridge = false;   // DeckM: altitude of the road on a bridge
};

struct FAtlasDriveSample
{
	double TimeS = 0;
	int32 Cell = INDEX_NONE;   // cell the phone camps on, none = no service
	float RsrpDbm = 0.f;
	float DominanceDb = 99.f;  // best cell above the next one, 99 = no other cell
	int32 CloseCells = 0;      // cells within 6 dB of the best one, best included
	double SiteDistanceM = 0;
	bool bTunnel = false;      // no prediction there
	bool bWeakDominance = false, bPollution = false, bOvershoot = false;
};

struct FAtlasDriveReselection
{
	double TimeS = 0;
	int32 From = INDEX_NONE, To = INDEX_NONE;
};

struct FAtlasDriveResult
{
	TArray<FAtlasDriveSample> Samples;
	TArray<FAtlasDriveReselection> Reselections;
	int32 Cells = 0;
	float MeanRsrpDbm = 0.f, MinRsrpDbm = 0.f;
	float GoodShare = 0.f, NoServiceShare = 0.f, WeakDominanceShare = 0.f, PollutionShare = 0.f, OvershootShare = 0.f;
	bool bAnyService = false;
};

struct FAtlasDriveLevels
{
	int32 Cell = INDEX_NONE;
	float RsrpDbm = 0.f, DominanceDb = 99.f;
	int32 CloseCells = 0;
};

// Place of the antenna of a cell on the map. Cells of one mast share the site number.
struct FAtlasDriveCell
{
	FVector2D At = FVector2D::ZeroVector;
	int32 Site = INDEX_NONE;
};

// Idle mode of LTE: Qrxlevmin, Qhyst and Treselection.
struct FAtlasIdleSettings
{
	float MinRsrpDbm = -120.f, HysteresisDb = 4.f, ReselectionS = 1.f;
};

class ATLASSCAPECORE_API FAtlasRoute
{
public:
	FAtlasRoute();
	~FAtlasRoute();
	FAtlasDrivePlace At(double TimeS) const;
	double DurationS() const;
	double LengthM() const;
	bool IsAgainstOneWay() const;
	// Best: best cell at a place. Level: RSRP of one given cell there, false if it is not received. Cells: place of every cell, by number.
	FAtlasDriveResult Simulate(TFunctionRef<FAtlasDriveLevels(const FVector2D&)> Best, TFunctionRef<bool(int32, const FVector2D&, float&)> Level,
		const TArray<FAtlasDriveCell>& Cells, const FAtlasIdleSettings& Settings) const;

private:
	friend class FAtlasRoadNetwork;
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};

class ATLASSCAPECORE_API FAtlasRoadNetwork
{
public:
	FAtlasRoadNetwork();
	~FAtlasRoadNetwork();
	// Points in decimetres: x0, y0, x1, y1... OneWay: 1 along the line, -1 against it. Z0, Z1: deck of a bridge.
	void Add(const TArray<int32>& Points, double Kmh, int32 OneWay, bool bTunnel, bool bBridge, double Z0, double Z1);
	bool FindRoute(const TArray<FVector2D>& Stops, FAtlasRoute& Out, FString& OutError);
	bool IsEmpty() const;

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
