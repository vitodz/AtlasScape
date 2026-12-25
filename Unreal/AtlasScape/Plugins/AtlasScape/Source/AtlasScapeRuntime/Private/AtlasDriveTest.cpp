// AtlasScape - simulated drive test
#include "AtlasDriveTest.h"

#include "AtlasCoverage.h"
#include "AtlasSite.h"
#include "AtlasTilePack.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"

AAtlasDriveTest::AAtlasDriveTest()
{
	PrimaryActorTick.bCanEverTick = false;   // the player controller calls Step
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	// Length, width, height and centre (m): body, cabin, front and rear wheels.
	const FVector Sizes[] = {{4.6, 1.9, 0.8}, {2.4, 1.7, 0.7}, {0.7, 2.0, 0.6}, {0.7, 2.0, 0.6}};
	const FVector Centres[] = {{0, 0, 0.75}, {-0.25, 0, 1.5}, {1.4, 0, 0.35}, {-1.4, 0, 0.35}};
	for (int32 i = 0; i < 4; ++i)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Part%d"), i));
		Part->SetupAttachment(Root);
		Part->SetStaticMesh(Cube.Object);
		Part->SetRelativeLocation(Centres[i] * 100.0);
		Part->SetRelativeScale3D(Sizes[i]);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(false);
		Parts.Add(Part);
	}
}

void AAtlasDriveTest::Init(AAtlasTilePack* InPack)
{
	Pack = InPack;
	const FLinearColor Colors[] = {FLinearColor(1.f, 0.2f, 0.02f), FLinearColor(0.9f, 0.9f, 0.9f), FLinearColor(0.02f, 0.02f, 0.03f), FLinearColor(0.02f, 0.02f, 0.03f)};
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/AtlasScape/M_AtlasBuilding.M_AtlasBuilding"));
	for (int32 i = 0; Base && i < Parts.Num(); ++i)
	{
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, this);
		Mid->SetVectorParameterValue(TEXT("Color"), Colors[i]);
		Parts[i]->SetMaterial(0, Mid);
	}
	ClearRoute();
}

void AAtlasDriveTest::ClearRoute()
{
	Route.Reset();
	Result = FAtlasDriveResult();
	Stops.Reset();
	SamplePlaces.Reset();
	ReselectionPlaces.Reset();
	StopPlaces.Reset();
	bPlaying = bWaiting = false;
	TimeS = 0.f;
	SetActorHiddenInGame(true);
	Message = TEXT("Click the start of the route on the map");
}

bool AAtlasDriveTest::AddStop(const FVector& World)
{
	if (!Pack || !Pack->GetRoads()) { return false; }
	TArray<FVector2D> Try = Stops;
	Try.Add(Pack->WorldToMap(World));
	TSharedPtr<FAtlasRoute> New = MakeShared<FAtlasRoute>();
	FString Error;
	if (Try.Num() == 1)
	{
		// Only checks that a road is near: a route needs two places.
		Pack->GetRoads()->FindRoute(Try, *New, Error);
		if (Error.StartsWith(TEXT("No road"))) { Message = Error + TEXT(". Try another place"); return false; }
		Message = TEXT("Now click the arrival");
	}
	else
	{
		if (!Pack->GetRoads()->FindRoute(Try, *New, Error)) { Message = Error + TEXT(". Try another place"); return false; }
		Route = New;
		Message = TEXT("Predicted values, not measurements. Click the map to go further");
	}
	Stops = Try;
	StopPlaces.Add(World);
	if (Route) { StopPlaces.Last() = PlaceAt(Route->DurationS()); StopPlaces[0] = PlaceAt(0); Measure(); }
	return true;
}

FVector AAtlasDriveTest::PlaceAt(double Seconds) const
{
	if (!Route || !Pack) { return FVector::ZeroVector; }
	const FAtlasDrivePlace P = Route->At(Seconds);
	return Pack->MapToWorld(P.At, P.bBridge ? P.DeckM : -1.0e9);
}

