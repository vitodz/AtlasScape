// AtlasScape - HUD
#include "AtlasHUD.h"

#include "AtlasPlayerController.h"
#include "AtlasDriveTest.h"
#include "AtlasSite.h"
#include "AtlasBuildingTile.h"
#include "AtlasLandmark.h"
#include "AtlasMapPawn.h"
#include "AtlasTilePack.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"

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
	Cards.Add(FBox2D(FVector2D(X, Y), FVector2D(X + W + 2 * Pad, Y + H + 2 * Pad)));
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
	const FString Note = TEXT("Model not calibrated");
	const FString More = FString::Printf(TEXT("... and %d more"), Entries.Num() - Shown);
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
	Cards.Add(FBox2D(FVector2D(X, Y), FVector2D(X + W + 2 * Pad, Y + Lines * LineH + 2 * Pad)));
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

bool AAtlasHUD::IsOnPanel(FVector2D Position, FVector2D Half) const
{
	const FBox2D Box(Position - Half, Position + Half);
	return Cards.ContainsByPredicate([&Box](const FBox2D& C) { return C.Intersect(Box); });
}

bool AAtlasHUD::GetArrow(FVector2D& Center, float& Angle, FString& Text) const
{
	Center = bArrow ? ArrowBox.GetCenter() : FVector2D::ZeroVector;
	Angle = ArrowAngle;
	Text = ArrowText;
	return bArrow;
}

static FString ShowDistance(const FVector& A, const FVector& B)
{
	const double M = FVector::Dist2D(A, B) / 100.0;
	return M < 1000.0 ? FString::Printf(TEXT("%.0f m"), M) : FString::Printf(TEXT("%.1f km"), M / 1000.0);
}

// Under the mouse: the site and the cell that cover the place.
void AAtlasHUD::DrawHoverLabel(AAtlasPlayerController& PC)
{
	FVector2D Mouse;
	if (!PC.bHoverLabel || !PC.GetMouse(Mouse)) { return; }
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const FString Text = IsValid(PC.HoverSite) ? FString::Printf(TEXT("%s   cell %s"), *PC.HoverSite->SiteId, *PC.HoverServer) : PC.HoverServer;
	float W = 0, H = 0;
	GetTextSize(Text, W, H, Font, TextScale);
	const float Bw = W + H + 20.f, Bh = H + 8.f;
	const float X = FMath::Min(static_cast<float>(Mouse.X) + 16.f, Canvas->ClipX - Bw - 6.f), Y = Mouse.Y + 22.f + Bh > Canvas->ClipY ? Mouse.Y - Bh - 10.f : Mouse.Y + 22.f;
	DrawRect(FLinearColor(0.02f, 0.05f, 0.1f, 0.9f), X, Y, Bw, Bh);
	DrawRect(FLinearColor::White, X + 6.f, Y + 4.f, H, H);
	DrawRect(PC.HoverColor, X + 7.f, Y + 5.f, H - 2.f, H - 2.f);
	DrawText(Text, FLinearColor::White, X + H + 13.f, Y + 4.f, Font, TextScale);
}

// At the edge of the screen, towards the site that covers the place when it is out of view.
void AAtlasHUD::DrawArrow(AAtlasPlayerController& PC)
{
	bArrow = false;
	FVector Place;
	AAtlasSite* Site = PC.GetShownSite(Place);
	const AAtlasMapPawn* Pawn = Cast<AAtlasMapPawn>(PC.GetPawn());
	if (!Site || !Pawn || Pawn->IsFlying() || !PC.PlayerCameraManager || (PC.IsAntennaView() && PC.SelectedSite == Site)) { return; }
	const FVector Eye = PC.PlayerCameraManager->GetCameraLocation();
	const FRotator Look = PC.PlayerCameraManager->GetCameraRotation();
	if (PC.IsSiteInView(*Site, Eye, Look, PC.PlayerCameraManager->GetFOVAngle(), 4.f)) { return; }

	const FVector V = Look.UnrotateVector(Site->GetAntennaWorld() - Eye);
	const double Flat = FMath::Sqrt(V.Y * V.Y + V.Z * V.Z);
	const FVector2D Dir = Flat > 100.0 ? FVector2D(V.Y / Flat, -V.Z / Flat) : FVector2D(0, 1);
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	ArrowText = FString::Printf(TEXT("%s   %s"), *Site->SiteId, *ShowDistance(Site->GetActorLocation(), Place));
	float W = 0, H = 0;
	GetTextSize(ArrowText, W, H, Font, TextScale);
	const float Icon = H + 8.f;
	const FVector2D Half((W + Icon + 30.f) / 2, H / 2 + 10.f), Middle(Canvas->ClipX / 2, Canvas->ClipY / 2), Room = Half + FVector2D(8, 8);
	// As near the edge as the panels allow; if they fill that side, the nearest free direction.
	FVector2D At = FVector2D::ZeroVector;
	bool bFound = false;
	for (int32 i = 0; i < 36 && !bFound; ++i)
	{
		const FVector2D U = Dir.GetRotated((i % 2 ? 1 : -1) * ((i + 1) / 2) * 10.0);
		const double Edge = FMath::Min((Middle.X - Room.X) / FMath::Max(1e-6, FMath::Abs(U.X)), (Middle.Y - Room.Y) / FMath::Max(1e-6, FMath::Abs(U.Y)));
		if (i == 0) { At = Middle + U * Edge; }
		for (double T = Edge; T > Edge * 0.3; T -= 6.0)
		{
			const FVector2D Try = Middle + U * T;
			if (!IsOnPanel(Try, Room) && !(PointCard.bIsValid && PointCard.Intersect(FBox2D(Try - Room, Try + Room)))) { At = Middle + U * T; bFound = true; break; }
		}
	}
	bArrow = true;
	ArrowBox = FBox2D(At - Half, At + Half);
	ArrowAngle = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Dir.X, -Dir.Y)));
	const FVector2D Min = ArrowBox.Min, Size = Half * 2;
	DrawRect(FLinearColor::White, Min.X - 2, Min.Y - 2, Size.X + 4, Size.Y + 4);
	DrawRect(FLinearColor(1.f, 0.36f, 0.05f, 1.f), Min.X, Min.Y, Size.X, Size.Y);
	const FVector2D C(Min.X + 12.f + Icon / 2, At.Y), Side(-Dir.Y, Dir.X);
	const double R = Icon * 0.55;
	const FVector2D Tip = C + Dir * R, Notch = C - Dir * R * 0.4;
	const UTexture2D* White = Canvas->DefaultTexture;
	for (const double S : {-1.0, 1.0})
	{
		FCanvasTriangleItem Triangle(Tip, C - Dir * R + Side * (S * R * 0.75), Notch, White->GetResource());
		Triangle.SetColor(FLinearColor::White);
		Canvas->DrawItem(Triangle);
	}
	DrawText(ArrowText, FLinearColor::White, Min.X + Icon + 20.f, At.Y - H / 2, Font, TextScale);
	TWeakObjectPtr<AAtlasPlayerController> Weak(&PC);
	Buttons.Add({ArrowBox, TEXT("arrow"), [Weak]() { if (Weak.IsValid()) { Weak->ShowPlaceAndSite(); } }});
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
	float Y = HelpBottom + Pad;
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
	Cards.Add(Panel);
	PickerBottom = Panel.Max.Y + 8.f;

	TWeakObjectPtr<AAtlasPlayerController> WeakPC(&PC);
	float Ry = Top + Pad;
	DrawText(TEXT("Sites and cells"), FLinearColor::White, X + Pad, Ry + 4.f, Font, TextScale);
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
		DrawButton(X + Pad, Y - 2 * Row, bOn ? TEXT("Leave the antenna view (V)") : TEXT("View from the antenna (V)"), true,
			[WeakPC, bOn]() { if (WeakPC.IsValid()) { WeakPC->SetAntennaView(!bOn); } }, W - 2 * Pad);
	}

	// Check box: how the camera moves to another site.
	const float Side = LineHeight(), Cy = Y - Row + 4.f;
	const FString Label = TEXT("Fly over between sites");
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

