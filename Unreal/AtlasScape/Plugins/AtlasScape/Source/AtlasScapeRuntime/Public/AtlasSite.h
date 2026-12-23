// AtlasScape - a radio site: mast + one antenna panel per sector.
// Make a Blueprint child of this class to give sites your own meshes.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AtlasSite.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

USTRUCT(BlueprintType)
struct ATLASSCAPERUNTIME_API FAtlasSector
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float AzimuthDeg = 0.f;    // clockwise from north
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float MechTiltDeg = 0.f;   // downtilt
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float ElecTiltDeg = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float FreqMHz = 1800.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float PilotPowerDbm = 15.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString Antenna = TEXT("default");
};

UCLASS(Blueprintable)
class ATLASSCAPERUNTIME_API AAtlasSite : public AActor
{
	GENERATED_BODY()

public:
	AAtlasSite();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString SiteId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") double Latitude = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") double Longitude = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float MastHeightM = 30.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float GroundAltitudeM = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") TArray<FAtlasSector> Sectors;

	// Visual exaggeration: real masts are invisible from a few km away.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") float VisualScale = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") TObjectPtr<UStaticMesh> MastMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") TObjectPtr<UStaticMesh> PanelMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") TObjectPtr<UMaterialInterface> ShapeMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") FLinearColor MastColor = FLinearColor(0.02f, 0.05f, 0.12f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") FLinearColor PanelColor = FLinearColor(1.f, 0.25f, 0.02f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") FLinearColor SelectedColor = FLinearColor(0.1f, 0.6f, 1.f);

	// Rebuilds the mast and panels from the current data (called automatically).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void RebuildVisual();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetSelected(bool bSelected);

	// Hook for Blueprint children (e.g. to add labels or custom meshes).
	UFUNCTION(BlueprintImplementableEvent, Category = "AtlasScape") void OnSiteDataChanged();

	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	bool bIsSelected = false;
	UStaticMeshComponent* AddPart(UStaticMesh* Mesh, const FTransform& Relative, const FLinearColor& Color);
};
