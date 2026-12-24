// AtlasScape - HUD
#include "AtlasHUD.h"

#include "AtlasPlayerController.h"
#include "AtlasSite.h"
#include "AtlasBuildingTile.h"
#include "AtlasLandmark.h"
#include "AtlasMapPawn.h"
#include "AtlasTilePack.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"

void AAtlasHUD::DrawPanel(float X, float Y, const TArray<FString>& Lines, const FLinearColor& Background)
{
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!Font || Lines.Num() == 0) { return; }
	float W = 0, H = 0, LineH = 0;
	for (const FString& L : Lines)
	{
		float Lw = 0, Lh = 0;
		GetTextSize(L, Lw, Lh, Font, TextScale);
		W = FMath::Max(W, Lw);
		LineH = FMath::Max(LineH, Lh);
	}
	H = LineH * Lines.Num();
	const float Pad = 8.f;
	if (Y < 0) { Y = Canvas->ClipY - H - 2 * Pad + Y; }   // negative Y: from the bottom
	if (X < 0) { X = Canvas->ClipX - W - 2 * Pad + X; }   // negative X: from the right
	DrawRect(Background, X, Y, W + 2 * Pad, H + 2 * Pad);
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		DrawText(Lines[i], FLinearColor::White, X + Pad, Y + Pad + i * LineH, Font, TextScale);
	}
}

void AAtlasHUD::DrawCoverageLegend(float X, float Y, const FAtlasCoverageLayer& Layer)
{
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!Font) { return; }
	const TArray<const FAtlasCoverageEntry*> Entries = Layer.LegendEntries();
	const int32 MaxLines = 16;
	const int32 Shown = FMath::Min(Entries.Num(), MaxLines);
	const FString Note = TEXT("Modele non calibre");
	const FString More = FString::Printf(TEXT("... et %d autres"), Entries.Num() - Shown);
	float W = 0, LineH = 0;
	auto Measure = [&](const FString& Text, float Indent)
	{
		float Lw = 0, Lh = 0;
		GetTextSize(Text, Lw, Lh, Font, TextScale);
		W = FMath::Max(W, Lw + Indent);
		LineH = FMath::Max(LineH, Lh);
	};
	Measure(Layer.Label, 0);
	Measure(Note, 0);
	Measure(More, 0);
	const float Pad = 8.f, Swatch = LineH + 6.f;
	for (int32 i = 0; i < Shown; ++i) { Measure(Entries[i]->Label, Swatch); }
	const int32 Lines = Shown + 2 + (Entries.Num() > Shown ? 1 : 0);
	DrawRect(FLinearColor(0.02f, 0.05f, 0.1f, 0.75f), X, Y, W + 2 * Pad, Lines * LineH + 2 * Pad);
	float Ly = Y + Pad;
	DrawText(Layer.Label, FLinearColor::White, X + Pad, Ly, Font, TextScale);
	for (int32 i = 0; i < Shown; ++i)
	{
		Ly += LineH;
		DrawRect(FLinearColor::FromSRGBColor(Entries[i]->Color), X + Pad, Ly + 1, LineH, LineH - 2);
		DrawText(Entries[i]->Label, FLinearColor::White, X + Pad + Swatch, Ly, Font, TextScale);
	}
	if (Entries.Num() > Shown) { Ly += LineH; DrawText(More, FLinearColor::White, X + Pad, Ly, Font, TextScale); }
	DrawText(Note, FLinearColor(1, 1, 1, 0.7f), X + Pad, Ly + LineH, Font, TextScale);
}

bool AAtlasHUD::ClickAt(FVector2D Mouse)
{
	// Last drawn = on top. The action may change the list, so it runs on a copy.
	for (int32 i = Buttons.Num() - 1; i >= 0; --i)
	{
		if (!Buttons[i].Box.IsInside(Mouse)) { continue; }
		const TFunction<void()> Run = Buttons[i].Run;
		if (Run) { Run(); }
		return true;
	}
	return false;
}

bool AAtlasHUD::FindButton(const FString& Text, FVector2D& Center) const
{
	const FButton* B = Buttons.FindByPredicate([&Text](const FButton& X) { return X.Run && X.Text == Text; });
	if (B) { Center = B->Box.GetCenter(); }
	return B != nullptr;
}

float AAtlasHUD::LineHeight() const
{
	float W = 0, H = 0;
	GetTextSize(TEXT("Ag"), W, H, GEngine ? GEngine->GetSmallFont() : nullptr, TextScale);
	return H;
}