// Route, places already driven in the colours of the layer, reselections, and a line to the serving site.
void AAtlasHUD::DrawDriveMarks(AAtlasPlayerController& PC)
{
	const AAtlasDriveTest* D = PC.Drive;
	if (!IsValid(D)) { return; }
	const FLinearColor Dark(0.005f, 0.015f, 0.04f, 1.f), Pink(0.67f, 0.f, 0.26f, 1.f), Blue(0.f, 0.1f, 0.68f, 1.f);
	auto Mark = [this, &PC](const FVector& World, const FLinearColor& Border, const FLinearColor& Color, float Half, float Edge, FVector2D* Last)
	{
		FVector2D S;
		if (!PC.ProjectWorldLocationToScreen(World, S) || S.X < 0 || S.Y < 0 || S.X > Canvas->ClipX || S.Y > Canvas->ClipY) { return; }
		if (Last) { if (FVector2D::DistSquared(S, *Last) < 25.0) { return; } *Last = S; }   // no need for two marks at the same place
		DrawRect(Border, S.X - Half - Edge, S.Y - Half - Edge, 2 * (Half + Edge), 2 * (Half + Edge));
		DrawRect(Color, S.X - Half, S.Y - Half, 2 * Half, 2 * Half);
	};
	const TArray<FAtlasDriveSample>& Samples = D->GetResult().Samples;
	const TArray<FVector>& Places = D->GetSamplePlaces();
	const int32 Now = D->CurrentIndex();
	FVector2D Last(-1e6, -1e6);
	for (int32 i = Now + 1; i < Places.Num(); ++i) { Mark(Places[i], Dark, FLinearColor::White, 1.5f, 1.5f, &Last); }
	Last = FVector2D(-1e6, -1e6);
	for (int32 i = 0; i <= Now && i < Places.Num(); ++i) { Mark(Places[i], Dark, D->SampleColor(Samples[i]), 3.5f, 1.5f, &Last); }
	const TArray<FAtlasDriveReselection>& Changes = D->GetResult().Reselections;
	for (int32 i = 0; i < Changes.Num(); ++i) { if (Samples.IsValidIndex(Now) && Changes[i].TimeS <= Samples[Now].TimeS + 1e-6) { Mark(D->GetReselectionPlaces()[i], FLinearColor::White, Pink, 5.5f, 2.f, nullptr); } }
	for (const FVector& Stop : D->GetStopPlaces()) { Mark(Stop, FLinearColor::White, Blue, 5.5f, 2.f, nullptr); }
	FVector2D A, B;
	if (const AAtlasSite* Site = D->CurrentSite())
	{
		if (PC.ProjectWorldLocationToScreen(D->GetActorLocation(), A) && PC.ProjectWorldLocationToScreen(Site->GetAntennaWorld(), B)) { DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor::White, 1.5f); }
	}
}

