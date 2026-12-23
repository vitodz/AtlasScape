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

private:
	void DrawCoverageLegend(float X, float Y, const struct FAtlasCoverageLayer& Layer);
	void DrawPanel(float X, float Y, const TArray<FString>& Lines, const FLinearColor& Background);
};
