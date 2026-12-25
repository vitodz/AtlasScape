// AtlasScape - map controls
#include "AtlasPlayerController.h"

#include "AtlasDriveTest.h"

#include "AtlasBuildingTile.h"
#include "AtlasLandmark.h"
#include "AtlasHUD.h"
#include "AtlasMapPawn.h"
#include "AtlasSite.h"
#include "AtlasTilePack.h"
#include "Camera/CameraComponent.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"
#include "SceneView.h"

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
	SetAntennaView(false);
	P->StopFlying();
	P->Yaw = -60.f;
	P->Pitch = -35.f;
	P->FocusOn(Pack->GetPackCenterWorld(), FMath::Max(700000.0, Pack->GetPackSizeM() * 70.0));
}

void AAtlasPlayerController::SelectLandmark(AAtlasLandmark* Landmark)
{
	if (SelectedLandmark == Landmark) { return; }
	if (SelectedLandmark) { SelectedLandmark->SetSelected(false); }
	SelectedLandmark = Landmark;
	if (Landmark)
	{
		if (!GetSelectedCell()) { SelectSite(nullptr); }   // a selected cell stays: its level is read there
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
		if (!GetSelectedCell()) { SelectSite(nullptr); }
		SelectLandmark(nullptr);
		SelectedBuildingTile->Highlight(Index);
	}
}

void AAtlasPlayerController::SelectSite(AAtlasSite* Site)
{
	if (Site) { SelectBuilding(nullptr, INDEX_NONE); SelectLandmark(nullptr); }
	if (Site && IsAntennaView())
	{
		// Stay in the antenna view: same band and sector on the other site.
		const FAtlasSector* Old = GetSelectedCell();
		const int32 Same = Old ? Site->Sectors.IndexOfByPredicate([Old](const FAtlasSector& S) { return S.Band == Old->Band && S.SectorNumber == Old->SectorNumber; }) : INDEX_NONE;
		SelectSector(Site, Same == INDEX_NONE ? 0 : Same);
		return;
	}
	ClearPoint();   // the level belongs to the cell
	if (GetTilePack()) { TilePack->ShineSite(Site); }   // no site: the light goes out
	SelectedSector = INDEX_NONE;
	if (SelectedSite) { SelectedSite->SetSelectedSector(INDEX_NONE); }
	if (SelectedSite == Site && !Site) { return; }
	const bool bOtherSite = SelectedSite != Site;
	if (SelectedSite) { SelectedSite->SetSelected(false); SelectedSite->SetActorHiddenInGame(false); }
	SelectedSite = Site;
	if (Site)
	{
		Site->SetSelected(true);
		if (AAtlasMapPawn* P = MapPawn())
		{
			const FVector At = Site->GetActorLocation();
			if (bOverflight && bOtherSite) { P->FlyOver(P->GetActorTransform(), At, 130000.0, AAtlasMapPawn::HeadingTo(P->GetActorLocation(), At), -35.f); }
			else { P->FlyTo(At, 130000.0, P->Yaw, -35.f); }
		}
	}
}

const FAtlasSector* AAtlasPlayerController::GetSelectedCell() const
{
	return IsValid(SelectedSite) && SelectedSite->Sectors.IsValidIndex(SelectedSector) ? &SelectedSite->Sectors[SelectedSector] : nullptr;
}