void AAtlasHUD::DrawDrivePanel(AAtlasPlayerController& PC, AAtlasTilePack& Pack)
{
	if (!Pack.GetRoads() || !Pack.HasCoverage()) { return; }
	TWeakObjectPtr<AAtlasPlayerController> Weak(&PC);
	const bool bOpen = PC.IsDriveOpen();
	const float ButtonW = 380.f * TextScale, Row = LineHeight() + 12.f;
	const float Bx = Canvas->ClipX - ButtonW - 12.f, By = bOpen || PickerBottom <= 0 ? HelpBottom : PickerBottom;
	DrawButton(Bx, By, bOpen ? TEXT("Close the drive test (T)") : TEXT("Drive test (T)"), bOpen, [Weak, bOpen]() { if (Weak.IsValid()) { Weak->SetDriveOpen(!bOpen); } }, ButtonW);
	Cards.Add(Buttons.Last().Box);
	AAtlasDriveTest* D = PC.Drive;
	if (!IsValid(D)) { return; }

	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float Pad = 10.f, W = FMath::Min(640.f * TextScale, Canvas->ClipX - 24.f), Line = LineHeight() + 3.f, Graph = 90.f * TextScale;
	const bool bResult = D->HasResult();
	const float H = 2 * Pad + 2 * Line + (bResult ? 6 * Line + Graph + 14.f + 2 * Row : 0.f);
	const float X = (Canvas->ClipX - W) / 2, Top = Canvas->ClipY - H - 40.f;
	const FBox2D Panel(FVector2D(X, Top), FVector2D(X + W, Top + H));
	DrawRect(FLinearColor(0.02f, 0.05f, 0.1f, 0.85f), X, Top, W, H);
	Buttons.Add({Panel, FString(), nullptr});
	Cards.Add(Panel);
	float Y = Top + Pad;
	auto Text = [&](const FString& T, const FLinearColor& C = FLinearColor::White) { DrawText(T, C, X + Pad, Y, Font, TextScale); Y += Line; };
	const FLinearColor Accent(1.f, 0.36f, 0.05f, 1.f), Pink(1.f, 0.2f, 0.55f, 1.f);
	Text(TEXT("Simulated drive test, idle mode"), Accent);
	Text(D->HasRoute() && !bResult ? FString(TEXT("Computing...")) : D->Message);
	if (!bResult) { return; }

	const FAtlasDriveResult& R = D->GetResult();
	const FAtlasDriveSample& S = *D->Current();
	const FAtlasDrivePlace P = D->GetRoute()->At(D->TimeS);
	auto Clock = [](double T) { return FString::Printf(TEXT("%d:%02d"), FMath::FloorToInt32(T / 60), FMath::FloorToInt32(T) % 60); };
	const double End = D->GetDurationS();
	Text(FString::Printf(TEXT("%s / %s   %.2f km   %.0f km/h"), *Clock(D->TimeS), *Clock(End), P.DistanceM / 1000, P.Kmh));
	FString Now = S.bTunnel ? FString(TEXT("Tunnel: no prediction")) : S.Cell == INDEX_NONE ? FString(TEXT("No service: below Qrxlevmin"))
		: FString::Printf(TEXT("RSRP %.1f dBm   cell %s, %.1f km away"), S.RsrpDbm, *D->CellName(S.Cell), S.SiteDistanceM / 1000);
	const FAtlasDriveReselection* Just = nullptr;
	for (const FAtlasDriveReselection& Ho : R.Reselections) { if (Ho.TimeS <= S.TimeS + 1e-6 && D->TimeS - Ho.TimeS < 8.0) { Just = &Ho; } }
	if (Just) { Now += FString::Printf(TEXT("   reselection from %s"), *D->CellName(Just->From)); }
	Text(Now, Just ? Pink : FLinearColor::White);
	FString Clear;
	if (!S.bTunnel && S.Cell != INDEX_NONE)
	{
		Clear = S.DominanceDb >= 99.f ? FString(TEXT("No other cell")) : FString::Printf(TEXT("Best cell %.1f dB above the next"), S.DominanceDb);
		if (S.CloseCells > 1) { Clear += FString::Printf(TEXT("   %d%s cells within 6 dB"), S.CloseCells, S.CloseCells < 6 ? TEXT("") : TEXT("+")); }
		if (S.bWeakDominance) { Clear += TEXT("   WEAK DOMINANCE"); }
		if (S.bPollution) { Clear += TEXT("   PILOT POLLUTION"); }
		if (S.bOvershoot) { Clear += TEXT("   OVERSHOOTING"); }
	}
	Text(Clear, S.bWeakDominance || S.bPollution || S.bOvershoot ? Accent : FLinearColor::White);

	// RSRP along the route; a click moves the car there.
	const float Gx = X + Pad, Gw = W - 2 * Pad, Gy = Y + 2.f;
	auto Px = [&](double T) { return static_cast<float>(Gx + T / End * Gw); };
	auto Py = [&](double V) { return static_cast<float>(Gy + 3 + FMath::Clamp((-60.0 - V) / 75.0, 0.0, 1.0) * (Graph - 6)); };
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.35f), Gx, Gy, Gw, Graph);
	for (const double V : {-75.0, -105.0})
	{
		DrawLine(Gx, Py(V), Gx + Gw, Py(V), FLinearColor(1, 1, 1, 0.25f), 1.f);
		DrawText(FString::Printf(TEXT("%.0f"), V), FLinearColor(1, 1, 1, 0.5f), Gx + 3.f, Py(V), Font, TextScale * 0.8f);
	}
	const FAtlasIdleSettings Idle = D->GetIdleSettings();
	DrawLine(Gx, Py(Idle.MinRsrpDbm), Gx + Gw, Py(Idle.MinRsrpDbm), FLinearColor(1.f, 0.3f, 0.2f, 0.8f), 1.f);
	for (const FAtlasDriveReselection& Ho : R.Reselections) { DrawLine(Px(Ho.TimeS), Gy, Px(Ho.TimeS), Gy + Graph, Pink * FLinearColor(1, 1, 1, 0.6f), 1.f); }
	const int32 Jump = FMath::Max(1, FMath::FloorToInt(R.Samples.Num() / Gw));
	const FAtlasDriveSample* Before = nullptr;
	for (int32 i = 0; i < R.Samples.Num(); i += Jump)
	{
		const FAtlasDriveSample* C = R.Samples[i].bTunnel || R.Samples[i].Cell == INDEX_NONE ? nullptr : &R.Samples[i];
		if (C && Before) { DrawLine(Px(Before->TimeS), Py(Before->RsrpDbm), Px(C->TimeS), Py(C->RsrpDbm), Accent, 2.f); }
		Before = C;
	}
	DrawLine(Px(D->TimeS), Gy, Px(D->TimeS), Gy + Graph, FLinearColor::White, 2.f);
	TWeakObjectPtr<AAtlasDriveTest> WeakD(D);
	Buttons.Add({FBox2D(FVector2D(Gx, Gy), FVector2D(Gx + Gw, Gy + Graph)), TEXT("graph"), [Weak, WeakD, Gx, Gw, End]()
	{
		FVector2D M;
		if (Weak.IsValid() && WeakD.IsValid() && Weak->GetMouse(M)) { WeakD->SetTime(static_cast<float>((M.X - Gx) / Gw * End)); }
	}});
	Y = Gy + Graph + 5.f;
	const FString Rsrp = R.bAnyService ? FString::Printf(TEXT("Mean RSRP %.1f dBm   lowest %.1f dBm   "), R.MeanRsrpDbm, R.MinRsrpDbm) : FString();
	Text(FString::Printf(TEXT("Length %.1f km   %s-105 dBm or more: %.0f %%"), D->GetLengthM() / 1000, *Rsrp, R.GoodShare * 100));
	Text(FString::Printf(TEXT("No service %.0f %%   Reselections %d   Cells %d%s"), R.NoServiceShare * 100, R.Reselections.Num(), R.Cells,
		D->GetRoute()->IsAgainstOneWay() ? TEXT("   One-way streets ignored: no other way") : TEXT("")));
	Text(FString::Printf(TEXT("Weak dominance %.0f %%   %sOvershooting %.0f %%"), R.WeakDominanceShare * 100,
		Pack.FindCoverageLayer(TEXT("overlap")) ? *FString::Printf(TEXT("Pilot pollution %.0f %%   "), R.PollutionShare * 100) : TEXT(""), R.OvershootShare * 100));

	// Idle settings: a click takes the next value.
	auto Next = [](TArray<float> Values, float Now) { const int32 i = Values.Find(Now); return Values[(i + 1) % Values.Num()]; };
	float Cx = X + Pad;
	Cx += DrawButton(Cx, Y, FString::Printf(TEXT("Qrxlevmin %.0f dBm"), Idle.MinRsrpDbm), false, [WeakD, Idle, Next]() { if (WeakD.IsValid()) { WeakD->SetIdleSettings(Next({-110.f, -115.f, -120.f, -125.f, -130.f, -140.f}, Idle.MinRsrpDbm), Idle.HysteresisDb, Idle.ReselectionS); } }) + 4.f;
	Cx += DrawButton(Cx, Y, FString::Printf(TEXT("Qhyst %.0f dB"), Idle.HysteresisDb), false, [WeakD, Idle, Next]() { if (WeakD.IsValid()) { WeakD->SetIdleSettings(Idle.MinRsrpDbm, Next({0.f, 2.f, 4.f, 6.f}, Idle.HysteresisDb), Idle.ReselectionS); } }) + 4.f;
	DrawButton(Cx, Y, FString::Printf(TEXT("Treselection %.0f s"), Idle.ReselectionS), false, [WeakD, Idle, Next]() { if (WeakD.IsValid()) { WeakD->SetIdleSettings(Idle.MinRsrpDbm, Idle.HysteresisDb, Next({1.f, 2.f, 5.f}, Idle.ReselectionS)); } });
	Y += Row;
	Cx = X + Pad;
	const bool bPlay = D->bPlaying;
	Cx += DrawButton(Cx, Y, bPlay ? TEXT("Pause") : D->TimeS >= End ? TEXT("Replay") : D->TimeS > 0 ? TEXT("Continue") : TEXT("Start"), true, [Weak, bPlay]() { if (Weak.IsValid()) { Weak->PlayDrive(!bPlay); } }) + 14.f;
	for (const float V : {1.f, 5.f, 20.f, 60.f}) { Cx += DrawButton(Cx, Y, FString::Printf(TEXT("x%.0f"), V), D->Speed == V, [WeakD, V]() { if (WeakD.IsValid()) { WeakD->Speed = V; } }) + 4.f; }
	Cx += 10.f;
	const bool bFollow = D->bFollow;
	Cx += DrawButton(Cx, Y, TEXT("Follow the car"), bFollow, [Weak, bFollow]() { if (Weak.IsValid()) { Weak->FollowDrive(!bFollow); } }) + 4.f;
	Cx += DrawButton(Cx, Y, TEXT("Save CSV"), false, [WeakD]() { if (WeakD.IsValid()) { WeakD->SaveCsv(); } }) + 4.f;
	DrawButton(Cx, Y, TEXT("New route"), false, [WeakD]() { if (WeakD.IsValid()) { WeakD->ClearRoute(); } });
}

