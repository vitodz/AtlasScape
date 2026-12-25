// AtlasScape - on-screen information drawn with the Canvas (no UMG asset needed):
// loading progress, coordinates under the mouse, selected site, site labels.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "AtlasHUD.generated.h"

UCLASS()
class ATLASSCAPERUNTIME_API AAtlasHUD : public AHUD
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bShowSiteLabels = true;
	// Names of important buildings, shown when the camera is closer than this (metres).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bShowLandmarkLabels = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float LandmarkLabelMaxDistanceM = 2500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float TextScale = 1.f;

	virtual void DrawHUD() override;
	// Runs the button under this screen position. True if the click was on a button or its panel.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") bool ClickAt(FVector2D Mouse);
	// Centre of the button with this text in the last frame (for tests).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") bool FindButton(const FString& Text, FVector2D& Center) const;
	// Panels and buttons of the last frame; Half = half size of a box around the position.
	bool IsOnPanel(FVector2D Position, FVector2D Half) const;
	bool IsOnArrow(FVector2D Position) const { return bArrow && ArrowBox.IsInside(Position); }
	// Arrow towards the site that covers the place, when it is out of view: centre and direction (degrees, 0 = up, clockwise).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") bool GetArrow(FVector2D& Center, float& Angle, FString& Text) const;

private:
	TArray<FBox2D> Cards;          // panels of this frame
	FBox2D PointCard = FBox2D(ForceInit);   // figures of the clicked place
	FBox2D ArrowBox = FBox2D(ForceInit);
	FString ArrowText;
	float ArrowAngle = 0.f;
	bool bArrow = false;
	void DrawHoverLabel(class AAtlasPlayerController& PC);
	void DrawArrow(class AAtlasPlayerController& PC);
	void DrawCoverageLegend(float X, float Y, const struct FAtlasCoverageLayer& Layer);
	void DrawModels(class AAtlasTilePack& Pack, float X, float Y, float Bottom);
	struct FButton { FBox2D Box; FString Text; TFunction<void()> Run; };
	TArray<FButton> Buttons;
	int32 SitePage = 0;
	float LineHeight() const;
	// Draws a button and returns its width.
	float DrawButton(float X, float Y, const FString& Text, bool bOn, TFunction<void()> Run, float MinWidth = 0.f);
	void DrawPicker(class AAtlasPlayerController& PC, class AAtlasTilePack& Pack);
	void DrawPoint(class AAtlasPlayerController& PC);
	void DrawLobe(class AAtlasPlayerController& PC);
	void DrawAntennaBar(class AAtlasPlayerController& PC, class AAtlasTilePack& Pack);
	float PickerBottom = 0.f;
	float HelpBottom = 92.f;   // bottom of the help, top right
	void DrawDriveMarks(class AAtlasPlayerController& PC);   // on the map, under the panels
	void DrawDrivePanel(class AAtlasPlayerController& PC, class AAtlasTilePack& Pack);
	void DrawBeam(class AAtlasPlayerController& PC, class AAtlasTilePack& Pack);
	void DrawLos(AAtlasPlayerController& PC);
	void DrawPanel(float X, float Y, const TArray<FString>& Lines, const FLinearColor& Background);
};
