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
	// Details from cells.json. Other bands (bSharedPanel) use the panel drawn for the same azimuth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString Band;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") int32 Pci = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") int32 SectorNumber = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bSharedPanel = false;

	// Values of the files, to compare with and to go back to.
	float BaseAzimuthDeg = 0.f, BaseMechTiltDeg = 0.f, BaseElecTiltDeg = 0.f;
	void KeepAsBase() { BaseAzimuthDeg = AzimuthDeg; BaseMechTiltDeg = MechTiltDeg; BaseElecTiltDeg = ElecTiltDeg; }
	bool IsChanged() const { return AzimuthDeg != BaseAzimuthDeg || MechTiltDeg != BaseMechTiltDeg || ElecTiltDeg != BaseElecTiltDeg; }

	float TotalTiltDeg() const { return MechTiltDeg + ElecTiltDeg; }
	FString BandLabel() const { return Band.IsEmpty() ? FString::Printf(TEXT("%.0f MHz"), FreqMHz) : Band; }
};

UCLASS(Blueprintable)
class ATLASSCAPERUNTIME_API AAtlasSite : public AActor
{
	GENERATED_BODY()

public:
	AAtlasSite();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString SiteId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString DisplayName;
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
	// Colours only the panel of this sector (index in Sectors); INDEX_NONE = the whole site.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetSelectedSector(int32 Index);
	// Sector drawn by a component of this actor (INDEX_NONE for the mast).
	int32 SectorOfComponent(const UActorComponent* Component) const;
	// Real antenna position (true mast height, whatever the visual scale).
	UFUNCTION(BlueprintPure, Category = "AtlasScape") FVector GetAntennaWorld() const { return GetActorLocation() + FVector(0, 0, MastHeightM * 100.0); }

	// Centre of the front face of the antenna of a cell, at its real size: where the camera of the antenna view stands.
	UFUNCTION(BlueprintPure, Category = "AtlasScape") FVector GetCellEye(int32 Index) const;
	// Enlarged from far away, real size from 200 m: the antenna seen when arriving is then where it really is.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ScaleForCamera(const FVector& Camera);
	// Size of the drawing seen from a camera position.
	float ScaleFrom(const FVector& Camera) const;
	// A line of sight starts at this site: its mast is shown at its real size.
	bool bRealSize = false;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") float GetDrawScale() const { return DrawScale > 0.f ? DrawScale : VisualScale; }

	// Hook for Blueprint children (e.g. to add labels or custom meshes).
	UFUNCTION(BlueprintImplementableEvent, Category = "AtlasScape") void OnSiteDataChanged();

	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	TArray<int32> PartSectors;   // sector of each part, INDEX_NONE for the mast
	int32 PanelOf(int32 Index) const;   // sector whose panel is drawn for this cell
	float Enlarge = 1.f;   // goes smoothly to 0 at the real size
	float DrawScale = 0.f;              // 0 = VisualScale
	bool bIsSelected = false;
	int32 SelectedSector = INDEX_NONE;
	UStaticMeshComponent* AddPart(UStaticMesh* Mesh, const FTransform& Relative, const FLinearColor& Color);
};