float AAtlasHUD::DrawButton(float X, float Y, const FString& Text, bool bOn, TFunction<void()> Run, float MinWidth)
{
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	float W = 0, H = 0;
	GetTextSize(Text, W, H, Font, TextScale);
	const float Bw = FMath::Max(W + 14.f, MinWidth), Bh = LineHeight() + 8.f;
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + Bw, Y + Bh));
	float Mx = 0, My = 0;
	const bool bHover = GetOwningPlayerController() && GetOwningPlayerController()->GetMousePosition(Mx, My) && Box.IsInside(FVector2D(Mx, My));
	DrawRect(bOn ? FLinearColor(1.f, 0.36f, 0.05f, 0.95f) : bHover ? FLinearColor(0.12f, 0.3f, 0.5f, 0.95f) : FLinearColor(0.05f, 0.12f, 0.22f, 0.9f), X, Y, Bw, Bh);
	DrawText(Text, FLinearColor::White, X + 7.f, Y + 4.f, Font, TextScale);
	Buttons.Add({Box, Text, MoveTemp(Run)});
	return Bw;
}

// Sites, then the cells of the selected site by band.
void AAtlasHUD::DrawPicker(AAtlasPlayerController& PC, AAtlasTilePack& Pack)
{
	const TArray<AAtlasSite*> Sites = Pack.GetSites();
	if (Sites.Num() == 0) { return; }
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float Row = LineHeight() + 12.f, W = 380.f * TextScale, X = Canvas->ClipX - W - 12.f, Pad = 8.f;
	const int32 PerPage = 8, Pages = FMath::DivideAndRoundUp(Sites.Num(), PerPage);
	SitePage = FMath::Clamp(SitePage, 0, Pages - 1);
	const int32 First = SitePage * PerPage, Last = FMath::Min(First + PerPage, Sites.Num());

	// Bands of the selected site, in file order.
	TArray<FString> Bands;
	AAtlasSite* Sel = IsValid(PC.SelectedSite) ? PC.SelectedSite.Get() : nullptr;
	if (Sel) { for (const FAtlasSector& S : Sel->Sectors) { Bands.AddUnique(S.BandLabel()); } }

	// Layout first (cells wrap), to know the height of the panel.
	struct FCell { float X, Y; int32 Index; };
	TArray<FCell> Cells;
	TArray<float> BandY;
	float Y = 92.f * TextScale + Pad;
	const float Top = Y - Pad;
	Y += Row * (Last - First + 1);
	const float CellLeft = X + Pad + 60.f * TextScale;
	for (const FString& Band : Bands)
	{
		BandY.Add(Y);
		float Cx = CellLeft;
		for (int32 i = 0; i < Sel->Sectors.Num(); ++i)
		{
			if (Sel->Sectors[i].BandLabel() != Band) { continue; }
			float Tw = 0, Th = 0;
			GetTextSize(Sel->Sectors[i].Name, Tw, Th, Font, TextScale);
			if (Cx > CellLeft && Cx + Tw + 14.f > X + W - Pad) { Cx = CellLeft; Y += Row; }
			Cells.Add({Cx, Y, i});
			Cx += Tw + 20.f;
		}
		Y += Row;
	}
	const bool bCell = PC.GetSelectedCell() != nullptr;
	if (bCell) { Y += Row; }
	Y += Row;   // check box
	const FBox2D Panel(FVector2D(X, Top), FVector2D(X + W, Y + Pad));
	DrawRect(FLinearColor(0.02f, 0.05f, 0.1f, 0.75f), X, Top, W, Y + Pad - Top);
	Buttons.Add({Panel, FString(), nullptr});   // clicks on the panel do not reach the map

	TWeakObjectPtr<AAtlasPlayerController> WeakPC(&PC);
	float Ry = Top + Pad;
	DrawText(TEXT("Sites et cellules"), FLinearColor::White, X + Pad, Ry + 4.f, Font, TextScale);
	if (Pages > 1)
	{
		DrawButton(X + W - 80.f, Ry, TEXT("<"), false, [this]() { --SitePage; });
		DrawButton(X + W - 40.f, Ry, TEXT(">"), false, [this]() { ++SitePage; });
	}
	Ry += Row;
	for (int32 i = First; i < Last; ++i, Ry += Row)
	{
		TWeakObjectPtr<AAtlasSite> S(Sites[i]);
		const FString Name = Sites[i]->DisplayName.IsEmpty() ? Sites[i]->SiteId : Sites[i]->SiteId + TEXT("  ") + Sites[i]->DisplayName;
		DrawButton(X + Pad, Ry, Name, Sites[i] == Sel, [WeakPC, S]() { if (WeakPC.IsValid() && S.IsValid()) { WeakPC->SelectSite(S.Get()); } }, W - 2 * Pad);
	}
	for (int32 b = 0; b < Bands.Num(); ++b) { DrawText(Bands[b], FLinearColor(1, 1, 1, 0.8f), X + Pad, BandY[b] + 4.f, Font, TextScale); }
	TWeakObjectPtr<AAtlasSite> WeakSel(Sel);
	for (const FCell& C : Cells)
	{
		const int32 Index = C.Index;
		DrawButton(C.X, C.Y, Sel->Sectors[Index].Name, PC.SelectedSector == Index,
			[WeakPC, WeakSel, Index]() { if (WeakPC.IsValid() && WeakSel.IsValid()) { WeakPC->SelectSector(WeakSel.Get(), Index); } });
	}
	if (bCell)
	{
		const bool bOn = PC.IsAntennaView();
		DrawButton(X + Pad, Y - 2 * Row, bOn ? TEXT("Quitter la vue antenne (V)") : TEXT("Voir depuis l'antenne (V)"), true,
			[WeakPC, bOn]() { if (WeakPC.IsValid()) { WeakPC->SetAntennaView(!bOn); } }, W - 2 * Pad);
	}

	// Check box: how the camera moves to another site.
	const float Side = LineHeight(), Cy = Y - Row + 4.f;
	const FString Label = TEXT("Survol entre les sites");
	DrawRect(FLinearColor::White, X + Pad, Cy, Side, Side);
	DrawRect(FLinearColor(0.05f, 0.12f, 0.22f, 1.f), X + Pad + 1.5f, Cy + 1.5f, Side - 3.f, Side - 3.f);
	if (PC.bOverflight)
	{
		const FLinearColor Tick(1.f, 0.36f, 0.05f, 1.f);
		DrawLine(X + Pad + Side * 0.22f, Cy + Side * 0.52f, X + Pad + Side * 0.43f, Cy + Side * 0.74f, Tick, 2.5f);
		DrawLine(X + Pad + Side * 0.43f, Cy + Side * 0.74f, X + Pad + Side * 0.8f, Cy + Side * 0.26f, Tick, 2.5f);
	}
	DrawText(Label, FLinearColor::White, X + Pad + Side + 8.f, Cy, Font, TextScale);
	Buttons.Add({FBox2D(FVector2D(X + Pad, Y - Row), FVector2D(X + W - Pad, Y)), Label,
		[WeakPC]() { if (WeakPC.IsValid()) { WeakPC->bOverflight = !WeakPC->bOverflight; } }});
}