void AAtlasPlayerController::SelectSector(AAtlasSite* Site, int32 Index)
{
	if (!IsValid(Site) || !Site->Sectors.IsValidIndex(Index)) { return; }
	const bool bFlyOver = bOverflight && SelectedSite != Site && MapPawn();
	const FTransform Start = MapPawn() ? MapPawn()->GetActorTransform() : FTransform::Identity;
	const float StartFov = MapPawn() ? MapPawn()->Camera->FieldOfView : 50.f;
	if (SelectedSite != Site)
	{
		SetAntennaView(false);
		SelectSite(Site);
	}
	SelectBuilding(nullptr, INDEX_NONE);
	SelectLandmark(nullptr);
	SelectedSector = Index;
	Site->SetSelectedSector(Index);
	const FAtlasSector& S = Site->Sectors[Index];
	bServedKnown = GetTilePack() && TilePack->ServedArea(S.Name, ServedKm2, ServedRsrpDbm);
	if (TilePack) { TilePack->ShineSite(Site, Index); }
	if (TilePack && TilePack->CanCompute(S.Name)) { TilePack->PrepareCompute(); }
	UpdatePoint();
	// Choosing a cell puts the camera in place of its antenna: real height, azimuth and tilt.
	if (AAtlasMapPawn* P = MapPawn())
	{
		SetAntennaView(true);
		if (bFlyOver) { P->FlyOverToEye(Start, StartFov); }
		else { P->GlideFrom(Start, StartFov); }
	}
}

void AAtlasPlayerController::SetCellAntenna(float AzimuthDeg, float TotalTiltDeg)
{
	const FAtlasSector* S = GetSelectedCell();
	if (!S || !GetTilePack()) { return; }
	const float Total = FMath::Clamp(TotalTiltDeg, -10.f, 30.f);
	float Mech = S->BaseMechTiltDeg, Elec = S->BaseElecTiltDeg;
	// The default antenna has an electrical tilt (0..12); an antenna file has a fixed one.
	if (S->Antenna.IsEmpty() || S->Antenna.Equals(TEXT("default"), ESearchCase::IgnoreCase)) { Elec = FMath::Clamp(Total - Mech, 0.f, FMath::Max(12.f, Elec)); }
	Mech = Total - Elec;
	TilePack->SetAntenna(SelectedSite, SelectedSector, AzimuthDeg, Mech, Elec);
	FollowCell();
}

void AAtlasPlayerController::ChangeCellAntenna(float DeltaAzimuth, float DeltaTilt)
{
	if (const FAtlasSector* S = GetSelectedCell()) { SetCellAntenna(S->AzimuthDeg + DeltaAzimuth, S->TotalTiltDeg() + DeltaTilt); }
}

void AAtlasPlayerController::AimCellAtView()
{
	const AAtlasMapPawn* P = MapPawn();
	if (P && P->bAntennaView && !P->IsFlying()) { SetCellAntenna(FMath::RoundToFloat(GetViewAzimuth()), FMath::RoundToFloat(GetViewTilt() * 2.f) / 2.f); }
}

void AAtlasPlayerController::ResetCellAntenna()
{
	const FAtlasSector* S = GetSelectedCell();
	if (!S || !GetTilePack()) { return; }
	TilePack->SetAntenna(SelectedSite, SelectedSector, S->BaseAzimuthDeg, S->BaseMechTiltDeg, S->BaseElecTiltDeg);
	FollowCell();
}

void AAtlasPlayerController::FollowCell()
{
	AAtlasMapPawn* P = MapPawn();
	const FAtlasSector* S = GetSelectedCell();
	if (!P || !P->bAntennaView || !S) { return; }
	const FTransform Start = P->GetActorTransform();
	const float StartFov = P->Camera->FieldOfView;
	P->Eye = SelectedSite->GetCellEye(SelectedSector);
	P->EyeYaw = S->AzimuthDeg - 90.f;
	P->EyePitch = -S->TotalTiltDeg();
	P->GlideFrom(Start, StartFov);
}

void AAtlasPlayerController::NextSector()
{
	if (!IsValid(SelectedSite) || SelectedSite->Sectors.Num() == 0) { return; }
	SelectSector(SelectedSite, (SelectedSector + 1) % SelectedSite->Sectors.Num());
}

bool AAtlasPlayerController::IsAntennaView() const
{
	const AAtlasMapPawn* P = MapPawn();
	return P && P->bAntennaView;
}

