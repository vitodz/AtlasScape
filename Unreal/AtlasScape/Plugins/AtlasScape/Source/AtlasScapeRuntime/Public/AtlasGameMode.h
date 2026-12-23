// AtlasScape - game mode: map camera, HUD, and an AtlasTilePack + lights if the level has none,
// so an empty level is enough to see the map.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "AtlasGameMode.generated.h"

UCLASS()
class ATLASSCAPERUNTIME_API AAtlasGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AAtlasGameMode();
	virtual void StartPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bSpawnTilePackIfMissing = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bSpawnLightsIfMissing = true;
};
