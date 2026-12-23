// AtlasScape - map controls
#include "AtlasPlayerController.h"

#include "AtlasBuildingTile.h"
#include "AtlasLandmark.h"
#include "AtlasMapPawn.h"
#include "AtlasSite.h"
#include "AtlasTilePack.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"

AAtlasPlayerController::AAtlasPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void AAtlasPlayerController::BeginPlay()
{
	Super::BeginPlay();
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
}

AAtlasTilePack* AAtlasPlayerController::GetTilePack()
{
	if (!TilePack)
	{
		for (TActorIterator<AAtlasTilePack> It(GetWorld()); It; ++It) { TilePack = *It; break; }
	}
	return TilePack;
}

AAtlasMapPawn* AAtlasPlayerController::MapPawn() const
{
	return Cast<AAtlasMapPawn>(GetPawn());
}

void AAtlasPlayerController::GoHome()
{
	AAtlasMapPawn* P = MapPawn();
	AAtlasTilePack* Pack = GetTilePack();
	if (!P || !Pack) { return; }
	P->Yaw = -60.f;
	P->Pitch = -35.f;
	P->FocusOn(Pack->GetPackCenterWorld(), 700000.0);
}

void AAtlasPlayerController::SelectLandmark(AAtlasLandmark* Landmark)
{
	if (SelectedLandmark == Landmark) { return; }
	if (SelectedLandmark) { SelectedLandmark->SetSelected(false); }
	SelectedLandmark = Landmark;
	if (Landmark)
	{
		SelectSite(nullptr);
		SelectBuilding(nullptr, INDEX_NONE);
		Landmark->SetSelected(true);
	}
}

void AAtlasPlayerController::SelectBuilding(AAtlasBuildingTile* Tile, int32 Index)
{
	if (SelectedBuildingTile) { SelectedBuildingTile->ClearHighlight(); }
	SelectedBuildingTile = (Tile && Index != INDEX_NONE) ? Tile : nullptr;
	SelectedBuildingIndex = SelectedBuildingTile ? Index : INDEX_NONE;
	if (SelectedBuildingTile)
	{
		SelectSite(nullptr);
		SelectLandmark(nullptr);
		SelectedBuildingTile->Highlight(Index);
	}
}

void AAtlasPlayerController::SelectSite(AAtlasSite* Site)
{
	if (Site) { SelectBuilding(nullptr, INDEX_NONE); SelectLandmark(nullptr); }
	if (SelectedSite == Site) { return; }
	if (SelectedSite) { SelectedSite->SetSelected(false); }
	SelectedSite = Site;
	if (Site)
	{
		Site->SetSelected(true);
		if (AAtlasMapPawn* P = MapPawn()) { P->FocusOn(Site->GetActorLocation(), FMath::Min(P->Distance, 150000.0)); }
	}
}

void AAtlasPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	AAtlasMapPawn* P = MapPawn();
	AAtlasTilePack* Pack = GetTilePack();
	if (!P) { return; }

	// Frame the map once it is loaded.
	if (!bHomed && Pack && Pack->IsLoaded()) { GoHome(); bHomed = true; }

	float Mx = 0, My = 0;
	const bool bHasMouse = GetMousePosition(Mx, My);
	const FVector2D Mouse(Mx, My);
	const FVector2D Delta = (bHasMouse && bHaveLastMouse) ? Mouse - LastMouse : FVector2D::ZeroVector;
	bHaveLastMouse = bHasMouse;
	LastMouse = Mouse;

	// Pan speed grows with the distance so a drag moves the map by about the same amount on screen.
	const float PanPerPixel = static_cast<float>(P->Distance * 0.0012);

	if (WasInputKeyJustPressed(EKeys::LeftMouseButton)) { PressMouse = Mouse; bDragged = false; }
	if (IsInputKeyDown(EKeys::LeftMouseButton) && !Delta.IsNearlyZero())
	{
		if (FVector2D::Distance(Mouse, PressMouse) > 4.f) { bDragged = true; }
		if (bDragged) { P->Pan(-Delta.X * PanPerPixel, Delta.Y * PanPerPixel); }
	}
	if (WasInputKeyJustReleased(EKeys::LeftMouseButton) && !bDragged)
	{
		FHitResult Hit;
		AAtlasSite* Site = nullptr;
		AAtlasBuildingTile* BuildingTile = nullptr;
		int32 BuildingIndex = INDEX_NONE;
		FVector Origin, Dir;
		if (DeprojectMousePositionToWorld(Origin, Dir))
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(AtlasPick), true);
			Params.bReturnFaceIndex = true;
			if (GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 5.0e7, ECC_Visibility, Params))
			{
				Site = Cast<AAtlasSite>(Hit.GetActor());
				BuildingTile = Cast<AAtlasBuildingTile>(Hit.GetActor());
				if (BuildingTile) { BuildingIndex = BuildingTile->FindBuildingAt(Hit.ImpactPoint, Hit.FaceIndex); }
			}
		}
		AAtlasLandmark* Landmark = Cast<AAtlasLandmark>(Hit.GetActor());
		if (Landmark) { SelectLandmark(Landmark); }
		else if (Site) { SelectSite(Site); }
		else if (BuildingTile && BuildingIndex != INDEX_NONE) { SelectBuilding(BuildingTile, BuildingIndex); }
		else { SelectSite(nullptr); SelectBuilding(nullptr, INDEX_NONE); SelectLandmark(nullptr); }
	}
	if (IsInputKeyDown(EKeys::RightMouseButton) && !Delta.IsNearlyZero())
	{
		P->Orbit(Delta.X * 0.25f, -Delta.Y * 0.25f);
	}

	float Wheel = GetInputAnalogKeyState(EKeys::MouseWheelAxis);
	if (FMath::IsNearlyZero(Wheel))
	{
		if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Wheel = 1.f; }
		else if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Wheel = -1.f; }
	}
	if (!FMath::IsNearlyZero(Wheel)) { P->Zoom(Wheel > 0 ? 0.85f : 1.f / 0.85f); }

	// Keyboard
	const float KeyPan = PanPerPixel * 600.f * DeltaTime;
	if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) { P->Pan(0, KeyPan); }
	if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) { P->Pan(0, -KeyPan); }
	if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) { P->Pan(KeyPan, 0); }
	if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) { P->Pan(-KeyPan, 0); }
	if (IsInputKeyDown(EKeys::Q)) { P->Orbit(-60.f * DeltaTime, 0); }
	if (IsInputKeyDown(EKeys::E)) { P->Orbit(60.f * DeltaTime, 0); }
	if (WasInputKeyJustPressed(EKeys::Home)) { GoHome(); }
	if (Pack && WasInputKeyJustPressed(EKeys::C)) { Pack->CycleCoverageLayer(); }
	if (Pack && WasInputKeyJustPressed(EKeys::B))
	{
		Pack->SetBuildingsVisible(!Pack->AreBuildingsVisible());
		if (!Pack->AreBuildingsVisible()) { SelectBuilding(nullptr, INDEX_NONE); }
	}

	// Keep the orbit target on the ground.
	if (Pack)
	{
		double Ground = 0;
		if (Pack->GroundAltitudeAt(P->Target, Ground))
		{
			const double Wanted = Pack->GetActorLocation().Z + Ground * 100.0;
			P->Target.Z = FMath::FInterpTo(P->Target.Z, Wanted, DeltaTime, 6.f);
			P->UpdateCamera();
		}
	}
	UpdateHover();
}

void AAtlasPlayerController::UpdateHover()
{
	bHoverValid = false;
	AAtlasTilePack* Pack = GetTilePack();
	if (!Pack || !Pack->IsLoaded()) { return; }
	FVector Origin, Dir, Hit;
	if (!DeprojectMousePositionToWorld(Origin, Dir) || !Pack->RaycastTerrain(Origin, Dir, Hit)) { return; }
	Pack->WorldToGeo(Hit, HoverLatitude, HoverLongitude, HoverAltitudeM);
	Pack->WorldToUtm(Hit, HoverEasting, HoverNorthing);
	HoverClutter = Pack->ClutterAt(Hit);
	HoverCoverage = Pack->CoverageTextAt(Hit);
	bHoverValid = true;
}
