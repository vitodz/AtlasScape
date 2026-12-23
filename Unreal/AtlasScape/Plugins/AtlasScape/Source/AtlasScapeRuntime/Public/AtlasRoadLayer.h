// AtlasScape - one layer of roads or railways (motorways, main roads, streets, paths, rail), as its own actor.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AtlasRoadLayer.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
struct FAtlasMeshData;

UCLASS(NotPlaceable)
class ATLASSCAPERUNTIME_API AAtlasRoadLayer : public AActor
{
	GENERATED_BODY()

public:
	AAtlasRoadLayer();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString LayerName;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float WidthM = 0.f;
	// Change it, then press "Apply Color".
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FLinearColor Color = FLinearColor::White;

	UFUNCTION(CallInEditor, BlueprintCallable, Category = "AtlasScape") void ApplyColor();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetLayerVisible(bool bVisible);
	UFUNCTION(BlueprintPure, Category = "AtlasScape") int32 GetTileCount() const { return Meshes.Num(); }

	// Adds the ribbons of one tile (positions relative to this actor).
	void AddTileMesh(const FAtlasMeshData& Data, UMaterialInterface* BaseMaterial);

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;
};
