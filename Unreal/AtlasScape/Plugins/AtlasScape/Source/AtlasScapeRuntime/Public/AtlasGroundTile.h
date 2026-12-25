// AtlasScape - one ground tile of the tile pack, as its own actor (select, hide, inspect).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AtlasGroundTile.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
class UTexture2D;
struct FAtlasCoverage;
struct FAtlasCoverageLayer;

UCLASS(NotPlaceable)
class ATLASSCAPERUNTIME_API AAtlasGroundTile : public AActor
{
	GENERATED_BODY()

public:
	AAtlasGroundTile();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString TileName;
	// Tile extent, in metres relative to the pack origin (UTM east / north).
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") double MinEastingM = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") double MinNorthingM = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") double SizeM = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float MinAltitudeM = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float MaxAltitudeM = 0.f;

	UFUNCTION(BlueprintPure, Category = "AtlasScape") UProceduralMeshComponent* GetMesh() const { return Mesh; }

	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetTileVisible(bool bVisible);

	// Clutter class of each mesh section (one section per class present in the tile).
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") TArray<int32> SectionClasses;
	// Shows / hides the part of the tile of one clutter class; Override = flat colour material (null: map texture).
	void ApplyClutterLayer(int32 Code, bool bVisible, UMaterialInterface* Override);
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> MapMaterial;

	// Map texture as loaded, and its PNG (kept to paint the coverage over it).
	UPROPERTY(Transient) TObjectPtr<UTexture2D> MapTexture;
	TArray<uint8> MapPng;
	// Paints a coverage layer over the map texture; Layer = nullptr: plain map.
	void ShowCoverage(const FAtlasCoverage& Coverage, const FAtlasCoverageLayer* Layer, float Opacity);
	// Area that shines (parameters of the ground material). Map = nullptr: only the light and the wave change.
	void SetShine(UTexture2D* Map, const FAtlasCoverage& Coverage, const FVector2D& From, float RadiusM, float Light);

private:
	UPROPERTY(VisibleAnywhere, Category = "AtlasScape") TObjectPtr<UProceduralMeshComponent> Mesh;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> CoverageTexture;
};
