// AtlasScape - the radio engine for the 3D application: loads the inputs of a tile pack once,
// then computes the coverage again when antennas are turned or tilted.
// Not a UObject: made to be used from a background thread, one call at a time.
#pragma once

#include "CoreMinimal.h"

struct FAtlasRadioAntenna
{
	FString Sector;
	double AzimuthDeg = 0, MechTiltDeg = 0, ElecTiltDeg = 0;
};

// Propagation model that the user can choose.
struct FAtlasRadioModel
{
	FString Id, Label, Note;
};

struct FAtlasRadioResult
{
	FString Error;                         // empty = OK
	double MinE = 0, MaxN = 0, ResM = 0;   // UTM metres, outer corner
	int32 Cols = 0, Rows = 0;              // row 0 = north
	TArray<float> Rsrp, Sinr;              // NoData where there is no service
	TArray<float> Handover;                // dB between the best cell and the next one, 99 = no other cell
	TArray<float> Overlap;                 // cells within 6 dB of the best one, best included (6 = 6 or more)
	TArray<int32> Server;                  // index in Sectors, -1 = none
	TArray<FString> Sectors;
	double Seconds = 0;
	static constexpr float NoData = -999.f;
};

class ATLASSCAPECORE_API FAtlasRadioSession
{
public:
	FAtlasRadioSession();
	~FAtlasRadioSession();
	// Options: names of the command line (dem, clutter, clutter-table, sites, antennas, res, radius...). Paths are absolute.
	bool Open(const TMap<FString, FString>& Options, FString& OutError);
	// Level of one sector at a UTM position, with the antennas of the last calculation. Not while Compute runs.
	bool SectorRsrp(const FString& Sector, double Easting, double Northing, float& OutDbm);
	// Model: a name of Models(); the terrain is not read again, so changing it is quick. Empty = no change.
	FAtlasRadioResult Compute(const TArray<FAtlasRadioAntenna>& Antennas, const FString& Model = FString());
	// Models to propose. The one of the options comes first.
	static TArray<FAtlasRadioModel> Models(const TMap<FString, FString>& Options);

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