void AAtlasPlayerController::SetAntennaView(bool bOn)
{
	AAtlasMapPawn* P = MapPawn();
	const FAtlasSector* S = GetSelectedCell();
	if (!P || (bOn && !S) || (!bOn && !P->bAntennaView)) { return; }
	const FTransform Start = P->GetActorTransform();
	const float StartFov = P->Camera->FieldOfView;
	if (IsValid(SelectedSite))
	{
		// PlayerTick hides the site when the camera is near its antenna.
		SelectedSite->SetActorEnableCollision(!bOn);
	}
	if (bOn)
	{
		P->Eye = SelectedSite->GetCellEye(SelectedSector);
		RecenterAntennaView();
	}
	else if (S)
	{
		P->Yaw = S->AzimuthDeg - 90.f;
		P->Pitch = -25.f;
		P->Distance = 100000.0;
		P->Target = SelectedSite->GetActorLocation() + FRotator(0.f, P->Yaw, 0.f).Vector() * 35000.0;
	}
	if (!bOn)
	{
		// What was clicked in the view belongs to the view.
		ClearPoint();
		SelectBuilding(nullptr, INDEX_NONE);
		SelectLandmark(nullptr);
	}
	P->SetAntennaView(bOn);
	P->GlideFrom(Start, StartFov);
}

void AAtlasPlayerController::ClearPoint()
{
	bPoint = bPointCell = bPointMap = bPointBefore = bPointWaiting = false;
	PointSite = nullptr;
	PointServer.Reset();
}

bool AAtlasPlayerController::IsDriveOpen() const { return IsValid(Drive); }

void AAtlasPlayerController::SetDriveOpen(bool bOpen)
{
	if (bOpen == IsDriveOpen()) { return; }
	if (!bOpen) { Drive->Destroy(); Drive = nullptr; return; }
	if (!GetTilePack() || !TilePack->GetRoads() || !TilePack->HasCoverage()) { return; }
	if (IsAntennaView()) { SetAntennaView(false); }
	SelectSite(nullptr);
	ClearPoint();
	TilePack->StopShine();
	Drive = GetWorld()->SpawnActor<AAtlasDriveTest>();
	if (Drive) { Drive->Init(TilePack); }
}

void AAtlasPlayerController::FlyToCar()
{
	AAtlasMapPawn* P = MapPawn();
	if (!P || !Drive || !Drive->HasResult()) { return; }
	P->FlyTo(Drive->PlaceAt(Drive->TimeS), 42000.0, static_cast<float>(Drive->GetRoute()->At(Drive->TimeS).HeadingDeg) - 90.f, -35.f, 1.5f);
}

void AAtlasPlayerController::ShowRoute()
{
	AAtlasMapPawn* P = MapPawn();
	if (!P || !Drive) { return; }
	const FBox Box(Drive->GetSamplePlaces());
	if (Box.IsValid) { P->FlyTo(Box.GetCenter(), FMath::Clamp(Box.GetSize().Size2D() * 1.35, 60000.0, P->MaxDistance), P->Yaw, -60.f, 1.5f); }
}

void AAtlasPlayerController::PlayDrive(bool bOn)
{
	if (!Drive) { return; }
	Drive->SetPlaying(bOn);
	if (Drive->bPlaying && Drive->bFollow) { FlyToCar(); }
}

void AAtlasPlayerController::FollowDrive(bool bOn)
{
	if (!Drive) { return; }
	Drive->bFollow = bOn;
	if (bOn && Drive->bPlaying) { FlyToCar(); }
}