void AAtlasDriveTest::Measure()
{
	if (!Route || !Pack) { return; }
	bWaiting = Pack->IsComputing();   // Step tries again when it is ready
	if (bWaiting) { return; }
	SeenVersion = Pack->GetCoverageVersion();
	Cells.Reset();
	const FAtlasCoverageLayer* Best = Pack->FindCoverageLayer(TEXT("best_server"));
	if (!Best) { return; }
	TArray<FAtlasDriveCell> Where;
	const TArray<AAtlasSite*> Sites = Pack->GetSites();
	for (const FAtlasCoverageEntry& E : Best->Entries)
	{
		Cells.Add(E.Label);
		FAtlasDriveCell& C = Where.AddDefaulted_GetRef();
		C.Site = Sites.IndexOfByPredicate([&E](const AAtlasSite* S) { return S->Sectors.ContainsByPredicate([&E](const FAtlasSector& X) { return X.Name == E.Label; }); });
		if (C.Site != INDEX_NONE) { C.At = Pack->WorldToMap(Sites[C.Site]->GetActorLocation()); }
	}
	auto World = [this](const FVector2D& At) { return Pack->MapToWorld(At, 0); };
	Result = Route->Simulate(
		[this, &World](const FVector2D& At)
		{
			FAtlasDriveLevels L;
			float Value = 0.f;
			uint8 Code = 0;
			const FVector W = World(At);
			if (!Pack->LayerValueAt(TEXT("rsrp"), W, L.RsrpDbm, Code) || !Pack->LayerValueAt(TEXT("best_server"), W, Value, Code)) { return L; }
			L.Cell = Code - 1;
			float Exact = 0.f;   // the map is rounded to 0.5 dB
			if (Cells.IsValidIndex(L.Cell) && Pack->CellRsrpAt(Cells[L.Cell], W, Exact)) { L.RsrpDbm = Exact; }
			if (Pack->LayerValueAt(TEXT("handover"), W, Value, Code) && Code != 255) { L.DominanceDb = FMath::Max(0.f, Value); }
			if (Pack->LayerValueAt(TEXT("overlap"), W, Value, Code)) { L.CloseCells = Code; }
			return L;
		},
		[this, &World](int32 Cell, const FVector2D& At, float& Dbm) { return Cells.IsValidIndex(Cell) && Pack->CellRsrpAt(Cells[Cell], World(At), Dbm); },
		Where, Idle);
	SamplePlaces.Reset();
	for (const FAtlasDriveSample& S : Result.Samples) { SamplePlaces.Add(PlaceAt(S.TimeS)); }
	ReselectionPlaces.Reset();
	for (const FAtlasDriveReselection& H : Result.Reselections) { ReselectionPlaces.Add(PlaceAt(H.TimeS)); }
	SetActorHiddenInGame(false);
}

void AAtlasDriveTest::SetIdleSettings(float MinRsrpDbm, float HysteresisDb, float ReselectionS)
{
	Idle.MinRsrpDbm = MinRsrpDbm;
	Idle.HysteresisDb = HysteresisDb;
	Idle.ReselectionS = ReselectionS;
	Measure();
}

void AAtlasDriveTest::SetPlaying(bool bOn)
{
	if (!HasResult()) { return; }
	if (bOn && TimeS >= GetDurationS()) { TimeS = 0.f; }
	bPlaying = bOn;
}

void AAtlasDriveTest::SetTime(float Seconds)
{
	TimeS = FMath::Clamp(Seconds, 0.f, GetDurationS());
}

int32 AAtlasDriveTest::CurrentIndex() const
{
	if (!HasResult()) { return INDEX_NONE; }
	const int32 Last = Result.Samples.Num() - 1;
	return TimeS >= GetDurationS() ? Last : FMath::Clamp(FMath::FloorToInt(TimeS + 1e-3f), 0, Last);   // one line per second
}

const FAtlasDriveSample* AAtlasDriveTest::Current() const
{
	const int32 i = CurrentIndex();
	return i == INDEX_NONE ? nullptr : &Result.Samples[i];
}

AAtlasSite* AAtlasDriveTest::CurrentSite() const
{
	const FAtlasDriveSample* S = Current();
	if (!S || S->bTunnel || !Cells.IsValidIndex(S->Cell) || !Pack) { return nullptr; }
	const FString& Name = Cells[S->Cell];
	for (AAtlasSite* Site : Pack->GetSites())
	{
		if (Site->Sectors.ContainsByPredicate([&Name](const FAtlasSector& X) { return X.Name == Name; })) { return Site; }
	}
	return nullptr;
}

FLinearColor AAtlasDriveTest::SampleColor(const FAtlasDriveSample& S) const
{
	if (S.bTunnel) { return FLinearColor(0.35f, 0.35f, 0.35f); }
	if (S.Cell == INDEX_NONE) { return FLinearColor(0.06f, 0.06f, 0.06f); }
	const FAtlasCoverageLayer* Shown = Pack->GetActiveCoverage();
	const bool bGap = Shown && Shown->Id == TEXT("handover"), bClose = Shown && Shown->Id == TEXT("overlap"), bCell = Shown && Shown->bSectors;
	const float Value = bGap ? S.DominanceDb : bClose ? S.CloseCells : S.RsrpDbm;
	const FAtlasCoverageLayer* Layer = bGap || bClose || bCell ? Shown : Pack->FindCoverageLayer(TEXT("rsrp"));
	if (!Layer) { return FLinearColor::White; }
	for (const FAtlasCoverageEntry& E : Layer->Entries)
	{
		if (bCell ? E.Label == Cells[S.Cell] : Value >= E.Min) { return FLinearColor::FromSRGBColor(E.Color); }
	}
	return FLinearColor::White;
}

