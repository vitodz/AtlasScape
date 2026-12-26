// AtlasScape - mouse/keyboard map controls, terrain picking and site selection.
// The camera moves like in a perspective view of the Unreal editor:
//   Right drag: look around | Left drag: forward, back and turn | Middle or left + right drag: pan | Wheel: forward, back
//   Any button held + W/A/S/D: fly, Q/E: down, up, Z/C: field of view | Arrows, Page Up / Down: fly at any time
//   Right button + wheel: speed | Alt + left drag: orbit | Alt + right drag: closer, further | F: focus
// Click a site or a panel: select
//   V: view from the antenna on / off | N: next cell
//   Home: overview | C: next coverage layer | B: buildings on / off
//   R: roads on / off | T: simulated drive test | Space: start or pause it
#pragma once

#include "CoreMinimal.h"
#include "AtlasLos.h"
#include "GameFramework/PlayerController.h"
#include "AtlasPlayerController.generated.h"

class AAtlasTilePack;
class AAtlasSite;
class AAtlasMapPawn;
class AAtlasBuildingTile;
class AAtlasLandmark;
class AAtlasDriveTest;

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
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") int32 SelectedSector = INDEX_NONE;
	FVector HoverWorld = FVector::ZeroVector;
	// Coverage of the selected cell (from the last calculation).
	bool bServedKnown = false;
	float ServedKm2 = 0.f, ServedRsrpDbm = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<AAtlasLandmark> SelectedLandmark;

	// Antenna view: point clicked on the ground or on a building, and the levels computed there.
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bPoint = false;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FVector PointWorld = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bPointCell = false;      // PointCellDbm is known
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") float PointCellDbm = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bPointMap = false;       // PointBest... are known
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") float PointBestDbm = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") float PointSinrDb = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FString PointBestCell;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bPointBefore = false;    // PointBeforeDbm is known
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") float PointBeforeDbm = 0.f;
	// Line of sight to the clicked place, from the selected cell or else from the site that covers it.
	FAtlasLosResult Los;
	FVector LosFrom = FVector::ZeroVector, LosTo = FVector::ZeroVector;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") FString DescribeLos(bool bNumbers = false) const;
	// The line of sight from a site to a place, as text (for tests). Place: metres east and north.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") FString TestLos(AAtlasSite* Site, FVector2D PlaceM, float FreqMHz);
	// Site and cell that cover the clicked place (the site is null if it is not on the map).
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<AAtlasSite> PointSite;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FString PointServer;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FLinearColor PointColor = FLinearColor::White;
	// Same for the place under the mouse; empty while the camera flies or a button is held.
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<AAtlasSite> HoverSite;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FString HoverServer;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FLinearColor HoverColor = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bHoverLabel = false;
	// Site to show with the arrow and the place it covers: the clicked place wins over the mouse.
	AAtlasSite* GetShownSite(FVector& Place) const;
	// Steps back until that site is in view, looking at the place all the time.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ShowPlaceAndSite();
	// Foot and top of the mast on the screen, not under a panel, seen from a camera position with a field of view (degrees).
	bool IsSiteInView(const AAtlasSite& Site, const FVector& Eye, const FRotator& Look, float Fov, float Margin) const;
	// Mouse position used instead of the real one (for tests; negative: the real mouse).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetTestMouse(FVector2D Screen) { TestMouse = Screen; }
	bool GetMouse(FVector2D& Screen) const;

	// Buildings answer to clicks in the antenna view only, unless this is set.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bPickBuildingsOutside = false;
	// A click at a screen position in the antenna view.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ReadLevelAt(FVector2D Screen);
	// Left click on the map: selects a site or an antenna, or reads the level when a cell is selected.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ClickMap(FVector2D Screen);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ClearPoint();

	UFUNCTION(BlueprintCallable, Category = "AtlasScape") AAtlasTilePack* GetTilePack();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SelectSite(AAtlasSite* Site);
	// Click on a site or one of its antennas: selects it, and a second click leaves it. Another antenna selects its cell.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void PickSite(AAtlasSite* Site, int32 Sector = -1);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SelectBuilding(AAtlasBuildingTile* Tile, int32 Index);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SelectLandmark(AAtlasLandmark* Landmark);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void GoHome();
	// Brings the camera to the clicked place, the selection or the drive test, keeping its direction.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void FocusSelection();
	// Sends a key or a mouse move as if it came from the keyboard or the mouse (for tests). Event: 0 pressed, 1 released, 4 axis.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void TestInput(FName Key, int32 Event, float Amount);

	// Selects a cell and puts the camera in place of its antenna.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SelectSector(AAtlasSite* Site, int32 Index);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void NextSector();
	// Move to another site: true = rise, turn towards it, then go to it; false = short direct move.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bOverflight = true;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetAntennaView(bool bOn);
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool IsAntennaView() const;
	// Turns the antenna view (degrees; positive tilt = down). The cell itself is not changed.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void TurnAntennaView(float DeltaAzimuth, float DeltaTilt);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void RecenterAntennaView();
	UFUNCTION(BlueprintPure, Category = "AtlasScape") float GetViewAzimuth() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") float GetViewTilt() const;
	const struct FAtlasSector* GetSelectedCell() const;
	// Changes the antenna of the selected cell; the coverage is computed again. Positive tilt = down.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetCellAntenna(float AzimuthDeg, float TotalTiltDeg);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ChangeCellAntenna(float DeltaAzimuth, float DeltaTilt);
	// Antenna view: points the antenna where the camera looks.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void AimCellAtView();
	// Back to the values of the files.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ResetCellAntenna();

	// Simulated drive test: while it is open, clicks on the map choose the route.
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<AAtlasDriveTest> Drive;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetDriveOpen(bool bOpen);
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool IsDriveOpen() const;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void PlayDrive(bool bOn);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void FollowDrive(bool bOn);

	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

private:
	UPROPERTY() TObjectPtr<AAtlasTilePack> TilePack;
	FVector2D PressMouse = FVector2D::ZeroVector;
	float DragPixels = 0.f;
	bool bWasOrbiting = false, bDragged = false, bHomed = false, bOnButton = false;
	int32 SeenCoverageVersion = 0;
	bool bPointWaiting = false;   // the level of the cell was not ready
	void UpdatePoint();
	void UpdateLos();
	TWeakObjectPtr<AAtlasSite> PickedSite;   // last one clicked
	double PickedAt = 0;
	FVector PointNormal = FVector::UpVector;   // of the clicked wall, roof or ground
	TWeakObjectPtr<AAtlasSite> LosSite;
	float LosFreq = 0.f;
	void FlyToCar();
	void ShowRoute();
	void ShinePoint();
	FVector HoverPlace = FVector::ZeroVector;
	FVector2D TestMouse = FVector2D(-1, -1);
	void FollowCell();
	AAtlasMapPawn* MapPawn() const;
	void UpdateHover();
	void Navigate(AAtlasMapPawn& P, float DeltaTime);
	// Height above the ground (cm): moves are faster from far and finer near the streets.
	double HeightAboveGround(const FVector& At);
};