void AAtlasPlayerController::ClickMap(FVector2D Screen)
{
	if (Drive)
	{
		FVector Eye, Way, Ground;
		if (MapPawn() && !MapPawn()->IsFlying() && DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Eye, Way) && TilePack->RaycastTerrain(Eye, Way, Ground))
		{
			const bool bFirst = !Drive->HasRoute();
			if (Drive->AddStop(Ground) && bFirst && Drive->HasRoute()) { ShowRoute(); }
		}
		return;
	}
	if (IsAntennaView()) { ReadLevelAt(Screen); return; }
	FVector Origin, Dir;
	if (!DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Origin, Dir)) { return; }
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AtlasPick), true);
	Params.bReturnFaceIndex = true;
	GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 5.0e7, ECC_Visibility, Params);
	if (AAtlasSite* Site = Cast<AAtlasSite>(Hit.GetActor()))
	{
		const int32 Sector = Site->SectorOfComponent(Hit.GetComponent());
		if (Sector != INDEX_NONE) { SelectSector(Site, Sector); }
		else { SelectSite(Site); }
		return;
	}
	if (GetSelectedCell())
	{
		// A cell is selected: read its level there. A click on the sky leaves the cell.
		const AAtlasMapPawn* P = MapPawn();
		if (P && P->IsFlying()) { return; }
		ReadLevelAt(Screen);
		if (!bPoint) { SelectSite(nullptr); }
		return;
	}
	if (MapPawn() && MapPawn()->IsFlying()) { return; }
	AAtlasBuildingTile* Tile = bPickBuildingsOutside ? Cast<AAtlasBuildingTile>(Hit.GetActor()) : nullptr;
	const int32 Building = Tile ? Tile->FindBuildingAt(Hit.ImpactPoint, Hit.FaceIndex) : INDEX_NONE;
	if (Building != INDEX_NONE) { SelectBuilding(Tile, Building); return; }
	// The site that covers the place shines. An empty place or the sky: the light goes out.
	SelectSite(nullptr);
	ReadLevelAt(Screen);
}

void AAtlasPlayerController::ReadLevelAt(FVector2D Screen)
{
	const AAtlasMapPawn* P = MapPawn();
	FVector Origin, Dir, Ground;
	if (!P || P->IsFlying() || !GetTilePack() || !DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Origin, Dir)) { return; }
	const bool bGround = TilePack->RaycastTerrain(Origin, Dir, Ground);
	// Building or landmark in front of the ground. The sites are ignored: their masts are drawn enlarged.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AtlasPickInView), true);
	Params.bReturnFaceIndex = true;
	for (const AAtlasSite* Site : TilePack->GetSites()) { Params.AddIgnoredActor(Site); }
	FHitResult Hit;
	AAtlasBuildingTile* Tile = nullptr;
	AAtlasLandmark* Landmark = nullptr;
	int32 Building = INDEX_NONE;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 5.0e7, ECC_Visibility, Params)
		&& (!bGround || FVector::Dist(Origin, Hit.ImpactPoint) < FVector::Dist(Origin, Ground) + 100.0))
	{
		Landmark = Cast<AAtlasLandmark>(Hit.GetActor());
		Tile = Cast<AAtlasBuildingTile>(Hit.GetActor());
		if (Tile) { Building = Tile->FindBuildingAt(Hit.ImpactPoint, Hit.FaceIndex); }
	}
	const bool bBuilding = Tile && Building != INDEX_NONE;
	SelectBuilding(bBuilding && GetSelectedCell() ? Tile : nullptr, Building);
	SelectLandmark(Landmark);
	ClearPoint();
	if (!bBuilding && !Landmark && !bGround) { TilePack->StopShine(); return; }   // the sky
	bPoint = true;
	PointWorld = bBuilding || Landmark ? FVector(Hit.ImpactPoint) : Ground;
	UpdatePoint();
	ShinePoint();
}

void AAtlasPlayerController::ShinePoint()
{
	const FAtlasSector* S = GetSelectedCell();
	if (PointServer.IsEmpty()) { TilePack->StopShine(); }
	else if (S && S->Name == PointServer) { TilePack->ShineSite(SelectedSite, SelectedSector); }
	else if (PointSite) { TilePack->ShineSite(PointSite); }
	else { TilePack->ShineCells({PointServer}, PointWorld); }
}

