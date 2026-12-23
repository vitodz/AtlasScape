// AtlasScape - map camera pawn
#include "AtlasMapPawn.h"

#include "Camera/CameraComponent.h"

AAtlasMapPawn::AAtlasMapPawn()
{
	PrimaryActorTick.bCanEverTick = false;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	SetRootComponent(Camera);
	Camera->SetFieldOfView(50.f);
}

void AAtlasMapPawn::UpdateCamera()
{
	Pitch = FMath::Clamp(Pitch, -89.f, -6.f);
	Distance = FMath::Clamp(Distance, MinDistance, MaxDistance);
	const FRotator R(Pitch, Yaw, 0.f);
	SetActorLocationAndRotation(Target - R.Vector() * Distance, R);
}

void AAtlasMapPawn::Pan(float RightCm, float ForwardCm)
{
	const FVector Forward = FRotator(0.f, Yaw, 0.f).Vector();
	const FVector Right = FRotator(0.f, Yaw + 90.f, 0.f).Vector();
	Target += Right * RightCm + Forward * ForwardCm;
	UpdateCamera();
}

void AAtlasMapPawn::Orbit(float DeltaYaw, float DeltaPitch)
{
	Yaw += DeltaYaw;
	Pitch += DeltaPitch;
	UpdateCamera();
}

void AAtlasMapPawn::Zoom(float Factor)
{
	Distance *= Factor;
	UpdateCamera();
}

void AAtlasMapPawn::FocusOn(const FVector& WorldPoint, double NewDistance)
{
	Target = WorldPoint;
	if (NewDistance > 0) { Distance = NewDistance; }
	UpdateCamera();
}
