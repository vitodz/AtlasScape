// AtlasScape - line of sight (Core/los.h) with Unreal types. Positions: metres east, north and altitude of the map.
#pragma once

#include "CoreMinimal.h"

enum class EAtlasLos : uint8
{
	None,      // not calculated
	Clear,     // at least 60 % of the first Fresnel zone is free
	Partial,   // the line passes, but something is inside that zone
	Blocked,   // the terrain or a building cuts the line
};

struct FAtlasLosResult
{
	EAtlasLos State = EAtlasLos::None;
	bool bBuilding = false;     // obstacle: a building, else the terrain
	double DistanceM = 0;       // of the obstacle, from the antenna
	double OverM = 0;           // height of the obstacle above the line
	double Fresnel = 0;         // free height in radii of the first Fresnel zone
	double LengthM = 0;
};

class ATLASSCAPECORE_API FAtlasLosPath
{
public:
	FAtlasLosPath(const FVector& Antenna, const FVector& Place, double FreqMHz);
	~FAtlasLosPath();
	void AddGround(TFunctionRef<bool(double East, double North, double& AltitudeM)> Ground);
	void AddTriangle(const FVector& A, const FVector& B, const FVector& C);
	FAtlasLosResult Result() const;

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