void AAtlasPlayerController::UpdatePoint()
{
	if (!bPoint || !GetTilePack()) { return; }
	AAtlasSite* Server = nullptr;
	const FString Old = PointServer;
	TilePack->ServerAt(PointWorld, PointServer, PointColor, Server);
	PointSite = Server;
	// Another model or antenna: the light moves to the site that covers the place now.
	if (Old != PointServer && TilePack->GetShiningCells().Num() > 0) { ShinePoint(); }
	float Unused = 0;
	FString Name;
	bPointMap = TilePack->LevelsAt(PointWorld, false, PointBestDbm, PointSinrDb, PointBestCell);
	bPointBefore = TilePack->HasNewCoverage() && TilePack->LevelsAt(PointWorld, true, PointBeforeDbm, Unused, Name);
	const FAtlasSector* S = GetSelectedCell();
	bPointCell = S && TilePack->CellRsrpAt(S->Name, PointWorld, PointCellDbm);
	bPointWaiting = S && !bPointCell && TilePack->IsComputing();
}

AAtlasSite* AAtlasPlayerController::GetShownSite(FVector& Place) const
{
	const bool bClicked = bPoint && IsValid(PointSite);
	Place = bClicked ? PointWorld : HoverPlace;
	return bClicked ? PointSite.Get() : IsValid(HoverSite) ? HoverSite.Get() : nullptr;
}

bool AAtlasPlayerController::IsSiteInView(const AAtlasSite& Site, const FVector& Eye, const FRotator& Look, float Fov, float Margin) const
{
	// Scale of the current projection, brought to the wanted field of view.
	const ULocalPlayer* Local = GetLocalPlayer();
	FSceneViewProjectionData View;
	int32 Vx = 0, Vy = 0;
	GetViewportSize(Vx, Vy);
	if (!PlayerCameraManager || !Local || !Local->ViewportClient || Vx <= 0 || !Local->GetProjectionData(Local->ViewportClient->Viewport, View)) { return false; }
	const double Zoom = FMath::Tan(FMath::DegreesToRadians(PlayerCameraManager->GetFOVAngle() / 2)) / FMath::Tan(FMath::DegreesToRadians(Fov / 2));
	const double Kx = View.ProjectionMatrix.M[0][0] * Zoom, Ky = View.ProjectionMatrix.M[1][1] * Zoom;
	const AAtlasHUD* Hud = Cast<AAtlasHUD>(GetHUD());
	for (const double Up : {0.0, Site.MastHeightM * 100.0 * Site.ScaleFrom(Eye)})
	{
		const FVector V = Look.UnrotateVector(Site.GetActorLocation() + FVector(0, 0, Up) - Eye);
		if (V.X <= 1.0) { return false; }
		const FVector2D P(Vx * 0.5 * (1 + V.Y / V.X * Kx), Vy * 0.5 * (1 - V.Z / V.X * Ky));
		if (P.X < Margin || P.Y < Margin || P.X > Vx - Margin || P.Y > Vy - Margin || (Hud && Hud->IsOnPanel(P, FVector2D(Margin, Margin)))) { return false; }
	}
	return true;
}