static FLinearColor LosColor(EAtlasLos State)
{
	return State == EAtlasLos::Clear ? FLinearColor(0.006f, 0.48f, 0.1f) : State == EAtlasLos::Partial ? FLinearColor(1.f, 0.29f, 0.008f) : FLinearColor(0.77f, 0.014f, 0.042f);
}

// Line between the antenna and the clicked place: green clear, orange partly blocked, red blocked.
void AAtlasHUD::DrawLos(AAtlasPlayerController& PC)
{
	const AAtlasMapPawn* Pawn = Cast<AAtlasMapPawn>(PC.GetPawn());
	if (PC.Los.State == EAtlasLos::None || !Pawn) { return; }
	FVector A = PC.LosFrom, B = PC.LosTo;
	if (PC.IsAntennaView()) { A.Z -= 150.0; }   // seen from the antenna itself the line would be a dot
	const FVector Start = A;
	// Only the part in front of the camera can be drawn.
	const FVector Eye = Pawn->GetActorLocation(), Look = Pawn->GetActorRotation().Vector();
	const double Da = (A - Eye) | Look, Db = (B - Eye) | Look, Near = 20.0;
	if (Da < Near && Db < Near) { return; }
	if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); }
	else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); }
	FVector2D P, Q;
	if (!PC.ProjectWorldLocationToScreen(A, P) || !PC.ProjectWorldLocationToScreen(B, Q)) { return; }
	// Kept close to the screen: very long lines are drawn badly.
	FVector2D Way = Q - P;
	double T0 = 0, T1 = 1;
	const double Lo = -50.0, Size[2] = {Canvas->ClipX + 50.0, Canvas->ClipY + 50.0};
	for (int32 i = 0; i < 2; ++i)
	{
		if (FMath::Abs(Way[i]) < 1e-6) { if (P[i] < Lo || P[i] > Size[i]) { return; } continue; }
		const double U = (Lo - P[i]) / Way[i], V = (Size[i] - P[i]) / Way[i];
		T0 = FMath::Max(T0, FMath::Min(U, V));
		T1 = FMath::Min(T1, FMath::Max(U, V));
	}
	if (T0 >= T1) { return; }
	const FVector2D S = P + Way * T0, E = P + Way * T1;
	DrawLine(S.X, S.Y, E.X, E.Y, FLinearColor::White, 8.f);
	DrawLine(S.X, S.Y, E.X, E.Y, LosColor(PC.Los.State), 5.f);
	FVector2D M;
	const FVector Obstacle = FMath::Lerp(Start, PC.LosTo, PC.Los.DistanceM / FMath::Max(PC.Los.LengthM, 1.0));
	if (PC.Los.State != EAtlasLos::Clear && ((Obstacle - Eye) | Look) > Near && PC.ProjectWorldLocationToScreen(Obstacle, M))
	{
		DrawRect(FLinearColor::White, M.X - 7, M.Y - 7, 14, 14);
		DrawRect(FLinearColor(0.005f, 0.015f, 0.04f, 1.f), M.X - 5, M.Y - 5, 10, 10);
	}
}

