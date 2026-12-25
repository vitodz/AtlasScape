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

void AAtlasMapPawn::FlyTo(const FVector& WorldPoint, double NewDistance, float NewYaw, float NewPitch, float Seconds)
{
	StopFlying();
	if (bFree)
	{
		// From anywhere: a direct move of the camera itself.
		Target = WorldPoint; Distance = NewDistance; Yaw = NewYaw; Pitch = NewPitch;
		GlideFrom(GetActorTransform(), Camera->FieldOfView);
		return;
	}
	FlySeconds = FMath::Max(Seconds, 0.05f);
	FlyTarget0 = Target; FlyTarget1 = WorldPoint;
	FlyDistance0 = Distance; FlyDistance1 = NewDistance;
	FlyYaw0 = Yaw; FlyYaw1 = Yaw + FMath::FindDeltaAngleDegrees(Yaw, NewYaw);
	FlyPitch0 = Pitch; FlyPitch1 = NewPitch;
	FlyTime = 0.f;
}

void AAtlasMapPawn::StopFlying()
{
	const bool bInAir = IsFlying() && bOverflight && !bAntennaView;
	FlyTime = -1.f;
	bOverflight = false;
	if (!bInAir) { return; }
	Camera->SetFieldOfView(50.f);
	// Interrupted on the way: free flight from here, so the picture does not jump.
	const FRotator R = GetActorRotation();
	Yaw = R.Yaw;
	Pitch = static_cast<float>(FRotator::NormalizeAxis(R.Pitch));
	bFree = true;
	Target = GetActorLocation() + FRotator(Pitch, Yaw, 0.f).Vector() * Distance;
	UpdateCamera();
}

void AAtlasMapPawn::BeginOverflight(const FTransform& Start, const FVector& LookAt)
{
	bFree = false;
	FlyTime = -1.f;
	OverEye0 = Start.GetLocation();
	const FRotator R = Start.Rotator();
	OverYaw0 = R.Yaw;
	OverPitch0 = FRotator::NormalizeAxis(R.Pitch);
	const double Dist = FVector::Dist2D(OverEye0, LookAt);
	const float Heading = Dist > 10000.0 ? HeadingTo(OverEye0, LookAt) : OverYaw0;
	OverTurn = FMath::FindDeltaAngleDegrees(OverYaw0, Heading);
	// Higher for longer trips; never lower than now.
	OverPeakZ = FMath::Max(OverEye0.Z + 5000.0, LookAt.Z + FMath::Clamp(Dist * 0.15, 60000.0, 400000.0));
	FlySeconds = FMath::Clamp(3.f + static_cast<float>(Dist / 2.0e6), 3.f, 5.5f);   // +1 s every 20 km
	bOverflight = true;
	bGlide = false;
	FlyTime = 0.f;
}

void AAtlasMapPawn::GlideFrom(const FTransform& Start, float StartFov)
{
	bFree = false;
	FlyTarget1 = Target;
	FlyDistance1 = Distance;
	FlyYaw1 = Yaw;
	FlyPitch1 = Pitch;
	OverEye0 = Start.GetLocation();
	const FRotator R = Start.Rotator();
	OverYaw0 = R.Yaw;
	OverPitch0 = FRotator::NormalizeAxis(R.Pitch);
	OverFov0 = StartFov;
	OverTurn = FMath::FindDeltaAngleDegrees(OverYaw0, bAntennaView ? EyeYaw : Yaw);
	const FVector End = bAntennaView ? Eye : Target - FRotator(Pitch, Yaw, 0.f).Vector() * Distance;
	const double Dist = FVector::Dist(OverEye0, End);
	// Pass above the hills when the two ends are far apart.
	OverPeakZ = FMath::Clamp((Dist - 200000.0) * 0.1, 0.0, 200000.0);
	const float ForMove = Dist < 1000.0 ? 0.6f : Dist < 500000.0 ? 1.8f : 2.8f;
	FlySeconds = FMath::Max(ForMove, 0.6f + FMath::Abs(OverTurn) / 80.f);
	bOverflight = bGlide = true;
	FlyTime = 0.f;
	SetActorLocationAndRotation(OverEye0, R);
	Camera->SetFieldOfView(StartFov);
}

