// AtlasScape - map camera: flies freely like the Unreal editor, or frames a point on the ground.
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
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void Orbit(float DeltaYaw, float DeltaPitch);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void Zoom(float Factor);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void FocusOn(const FVector& WorldPoint, double NewDistance);
	// Same as FocusOn with a smooth move and new angles.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void FlyTo(const FVector& WorldPoint, double NewDistance, float NewYaw, float NewPitch, float Seconds = 0.8f);
	// Overflight: the camera rises, turns towards the point, then goes to it. Starts from the pose Start.
	void FlyOver(const FTransform& Start, const FVector& WorldPoint, double NewDistance, float NewYaw, float NewPitch);
	// Same, ending in the antenna view (Eye, EyeYaw, EyePitch).
	void FlyOverToEye(const FTransform& Start, float StartFov);
	// Short smooth move from the pose Start to the current view (antenna or map): entering, leaving, changing cell.
	void GlideFrom(const FTransform& Start, float StartFov);
	// Yaw from a camera position to a point.
	static float HeadingTo(const FVector& From, const FVector& To) { return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(To.Y - From.Y, To.X - From.X))); }
	// Free flight: the user moves the camera itself. The first call keeps the current picture.
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bFree = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float SpeedScale = 1.f;
	void BeginFree();
	// Turns the camera on the spot (degrees).
	void Look(float DeltaYaw, float DeltaPitch);
	void MoveBy(const FVector& WorldOffset);
	// Flies with the inertia of the editor; Wanted is the speed to reach (cm/s). Returns true while moving.
	bool Fly(const FVector& Wanted, float DeltaTime);
	float FlightProgress() const { return FlyTime; }
	void StopFlying();
	bool IsFlying() const { return FlyTime >= 0.f; }
	void AdvanceFlight(float DeltaTime);

	// Antenna view: the camera stays at Eye and looks along EyeYaw / EyePitch.
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bAntennaView = false;
	FVector Eye = FVector::ZeroVector;
	float EyeYaw = 0.f, EyePitch = 0.f, EyeZoom = 1.f;
	void SetAntennaView(bool bOn);

private:
	FVector Velocity = FVector::ZeroVector;
	double WantedSpeed = 0;   // last speed asked for: the flight ends at 2 % of it
	float FlyTime = -1.f, FlySeconds = 0.8f;
	bool bOverflight = false, bGlide = false;
	FVector OverEye0 = FVector::ZeroVector;
	double OverPeakZ = 0;
	float OverYaw0 = 0, OverPitch0 = 0, OverFov0 = 50.f, OverTurn = 0, OverSwing = 0;
	void BeginOverflight(const FTransform& Start, const FVector& LookAt);
	void SetOverSwing(float FinalYaw);
	void AdvanceOverflight();
	FVector FlyTarget0 = FVector::ZeroVector, FlyTarget1 = FVector::ZeroVector;
	double FlyDistance0 = 0, FlyDistance1 = 0;
	float FlyYaw0 = 0, FlyYaw1 = 0, FlyPitch0 = 0, FlyPitch1 = 0;
};