void AAtlasDriveTest::Step(float DeltaSeconds, bool bWait, const FVector& Camera)
{
	if (!Route || !Pack) { return; }
	if (!Pack->IsComputing() && (bWaiting || SeenVersion != Pack->GetCoverageVersion())) { Measure(); }
	if (!HasResult()) { return; }
	if (bPlaying && !bWait)
	{
		SetTime(TimeS + DeltaSeconds * Speed);
		if (TimeS >= GetDurationS()) { bPlaying = false; }
	}
	const FVector At = PlaceAt(TimeS);
	SetActorLocationAndRotation(At, FRotator(0, Route->At(TimeS).HeadingDeg - 90.0, 0));
	SetActorScale3D(FVector(FMath::Max(1.0, FVector::Dist(At, Camera) / 9000.0)));   // always visible
}

FString AAtlasDriveTest::Summary() const
{
	FString Out = FString::Printf(TEXT("%.1f m, %.2f s, mean %.2f dBm, min %.1f, good %.4f, none %.4f, weak %.4f, pollution %.4f, overshoot %.4f, cells %d, reselections"),
		GetLengthM(), GetDurationS(), Result.MeanRsrpDbm, Result.MinRsrpDbm, Result.GoodShare, Result.NoServiceShare, Result.WeakDominanceShare, Result.PollutionShare, Result.OvershootShare, Result.Cells);
	for (const FAtlasDriveReselection& H : Result.Reselections) { Out += FString::Printf(TEXT(" %.1f:%s>%s"), H.TimeS, *CellName(H.From), *CellName(H.To)); }
	return Out;
}

FString AAtlasDriveTest::SaveCsv()
{
	if (!HasResult()) { return FString(); }
	auto Quote = [](const FString& V) { return V.Contains(TEXT(",")) || V.Contains(TEXT("\"")) ? TEXT("\"") + V.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\"") : V; };
	FString Csv = TEXT("source,model,time_s,lat,lon,distance_m,speed_kmh,cell,rsrp_dbm,dominance_db,cells_within_6db,site_distance_m,overshooting,event\n");
	const FString Model = Pack->GetModel().IsEmpty() ? FString(TEXT("map")) : Pack->GetModel();
	int32 Next = 0;
	for (int32 i = 0; i < Result.Samples.Num(); ++i)
	{
		const FAtlasDriveSample& S = Result.Samples[i];
		FString Event;
		for (; Next < Result.Reselections.Num() && Result.Reselections[Next].TimeS <= S.TimeS + 1e-6; ++Next)
		{
			const FAtlasDriveReselection& H = Result.Reselections[Next];
			Event += FString::Printf(TEXT("%sreselection from %s"), Event.IsEmpty() ? TEXT("") : TEXT(" + "), *CellName(H.From));
		}
		if (Event.IsEmpty() && (S.bTunnel || S.Cell == INDEX_NONE)) { Event = S.bTunnel ? TEXT("tunnel") : TEXT("no service"); }
		double Lat = 0, Lon = 0, Alt = 0;
		Pack->WorldToGeo(SamplePlaces[i], Lat, Lon, Alt);
		const FAtlasDrivePlace P = Route->At(S.TimeS);
		const bool bValue = !S.bTunnel && S.Cell != INDEX_NONE;
		Csv += FString::Printf(TEXT("simulated,%s,%.1f,%.6f,%.6f,%.0f,%.0f,%s,%s,%s,%s,%s,%d,%s\n"), *Model, S.TimeS, Lat, Lon, P.DistanceM, P.Kmh,
			bValue ? *Quote(CellName(S.Cell)) : TEXT(""), bValue ? *FString::Printf(TEXT("%.1f"), S.RsrpDbm) : TEXT(""), bValue && S.DominanceDb < 99.f ? *FString::Printf(TEXT("%.1f"), S.DominanceDb) : TEXT(""),
			bValue && S.CloseCells > 0 ? *FString::FromInt(S.CloseCells) : TEXT(""), bValue ? *FString::Printf(TEXT("%.0f"), S.SiteDistanceM) : TEXT(""), S.bOvershoot ? 1 : 0, *Quote(Event));
	}
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("AtlasScape") /
		FString::Printf(TEXT("drive_%s_%s.csv"), *FPaths::GetCleanFilename(Pack->PackDirectory), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"))));
	const bool bOk = FFileHelper::SaveStringToFile(Csv, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Message = bOk ? TEXT("Saved: ") + File : TEXT("The file could not be written: ") + File;
	return bOk ? File : FString();
}