void AAtlasMapPawn::SetOverSwing(float FinalYaw)
{
	OverSwing = FMath::FindDeltaAngleDegrees(OverYaw0 + OverTurn, FinalYaw);
	// Large turns take longer, so that the picture never spins.
	FlySeconds = FMath::Clamp(3.f + (FMath::Abs(OverTurn) + FMath::Abs(OverSwing)) / 60.f, FlySeconds, 8.f);
}

void AAtlasMapPawn::FlyOver(const FTransform& Start, const FVector& WorldPoint, double NewDistance, float NewYaw, float NewPitch)
{
	FlyTarget1 = WorldPoint;
	FlyDistance1 = NewDistance;
	FlyYaw1 = NewYaw;
	FlyPitch1 = NewPitch;
	BeginOverflight(Start, WorldPoint);
	SetOverSwing(NewYaw);
}

void AAtlasMapPawn::FlyOverToEye(const FTransform& Start, float StartFov)
{
	FlyTarget1 = Eye;
	OverFov0 = StartFov;
	BeginOverflight(Start, Eye);
	SetOverSwing(EyeYaw);
}

void AAtlasMapPawn::AdvanceOverflight()
{
	// The steps overlap so that the camera never stops: rise, turn, travel, come down.
	auto Step = [this](float From, float To)
	{
		const float T = FMath::Clamp((FlyTime - From) / (To - From), 0.f, 1.f);
		return T * T * T * (T * (T * 6.f - 15.f) + 10.f);
	};
	const float Rise = Step(0.f, 0.4f), Turn = Step(0.05f, 0.5f), Travel = Step(0.25f, 1.f), Down = Step(0.4f, 1.f);
	const FVector2D To(FlyTarget1.X, FlyTarget1.Y), From(OverEye0.X, OverEye0.Y);
	FVector At;
	FRotator R(0.f, 0.f, 0.f);
	if (bGlide)
	{
		const float K = Step(0.f, 1.f);
		const FVector End = bAntennaView ? Eye : FlyTarget1 - FRotator(FlyPitch1, FlyYaw1, 0.f).Vector() * FlyDistance1;
		At = FMath::Lerp(OverEye0, End, static_cast<double>(K));
		At.Z += OverPeakZ * 4.0 * K * (1.0 - K);
		R.Yaw = OverYaw0 + OverTurn * K;
		R.Pitch = FMath::Lerp(OverPitch0, bAntennaView ? EyePitch : FlyPitch1, K);
		Camera->SetFieldOfView(FMath::Lerp(OverFov0, bAntennaView ? 80.f / EyeZoom : 50.f, K));
	}
	else if (bAntennaView)
	{
		const FVector2D Xy = FMath::Lerp(From, To, static_cast<double>(Travel));
		At = FVector(Xy.X, Xy.Y, FMath::Lerp(FMath::Lerp(OverEye0.Z, OverPeakZ, static_cast<double>(Rise)), Eye.Z, static_cast<double>(Down)));
		const float Align = Step(0.6f, 1.f);
		const double Flat = FMath::Max(FVector2D::Distance(Xy, To), 1.0);
		const float Look = FMath::Clamp(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Eye.Z - At.Z, Flat))), -35.f, 0.f);
		R.Yaw = OverYaw0 + OverTurn * Turn + OverSwing * Align;
		R.Pitch = FMath::Lerp(FMath::Lerp(OverPitch0, Look, Turn), EyePitch, Align);
		Camera->SetFieldOfView(FMath::Lerp(OverFov0, 80.f / EyeZoom, Turn));
	}
	else
	{
		// Around the point: the distance shrinks while the direction swings to the final one.
		const FRotator End(FlyPitch1, 0.f, 0.f);
		const double Flat1 = FlyDistance1 * FMath::Cos(FMath::DegreesToRadians(FlyPitch1));
		const double EndZ = FlyTarget1.Z - End.Vector().Z * FlyDistance1;
		const double Flat = FMath::Lerp(FVector2D::Distance(From, To), Flat1, static_cast<double>(Travel));
		const float Around = (FVector2D::Distance(From, To) > 10000.0 ? HeadingTo(OverEye0, FlyTarget1) : OverYaw0) + OverSwing * Travel;
		const FVector Dir = FRotator(0.f, Around, 0.f).Vector();
		At = FlyTarget1 - Dir * Flat;
		At.Z = FMath::Lerp(FMath::Lerp(OverEye0.Z, OverPeakZ, static_cast<double>(Rise)), EndZ, static_cast<double>(Down));
		const float Look = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FlyTarget1.Z - At.Z, FMath::Max(Flat, 1.0))));
		R.Yaw = OverYaw0 + OverTurn * Turn + OverSwing * Travel;
		R.Pitch = FMath::Lerp(OverPitch0, Look, Turn);
	}
	SetActorLocationAndRotation(At, R);
	if (FlyTime >= 1.f)
	{
		FlyTime = -1.f;
		bOverflight = false;
		if (!bAntennaView) { Target = FlyTarget1; Distance = FlyDistance1; Yaw = FlyYaw1; Pitch = FlyPitch1; }
		UpdateCamera();
	}
}