void AAtlasPlayerController::ShowPlaceAndSite()
{
	AAtlasMapPawn* P = MapPawn();
	FVector Place;
	AAtlasSite* Site = GetShownSite(Place);
	if (!P || !Site || !GetTilePack() || P->IsFlying()) { return; }
	const FTransform Start = P->GetActorTransform();
	const float StartFov = P->Camera->FieldOfView;
	const FVector Back = Start.GetLocation() - Place;
	const float Yaw = AAtlasMapPawn::HeadingTo(Start.GetLocation(), Place);
	const float Down = FMath::Clamp(static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(Back.Z / FMath::Max(Back.Size(), 1.0)))), 25.f, 75.f);
	const double From = FMath::Clamp(Back.Size(), 30000.0, P->MaxDistance);

	double Best = TNumericLimits<double>::Max(), Distance = P->MaxDistance;
	float BestYaw = Yaw, BestPitch = -80.f;
	bool bFound = false;
	for (const float Turn : {0.f, 40.f, -40.f, 80.f, -80.f, 130.f, -130.f, 180.f})   // turns around the place only if it has to
	{
		if (bFound) { break; }
		for (float Pitch = Down; Pitch <= 80.f; Pitch += 8.f)
		{
			for (double D = From; D <= P->MaxDistance; D *= 1.06)
			{
				const double Cost = D * (1.0 + FMath::DegreesToRadians(Pitch - Down));
				if (Cost >= Best) { break; }
				const FRotator Look(-Pitch, Yaw + Turn, 0.f);
				const FVector Eye = Place - Look.Vector() * D;
				double Ground = 0;
				if (TilePack->GroundAltitudeAt(Eye, Ground) && Eye.Z < TilePack->GetActorLocation().Z + (Ground + 60.0) * 100.0) { continue; }
				if (!IsSiteInView(*Site, Eye, Look, 50.f, 50.f)) { continue; }
				Best = Cost;
				Distance = D;
				BestYaw = Look.Yaw;
				BestPitch = Look.Pitch;
				bFound = true;
				break;
			}
		}
	}
	const bool bFromAntenna = P->bAntennaView;
	if (bFromAntenna) { SetAntennaView(false); }
	bPoint = true;   // the place under the mouse is kept, like a click
	PointWorld = Place;
	UpdatePoint();
	ShinePoint();
	if (!bFromAntenna) { P->FlyTo(Place, Distance, BestYaw, BestPitch, 1.8f); return; }
	P->StopFlying();
	P->Target = Place;
	P->Distance = Distance;
	P->Yaw = BestYaw;
	P->Pitch = BestPitch;
	P->GlideFrom(Start, StartFov);
}

void AAtlasPlayerController::RecenterAntennaView()
{
	AAtlasMapPawn* P = MapPawn();
	const FAtlasSector* S = GetSelectedCell();
	if (!P || !S) { return; }
	const FTransform Start = P->GetActorTransform();
	const float StartFov = P->Camera->FieldOfView;
	P->EyeYaw = S->AzimuthDeg - 90.f;
	P->EyePitch = -S->TotalTiltDeg();
	P->EyeZoom = 1.f;
	if (P->bAntennaView) { P->GlideFrom(Start, StartFov); }
}

void AAtlasPlayerController::TurnAntennaView(float DeltaAzimuth, float DeltaTilt)
{
	AAtlasMapPawn* P = MapPawn();
	if (!P || !P->bAntennaView || P->IsFlying()) { return; }
	P->EyeYaw += DeltaAzimuth;
	P->EyePitch -= DeltaTilt;
	P->UpdateCamera();
}

float AAtlasPlayerController::GetViewAzimuth() const
{
	const AAtlasMapPawn* P = MapPawn();
	return P ? FMath::Fmod(FMath::Fmod(P->EyeYaw + 90.f, 360.f) + 360.f, 360.f) : 0.f;
}