// Antenna view: levels computed at the point clicked.
void AAtlasHUD::DrawPoint(AAtlasPlayerController& PC)
{
	const FAtlasSector* S = PC.GetSelectedCell();
	FVector2D P;
	if (!PC.bPoint || !S || !PC.ProjectWorldLocationToScreen(PC.PointWorld, P)) { return; }
	const FLinearColor Accent(1.f, 0.36f, 0.05f, 1.f);
	for (int32 i = 0; i < 24; ++i)
	{
		const float A0 = i * UE_TWO_PI / 24, A1 = (i + 1) * UE_TWO_PI / 24;
		DrawLine(P.X + 9 * FMath::Cos(A0), P.Y + 9 * FMath::Sin(A0), P.X + 9 * FMath::Cos(A1), P.Y + 9 * FMath::Sin(A1), Accent, 2.5f);
	}
	DrawRect(Accent, P.X - 2, P.Y - 2, 4, 4);

	TArray<FString> Lines;
	if (PC.bPointCell) { Lines.Add(FString::Printf(TEXT("%s : RSRP predit %.1f dBm"), *S->Name, PC.PointCellDbm)); }
	else if (PC.GetTilePack() && PC.GetTilePack()->IsComputing()) { Lines.Add(S->Name + TEXT(" : calcul...")); }
	else { Lines.Add(S->Name + TEXT(" : RSRP non calcule ici")); }
	if (!PC.bPointMap) { Lines.Add(TEXT("Carte : pas de service calcule ici")); }
	else
	{
		if (PC.PointBestCell == S->Name) { Lines.Add(TEXT("C'est la meilleure cellule ici")); }
		else { Lines.Add(FString::Printf(TEXT("Meilleure cellule %s : %.1f dBm"), *PC.PointBestCell, PC.PointBestDbm)); }
		if (PC.bPointBefore) { Lines.Add(FString::Printf(TEXT("Carte avant %.1f -> apres %.1f dBm"), PC.PointBeforeDbm, PC.PointBestDbm)); }
		Lines.Add(FString::Printf(TEXT("SINR %.1f dB"), PC.PointSinrDb));
	}
	const FVector D = PC.PointWorld - PC.SelectedSite->GetAntennaWorld();
	const double Az = FMath::RadiansToDegrees(FMath::Atan2(D.X, -D.Y));
	Lines.Add(FString::Printf(TEXT("Distance %.0f m   ecart d'azimut %+.0f"), FVector2D(D.X, D.Y).Size() / 100.0, FMath::FindDeltaAngleDegrees(static_cast<double>(S->AzimuthDeg), Az)));

	// Beside the point, always inside the screen.
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	float W = 0;
	for (const FString& L : Lines) { float Lw = 0, Lh = 0; GetTextSize(L, Lw, Lh, Font, TextScale); W = FMath::Max(W, Lw + 16.f); }
	const float H = Lines.Num() * LineHeight() + 16.f;
	const float X = P.X + 18 + W < Canvas->ClipX ? P.X + 18 : P.X - 18 - W;
	DrawPanel(FMath::Max(X, 4.f), FMath::Clamp(P.Y - H - 10.f, 4.f, FMath::Max(4.f, Canvas->ClipY - H - 4.f)), Lines, FLinearColor(0.02f, 0.05f, 0.1f, 0.9f));
}

