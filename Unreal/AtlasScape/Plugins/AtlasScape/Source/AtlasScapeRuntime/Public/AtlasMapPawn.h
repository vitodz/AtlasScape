// AtlasScape - map camera: orbits around a target point on the ground.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "AtlasMapPawn.generated.h"

class UCameraComponent;

UCLASS()
class ATLASSCAPERUNTIME_API AAtlasMapPawn : public APawn
{
	GENERATED_BODY()

public:
	AAtlasMapPawn();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") TObjectPtr<UCameraComponent> Camera;

	// Point looked at (world, cm), orbit angles (deg) and distance (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FVector Target = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float Yaw = -60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float Pitch = -35.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") double Distance = 700000.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") double MinDistance = 5000.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") double MaxDistance = 4000000.0;

	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void UpdateCamera();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void Pan(float RightCm, float ForwardCm);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void Orbit(float DeltaYaw, float DeltaPitch);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void Zoom(float Factor);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void FocusOn(const FVector& WorldPoint, double NewDistance);
};