float AAtlasPlayerController::GetViewTilt() const
{
	const AAtlasMapPawn* P = MapPawn();
	return P ? -P->EyePitch : 0.f;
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

	const bool bAntenna = P->bAntennaView;
	const float DegPerPixel = P->Camera->FieldOfView / 1600.f;
	if (WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		PressMouse = Mouse;
		bDragged = false;
		AAtlasHUD* Hud = Cast<AAtlasHUD>(GetHUD());
		bOnButton = Hud && Hud->ClickAt(Mouse);
	}
	if (!bOnButton && IsInputKeyDown(EKeys::LeftMouseButton) && !Delta.IsNearlyZero())
	{
		if (FVector2D::Distance(Mouse, PressMouse) > 4.f) { bDragged = true; }
		if (bDragged && bAntenna) { TurnAntennaView(-Delta.X * DegPerPixel, -Delta.Y * DegPerPixel); }
		else if (bDragged) { P->StopFlying(); P->Pan(-Delta.X * PanPerPixel, Delta.Y * PanPerPixel); if (Drive) { Drive->bFollow = false; } }
	}
	if (WasInputKeyJustReleased(EKeys::LeftMouseButton) && !bDragged && !bOnButton) { ClickMap(Mouse); }
	if (IsInputKeyDown(EKeys::RightMouseButton) && !Delta.IsNearlyZero())
	{
		if (!bAntenna) { P->StopFlying(); }
		if (bAntenna) { TurnAntennaView(-Delta.X * DegPerPixel, -Delta.Y * DegPerPixel); }
		else { P->Orbit(Delta.X * 0.25f, -Delta.Y * 0.25f); }
	}

	float Wheel = GetInputAnalogKeyState(EKeys::MouseWheelAxis);
	if (FMath::IsNearlyZero(Wheel))
	{
		if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Wheel = 1.f; }
		else if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Wheel = -1.f; }
	}
	if (!FMath::IsNearlyZero(Wheel))
	{
		if (!bAntenna) { P->StopFlying(); }
		if (bAntenna) { P->EyeZoom *= Wheel > 0 ? 1.15f : 1.f / 1.15f; P->UpdateCamera(); }
		else { P->Zoom(Wheel > 0 ? 0.85f : 1.f / 0.85f); }
	}

	// Keyboard
	if (WasInputKeyJustPressed(EKeys::T)) { SetDriveOpen(!IsDriveOpen()); }
	if (Drive && WasInputKeyJustPressed(EKeys::SpaceBar)) { PlayDrive(!Drive->bPlaying); }
	if (!Drive && WasInputKeyJustPressed(EKeys::V)) { SetAntennaView(!P->bAntennaView); }
	if (!Drive && WasInputKeyJustPressed(EKeys::N)) { NextSector(); }
	auto Move = [this, P, DeltaTime, PanPerPixel](float Right, float Forward)
	{
		if (P->bAntennaView) { TurnAntennaView(Right * 25.f * DeltaTime / P->EyeZoom, -Forward * 15.f * DeltaTime / P->EyeZoom); return; }
		P->StopFlying();
		if (Drive) { Drive->bFollow = false; }
		P->Pan(Right * PanPerPixel * 600.f * DeltaTime, Forward * PanPerPixel * 600.f * DeltaTime);
	};
	if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) { Move(0, 1); }
	if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) { Move(0, -1); }
	if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) { Move(1, 0); }
	if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) { Move(-1, 0); }
	if (IsInputKeyDown(EKeys::Q)) { P->StopFlying(); P->Orbit(-60.f * DeltaTime, 0); }
	if (IsInputKeyDown(EKeys::E)) { P->StopFlying(); P->Orbit(60.f * DeltaTime, 0); }
	if (WasInputKeyJustPressed(EKeys::Home)) { GoHome(); }
	if (Pack && WasInputKeyJustPressed(EKeys::C)) { Pack->CycleCoverageLayer(); }
	if (Pack && WasInputKeyJustPressed(EKeys::M)) { Pack->NextModel(); }
	if (Pack && WasInputKeyJustPressed(EKeys::R)) { Pack->SetRoadsVisible(!Pack->AreRoadsVisible()); }
	if (Pack && WasInputKeyJustPressed(EKeys::B))
	{
		Pack->SetBuildingsVisible(!Pack->AreBuildingsVisible());
		if (!Pack->AreBuildingsVisible()) { SelectBuilding(nullptr, INDEX_NONE); }
	}

	if (Drive)
	{
		Drive->Step(DeltaTime, P->IsFlying(), P->GetActorLocation());
		if (Drive->bPlaying && Drive->bFollow && !P->IsFlying()) { P->Target = Drive->GetActorLocation(); P->UpdateCamera(); }
	}
	// Keep the orbit target on the ground.
	if (P->IsFlying()) { P->AdvanceFlight(DeltaTime); }
	else if (Pack && !P->bAntennaView)
	{
		double Ground = 0;
		if (Pack->GroundAltitudeAt(P->Target, Ground))
		{
			const double Wanted = Pack->GetActorLocation().Z + Ground * 100.0;
			P->Target.Z = FMath::FInterpTo(P->Target.Z, Wanted, DeltaTime, 6.f);
			P->UpdateCamera();
		}
	}
	// New calculation: refresh the figures of the cell.
	if (Pack && Pack->GetCoverageVersion() != SeenCoverageVersion)
	{
		SeenCoverageVersion = Pack->GetCoverageVersion();
		if (const FAtlasSector* S = GetSelectedCell()) { bServedKnown = Pack->ServedArea(S->Name, ServedKm2, ServedRsrpDbm); }
		UpdatePoint();
	}
	if (bPointWaiting && Pack && !Pack->IsComputing()) { UpdatePoint(); }
	// Real size when the camera is close; hidden once the camera takes the place of the antenna.
	if (Pack) { for (AAtlasSite* Site : Pack->GetSites()) { if (IsValid(Site)) { Site->ScaleForCamera(P->GetActorLocation()); } } }
	if (IsValid(SelectedSite))
	{
		const bool bNear = FVector::Dist(P->GetActorLocation(), SelectedSite->GetAntennaWorld()) < 800.0;
		SelectedSite->SetActorHiddenInGame(bNear && (P->bAntennaView || P->IsFlying()));
	}
	UpdateHover();
}