// Antenna view: main lobe of the cell.
void AAtlasHUD::DrawLobe(AAtlasPlayerController& PC)
{
	const FAtlasSector* S = PC.GetSelectedCell();
	const AAtlasMapPawn* Pawn = Cast<AAtlasMapPawn>(PC.GetPawn());
	if (!S || !PC.PlayerCameraManager || !Pawn || Pawn->IsFlying()) { return; }
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const FLinearColor Accent(1.f, 0.36f, 0.05f, 1.f);
	const FVector Eye = PC.PlayerCameraManager->GetCameraLocation();
	const float Yaw = S->AzimuthDeg - 90.f, Pitch = -S->TotalTiltDeg();
	FVector2D Prev = FVector2D::ZeroVector;
	bool bPrev = false;
	// Outline of the -3 dB lobe: 65 deg x 10 deg.
	for (int32 i = 0; i <= 80; ++i)
	{
		const float T = (i % 80) / 20.f;
		const int32 Side = static_cast<int32>(T);
		const float K = T - Side;
		const float Dx = Side == 0 ? -1 + 2 * K : Side == 1 ? 1 : Side == 2 ? 1 - 2 * K : -1;
		const float Dy = Side == 0 ? 1 : Side == 1 ? 1 - 2 * K : Side == 2 ? -1 : -1 + 2 * K;
		FVector2D P;
		const bool bOk = PC.ProjectWorldLocationToScreen(Eye + FRotator(Pitch + 5.f * Dy, Yaw + 32.5f * Dx, 0.f).Vector() * 100000.0, P);
		if (bOk && bPrev) { DrawLine(Prev.X, Prev.Y, P.X, P.Y, Accent, 2.f); }
		if (i == 0 && bOk) { DrawText(TEXT("Lobe principal 65 x 10 deg"), Accent, P.X, P.Y - LineHeight() - 4.f, Font, TextScale); }
		Prev = P;
		bPrev = bOk;
	}
}

