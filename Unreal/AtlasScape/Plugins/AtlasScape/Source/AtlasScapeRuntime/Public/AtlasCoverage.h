// AtlasScape - radio coverage layers of a tile pack (coverage/coverage.json, written by
// scripts/build_coverage_layers.py). One 8-bit image per layer; code 0 = no service.
#pragma once

#include "CoreMinimal.h"

struct FAtlasCoverageEntry
{
	double Min = 0;          // lowest value of the class (value layers)
	FColor Color = FColor::White;
	FString Label;           // class label, or sector name
};

struct FAtlasCoverageLayer
{
	FString Id, Label, Unit, File;
	double Offset = 0, Scale = 1;            // value = Offset + code * Scale
	bool bSectors = false;                   // code - 1 = index in Entries (best server)
	TArray<FAtlasCoverageEntry> Entries;     // legend, highest class first, or sectors
	TArray<uint8> Codes;                     // Cols x Rows, row 0 = north

	// Legend entry of a code, or nullptr (no service).
	const FAtlasCoverageEntry* EntryFor(uint8 Code) const;
	FString Describe(uint8 Code) const;
	// Entries to list in a legend: every class, or only the sectors present on the map.
	TArray<const FAtlasCoverageEntry*> LegendEntries() const;
};

struct FAtlasCoverage
{
	// Grid in metres relative to the pack origin.
	double MinE = 0, MinN = 0, ResM = 25;
	int32 Cols = 0, Rows = 0;
	TArray<FAtlasCoverageLayer> Layers;

	bool ParseIndex(const FString& Json);
	bool SetCodes(int32 LayerIndex, const TArray<uint8>& Png);
	// Replaces the values of the layers (rsrp, sinr, best_server, handover) with a new calculation on the same grid.
	// OriginE / OriginN: UTM position of the pack origin. False if the grids do not match.
	bool SetResult(const struct FAtlasRadioResult& Result, double OriginE, double OriginN);
	// Change of a value layer between two calculations, as a layer (0 = less than 1 dB).
	static FAtlasCoverageLayer Difference(const FAtlasCoverageLayer& Before, const FAtlasCoverageLayer& After);
	// Area (km2) where the layer is at least Value.
	double AreaAbove(const FAtlasCoverageLayer& Layer, double Value) const;
	const FAtlasCoverageLayer* Find(const FString& Id) const;
	// Area served by some cells (best server): 0..255 on the grid, softened over 5 cells; empty if they serve nothing.
	TArray<uint8> Footprint(const TArray<FString>& Cells) const;
	// False outside the grid.
	bool CodeAt(const FAtlasCoverageLayer& Layer, double E, double N, uint8& OutCode) const;
	// Blends a layer over a north-up square image of the ground (BGRA).
	void Blend(const FAtlasCoverageLayer& Layer, TArray<FColor>& Pixels, int32 Width, int32 Height,
		double ImageMinE, double ImageMinN, double SizeM, float Opacity) const;
};