// Levels of the selected cell at the point clicked.
void AAtlasHUD::DrawPoint(AAtlasPlayerController& PC)
{
	const FAtlasSector* S = PC.GetSelectedCell();
	FVector2D P;
	if (!PC.bPoint || !PC.ProjectWorldLocationToScreen(PC.PointWorld, P)) { return; }
	const FLinearColor Accent(1.f, 0.36f, 0.05f, 1.f);
	for (int32 i = 0; i < 24; ++i)
	{
		const float A0 = i * UE_TWO_PI / 24, A1 = (i + 1) * UE_TWO_PI / 24;
		DrawLine(P.X + 9 * FMath::Cos(A0), P.Y + 9 * FMath::Sin(A0), P.X + 9 * FMath::Cos(A1), P.Y + 9 * FMath::Sin(A1), Accent, 2.5f);
	}
	DrawRect(Accent, P.X - 2, P.Y - 2, 4, 4);

	TArray<FString> Lines;
	const FString Away = IsValid(PC.PointSite) ? ShowDistance(PC.PointSite->GetActorLocation(), PC.PointWorld) : FString();
	if (!S)
	{
		// No cell selected: only who covers the place.
		if (PC.PointServer.IsEmpty()) { Lines.Add(TEXT("No service computed here")); }
		else
		{
			Lines.Add(FString::Printf(TEXT("%s covers this place"), IsValid(PC.PointSite) ? *PC.PointSite->SiteId : *PC.PointServer));
			if (IsValid(PC.PointSite)) { Lines.Add(FString::Printf(TEXT("Cell %s   site at %s"), *PC.PointServer, *Away)); }
		}
		Lines.Add(TEXT("Select a cell to read the level"));
	}
	else if (PC.bPointCell) { Lines.Add(FString::Printf(TEXT("%s: predicted RSRP %.1f dBm"), *S->Name, PC.PointCellDbm)); }
	else if (PC.GetTilePack() && PC.GetTilePack()->IsComputing()) { Lines.Add(S->Name + TEXT(": computing...")); }
	else { Lines.Add(S->Name + TEXT(": RSRP not computed here")); }
	if (!S) {}
	else if (!PC.bPointMap) { Lines.Add(TEXT("Map: no service computed here")); }
	else
	{
		if (PC.PointBestCell == S->Name) { Lines.Add(TEXT("This is the best cell here")); }
		else { Lines.Add(FString::Printf(TEXT("Best cell %s: %.1f dBm"), *PC.PointBestCell, PC.PointBestDbm) + (Away.IsEmpty() ? FString() : FString::Printf(TEXT(", %s away"), *Away))); }
		if (PC.bPointBefore) { Lines.Add(FString::Printf(TEXT("Map before %.1f -> after %.1f dBm"), PC.PointBeforeDbm, PC.PointBestDbm)); }
		Lines.Add(FString::Printf(TEXT("SINR %.1f dB"), PC.PointSinrDb));
	}
	if (PC.Los.State != EAtlasLos::None) { Lines.Add(PC.DescribeLos()); }
	if (S)
	{
		const FVector D = PC.PointWorld - PC.SelectedSite->GetAntennaWorld();
		const double Az = FMath::RadiansToDegrees(FMath::Atan2(D.X, -D.Y));
		Lines.Add(FString::Printf(TEXT("Distance %.0f m   azimuth offset %+.0f"), FVector2D(D.X, D.Y).Size() / 100.0, FMath::FindDeltaAngleDegrees(static_cast<double>(S->AzimuthDeg), Az)));
	}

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
		if (i == 0 && bOk) { DrawText(TEXT("Main lobe 65 x 10 deg"), Accent, P.X, P.Y - LineHeight() - 4.f, Font, TextScale); }
		Prev = P;
		bPrev = bOk;
	}
}