void AAtlasMapPawn::AdvanceFlight(float DeltaTime)
{
	if (!IsFlying()) { return; }
	FlyTime = FMath::Min(FlyTime + FMath::Min(DeltaTime, 0.05f) / FlySeconds, 1.f);
	if (bOverflight) { AdvanceOverflight(); return; }
	const float K = FMath::SmoothStep(0.f, 1.f, FlyTime);
	Target = FMath::Lerp(FlyTarget0, FlyTarget1, K);
	Distance = FMath::Lerp(FlyDistance0, FlyDistance1, static_cast<double>(K));
	Yaw = FMath::Lerp(FlyYaw0, FlyYaw1, K);
	Pitch = FMath::Lerp(FlyPitch0, FlyPitch1, K);
	if (FlyTime >= 1.f) { FlyTime = -1.f; }
	UpdateCamera();
}

void AAtlasMapPawn::SetAntennaView(bool bOn)
{
	bAntennaView = bOn;
	bFree = false;
	Velocity = FVector::ZeroVector;
	FlyTime = -1.f;
	bOverflight = false;
	if (!bOn) { Camera->SetFieldOfView(50.f); }
	UpdateCamera();
}

void AAtlasMapPawn::UpdateCamera()
{
	if (bOverflight) { return; }   // AdvanceOverflight places the camera
	if (bAntennaView)
	{
		EyePitch = FMath::Clamp(EyePitch, -85.f, 60.f);
		EyeZoom = FMath::Clamp(EyeZoom, 1.f, 8.f);
		Camera->SetFieldOfView(80.f / EyeZoom);   // a little wider than the 65 deg beam
		SetActorLocationAndRotation(Eye, FRotator(EyePitch, EyeYaw, 0.f));
		return;
	}
	Pitch = FMath::Clamp(Pitch, -89.f, bFree ? 89.f : -6.f);
	Distance = FMath::Clamp(Distance, MinDistance, MaxDistance);
	const FRotator R(Pitch, Yaw, 0.f);
	SetActorLocationAndRotation(Target - R.Vector() * Distance, R);
}

void AAtlasMapPawn::BeginFree()
{
	if (bAntennaView || bFree) { return; }
	StopFlying();
	bFree = true;
}

void AAtlasMapPawn::Look(float DeltaYaw, float DeltaPitch)
{
	const FVector At = GetActorLocation();
	Yaw = FRotator::NormalizeAxis(Yaw + DeltaYaw);
	Pitch = FMath::Clamp(Pitch + DeltaPitch, -89.f, 89.f);
	Target = At + FRotator(Pitch, Yaw, 0.f).Vector() * Distance;
	UpdateCamera();
}

void AAtlasMapPawn::MoveBy(const FVector& WorldOffset)
{
	Target += WorldOffset;
	UpdateCamera();
}

bool AAtlasMapPawn::Fly(const FVector& Wanted, float DeltaTime)
{
	if (!Wanted.IsNearlyZero()) { BeginFree(); WantedSpeed = Wanted.Size(); }
	if (!bFree) { Velocity = FVector::ZeroVector; return false; }
	const float Dt = FMath::Min(DeltaTime, 0.1f);
	Velocity = FMath::Lerp(Velocity, Wanted, static_cast<double>(1.f - FMath::Exp(-10.f * Dt)));
	if (Wanted.IsNearlyZero() && Velocity.Size() < WantedSpeed * 0.02) { Velocity = FVector::ZeroVector; return false; }
	MoveBy(Velocity * Dt);
	return true;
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
	bFree = false;
	Target = WorldPoint;
	if (NewDistance > 0) { Distance = NewDistance; }
	UpdateCamera();
}