bool AAtlasPlayerController::GetMouse(FVector2D& Screen) const
{
	if (TestMouse.X >= 0) { Screen = TestMouse; return true; }
	float X = 0, Y = 0;
	if (!GetMousePosition(X, Y)) { return false; }
	Screen = FVector2D(X, Y);
	return true;
}

void AAtlasPlayerController::UpdateHover()
{
	bHoverValid = bHoverLabel = false;
	AAtlasTilePack* Pack = GetTilePack();
	const AAtlasMapPawn* P = MapPawn();
	FVector2D Mouse(-1, -1);
	const bool bMouse = GetMouse(Mouse);
	const AAtlasHUD* Hud = Cast<AAtlasHUD>(GetHUD());
	const bool bOnArrow = Hud && Hud->IsOnArrow(Mouse);   // going to the arrow must not make it disappear
	if (!bOnArrow) { HoverSite = nullptr; HoverServer.Reset(); }
	if (!Pack || !Pack->IsLoaded() || !bMouse) { return; }
	FVector Origin, Dir, Hit;
	if (!DeprojectScreenPositionToWorld(Mouse.X, Mouse.Y, Origin, Dir) || !Pack->RaycastTerrain(Origin, Dir, Hit)) { return; }
	HoverWorld = Hit;
	Pack->WorldToGeo(Hit, HoverLatitude, HoverLongitude, HoverAltitudeM);
	Pack->WorldToUtm(Hit, HoverEasting, HoverNorthing);
	HoverClutter = Pack->ClutterAt(Hit);
	HoverCoverage = Pack->CoverageTextAt(Hit);
	bHoverValid = true;
	const bool bBusy = !P || P->IsFlying() || IsInputKeyDown(EKeys::LeftMouseButton) || IsInputKeyDown(EKeys::RightMouseButton);
	if (Drive || bOnArrow || bBusy || !Pack->GetActiveCoverage() || (Hud && Hud->IsOnPanel(Mouse, FVector2D::ZeroVector))) { return; }
	AAtlasSite* Server = nullptr;
	bHoverLabel = Pack->ServerAt(Hit, HoverServer, HoverColor, Server);
	HoverSite = Server;
	HoverPlace = Hit;
}