// Settings of the selected cell: azimuth, tilt, before / after.
void AAtlasHUD::DrawAntennaBar(AAtlasPlayerController& PC, AAtlasTilePack& Pack)
{
	const FAtlasSector* S = PC.GetSelectedCell();
	if (!S) { return; }
	const bool bAntenna = PC.IsAntennaView(), bCan = Pack.CanCompute(S->Name), bNew = Pack.HasNewCoverage();
	if (!bCan && !bAntenna) { return; }
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;

	TArray<FString> Lines;
	auto Change = [](float Before, float After, bool bDecimal) -> FString
	{
		auto Show = [bDecimal](float V) { return bDecimal ? FString::Printf(TEXT("%.1f"), V) : FString::Printf(TEXT("%.0f"), V); };
		return Before == After ? Show(After) : Show(Before) + TEXT(" -> ") + Show(After);
	};
	Lines.Add(FString::Printf(TEXT("%s    azimut %s    tilt %s"), *S->Name, *Change(S->BaseAzimuthDeg, S->AzimuthDeg, false),
		*Change(S->BaseMechTiltDeg + S->BaseElecTiltDeg, S->TotalTiltDeg(), true)));
	float Cell0 = 0, Cell1 = 0, Map0 = 0, Map1 = 0;
	if (!bCan) { Lines.Add(TEXT("Pas de recalcul pour cette bande")); }
	else if (!Pack.GetComputeError().IsEmpty()) { Lines.Add(TEXT("Recalcul impossible : ") + Pack.GetComputeError()); }
	else if (bNew && Pack.CompareAreas(S->Name, Cell0, Cell1, Map0, Map1))
	{
		Lines.Add(FString::Printf(TEXT("Zone de la cellule %.1f -> %.1f km2    Carte >= -115 dBm %.1f -> %.1f km2"), Cell0, Cell1, Map0, Map1));
	}
	else { Lines.Add(TEXT("Changer l'azimut ou le tilt pour recalculer la couverture")); }
	const bool bUnsaved = Pack.HasUnsavedAntennas();
	if (!Pack.GetSaveError().IsEmpty()) { Lines.Add(TEXT("Enregistrement impossible : ") + Pack.GetSaveError()); }
	else if (bUnsaved) { Lines.Add(TEXT("Reglages non enregistres")); }
	else if (S->IsChanged()) { Lines.Add(TEXT("Reglages enregistres")); }
	if (Pack.IsComputing() && (bNew || S->IsChanged())) { Lines[0] += TEXT("    calcul..."); }

	TWeakObjectPtr<AAtlasPlayerController> Weak(&PC);
	TWeakObjectPtr<AAtlasTilePack> WeakPack(&Pack);
	auto Turn = [Weak](float A, float T) { return [Weak, A, T]() { if (Weak.IsValid()) { Weak->ChangeCellAntenna(A, T); } }; };
	auto Show = [WeakPack](EAtlasCompare M) { return [WeakPack, M]() { if (WeakPack.IsValid()) { WeakPack->SetCompare(M); } }; };
	struct FItem { FString Text; bool bOn; TFunction<void()> Run; };
	TArray<TArray<FItem>> Rows;
	if (bCan)
	{
		Rows.Add({{TEXT("Azimut -5"), false, Turn(-5, 0)}, {TEXT("Azimut -1"), false, Turn(-1, 0)}, {TEXT("Azimut +1"), false, Turn(1, 0)},
			{TEXT("Azimut +5"), false, Turn(5, 0)}, {TEXT("Tilt -1"), false, Turn(0, -1)}, {TEXT("Tilt +1"), false, Turn(0, 1)}});
	}
	TArray<FItem> Second;
	if (bNew)
	{
		const EAtlasCompare M = Pack.GetCompare();
		Second.Add({TEXT("Avant"), M == EAtlasCompare::Before, Show(EAtlasCompare::Before)});
		Second.Add({TEXT("Apres"), M == EAtlasCompare::After, Show(EAtlasCompare::After)});
		Second.Add({TEXT("Ecart"), M == EAtlasCompare::Difference, Show(EAtlasCompare::Difference)});
	}
	if (S->IsChanged()) { Second.Add({TEXT("Annuler"), false, [Weak]() { if (Weak.IsValid()) { Weak->ResetCellAntenna(); } }}); }
	if (bUnsaved) { Second.Add({TEXT("Enregistrer"), false, [WeakPack]() { if (WeakPack.IsValid()) { WeakPack->SaveAntennas(); } }}); }
	if (bAntenna)
	{
		if (bCan) { Second.Add({TEXT("Viser ici"), false, [Weak]() { if (Weak.IsValid()) { Weak->AimCellAtView(); } }}); }
		Second.Add({TEXT("Recentrer"), false, [Weak]() { if (Weak.IsValid()) { Weak->RecenterAntennaView(); } }});
		Second.Add({TEXT("Quitter"), false, [Weak]() { if (Weak.IsValid()) { Weak->SetAntennaView(false); } }});
	}
	if (Second.Num() > 0) { Rows.Add(MoveTemp(Second)); }

	// Size, then drawing from the bottom of the screen.
	const float Gap = 6.f, Pad = 10.f, Lh = LineHeight(), Row = Lh + 8.f + Gap;
	auto Width = [&](const FString& T) { float Tw = 0, Th = 0; GetTextSize(T, Tw, Th, Font, TextScale); return Tw; };
	auto RowWidth = [&](const TArray<FItem>& R) { float Sum = -Gap; for (const FItem& I : R) { Sum += Width(I.Text) + 14.f + Gap; } return Sum; };
	float W = 0;
	for (const FString& L : Lines) { W = FMath::Max(W, Width(L)); }
	for (const TArray<FItem>& R : Rows) { W = FMath::Max(W, RowWidth(R)); }
	const float H = Lines.Num() * (Lh + 2.f) + Rows.Num() * Row + 4.f, X = (Canvas->ClipX - W) / 2;
	float Y = Canvas->ClipY - H - Pad - 40.f;
	Buttons.Add({FBox2D(FVector2D(X - Pad, Y - Pad), FVector2D(X + W + Pad, Y + H + Pad)), FString(), nullptr});
	DrawRect(FLinearColor(0.02f, 0.05f, 0.1f, 0.8f), X - Pad, Y - Pad, W + 2 * Pad, H + 2 * Pad);
	for (const FString& L : Lines) { DrawText(L, FLinearColor::White, X + (W - Width(L)) / 2, Y, Font, TextScale); Y += Lh + 2.f; }
	Y += 6.f;
	for (TArray<FItem>& R : Rows)
	{
		float Bx = X + (W - RowWidth(R)) / 2;
		for (FItem& I : R) { Bx += DrawButton(Bx, Y, I.Text, I.bOn, MoveTemp(I.Run)) + Gap; }
		Y += Row;
	}
}

