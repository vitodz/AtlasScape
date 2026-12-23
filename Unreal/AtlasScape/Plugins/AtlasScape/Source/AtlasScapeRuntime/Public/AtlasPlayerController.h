// AtlasScape - mouse/keyboard map controls, terrain picking and site selection.
//   Left drag: pan | Right drag: rotate | Wheel: zoom | Click a site: details
//   W/A/S/D or arrows: pan | Q/E: rotate | Home: overview | C: next coverage layer | B: buildings on / off
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "AtlasPlayerController.generated.h"

class AAtlasTilePack;
class AAtlasSite;
class AAtlasMapPawn;
class AAtlasBuildingTile;
class AAtlasLandmark;

UCLASS()
class ATLASSCAPERUNTIME_API AAtlasPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AAtlasPlayerController();

	// What is under the mouse (updated every frame).
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bHoverValid = false;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") double HoverLatitude = 0;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") double HoverLongitude = 0;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") double HoverAltitudeM = 0;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") double HoverEasting = 0;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") double HoverNorthing = 0;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FString HoverCoverage;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") int32 HoverClutter = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<AAtlasSite> SelectedSite;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<AAtlasBuildingTile> SelectedBuildingTile;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") int32 SelectedBuildingIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<AAtlasLandmark> SelectedLandmark;

	UFUNCTION(BlueprintCallable, Category = "AtlasScape") AAtlasTilePack* GetTilePack();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SelectSite(AAtlasSite* Site);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SelectBuilding(AAtlasBuildingTile* Tile, int32 Index);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SelectLandmark(AAtlasLandmark* Landmark);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void GoHome();

	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

private:
	UPROPERTY() TObjectPtr<AAtlasTilePack> TilePack;
	FVector2D LastMouse = FVector2D::ZeroVector;
	FVector2D PressMouse = FVector2D::ZeroVector;
	bool bHaveLastMouse = false, bDragged = false, bHomed = false;
	AAtlasMapPawn* MapPawn() const;
	void UpdateHover();
};
