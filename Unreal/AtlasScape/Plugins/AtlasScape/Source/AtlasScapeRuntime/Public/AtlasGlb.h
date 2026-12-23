// AtlasScape - minimal reader for the .glb files written by build_tile_pack.py
#pragma once

#include "CoreMinimal.h"

struct ATLASSCAPERUNTIME_API FAtlasMeshData
{
	// Unreal space, centimetres: X = East, Y = South, Z = Up (absolute altitude).
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Indices;
	// Raw glTF heights (metres), in file order: the terrain grid for ground lookups.
	TArray<float> HeightsM;
	TArray<uint8> ImagePng;   // embedded base-colour texture, if any
	FLinearColor BaseColor = FLinearColor::White;
};

// Parses one glTF 2.0 binary with a single mesh primitive (POSITION, NORMAL,
// optional TEXCOORD_0, uint16/uint32 indices, optional embedded PNG).
ATLASSCAPERUNTIME_API bool AtlasLoadGlb(const TArray<uint8>& Bytes, FAtlasMeshData& Out, FString& OutError);