// 65 deg beam of the selected cell, drawn on the ground up to 1.5 km.
void AAtlasHUD::DrawBeam(AAtlasPlayerController& PC, AAtlasTilePack& Pack)
{
	const FAtlasSector* S = PC.GetSelectedCell();
	if (!S) { return; }
	const FVector Base = PC.SelectedSite->GetActorLocation();
	FVector2D Prev = FVector2D::ZeroVector;
	bool bPrev = false;
	auto Add = [&](double DistM, float Az)
	{
		FVector P = Base + FRotator(0.f, Az - 90.f, 0.f).Vector() * DistM * 100.0;
		double Alt = 0;
		if (Pack.GroundAltitudeAt(P, Alt)) { P.Z = Pack.GetActorLocation().Z + Alt * 100.0 + 400.0; }
		FVector2D Screen;
		const bool bOk = PC.ProjectWorldLocationToScreen(P, Screen);
		if (bOk && bPrev) { DrawLine(Prev.X, Prev.Y, Screen.X, Screen.Y, FLinearColor(0.1f, 0.6f, 1.f), 2.f); }
		Prev = Screen;
		bPrev = bOk;
	};
	for (int32 D = 0; D < 1500; D += 75) { Add(D, S->AzimuthDeg - 32.5f); }
	for (float A = -32.5f; A <= 32.5f; A += 2.5f) { Add(1500, S->AzimuthDeg + A); }
	for (int32 D = 1500; D >= 0; D -= 75) { Add(D, S->AzimuthDeg + 32.5f); }
}

