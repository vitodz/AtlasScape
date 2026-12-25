// AtlasScape - the buildings of one tile: one mesh for speed, but each building can be found,
// highlighted and inspected (index read from buildings/<tile>.json).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AtlasBuildingTile.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
struct FAtlasMeshData;

USTRUCT(BlueprintType)
struct ATLASSCAPERUNTIME_API FAtlasBuildingInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Id;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Class;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Source;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float HeightM = 0.f;
	// False when the height is the default value (no height or floor count in the data).
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") bool bHeightKnown = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") int32 Levels = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float BaseAltitudeM = 0.f;
	// Centre of the footprint, local metres (east, north) from the pack origin.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") double LocalEastM = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") double LocalNorthM = 0.0;
	UPROPERTY() int32 FirstTriangle = 0;
	UPROPERTY() int32 NumTriangles = 0;
	UPROPERTY() FBox Bounds = FBox(ForceInit);   // world space
};

UCLASS(NotPlaceable)
class ATLASSCAPERUNTIME_API AAtlasBuildingTile : public AActor
{
	GENERATED_BODY()

public:
	AAtlasBuildingTile();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString TileName;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") int32 BuildingCount = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FLinearColor HighlightColor = FLinearColor(1.f, 0.36f, 0.05f);

	// Building at a hit on this tile (FaceIndex from a complex trace, may be -1). INDEX_NONE if none.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") int32 FindBuildingAt(const FVector& WorldHit, int32 FaceIndex) const;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") int32 FindBuildingById(const FString& Id) const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool GetBuilding(int32 Index, FAtlasBuildingInfo& Out) const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") FVector GetBuildingTopCenter(int32 Index) const;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void Highlight(int32 Index);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ClearHighlight();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetTileVisible(bool bVisible);

	// Editor: type an Id (from the HUD or the JSON), then press "Select Building".
	UPROPERTY(EditAnywhere, Category = "AtlasScape|Editor") FString BuildingIdToSelect;
	UPROPERTY(VisibleAnywhere, Category = "AtlasScape|Editor") FAtlasBuildingInfo SelectedBuilding;
	UFUNCTION(CallInEditor, Category = "AtlasScape|Editor") void SelectBuilding();

	void SetMesh(const FAtlasMeshData& Data, UMaterialInterface* Material, const FLinearColor& Color, bool bCollision);
	// Parses buildings/<tile>.json (fields + rows).
	void SetIndex(const FString& Json);
	// Gives the triangles of the tile (world space) if its box touches this one.
	void ForTrianglesIn(const FBox& World, TFunctionRef<void(const FVector&, const FVector&, const FVector&)> Use) const;

private:
	UPROPERTY(VisibleAnywhere, Category = "AtlasScape") TObjectPtr<UProceduralMeshComponent> Mesh;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> HighlightMesh;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> BaseMaterial;
	TArray<FAtlasBuildingInfo> Buildings;
	TArray<FVector> Positions;   // actor space, kept to rebuild highlights and bounds
	TArray<int32> Indices;
	TArray<FVector> Normals;
	FBox LocalBounds = FBox(ForceInit);
	void ComputeBounds();
};
