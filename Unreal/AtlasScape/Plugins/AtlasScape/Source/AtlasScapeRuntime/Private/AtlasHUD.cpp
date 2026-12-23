// AtlasScape - HUD
#include "AtlasHUD.h"

#include "AtlasPlayerController.h"
#include "AtlasSite.h"
#include "AtlasBuildingTile.h"
#include "AtlasLandmark.h"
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

void AAtlasHUD::DrawHUD()
{
	Super::DrawHUD();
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
	if (PC && PC->SelectedSite)
	{
		const AAtlasSite* S = PC->SelectedSite;
		TArray<FString> Info;
		Info.Add(FString::Printf(TEXT("Site %s"), *S->SiteId));
		Info.Add(FString::Printf(TEXT("%.5f, %.5f   sol %.0f m   mat %.0f m"), S->Latitude, S->Longitude, S->GroundAltitudeM, S->MastHeightM));
		for (const FAtlasSector& Sec : S->Sectors)
		{
			Info.Add(FString::Printf(TEXT("%-16s az %3.0f  tilt %.0f+%.0f  %.0f MHz  %.1f dBm"), *Sec.Name, Sec.AzimuthDeg,
				Sec.MechTiltDeg, Sec.ElecTiltDeg, Sec.FreqMHz, Sec.PilotPowerDbm));
		}
		DrawPanel(-12, -40, Info, Dark);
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
		DrawPanel(-12, -40, Info, Dark);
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
		DrawPanel(-12, -40, Info, Dark);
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
	if (bShowSiteLabels && PC && Pack)
	{
		UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
		for (AAtlasSite* S : Pack->GetSites())
		{
			FVector2D Screen;
			const FVector Top3 = S->GetActorLocation() + FVector(0, 0, S->MastHeightM * 100.f * S->VisualScale);
			if (!PC->ProjectWorldLocationToScreen(Top3, Screen)) { continue; }
			float W = 0, H = 0;
			GetTextSize(S->SiteId, W, H, Font, TextScale);
			const bool bSel = PC->SelectedSite == S;
			DrawRect(bSel ? Accent : Dark, Screen.X - W / 2 - 5, Screen.Y - H - 8, W + 10, H + 4);
			DrawText(S->SiteId, FLinearColor::White, Screen.X - W / 2, Screen.Y - H - 6, Font, TextScale);
		}
	}

	// Help and attribution
	TArray<FString> Help = {TEXT("Clic gauche + glisser : deplacer   Clic droit + glisser : pivoter   Molette : zoom   Clic sur un site : details   Origine : vue d'ensemble")};
	if (Pack && Pack->HasCoverage()) { Help.Add(TEXT("C : couche de couverture suivante   B : afficher ou masquer les batiments")); }
	if (Pack && !Pack->GetAttribution().IsEmpty()) { Help.Add(Pack->GetAttribution()); }
	DrawPanel(-12, 12, Help, FLinearColor(0.02f, 0.05f, 0.1f, 0.55f));
}