void AAtlasHUD::DrawHUD()
{
	Super::DrawHUD();
	Buttons.Reset();
	AAtlasPlayerController* PC = Cast<AAtlasPlayerController>(GetOwningPlayerController());
	AAtlasTilePack* Pack = PC ? PC->GetTilePack() : nullptr;
	const FLinearColor Dark(0.02f, 0.05f, 0.1f, 0.75f);
	const FLinearColor Accent(1.f, 0.36f, 0.05f, 0.9f);

	// Title + status
	TArray<FString> Top = {TEXT("AtlasScape")};
	if (!Pack) { Top.Add(TEXT("Aucun AtlasTilePack dans le niveau")); }
	else if (!Pack->IsLoaded()) { Top.Add(FString::Printf(TEXT("%s  (%.0f %%)"), *Pack->GetStatus(), Pack->GetLoadProgress() * 100.f)); }
	else { Top.Add(Pack->GetStatus()); }
	DrawPanel(12, 12, Top, Dark);
	const FAtlasCoverageLayer* Coverage = Pack ? Pack->GetActiveCoverage() : nullptr;
	if (Coverage) { DrawCoverageLegend(12, 72 * TextScale, *Coverage); }

	// Under the mouse
	TArray<FString> Hover;
	if (PC && PC->bHoverValid && Pack)
	{
		Hover.Add(FString::Printf(TEXT("Latitude   %.6f"), PC->HoverLatitude));
		Hover.Add(FString::Printf(TEXT("Longitude  %.6f"), PC->HoverLongitude));
		Hover.Add(FString::Printf(TEXT("Altitude   %.1f m"), PC->HoverAltitudeM));
		Hover.Add(FString::Printf(TEXT("Clutter    %s (%d)"), *Pack->ClutterName(PC->HoverClutter), PC->HoverClutter));
		Hover.Add(FString::Printf(TEXT("UTM %d%s   %.0f E  %.0f N"), Pack->UtmZone, Pack->bUtmNorth ? TEXT("N") : TEXT("S"),
			PC->HoverEasting, PC->HoverNorthing));
		if (Coverage) { Hover.Add(FString::Printf(TEXT("%s   %s"), *Coverage->Label, *PC->HoverCoverage)); }
	}
	else
	{
		Hover.Add(TEXT("Survolez la carte pour lire les coordonnees"));
	}
	DrawPanel(12, -40, Hover, Dark);

	// Selected site
	float Bottom = -40.f;   // the next panel goes above
	if (PC && PC->SelectedSite)
	{
		const AAtlasSite* S = PC->SelectedSite;
		TArray<FString> Info;
		Info.Add(FString::Printf(TEXT("Site %s"), *S->SiteId));
		Info.Add(FString::Printf(TEXT("%.5f, %.5f   sol %.0f m   mat %.0f m"), S->Latitude, S->Longitude, S->GroundAltitudeM, S->MastHeightM));
		if (const FAtlasSector* Sec = PC->GetSelectedCell())
		{
			Info[0] = FString::Printf(TEXT("Cellule %s   site %s"), *Sec->Name, *S->SiteId);
			Info.Add(FString::Printf(TEXT("Bande %s   %.1f MHz"), *Sec->BandLabel(), Sec->FreqMHz) + (Sec->Pci >= 0 ? FString::Printf(TEXT("   PCI %d"), Sec->Pci) : FString()));
			Info.Add(FString::Printf(TEXT("Azimut %.0f   tilt %.1f meca + %.1f elec"), Sec->AzimuthDeg, Sec->MechTiltDeg, Sec->ElecTiltDeg));
			Info.Add(PC->bServedKnown ? FString::Printf(TEXT("Zone servie %.1f km2   RSRP moyen %.1f dBm (calcul)"), PC->ServedKm2, PC->ServedRsrpDbm)
				: FString(TEXT("Couverture non calculee pour cette bande")));
			if (PC->bHoverValid)
			{
				const FVector D = PC->HoverWorld - S->GetAntennaWorld();
				const double Dist = FVector2D(D.X, D.Y).Size() / 100.0;
				const double Az = FMath::RadiansToDegrees(FMath::Atan2(D.X, -D.Y));
				Info.Add(FString::Printf(TEXT("Souris : %.0f m, ecart d'azimut %+.0f"), Dist, FMath::FindDeltaAngleDegrees(static_cast<double>(Sec->AzimuthDeg), Az)));
			}
		}
		else { Info.Add(TEXT("Choisir une cellule dans la liste, ou cliquer sur une antenne")); }
		DrawPanel(-12, -40, Info, Dark);
		Bottom -= Info.Num() * LineHeight() + 16.f + 8.f;
	}

	// Selected building
	FAtlasBuildingInfo B;
	if (PC && PC->SelectedBuildingTile && PC->SelectedBuildingTile->GetBuilding(PC->SelectedBuildingIndex, B))
	{
		TArray<FString> Info;
		Info.Add(TEXT("Batiment"));
		Info.Add(FString::Printf(TEXT("Id %s"), *B.Id));
		if (!B.Class.IsEmpty()) { Info.Add(FString::Printf(TEXT("Type %s"), *B.Class)); }
		Info.Add(FString::Printf(TEXT("Hauteur %.1f m %s"), B.HeightM, B.bHeightKnown ? TEXT("(donnee)") : TEXT("(par defaut)")));
		if (B.Levels > 0) { Info.Add(FString::Printf(TEXT("Etages %d"), B.Levels)); }
		Info.Add(FString::Printf(TEXT("Sol %.0f m   toit %.0f m"), B.BaseAltitudeM, B.BaseAltitudeM + B.HeightM));
		if (Pack)
		{
			double Lat, Lon, Alt;
			Pack->WorldToGeo(PC->SelectedBuildingTile->GetBuildingTopCenter(PC->SelectedBuildingIndex), Lat, Lon, Alt);
			Info.Add(FString::Printf(TEXT("%.5f, %.5f"), Lat, Lon));
		}
		if (!B.Source.IsEmpty()) { Info.Add(FString::Printf(TEXT("Source %s"), *B.Source)); }
		Info.Add(FString::Printf(TEXT("Tuile %s"), *PC->SelectedBuildingTile->TileName));
		DrawPanel(-12, Bottom, Info, Dark);
	}

	// Selected landmark
	if (PC && PC->SelectedLandmark)
	{
		const FAtlasLandmarkInfo& L = PC->SelectedLandmark->Info;
		TArray<FString> Info;
		Info.Add(FString::Printf(TEXT("%s - %s"), *L.Category, *L.Label));
		if (!L.Class.IsEmpty() || !L.Subtype.IsEmpty()) { Info.Add(FString::Printf(TEXT("Type %s / %s"), *L.Subtype, *L.Class)); }
		Info.Add(FString::Printf(TEXT("Hauteur %.1f m %s"), L.HeightM, L.bHeightKnown ? TEXT("(donnee)") : TEXT("(par defaut)")));
		Info.Add(FString::Printf(TEXT("Sol %.0f m   haut %.0f m"), L.BaseAltitudeM, L.BaseAltitudeM + L.HeightM));
		if (Pack)
		{
			double Lat, Lon, Alt;
			Pack->WorldToGeo(PC->SelectedLandmark->GetTopCenter(), Lat, Lon, Alt);
			Info.Add(FString::Printf(TEXT("%.5f, %.5f"), Lat, Lon));
		}
		Info.Add(FString::Printf(TEXT("Id %s"), *L.Id));
		DrawPanel(-12, Bottom, Info, Dark);
	}

	// Landmark labels (close to the camera only)
	if (bShowLandmarkLabels && PC && Pack && PC->PlayerCameraManager)
	{
		UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
		const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
		const double MaxD2 = FMath::Square(LandmarkLabelMaxDistanceM * 100.0);
		for (AAtlasLandmark* L : Pack->GetLandmarks())
		{
			if (!L->IsLandmarkVisible() || !Pack->ShowLabelsFor(L->Info.Category)) { continue; }
			const FVector Top3 = L->GetTopCenter();
			if (FVector::DistSquared(Top3, Cam) > MaxD2 && PC->SelectedLandmark != L) { continue; }
			FVector2D Screen;
			if (!PC->ProjectWorldLocationToScreen(Top3, Screen)) { continue; }
			float W = 0, H = 0;
			GetTextSize(L->Info.Label, W, H, Font, TextScale * 0.9f);
			FLinearColor Back = L->Color;
			Back.A = 0.8f;
			DrawRect(PC->SelectedLandmark == L ? Accent : Back, Screen.X - W / 2 - 4, Screen.Y - H - 6, W + 8, H + 2);
			DrawText(L->Info.Label, FLinearColor::White, Screen.X - W / 2, Screen.Y - H - 5, Font, TextScale * 0.9f);
		}
	}

	// Site labels
	const bool bAntenna = PC && PC->IsAntennaView();
	if (PC && Pack && !bAntenna) { DrawBeam(*PC, *Pack); }
	if (bShowSiteLabels && PC && Pack)
	{
		UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
		for (AAtlasSite* S : Pack->GetSites())
		{
			if (bAntenna && PC->SelectedSite == S) { continue; }
			FVector2D Screen;
			const FVector Top3 = S->GetActorLocation() + FVector(0, 0, (S->MastHeightM * 100.f + 130.f) * S->GetDrawScale());
			if (!PC->ProjectWorldLocationToScreen(Top3, Screen)) { continue; }
			float W = 0, H = 0;
			GetTextSize(S->SiteId, W, H, Font, TextScale);
			const bool bSel = PC->SelectedSite == S;
			DrawRect(bSel ? Accent : Dark, Screen.X - W / 2 - 5, Screen.Y - H - 8, W + 10, H + 4);
			DrawText(S->SiteId, FLinearColor::White, Screen.X - W / 2, Screen.Y - H - 6, Font, TextScale);
		}
	}

	// Help and attribution
	TArray<FString> Help = {TEXT("Clic gauche + glisser : deplacer   Clic droit + glisser : pivoter   Molette : zoom   Clic sur un site ou une antenne : selection   Origine : vue d'ensemble")};
	if (Pack && Pack->HasCoverage()) { Help.Add(TEXT("C : couche de couverture suivante   B : afficher ou masquer les batiments")); }
	if (Pack && Pack->GetSites().Num() > 0) { Help.Add(bAntenna ? TEXT("V : quitter la vue   N : cellule suivante   Clic sur le sol ou un batiment : RSRP predit") : TEXT("V : vue depuis l'antenne   N : cellule suivante")); }
	if (Pack && !Pack->GetAttribution().IsEmpty()) { Help.Add(Pack->GetAttribution()); }
	DrawPanel(-12, 12, Help, FLinearColor(0.02f, 0.05f, 0.1f, 0.55f));
	if (PC && Pack && Pack->IsLoaded()) { DrawPicker(*PC, *Pack); }
	if (bAntenna) { DrawLobe(*PC); DrawPoint(*PC); }
	if (PC && Pack && Pack->IsLoaded()) { DrawAntennaBar(*PC, *Pack); }
}
