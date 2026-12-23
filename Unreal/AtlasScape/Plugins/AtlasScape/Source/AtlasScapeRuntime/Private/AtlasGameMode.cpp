// AtlasScape - game mode
#include "AtlasGameMode.h"

#include "AtlasHUD.h"
#include "AtlasMapPawn.h"
#include "AtlasPlayerController.h"
#include "AtlasTilePack.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"

AAtlasGameMode::AAtlasGameMode()
{
	DefaultPawnClass = AAtlasMapPawn::StaticClass();
	PlayerControllerClass = AAtlasPlayerController::StaticClass();
	HUDClass = AAtlasHUD::StaticClass();
}

namespace
{
	void SpawnLight(UWorld* World, const FRotator& Rotation, float Intensity, bool bSun)
	{
		const FTransform Xf(Rotation);
		ADirectionalLight* Light = World->SpawnActorDeferred<ADirectionalLight>(ADirectionalLight::StaticClass(), Xf);
		if (!Light) { return; }
		if (UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(Light->GetLightComponent()))
		{
			C->SetMobility(EComponentMobility::Movable);
			C->SetIntensity(Intensity);
			C->SetCastShadows(bSun);
			C->SetAtmosphereSunLight(bSun);
		}
		Light->FinishSpawning(Xf);
	}
}

void AAtlasGameMode::StartPlay()
{
	UWorld* World = GetWorld();
	if (bSpawnTilePackIfMissing && World)
	{
		TActorIterator<AAtlasTilePack> It(World);
		if (!It) { World->SpawnActor<AAtlasTilePack>(AAtlasTilePack::StaticClass(), FTransform::Identity); }
	}
	if (bSpawnLightsIfMissing && World)
	{
		TActorIterator<ADirectionalLight> It(World);
		if (!It)
		{
			SpawnLight(World, FRotator(-50.f, 35.f, 0.f), 8.f, true);     // sun (also lights the sky)
			SpawnLight(World, FRotator(-30.f, -145.f, 0.f), 2.5f, false); // fill light for the shaded walls
			TActorIterator<ASkyAtmosphere> Sky(World);
			if (!Sky) { World->SpawnActor<ASkyAtmosphere>(ASkyAtmosphere::StaticClass(), FTransform::Identity); }
		}
	}
	Super::StartPlay();
}
