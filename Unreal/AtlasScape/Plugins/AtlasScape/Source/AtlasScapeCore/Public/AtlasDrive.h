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
	int32 Cell = INDEX_NONE;   // none = no service
	float RsrpDbm = 0.f, SinrDb = 0.f;
	bool bTunnel = false;      // no prediction there
};

struct FAtlasDriveHandover
{
	double TimeS = 0;
	int32 From = INDEX_NONE, To = INDEX_NONE;
	bool bPingPong = false;
};

struct FAtlasDriveResult
{
	TArray<FAtlasDriveSample> Samples;
	TArray<FAtlasDriveHandover> Handovers;
	int32 PingPongs = 0, Cells = 0;
	float MeanRsrpDbm = 0.f, MinRsrpDbm = 0.f, MeanSinrDb = 0.f, GoodShare = 0.f, NoServiceShare = 0.f;
	bool bAnyService = false;
};

struct FAtlasDriveLevels
{
	int32 Cell = INDEX_NONE;
	float RsrpDbm = 0.f, SinrDb = 0.f;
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
	// Best: best cell at a place. Level: RSRP of one given cell there, false if it is not received.
	FAtlasDriveResult Simulate(TFunctionRef<FAtlasDriveLevels(const FVector2D&)> Best, TFunctionRef<bool(int32, const FVector2D&, float&)> Level) const;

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