// Choice of the propagation model, under the legend: the whole list, or one button when there is no room.
void AAtlasHUD::DrawModels(AAtlasTilePack& Pack, float X, float Y, float Bottom)
{
	const TArray<FAtlasRadioModel>& Models = Pack.GetModels();
	if (Models.Num() < 2) { return; }
	const FAtlasRadioModel* Now = Models.FindByPredicate([&Pack](const FAtlasRadioModel& M) { return M.Id == Pack.GetModel(); });
	if (!Now) { return; }
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float Pad = 8.f, Lh = LineHeight(), Row = Lh + 12.f;
	auto Width = [&](const FString& T) { float Tw = 0, Th = 0; GetTextSize(T, Tw, Th, Font, TextScale); return Tw; };
	const FString Title = TEXT("Propagation model"), Wait = TEXT("computing...");
	// The width does not change with the choice.
	float W = Width(Title);
	for (const FAtlasRadioModel& M : Models) { W = FMath::Max3(W, Width(M.Label) + 14.f, Width(M.Note)); }
	const bool bAll = Y + 2 * Lh + Models.Num() * Row + 2 * Pad + 4.f <= Bottom;
	const float H = 2 * Lh + (bAll ? Models.Num() : 1) * Row + 2 * Pad;
	Buttons.Add({FBox2D(FVector2D(X, Y), FVector2D(X + W + 2 * Pad, Y + H)), FString(), nullptr});
	Cards.Add(Buttons.Last().Box);
	DrawRect(FLinearColor(0.02f, 0.05f, 0.1f, 0.75f), X, Y, W + 2 * Pad, H);
	DrawText(Title, FLinearColor::White, X + Pad, Y + Pad, Font, TextScale);
	float By = Y + Pad + Lh + 4.f;
	TWeakObjectPtr<AAtlasTilePack> Weak(&Pack);
	for (const FAtlasRadioModel& M : Models)
	{
		if (!bAll && &M != Now) { continue; }
		DrawButton(X + Pad, By, M.Label, &M == Now, [Weak, Id = M.Id, bAll]()
		{
			if (Weak.IsValid()) { if (bAll) { Weak->SetModel(Id); } else { Weak->NextModel(); } }
		}, W);
		By += Row;
	}
	DrawText(Pack.IsComputing() ? Wait : Now->Note, FLinearColor(0.7f, 0.75f, 0.8f), X + Pad, By, Font, TextScale);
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
	Lines.Add(FString::Printf(TEXT("%s    azimuth %s    tilt %s"), *S->Name, *Change(S->BaseAzimuthDeg, S->AzimuthDeg, false),
		*Change(S->BaseMechTiltDeg + S->BaseElecTiltDeg, S->TotalTiltDeg(), true)));
	float Cell0 = 0, Cell1 = 0, Map0 = 0, Map1 = 0;
	if (!bCan) { Lines.Add(TEXT("No recalculation for this band")); }
	else if (!Pack.GetComputeError().IsEmpty()) { Lines.Add(TEXT("Recalculation failed: ") + Pack.GetComputeError()); }
	else if (bNew && Pack.CompareAreas(S->Name, Cell0, Cell1, Map0, Map1))
	{
		Lines.Add(FString::Printf(TEXT("Cell area %.1f -> %.1f km2    Map >= -115 dBm %.1f -> %.1f km2"), Cell0, Cell1, Map0, Map1));
	}
	else { Lines.Add(TEXT("Change the azimuth or tilt to compute the coverage again")); }
	const bool bUnsaved = Pack.HasUnsavedAntennas();
	if (!Pack.GetSaveError().IsEmpty()) { Lines.Add(TEXT("Could not save: ") + Pack.GetSaveError()); }
	else if (bUnsaved) { Lines.Add(TEXT("Settings not saved")); }
	else if (S->IsChanged()) { Lines.Add(TEXT("Settings saved")); }
	if (Pack.IsComputing() && (bNew || S->IsChanged())) { Lines[0] += TEXT("    computing..."); }

	TWeakObjectPtr<AAtlasPlayerController> Weak(&PC);
	TWeakObjectPtr<AAtlasTilePack> WeakPack(&Pack);
	auto Turn = [Weak](float A, float T) { return [Weak, A, T]() { if (Weak.IsValid()) { Weak->ChangeCellAntenna(A, T); } }; };
	auto Show = [WeakPack](EAtlasCompare M) { return [WeakPack, M]() { if (WeakPack.IsValid()) { WeakPack->SetCompare(M); } }; };
	struct FItem { FString Text; bool bOn; TFunction<void()> Run; };
	TArray<TArray<FItem>> Rows;
	if (bCan)
	{
		Rows.Add({{TEXT("Azimuth -5"), false, Turn(-5, 0)}, {TEXT("Azimuth -1"), false, Turn(-1, 0)}, {TEXT("Azimuth +1"), false, Turn(1, 0)},
			{TEXT("Azimuth +5"), false, Turn(5, 0)}, {TEXT("Tilt -1"), false, Turn(0, -1)}, {TEXT("Tilt +1"), false, Turn(0, 1)}});
	}
	TArray<FItem> Second;
	if (bNew)
	{
		const EAtlasCompare M = Pack.GetCompare();
		Second.Add({TEXT("Before"), M == EAtlasCompare::Before, Show(EAtlasCompare::Before)});
		Second.Add({TEXT("After"), M == EAtlasCompare::After, Show(EAtlasCompare::After)});
		Second.Add({TEXT("Difference"), M == EAtlasCompare::Difference, Show(EAtlasCompare::Difference)});
	}
	if (S->IsChanged()) { Second.Add({TEXT("Undo"), false, [Weak]() { if (Weak.IsValid()) { Weak->ResetCellAntenna(); } }}); }
	if (bUnsaved) { Second.Add({TEXT("Save"), false, [WeakPack]() { if (WeakPack.IsValid()) { WeakPack->SaveAntennas(); } }}); }
	if (bAntenna)
	{
		if (bCan) { Second.Add({TEXT("Aim here"), false, [Weak]() { if (Weak.IsValid()) { Weak->AimCellAtView(); } }}); }
		Second.Add({TEXT("Recentre"), false, [Weak]() { if (Weak.IsValid()) { Weak->RecenterAntennaView(); } }});
		Second.Add({TEXT("Leave"), false, [Weak]() { if (Weak.IsValid()) { Weak->SetAntennaView(false); } }});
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
	Cards.Add(Buttons.Last().Box);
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
	Cards.Reset();
	AAtlasPlayerController* PC = Cast<AAtlasPlayerController>(GetOwningPlayerController());
	AAtlasTilePack* Pack = PC ? PC->GetTilePack() : nullptr;
	const FLinearColor Dark(0.02f, 0.05f, 0.1f, 0.75f);
	const FLinearColor Accent(1.f, 0.36f, 0.05f, 0.9f);

	// Title + status
	TArray<FString> Top = {TEXT("AtlasScape")};
	if (!Pack) { Top.Add(TEXT("No AtlasTilePack in the level")); }
	else if (!Pack->IsLoaded()) { Top.Add(FString::Printf(TEXT("%s  (%.0f %%)"), *Pack->GetStatus(), Pack->GetLoadProgress() * 100.f)); }
	else { Top.Add(Pack->GetStatus()); }
	DrawPanel(12, 12, Top, Dark);
	const FAtlasCoverageLayer* Coverage = Pack ? Pack->GetActiveCoverage() : nullptr;
	if (Coverage) { DrawCoverageLegend(12, 72 * TextScale, *Coverage); }
	const float UnderLegend = Coverage && Cards.Num() > 0 ? Cards.Last().Max.Y + 8.f : 0.f;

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
		Hover.Add(TEXT("Move the mouse over the map to read coordinates"));
	}
	DrawPanel(12, -40, Hover, Dark);
	if (Coverage) { DrawModels(*Pack, 12, UnderLegend, Cards.Last().Min.Y - 8.f); }

	// Selected site
	float Bottom = -40.f;   // the next panel goes above
	if (PC && PC->SelectedSite)
	{
		const AAtlasSite* S = PC->SelectedSite;
		TArray<FString> Info;
		Info.Add(FString::Printf(TEXT("Site %s"), *S->SiteId));
		Info.Add(FString::Printf(TEXT("%.5f, %.5f   ground %.0f m   mast %.0f m"), S->Latitude, S->Longitude, S->GroundAltitudeM, S->MastHeightM));
		if (const FAtlasSector* Sec = PC->GetSelectedCell())
		{
			Info[0] = FString::Printf(TEXT("Cell %s   site %s"), *Sec->Name, *S->SiteId);
			Info.Add(FString::Printf(TEXT("Band %s   %.1f MHz"), *Sec->BandLabel(), Sec->FreqMHz) + (Sec->Pci >= 0 ? FString::Printf(TEXT("   PCI %d"), Sec->Pci) : FString()));
			Info.Add(FString::Printf(TEXT("Azimuth %.0f   tilt %.1f mech + %.1f elec"), Sec->AzimuthDeg, Sec->MechTiltDeg, Sec->ElecTiltDeg));
			Info.Add(PC->bServedKnown ? FString::Printf(TEXT("Served area %.1f km2   mean RSRP %.1f dBm (computed)"), PC->ServedKm2, PC->ServedRsrpDbm)
				: FString(TEXT("Coverage not computed for this band")));
			if (PC->bHoverValid)
			{
				const FVector D = PC->HoverWorld - S->GetAntennaWorld();
				const double Dist = FVector2D(D.X, D.Y).Size() / 100.0;
				const double Az = FMath::RadiansToDegrees(FMath::Atan2(D.X, -D.Y));
				Info.Add(FString::Printf(TEXT("Mouse: %.0f m, azimuth offset %+.0f"), Dist, FMath::FindDeltaAngleDegrees(static_cast<double>(Sec->AzimuthDeg), Az)));
			}
		}
		else { Info.Add(TEXT("Choose a cell in the list, or click an antenna")); }
		DrawPanel(-12, -40, Info, Dark);
		Bottom -= Info.Num() * LineHeight() + 16.f + 8.f;
	}

	// Selected building
	FAtlasBuildingInfo B;
	if (PC && PC->SelectedBuildingTile && PC->SelectedBuildingTile->GetBuilding(PC->SelectedBuildingIndex, B))
	{
		TArray<FString> Info;
		Info.Add(TEXT("Building"));
		Info.Add(FString::Printf(TEXT("Id %s"), *B.Id));
		if (!B.Class.IsEmpty()) { Info.Add(FString::Printf(TEXT("Type %s"), *B.Class)); }
		Info.Add(FString::Printf(TEXT("Height %.1f m %s"), B.HeightM, B.bHeightKnown ? TEXT("(from data)") : TEXT("(default)")));
		if (B.Levels > 0) { Info.Add(FString::Printf(TEXT("Floors %d"), B.Levels)); }
		Info.Add(FString::Printf(TEXT("Ground %.0f m   roof %.0f m"), B.BaseAltitudeM, B.BaseAltitudeM + B.HeightM));
		if (Pack)
		{
			double Lat, Lon, Alt;
			Pack->WorldToGeo(PC->SelectedBuildingTile->GetBuildingTopCenter(PC->SelectedBuildingIndex), Lat, Lon, Alt);
			Info.Add(FString::Printf(TEXT("%.5f, %.5f"), Lat, Lon));
		}
		if (!B.Source.IsEmpty()) { Info.Add(FString::Printf(TEXT("Source %s"), *B.Source)); }
		Info.Add(FString::Printf(TEXT("Tile %s"), *PC->SelectedBuildingTile->TileName));
		DrawPanel(-12, Bottom, Info, Dark);
	}

	// Selected landmark
	if (PC && PC->SelectedLandmark)
	{
		const FAtlasLandmarkInfo& L = PC->SelectedLandmark->Info;
		TArray<FString> Info;
		Info.Add(FString::Printf(TEXT("%s - %s"), *L.Category, *L.Label));
		if (!L.Class.IsEmpty() || !L.Subtype.IsEmpty()) { Info.Add(FString::Printf(TEXT("Type %s / %s"), *L.Subtype, *L.Class)); }
		Info.Add(FString::Printf(TEXT("Height %.1f m %s"), L.HeightM, L.bHeightKnown ? TEXT("(from data)") : TEXT("(default)")));
		Info.Add(FString::Printf(TEXT("Ground %.0f m   top %.0f m"), L.BaseAltitudeM, L.BaseAltitudeM + L.HeightM));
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
	if (PC) { DrawDriveMarks(*PC); DrawLos(*PC); }
	if (bShowSiteLabels && PC && Pack)
	{
		UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
		for (AAtlasSite* S : Pack->GetSites())
		{
			if (bAntenna && PC->SelectedSite == S) { continue; }
			FVector2D Screen;
			FVector Top3 = S->GetActorLocation() + FVector(0, 0, (S->MastHeightM * 100.f + 130.f) * S->GetDrawScale());
			// Under the mast when the line of sight goes up the screen, so that the name does not hide it.
			FVector2D Place;
			const bool bUnder = S->bRealSize && PC->ProjectWorldLocationToScreen(PC->LosTo, Place) && PC->ProjectWorldLocationToScreen(Top3, Screen) && Place.Y < Screen.Y;
			if (bUnder) { Top3 = S->GetActorLocation(); }
			if (!PC->ProjectWorldLocationToScreen(Top3, Screen)) { continue; }
			float W = 0, H = 0;
			GetTextSize(S->SiteId, W, H, Font, TextScale);
			if (bUnder) { Screen.Y += H + 18; }
			const bool bSel = PC->SelectedSite == S;
			DrawRect(bSel ? Accent : Dark, Screen.X - W / 2 - 5, Screen.Y - H - 8, W + 10, H + 4);
			DrawText(S->SiteId, FLinearColor::White, Screen.X - W / 2, Screen.Y - H - 6, Font, TextScale);
		}
	}

	// Help and attribution
	TArray<FString> Help;
	const AAtlasMapPawn* View = PC ? Cast<AAtlasMapPawn>(PC->GetPawn()) : nullptr;
	if (bAntenna) { Help.Add(TEXT("Drag or arrows: look around   Wheel: zoom   Click a site or an antenna: select   Home: overview")); }
	else
	{
		Help.Add(TEXT("Right drag: look   Button held + W A S D Q E: fly   Left drag: move and turn   Middle drag: pan   Wheel: forward, back"));
		Help.Add(FString::Printf(TEXT("Alt + left drag: orbit   F: focus   Home: overview   Right button + wheel: speed x%.1f   Click a site or an antenna: select"), View ? View->SpeedScale : 1.f));
	}
	if (Pack && Pack->HasCoverage()) { Help.Add(FString(TEXT("C: next coverage layer   ")) + (Pack->GetModels().Num() > 1 ? TEXT("M: next propagation model   ") : TEXT("")) + (Pack->HasRoads() ? TEXT("R: roads   ") : TEXT("")) + TEXT("B: show or hide buildings")); }
	if (PC && PC->IsDriveOpen()) { Help.Add(TEXT("Click the map: start, arrival, more stops   Space: start or pause   T: close the drive test")); }
	else if (Pack && Pack->GetSites().Num() > 0) { Help.Add(bAntenna ? TEXT("V: leave the view   N: next cell   Click the ground or a building: predicted RSRP") : PC && PC->GetSelectedCell() ? TEXT("V: view from the antenna   N: next cell   Click the ground or a building: predicted RSRP") : TEXT("Click the map: the site that covers the place shines   Click an empty place: the light stops")); }
	if (Pack && !Pack->GetAttribution().IsEmpty()) { Help.Add(Pack->GetAttribution()); }
	DrawPanel(-12, 12, Help, FLinearColor(0.02f, 0.05f, 0.1f, 0.55f));
	HelpBottom = Cards.Num() > 0 ? static_cast<float>(Cards.Last().Max.Y) + 6.f : 92.f * TextScale;
	const bool bDrive = PC && PC->IsDriveOpen();
	PickerBottom = 0.f;
	if (PC && Pack && Pack->IsLoaded() && !bDrive) { DrawPicker(*PC, *Pack); }
	if (PC && Pack && Pack->IsLoaded() && !bAntenna) { DrawDrivePanel(*PC, *Pack); }
	if (bAntenna) { DrawLobe(*PC); }
	if (PC && Pack && Pack->IsLoaded() && !bDrive) { DrawAntennaBar(*PC, *Pack); }
	const int32 Panels = Cards.Num();
	if (PC) { DrawPoint(*PC); }
	PointCard = Cards.Num() > Panels ? Cards.Pop() : FBox2D(ForceInit);   // moves with the place
	if (PC && Pack && Pack->IsLoaded()) { DrawArrow(*PC); DrawHoverLabel(*PC); }
}
