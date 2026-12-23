// AtlasScape - an important building (ministry, mosque, hospital...) or infrastructure (pier, plant, tower...),
// drawn and selectable on its own (from landmarks.json of the tile pack).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AtlasLandmark.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
struct FAtlasMeshData;

USTRUCT(BlueprintType)
struct ATLASSCAPERUNTIME_API FAtlasLandmarkInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Id;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Name;    // full name (French / Arabic)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Label;   // short, Latin script
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Category;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Kind;    // building / infrastructure
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Subtype;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Class;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float HeightM = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") bool bHeightKnown = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float BaseAltitudeM = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") double LocalEastM = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") double LocalNorthM = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString File;
};

UCLASS(NotPlaceable)
class ATLASSCAPERUNTIME_API AAtlasLandmark : public AActor
{
	GENERATED_BODY()

public:
	AAtlasLandmark();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FAtlasLandmarkInfo Info;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FLinearColor Color = FLinearColor::White;

	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetSelected(bool bSelected);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetLandmarkVisible(bool bVisible);
	UFUNCTION(BlueprintPure, Category = "AtlasScape") FVector GetTopCenter() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool IsLandmarkVisible() const { return bShown; }

	void SetMesh(const FAtlasMeshData& Data, UMaterialInterface* Material, bool bCollision);
	void ApplyColor();

private:
	UPROPERTY(VisibleAnywhere, Category = "AtlasScape") TObjectPtr<UProceduralMeshComponent> Mesh;
	bool bShown = true, bSelected = false;
};
