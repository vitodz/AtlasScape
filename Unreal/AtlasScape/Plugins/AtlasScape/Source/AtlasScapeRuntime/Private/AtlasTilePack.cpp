// AtlasScape - tile pack loader
#include "AtlasTilePack.h"

#include "AtlasLos.h"

#include "AtlasDrive.h"
#include "AtlasGeo.h"
#include "AtlasGlb.h"
#include "AtlasRadioSession.h"
#include "AtlasGroundTile.h"
#include "AtlasRoadLayer.h"
#include "AtlasBuildingTile.h"
#include "AtlasSite.h"

#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "HttpModule.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageUtils.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/Engine.h"
#if WITH_EDITOR
#include "Editor.h"
#include "LevelEditorViewport.h"
#include "SceneView.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogAtlasScape, Log, All);

namespace
{
	FString BytesToString(const TArray<uint8>& Bytes)
	{
		const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		return FString(Conv.Length(), Conv.Get());
	}

}

AAtlasTilePack::AAtlasTilePack()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	SiteClass = AAtlasSite::StaticClass();
}

// ------------------------------------------------------------------ files

FString AAtlasTilePack::DiskPath(const FString& Rel) const
{
	return FPaths::Combine(FPaths::ProjectContentDir(), PackDirectory, Rel);
}

void AAtlasTilePack::ReadFileAsync(const FString& Rel, TFunction<void(bool, const TArray<uint8>&)> Done)
{
	TArray<uint8> Bytes;
	if (FFileHelper::LoadFileToArray(Bytes, *DiskPath(Rel), FILEREAD_Silent))
	{
		Done(true, Bytes);
		return;
	}
	if (BaseUrl.IsEmpty())
	{
		UE_LOG(LogAtlasScape, Warning, TEXT("File not found: %s"), *DiskPath(Rel));
		Done(false, Bytes);
		return;
	}
	// Fallback: HTTP (e.g. a local server when the packaged build has no files).
	FString Url = BaseUrl;
	if (!Url.EndsWith(TEXT("/"))) { Url += TEXT("/"); }
	Url += Rel;
	bWaitingHttp = true;
	TWeakObjectPtr<AAtlasTilePack> Weak(this);
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(Url);
	Req->SetVerb(TEXT("GET"));
	Req->OnProcessRequestComplete().BindLambda(
		[Weak, Done, Url](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk)
		{
			if (!Weak.IsValid()) { return; }
			Weak->bWaitingHttp = false;
			const bool bGood = bOk && Resp.IsValid() && Resp->GetResponseCode() == 200;
			if (!bGood) { UE_LOG(LogAtlasScape, Warning, TEXT("HTTP failed: %s"), *Url); }
			static const TArray<uint8> Empty;
			Done(bGood, bGood ? Resp->GetContent() : Empty);
		});
	Req->ProcessRequest();
}

// ------------------------------------------------------------------ loading

void AAtlasTilePack::BeginPlay()
{
	Super::BeginPlay();
	StartLoading();
}

bool AAtlasTilePack::IsEditorPreviewWorld() const
{
	const UWorld* World = GetWorld();
	return World && World->WorldType == EWorldType::Editor && !HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject);
}

bool AAtlasTilePack::ShouldTickIfViewportsOnly() const
{
	return bPreviewInEditor && IsEditorPreviewWorld();
}

void AAtlasTilePack::ClearLoaded()
{
	for (UProceduralMeshComponent* Mesh : Meshes) { if (Mesh) { Mesh->DestroyComponent(); } }
	Meshes.Reset();
	for (AAtlasSite* Site : SiteActors) { if (IsValid(Site)) { Site->Destroy(); } }
	SiteActors.Reset();
	for (AAtlasGroundTile* Ground : GroundTiles) { if (IsValid(Ground)) { Ground->Destroy(); } }
	GroundTiles.Reset();
	for (AAtlasRoadLayer* Layer : RoadLayers) { if (IsValid(Layer)) { Layer->Destroy(); } }
	RoadLayers.Reset();
	Network.Reset();
	for (AAtlasBuildingTile* B : BuildingTiles) { if (IsValid(B)) { B->Destroy(); } }
	BuildingTiles.Reset();
	for (AAtlasLandmark* L : Landmarks) { if (IsValid(L)) { L->Destroy(); } }
	Landmarks.Reset();
	LandmarkInfos.Reset();
	for (FAtlasLandmarkCategory& C : LandmarkCategories) { C.Count = 0; }
	RoadLayerInfos.Reset();
	ClutterColorMaterials.Reset();
	for (FAtlasClutterLayer& L : ClutterLayers) { L.AreaKm2 = 0.f; }
	Coverage = BaseCoverage = FAtlasCoverage();
	DifferenceLayer = FAtlasCoverageLayer();
	Compare = EAtlasCompare::After;
	Shining.Reset();
	ShineLight = 0.f;
	ShineTexture = nullptr;
	RepaintQueue.Reset();
	ComputeOptions.Reset();
	Radio.Reset();
	bComputing = bComputeAgain = bNewCoverage = bPrepared = false;
	Models.Reset();
	Model.Reset();
	ShownModel.Reset();
	ComputeError.Reset();
	++LoadSerial;   // a calculation still running is for the old map
	Tiles.Reset();
	TileLookup.Reset();
	Queue.Reset();
	TotalFiles = DoneFiles = 0;
	bWaitingHttp = bLoaded = bStarted = false;
	Status = TEXT("Idle");
}

void AAtlasTilePack::ReloadPreview()
{
	ClearLoaded();
	if (bPreviewInEditor && IsEditorPreviewWorld()) { StartLoading(); }
}

void AAtlasTilePack::Destroyed()
{
	StopPreviewTicker();
	ClearLoaded();
	Super::Destroyed();
}

void AAtlasTilePack::BeginDestroy()
{
	StopPreviewTicker();
	Super::BeginDestroy();
}

#if WITH_EDITOR
void AAtlasTilePack::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (IsEditorPreviewWorld() && !IsRunningCommandlet()) { StartPreviewTicker(); }
}
#endif

void AAtlasTilePack::StartPreviewTicker()
{
	if (PreviewTicker.IsValid()) { return; }
	PreviewTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float) { return TickPreview(); }));
}

void AAtlasTilePack::StopPreviewTicker()
{
	if (PreviewTicker.IsValid()) { FTSTicker::RemoveTicker(PreviewTicker); PreviewTicker.Reset(); }
}

bool AAtlasTilePack::TickPreview()
{
	// Keeps running once loaded, because Reload Preview starts the loading again.
	if (!IsEditorPreviewWorld() || bLoaded) { return true; }
	if (!bStarted)
	{
		if (bPreviewInEditor) { StartLoading(); }
		return true;
	}
	// In the background the editor runs at about 3 frames per second, so each one reads more files.
	const double Budget = FApp::HasFocus() ? 0.010 : 0.200;
	const double End = FPlatformTime::Seconds() + Budget;
	while (LoadNextFile() && FPlatformTime::Seconds() < End) {}
	return true;
}

#if WITH_EDITOR
void AAtlasTilePack::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Member = Event.MemberProperty ? Event.MemberProperty->GetFName() : NAME_None;
	if (Member == GET_MEMBER_NAME_CHECKED(AAtlasTilePack, ClutterLayers)) { ApplyClutterLayers(); return; }
	if (Member == GET_MEMBER_NAME_CHECKED(AAtlasTilePack, LandmarkCategories)) { ApplyLandmarkCategories(); return; }
	if (Member == GET_MEMBER_NAME_CHECKED(AAtlasTilePack, CoverageLayer) || Member == GET_MEMBER_NAME_CHECKED(AAtlasTilePack, CoverageOpacity))
	{
		ApplyCoverage();
		return;
	}
	if (Member == GET_MEMBER_NAME_CHECKED(AAtlasTilePack, bShowCursorInfoInEditor)) { return; }
	if (IsEditorPreviewWorld()) { ReloadPreview(); }
}
#endif

void AAtlasTilePack::UpdateEditorCursorInfo()
{
#if WITH_EDITOR
	if (!bShowCursorInfoInEditor || !GEngine) { return; }
	FLevelEditorViewportClient* Client = GCurrentLevelEditingViewportClient;
	if (!Client || !Client->Viewport || Client->GetWorld() != GetWorld()) { return; }
	FViewport* Viewport = Client->Viewport;
	const FIntPoint Mouse(Viewport->GetMouseX(), Viewport->GetMouseY());
	const FIntPoint Size = Viewport->GetSizeXY();
	const uint64 Key = 0xA71A5000ull + static_cast<uint64>(GetUniqueID());
	if (Mouse.X < 0 || Mouse.Y < 0 || Mouse.X >= Size.X || Mouse.Y >= Size.Y) { return; }

	FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(Viewport, Client->GetScene(), Client->EngineShowFlags)
		.SetRealtimeUpdate(Client->IsRealtime()));
	FSceneView* View = Client->CalcSceneView(&Family);
	if (!View) { return; }
	FVector Origin, Dir;
	View->DeprojectFVector2D(FVector2D(Mouse), Origin, Dir);
	FVector Hit;
	if (!RaycastTerrain(Origin, Dir, Hit))
	{
		EditorCursorInfo = TEXT("Outside the map");
	}
	else
	{
		double Lat, Lon, Alt, E, N;
		WorldToGeo(Hit, Lat, Lon, Alt);
		WorldToUtm(Hit, E, N);
		const int32 Code = ClutterAt(Hit);
		EditorCursorInfo = FString::Printf(TEXT("Lat %.6f  Lon %.6f  |  Alt %.1f m  |  Clutter %d %s  |  UTM %d%s  E %.1f  N %.1f"),
			Lat, Lon, Alt, Code, *ClutterName(Code), UtmZone, bUtmNorth ? TEXT("N") : TEXT("S"), E, N);
	}
	GEngine->AddOnScreenDebugMessage(Key, 0.5f, FColor::White, EditorCursorInfo, false, FVector2D(1.2f, 1.2f));
#endif
}

void AAtlasTilePack::StartLoading()
{
	// Command line: -AtlasPack=alger shows Content/TilePack/alger.
	FString Pack;
	if (FParse::Value(FCommandLine::Get(), TEXT("AtlasPack="), Pack)) { PackDirectory = TEXT("TilePack") / Pack; }
	bStarted = true;
	Status = TEXT("Reading georef.json");
	ReadFileAsync(TEXT("georef.json"), [this](bool bOk, const TArray<uint8>& Bytes)
	{
		if (bOk) { OnGeoref(Bytes); }
		else { Status = FString::Printf(TEXT("georef.json not found in Content/%s"), *PackDirectory); }
	});
}

void AAtlasTilePack::OnGeoref(const TArray<uint8>& Bytes)
{
	TSharedPtr<FJsonObject> J;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(BytesToString(Bytes)), J) || !J.IsValid())
	{
		Status = TEXT("invalid georef.json");
		return;
	}
	const TSharedPtr<FJsonObject> O = J->GetObjectField(TEXT("origin_wgs84"));
	const TSharedPtr<FJsonObject> P = J->GetObjectField(TEXT("projection"));
	OriginLatitude = O->GetNumberField(TEXT("lat"));
	OriginLongitude = O->GetNumberField(TEXT("lon"));
	UtmZone = static_cast<int32>(P->GetNumberField(TEXT("zone")));
	bUtmNorth = P->GetStringField(TEXT("hemisphere")) != TEXT("S");
	OriginEasting = P->GetNumberField(TEXT("origin_easting"));
	OriginNorthing = P->GetNumberField(TEXT("origin_northing"));
	TileSizeM = J->GetNumberField(TEXT("tile_size_m"));
	TerrainStepM = J->GetNumberField(TEXT("terrain_step_m"));

	const TArray<TSharedPtr<FJsonValue>>* Sources;
	if (J->TryGetArrayField(TEXT("sources"), Sources))
	{
		TArray<FString> Parts;
		for (const TSharedPtr<FJsonValue>& S : *Sources) { Parts.Add(S->AsString()); }
		Attribution = FString::Join(Parts, TEXT(" | "));
	}

	Tiles.Reset();
	Queue.Reset();
	PackMinE = PackMinN = TNumericLimits<double>::Max();
	for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("tiles")))
	{
		const TSharedPtr<FJsonObject> T = V->AsObject();
		FTile Tile;
		Tile.Name = T->GetStringField(TEXT("name"));
		Tile.MinE = T->GetNumberField(TEXT("min_e"));
		Tile.MinN = T->GetNumberField(TEXT("min_n"));
		Tile.SizeM = T->GetNumberField(TEXT("size_m"));
		Tile.TerrainFile = T->GetStringField(TEXT("terrain"));
		T->TryGetStringField(TEXT("buildings"), Tile.BuildingsFile);
		T->TryGetStringField(TEXT("building_index"), Tile.BuildingIndexFile);
		const TSharedPtr<FJsonObject>* Roads;
		if (T->TryGetObjectField(TEXT("roads"), Roads))
		{
			for (const auto& Pair : (*Roads)->Values) { Tile.RoadFiles.Add(FString(Pair.Key), Pair.Value->AsString()); }
		}
		Tile.GridN = FMath::RoundToInt(Tile.SizeM / TerrainStepM) + 1;
		PackMinE = FMath::Min(PackMinE, Tile.MinE);
		PackMinN = FMath::Min(PackMinN, Tile.MinN);
		Tiles.Add(Tile);
	}
	TilesPerSide = FMath::RoundToInt(FMath::Sqrt(static_cast<float>(Tiles.Num())));
	TileLookup.Reset();
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		TileLookup.Add(FIntPoint(FMath::RoundToInt((Tiles[i].MinE - PackMinE) / TileSizeM),
			FMath::RoundToInt((Tiles[i].MinN - PackMinN) / TileSizeM)), i);
	}
	// Terrain first (the sites need the ground), buildings after.
	for (int32 i = 0; i < Tiles.Num(); ++i) { Queue.Add({Tiles[i].TerrainFile, i, true}); }
	if (bLoadBuildings)
	{
		for (int32 i = 0; i < Tiles.Num(); ++i)
		{
			if (!Tiles[i].BuildingsFile.IsEmpty()) { Queue.Add({Tiles[i].BuildingsFile, i, false}); }
		}
	}
	RoadLayerInfos.Reset();
	const TArray<TSharedPtr<FJsonValue>>* LayerArray;
	if (J->TryGetArrayField(TEXT("road_layers"), LayerArray))
	{
		for (const TSharedPtr<FJsonValue>& V : *LayerArray)
		{
			const TSharedPtr<FJsonObject> L = V->AsObject();
			FRoadLayerInfo Info;
			Info.Name = L->GetStringField(TEXT("name"));
			Info.WidthM = static_cast<float>(L->GetNumberField(TEXT("width_m")));
			const TArray<TSharedPtr<FJsonValue>>* Rgb;
			if (L->TryGetArrayField(TEXT("color"), Rgb) && Rgb->Num() >= 3)
			{
				Info.Color = FLinearColor((*Rgb)[0]->AsNumber(), (*Rgb)[1]->AsNumber(), (*Rgb)[2]->AsNumber());
			}
			RoadLayerInfos.Add(Info);
		}
	}
	if (bLoadRoads)
	{
		// Layer order from georef.json (widest first), then tile order.
		for (const FRoadLayerInfo& Info : RoadLayerInfos)
		{
			for (int32 i = 0; i < Tiles.Num(); ++i)
			{
				if (const FString* Rel = Tiles[i].RoadFiles.Find(Info.Name)) { Queue.Add({*Rel, i, false, Info.Name}); }
			}
		}
	}
	FString RoadsFile;
	if (bLoadRoads && J->TryGetStringField(TEXT("roads_file"), RoadsFile))
	{
		// After the terrain: the roads need its heights.
		FPendingFile File;
		File.RelPath = RoadsFile;
		File.bTerrain = false;
		File.bRoadLines = true;
		Queue.Add(File);
	}
	FString LandmarksFile;
	if (bLoadLandmarks && J->TryGetStringField(TEXT("landmarks"), LandmarksFile))
	{
		ReadFileAsync(LandmarksFile, [this](bool bOk, const TArray<uint8>& B) { if (bOk) { OnLandmarks(B); } });
	}
	TotalFiles = Queue.Num();
	DoneFiles = 0;

	const TSharedPtr<FJsonObject>* C;
	if (J->TryGetObjectField(TEXT("clutter"), C))
	{
		ClutterMinE = (*C)->GetNumberField(TEXT("min_e"));
		ClutterMinN = (*C)->GetNumberField(TEXT("min_n"));
		ClutterRes = (*C)->GetNumberField(TEXT("res_m"));
		const TSharedPtr<FJsonObject>* Classes;
		if ((*C)->TryGetObjectField(TEXT("classes"), Classes))
		{
			for (const auto& KV : (*Classes)->Values) { ClutterNames.Add(FCString::Atoi(*KV.Key), KV.Value->AsString()); }
		}
		const FString File = (*C)->GetStringField(TEXT("file"));
		ReadFileAsync(File, [this](bool bOk, const TArray<uint8>& B) { if (bOk) { OnClutter(B); } });
	}
	FString CoverageFile;
	if (J->TryGetStringField(TEXT("coverage"), CoverageFile))
	{
		ReadFileAsync(CoverageFile, [this](bool bOk, const TArray<uint8>& B) { if (bOk) { OnCoverageIndex(B); } });
	}
	Status = FString::Printf(TEXT("Loading %d files"), TotalFiles);
}

void AAtlasTilePack::OnClutter(const TArray<uint8>& Bytes)
{
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	TSharedPtr<IImageWrapper> W = Module.CreateImageWrapper(EImageFormat::PNG);
	TArray<uint8> Raw;
	if (W.IsValid() && W->SetCompressed(Bytes.GetData(), Bytes.Num()) && W->GetRaw(ERGBFormat::Gray, 8, Raw))
	{
		ClutterCols = static_cast<int32>(W->GetWidth());
		ClutterRows = static_cast<int32>(W->GetHeight());
		ClutterCodes = MoveTemp(Raw);
	}
}

// ------------------------------------------------------------------ radio coverage

void AAtlasTilePack::OnCoverageIndex(const TArray<uint8>& Bytes)
{
	if (!Coverage.ParseIndex(BytesToString(Bytes)))
	{
		UE_LOG(LogAtlasScape, Warning, TEXT("invalid coverage.json"));
		return;
	}
	// Optional: what is needed to compute again (written by scripts/build_area.py). The inputs are local files.
	const FString ComputeFile = DiskPath(TEXT("coverage/compute.json"));
	FString ComputeText;
	TSharedPtr<FJsonObject> Options;
	if (FPaths::FileExists(ComputeFile) && FFileHelper::LoadFileToString(ComputeText, *ComputeFile)
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ComputeText), Options) && Options.IsValid())
	{
		for (const TCHAR* Key : {TEXT("dem"), TEXT("clutter"), TEXT("clutter-table"), TEXT("sites"), TEXT("antennas")})
		{
			FString Path;
			if (!Options->TryGetStringField(Key, Path)) { continue; }
			if (FPaths::IsRelative(Path)) { Path = FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(DiskPath(TEXT(""))), Path); }
			if (!FPaths::FileExists(Path) && !FPaths::DirectoryExists(Path))
			{
				UE_LOG(LogAtlasScape, Log, TEXT("No recalculation: missing data (%s). Run scripts/build_area.py."), Key);
				Options.Reset();
				break;
			}
			Options->SetStringField(Key, Path);
		}
		if (Options.IsValid())
		{
			for (const auto& Field : Options->Values) { ComputeOptions.Add(FString(*Field.Key), Field.Value->AsString()); }
			// Two cores stay free for the 3D view.
			ComputeOptions.Add(TEXT("threads"), FString::FromInt(FMath::Max(1, FPlatformMisc::NumberOfCoresIncludingHyperthreads() - 2)));
			Models = FAtlasRadioSession::Models(ComputeOptions);
			if (Models.Num() > 0) { Model = ShownModel = Models[0].Id; }
		}
	}
	for (int32 i = 0; i < Coverage.Layers.Num(); ++i)
	{
		const FString File = Coverage.Layers[i].File;
		ReadFileAsync(File, [this, i, File](bool bOk, const TArray<uint8>& B)
		{
			if (!bOk) { return; }
			if (!Coverage.SetCodes(i, B)) { UE_LOG(LogAtlasScape, Warning, TEXT("%s: invalid coverage image"), *File); return; }
			BaseCoverage = Coverage;
			if (Coverage.Layers[i].Id == CoverageLayer) { ApplyCoverage(); }
		});
	}
}

void AAtlasTilePack::ApplyCoverage()
{
	const FAtlasCoverageLayer* Layer = GetActiveCoverage();
	const UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		for (AAtlasGroundTile* G : GroundTiles) { if (IsValid(G)) { G->ShowCoverage(Coverage, Layer, CoverageOpacity); } }
		return;
	}
	// In the game: a few tiles per frame, so that the picture never freezes.
	const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0);
	FVector Near = Camera ? Camera->GetCameraLocation() : FVector::ZeroVector;
	if (Camera)
	{
		FVector Hit;
		if (RaycastTerrain(Near, Camera->GetCameraRotation().Vector(), Hit)) { Near = (Near + Hit) * 0.5; }
	}
	double E, N;
	WorldToLocalM(Near, E, N);
	RepaintQueue = GroundTiles;
	RepaintQueue.RemoveAll([](const TObjectPtr<AAtlasGroundTile>& G) { return !IsValid(G); });
	auto Far = [E, N](const AAtlasGroundTile& G) { return FMath::Square(G.MinEastingM + G.SizeM / 2 - E) + FMath::Square(G.MinNorthingM + G.SizeM / 2 - N); };
	// The next one is taken at the end.
	RepaintQueue.Sort([&Far](const AAtlasGroundTile& A, const AAtlasGroundTile& B) { return Far(A) > Far(B); });
}

void AAtlasTilePack::RepaintSome()
{
	if (RepaintQueue.Num() == 0) { return; }
	const FAtlasCoverageLayer* Layer = GetActiveCoverage();
	const double End = FPlatformTime::Seconds() + 0.006;
	while (RepaintQueue.Num() > 0)
	{
		AAtlasGroundTile* G = RepaintQueue.Pop();
		if (IsValid(G)) { G->ShowCoverage(Coverage, Layer, CoverageOpacity); }
		if (FPlatformTime::Seconds() > End) { break; }
	}
}

const FAtlasCoverageLayer* AAtlasTilePack::GetActiveCoverage() const
{
	if (!bNewCoverage || Compare == EAtlasCompare::After) { return Coverage.Find(CoverageLayer); }
	if (Compare == EAtlasCompare::Before) { return BaseCoverage.Find(CoverageLayer); }
	return Coverage.Find(CoverageLayer) ? &DifferenceLayer : nullptr;
}

void AAtlasTilePack::UpdateDifference()
{
	const TCHAR* Id = CoverageLayer == TEXT("sinr") ? TEXT("sinr") : TEXT("rsrp");
	const FAtlasCoverageLayer* Before = BaseCoverage.Find(Id);
	const FAtlasCoverageLayer* After = Coverage.Find(Id);
	DifferenceLayer = Before && After ? FAtlasCoverage::Difference(*Before, *After) : FAtlasCoverageLayer();
}

void AAtlasTilePack::SetCompare(EAtlasCompare Mode)
{
	if (Compare == Mode) { return; }
	Compare = Mode;
	if (bNewCoverage) { UpdateDifference(); ApplyCoverage(); PaintShine(); }
}

bool AAtlasTilePack::CanCompute(const FString& SectorName) const
{
	const FAtlasCoverageLayer* Best = Coverage.Find(TEXT("best_server"));
	return ComputeOptions.Num() > 0 && Best && Best->Entries.ContainsByPredicate([&SectorName](const FAtlasCoverageEntry& E) { return E.Label == SectorName; });
}

void AAtlasTilePack::SetAntenna(AAtlasSite* Site, int32 Sector, float AzimuthDeg, float MechTiltDeg, float ElecTiltDeg)
{
	if (!IsValid(Site) || !Site->Sectors.IsValidIndex(Sector) || !CanCompute(Site->Sectors[Sector].Name)) { return; }
	FAtlasSector& S = Site->Sectors[Sector];
	S.AzimuthDeg = FMath::Fmod(FMath::Fmod(AzimuthDeg, 360.f) + 360.f, 360.f);
	S.MechTiltDeg = MechTiltDeg;
	S.ElecTiltDeg = ElecTiltDeg;
	Site->RebuildVisual();
	bComputeAgain = true;
	StartCompute();
}

FString AAtlasTilePack::SettingsPath() const
{
	FString File;
	if (FParse::Value(FCommandLine::Get(), TEXT("AtlasSettings="), File)) { return File; }
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AtlasScape"), FPaths::GetCleanFilename(PackDirectory) + TEXT("_antennas.csv")));
}

bool AAtlasTilePack::HasUnsavedAntennas() const
{
	for (const AAtlasSite* Site : SiteActors)
	{
		if (!IsValid(Site)) { continue; }
		for (const FAtlasSector& S : Site->Sectors)
		{
			const FVector3f* Saved = SavedAntennas.Find(S.Name);
			const FVector3f Kept = Saved ? *Saved : FVector3f(S.BaseAzimuthDeg, S.BaseMechTiltDeg, S.BaseElecTiltDeg);
			if (!Kept.Equals(FVector3f(S.AzimuthDeg, S.MechTiltDeg, S.ElecTiltDeg), 0.002f)) { return true; }
		}
	}
	return false;
}

bool AAtlasTilePack::SaveAntennas()
{
	TMap<FString, FVector3f> Next = SavedAntennas;
	for (const AAtlasSite* Site : SiteActors)
	{
		if (!IsValid(Site)) { continue; }
		for (const FAtlasSector& S : Site->Sectors)
		{
			if (S.IsChanged()) { Next.Add(S.Name, FVector3f(S.AzimuthDeg, S.MechTiltDeg, S.ElecTiltDeg)); }
			else { Next.Remove(S.Name); }
		}
	}
	FString Text = TEXT("sector,azimuth_deg,mech_tilt_deg,elec_tilt_deg\n");
	for (const auto& Row : Next) { Text += FString::Printf(TEXT("%s,%.3f,%.3f,%.3f\n"), *Row.Key, Row.Value.X, Row.Value.Y, Row.Value.Z); }
	// Written beside, then moved: a failure never damages the previous file.
	const FString File = SettingsPath(), Temp = File + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) || !IFileManager::Get().Move(*File, *Temp, true))
	{
		SaveError = File;
		UE_LOG(LogAtlasScape, Warning, TEXT("Could not save: %s"), *File);
		return false;
	}
	SaveError.Reset();
	SavedAntennas = MoveTemp(Next);
	UE_LOG(LogAtlasScape, Log, TEXT("Settings saved: %s"), *File);
	return true;
}

void AAtlasTilePack::LoadAntennas()
{
	SavedAntennas.Reset();
	SaveError.Reset();
	const UWorld* World = GetWorld();
	TArray<FString> Lines;
	if (!World || !World->IsGameWorld() || !FPaths::FileExists(SettingsPath()) || !FFileHelper::LoadFileToStringArray(Lines, *SettingsPath())) { return; }
	for (const FString& Line : Lines)
	{
		TArray<FString> F;
		Line.ParseIntoArray(F, TEXT(","), false);
		if (F.Num() == 4 && F[1].IsNumeric() && F[2].IsNumeric() && F[3].IsNumeric()) { SavedAntennas.Add(F[0], FVector3f(FCString::Atof(*F[1]), FCString::Atof(*F[2]), FCString::Atof(*F[3]))); }
	}
	for (AAtlasSite* Site : SiteActors)
	{
		if (!IsValid(Site)) { continue; }
		for (int32 i = 0; i < Site->Sectors.Num(); ++i)
		{
			if (const FVector3f* A = SavedAntennas.Find(Site->Sectors[i].Name)) { SetAntenna(Site, i, A->X, A->Y, A->Z); }
		}
	}
}

void AAtlasTilePack::PrepareCompute()
{
	if (!Radio && ComputeOptions.Num() > 0) { StartCompute(); }
}

void AAtlasTilePack::SetModel(const FString& Id)
{
	if (Id == Model || !Models.ContainsByPredicate([&Id](const FAtlasRadioModel& M) { return M.Id == Id; })) { return; }
	Model = Id;
	bComputeAgain = true;
	StartCompute();
}

void AAtlasTilePack::NextModel()
{
	if (Models.Num() == 0) { return; }
	const int32 Now = Models.IndexOfByPredicate([this](const FAtlasRadioModel& M) { return M.Id == Model; });
	SetModel(Models[(Now + 1) % Models.Num()].Id);
}

void AAtlasTilePack::StartCompute()
{
	if (bComputing || ComputeOptions.Num() == 0) { return; }   // OnComputed starts the next one
	bComputing = true;
	ComputeError.Reset();
	const bool bChanged = bComputeAgain;
	bComputeAgain = false;
	TArray<FAtlasRadioAntenna> Antennas, BaseAntennas;
	for (const AAtlasSite* Site : SiteActors)
	{
		if (!IsValid(Site)) { continue; }
		for (const FAtlasSector& S : Site->Sectors)
		{
			if (!CanCompute(S.Name)) { continue; }
			Antennas.Add({S.Name, S.AzimuthDeg, S.MechTiltDeg, S.ElecTiltDeg});
			BaseAntennas.Add({S.Name, S.BaseAzimuthDeg, S.BaseMechTiltDeg, S.BaseElecTiltDeg});
		}
	}
	const bool bOpen = !Radio.IsValid();
	if (bOpen) { Radio = MakeShared<FAtlasRadioSession, ESPMode::ThreadSafe>(); }
	Async(EAsyncExecution::Thread, [Weak = TWeakObjectPtr<AAtlasTilePack>(this), Session = Radio, Options = ComputeOptions, Antennas = MoveTemp(Antennas), BaseAntennas = MoveTemp(BaseAntennas),
		Used = Model, bNewModel = Model != ShownModel, bOpen, bChanged, Serial = LoadSerial]()
	{
		TSharedRef<FAtlasRadioResult, ESPMode::ThreadSafe> Result = MakeShared<FAtlasRadioResult, ESPMode::ThreadSafe>();
		TSharedRef<FAtlasRadioResult, ESPMode::ThreadSafe> Base = MakeShared<FAtlasRadioResult, ESPMode::ThreadSafe>();
		if (!bOpen || Session->Open(Options, Result->Error))
		{
			if (bChanged && bNewModel) { *Base = Session->Compute(BaseAntennas, Used); }
			if (bChanged) { *Result = Session->Compute(Antennas, Used); }
		}
		AsyncTask(ENamedThreads::GameThread, [Weak, Result, Base, Used, bChanged, Serial]()
		{
			if (Weak.IsValid() && Weak->LoadSerial == Serial) { Weak->OnComputed(*Result, *Base, Used, bChanged); }
		});
	});
}

void AAtlasTilePack::OnComputed(const FAtlasRadioResult& Result, const FAtlasRadioResult& Base, const FString& UsedModel, bool bChanged)
{
	bComputing = false;
	if (!Result.Error.IsEmpty())
	{
		ComputeError = Result.Error;
		UE_LOG(LogAtlasScape, Warning, TEXT("Recalculation failed: %s"), *Result.Error);
		if (Result.Cols == 0 && !bNewCoverage) { Radio.Reset(); }   // try to open the files again next time
		bComputeAgain = false;
		Model = ShownModel;
		return;
	}
	if (bChanged)
	{
		if (Coverage.SetResult(Result, OriginEasting, OriginNorthing))
		{
			ComputeSeconds = static_cast<float>(Result.Seconds + Base.Seconds);
			if (Base.Cols > 0) { BaseCoverage.SetResult(Base, OriginEasting, OriginNorthing); }
			ShownModel = UsedModel;
			bNewCoverage = false;
			for (const AAtlasSite* Site : SiteActors)
			{
				if (IsValid(Site)) { for (const FAtlasSector& S : Site->Sectors) { bNewCoverage |= S.IsChanged(); } }
			}
			if (!bNewCoverage) { Coverage = BaseCoverage; Compare = EAtlasCompare::After; }
			++CoverageVersion;
			UpdateDifference();
			ApplyCoverage();
			PaintShine();   // the area of the cell has changed
		}
		else { ComputeError = TEXT("the computed grid does not match the map"); Model = ShownModel; bComputeAgain = false; }
	}
	if (bComputeAgain) { StartCompute(); }
}

bool AAtlasTilePack::CompareAreas(const FString& SectorName, float& CellBefore, float& CellAfter, float& MapBefore, float& MapAfter) const
{
	float Mean = 0;
	const FAtlasCoverageLayer* Before = BaseCoverage.Find(TEXT("rsrp"));
	const FAtlasCoverageLayer* After = Coverage.Find(TEXT("rsrp"));
	if (!Before || !After || !ServedAreaIn(BaseCoverage, SectorName, CellBefore, Mean) || !ServedAreaIn(Coverage, SectorName, CellAfter, Mean)) { return false; }
	MapBefore = static_cast<float>(BaseCoverage.AreaAbove(*Before, -115.0));
	MapAfter = static_cast<float>(Coverage.AreaAbove(*After, -115.0));
	return true;
}

int32 AAtlasTilePack::CountChangedPixels(const FString& LayerId) const
{
	const FAtlasCoverageLayer* Before = BaseCoverage.Find(LayerId);
	const FAtlasCoverageLayer* After = Coverage.Find(LayerId);
	if (!Before || !After || Before->Codes.Num() != After->Codes.Num()) { return -1; }
	int32 Count = 0;
	for (int32 i = 0; i < After->Codes.Num(); ++i) { Count += Before->Codes[i] != After->Codes[i]; }
	return Count;
}

void AAtlasTilePack::SetCoverageLayer(const FString& Id)
{
	CoverageLayer = Id;
	if (bNewCoverage) { UpdateDifference(); }
	ApplyCoverage();
}

void AAtlasTilePack::CycleCoverageLayer()
{
	const int32 Current = Coverage.Layers.IndexOfByPredicate([this](const FAtlasCoverageLayer& L) { return L.Id == CoverageLayer; });
	// INDEX_NONE (-1) is "off": the next one is the first layer.
	const int32 Next = Current + 1;
	SetCoverageLayer(Coverage.Layers.IsValidIndex(Next) ? Coverage.Layers[Next].Id : FString());
}

bool AAtlasTilePack::ServerAt(const FVector& World, FString& Cell, FLinearColor& Color, AAtlasSite*& Site) const
{
	Cell.Reset();
	Site = nullptr;
	const FAtlasCoverage& In = ShownCoverage();
	const FAtlasCoverageLayer* Best = In.Find(TEXT("best_server"));
	double E, N;
	WorldToLocalM(World, E, N);
	uint8 Code = 0;
	if (!Best || !In.CodeAt(*Best, E, N, Code)) { return false; }
	const FAtlasCoverageEntry* Entry = Best->EntryFor(Code);
	if (!Entry) { return false; }
	Cell = Entry->Label;
	Color = FLinearColor::FromSRGBColor(Entry->Color);
	for (AAtlasSite* S : SiteActors)
	{
		if (IsValid(S) && S->Sectors.ContainsByPredicate([&Cell](const FAtlasSector& X) { return X.Name == Cell; })) { Site = S; break; }
	}
	return true;
}

void AAtlasTilePack::ShineSite(const AAtlasSite* Site, int32 Sector)
{
	if (!IsValid(Site)) { StopShine(); return; }
	TArray<FString> Cells;
	for (int32 i = 0; i < Site->Sectors.Num(); ++i) { if (Sector < 0 || i == Sector) { Cells.Add(Site->Sectors[i].Name); } }
	ShineCells(Cells, Site->GetActorLocation());
}

void AAtlasTilePack::ShineCells(const TArray<FString>& Cells, const FVector& From)
{
	if (Cells == Shining) { return; }
	Shining = Cells;
	double E, N;
	WorldToLocalM(From, E, N);
	ShineFrom = FVector2D(E, N);
	ShineTime = ShineLight = 0.f;
	PaintShine();
}

void AAtlasTilePack::StopShine()
{
	Shining.Reset();   // StepShine puts the light out
}

void AAtlasTilePack::PaintShine()
{
	if (Shining.Num() == 0) { return; }
	const FAtlasCoverage& In = ShownCoverage();
	const TArray<uint8> Mask = In.Footprint(Shining);
	UTexture2D* Tex = Mask.Num() > 0 ? UTexture2D::CreateTransient(In.Cols, In.Rows, PF_B8G8R8A8) : nullptr;
	if (!Tex) { StopShine(); return; }
	Tex->SRGB = true;   // like the default texture of the material: the values are encoded for it
	Tex->AddressX = Tex->AddressY = TA_Clamp;
	Tex->Filter = TF_Bilinear;
	FColor Lut[256];
	for (int32 i = 0; i < 256; ++i) { const float V = i / 255.f; Lut[i] = FLinearColor(V, V, V).ToFColorSRGB(); }
	FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
	FColor* To = static_cast<FColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 i = 0; i < Mask.Num(); ++i) { To[i] = Lut[Mask[i]]; }
	Mip.BulkData.Unlock();
	Tex->UpdateResource();
	ShineTexture = Tex;
	for (AAtlasGroundTile* G : GroundTiles) { if (IsValid(G)) { G->SetShine(Tex, In, ShineFrom, 0.f, ShineLight); } }
	StepShine(0.f);
}

// A wave leaves the site, then the light breathes slowly.
void AAtlasTilePack::StepShine(float DeltaSeconds)
{
	const bool bOn = Shining.Num() > 0;
	if (!bOn && ShineLight <= 0.f) { return; }
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	ShineTime += Dt;
	ShineLight = bOn ? FMath::Min(ShineLight + Dt * 3.f, 0.8f + 0.2f * FMath::Sin(ShineTime * 2.4f)) : FMath::Max(0.f, ShineLight - Dt * 3.f);
	const float Radius = FMath::Min(300.f + 9000.f * ShineTime * ShineTime, 1.0e6f);
	for (AAtlasGroundTile* G : GroundTiles) { if (IsValid(G)) { G->SetShine(nullptr, Coverage, ShineFrom, Radius, ShineLight); } }
}

FString AAtlasTilePack::CoverageTextAt(const FVector& World) const
{
	const FAtlasCoverageLayer* Layer = GetActiveCoverage();
	if (!Layer) { return FString(); }
	double E, N;
	WorldToLocalM(World, E, N);
	uint8 Code = 0;
	return Coverage.CodeAt(*Layer, E, N, Code) ? Layer->Describe(Code) : FString(TEXT("Not computed"));
}

bool AAtlasTilePack::LevelsAt(const FVector& World, bool bBefore, float& RsrpDbm, float& SinrDb, FString& BestCell) const
{
	const FAtlasCoverage& In = bBefore ? BaseCoverage : Coverage;
	const FAtlasCoverageLayer* Rsrp = In.Find(TEXT("rsrp"));
	const FAtlasCoverageLayer* Sinr = In.Find(TEXT("sinr"));
	const FAtlasCoverageLayer* Best = In.Find(TEXT("best_server"));
	double E, N;
	WorldToLocalM(World, E, N);
	uint8 Code = 0;
	if (!Rsrp || !In.CodeAt(*Rsrp, E, N, Code) || Code == 0) { return false; }
	RsrpDbm = static_cast<float>(Rsrp->Offset + Code * Rsrp->Scale);
	SinrDb = Sinr && In.CodeAt(*Sinr, E, N, Code) && Code > 0 ? static_cast<float>(Sinr->Offset + Code * Sinr->Scale) : 0.f;
	BestCell = Best && In.CodeAt(*Best, E, N, Code) && Best->Entries.IsValidIndex(Code - 1) ? Best->Entries[Code - 1].Label : FString();
	return true;
}

bool AAtlasTilePack::LayerValueAt(const FString& Id, const FVector& World, float& Value, uint8& Code) const
{
	const FAtlasCoverageLayer* Layer = Coverage.Find(Id);
	double E, N;
	WorldToLocalM(World, E, N);
	if (!Layer || !Coverage.CodeAt(*Layer, E, N, Code) || Code == 0) { return false; }
	Value = static_cast<float>(Layer->Offset + Code * Layer->Scale);
	return true;
}

bool AAtlasTilePack::CellRsrpAt(const FString& SectorName, const FVector& World, float& RsrpDbm) const
{
	if (!Radio || bComputing) { return false; }
	double E, N;
	WorldToUtm(World, E, N);
	return Radio->SectorRsrp(SectorName, E, N, RsrpDbm);
}

bool AAtlasTilePack::ServedArea(const FString& SectorName, float& AreaKm2, float& MeanRsrpDbm) const
{
	return ServedAreaIn(Coverage, SectorName, AreaKm2, MeanRsrpDbm);
}

bool AAtlasTilePack::ServedAreaIn(const FAtlasCoverage& In, const FString& SectorName, float& AreaKm2, float& MeanRsrpDbm)
{
	const FAtlasCoverageLayer* Best = In.Find(TEXT("best_server"));
	const FAtlasCoverageLayer* Rsrp = In.Find(TEXT("rsrp"));
	if (!Best || !Rsrp || Best->Codes.Num() != Rsrp->Codes.Num()) { return false; }
	const int32 Index = Best->Entries.IndexOfByPredicate([&SectorName](const FAtlasCoverageEntry& E) { return E.Label == SectorName; });
	if (Index == INDEX_NONE) { return false; }
	int64 Count = 0;
	double Sum = 0;
	for (int32 i = 0; i < Best->Codes.Num(); ++i)
	{
		if (Best->Codes[i] == Index + 1) { ++Count; Sum += Rsrp->Offset + Rsrp->Codes[i] * Rsrp->Scale; }
	}
	AreaKm2 = static_cast<float>(Count * In.ResM * In.ResM / 1.0e6);
	MeanRsrpDbm = Count > 0 ? static_cast<float>(Sum / Count) : 0.f;
	return true;
}

void AAtlasTilePack::SetBuildingsVisible(bool bVisible)
{
	bBuildingsVisible = bVisible;
	for (AAtlasBuildingTile* B : BuildingTiles)
	{
		if (!IsValid(B)) { continue; }
		B->SetActorHiddenInGame(!bVisible);
		B->SetActorEnableCollision(bVisible);   // hidden buildings must not catch the clicks
	}
}

UMaterialInterface* AAtlasTilePack::ResolveMaterial(UMaterialInterface* Explicit, const TCHAR* DefaultPath) const
{
	if (Explicit) { return Explicit; }
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, DefaultPath, nullptr, LOAD_NoWarn | LOAD_Quiet)) { return M; }
	return LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

void AAtlasTilePack::OnLandmarks(const TArray<uint8>& Bytes)
{
	TSharedPtr<FJsonObject> J;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(BytesToString(Bytes)), J) || !J.IsValid()) { return; }
	const TArray<TSharedPtr<FJsonValue>>* Cats;
	if (J->TryGetArrayField(TEXT("categories"), Cats))
	{
		for (const TSharedPtr<FJsonValue>& V : *Cats)
		{
			const TSharedPtr<FJsonObject> C = V->AsObject();
			const FString Name = C->GetStringField(TEXT("name"));
			if (LandmarkCategories.ContainsByPredicate([&Name](const FAtlasLandmarkCategory& X) { return X.Name == Name; })) { continue; }
			FAtlasLandmarkCategory Cat;
			Cat.Name = Name;
			const TArray<TSharedPtr<FJsonValue>>* Rgb;
			if (C->TryGetArrayField(TEXT("color"), Rgb) && Rgb->Num() >= 3)
			{
				Cat.Color = FLinearColor((*Rgb)[0]->AsNumber(), (*Rgb)[1]->AsNumber(), (*Rgb)[2]->AsNumber());
			}
			Cat.bShowLabels = Name != TEXT("Energy") && Name != TEXT("Port") && Name != TEXT("Telecom");
			LandmarkCategories.Add(Cat);
		}
	}
	auto Str = [](const TSharedPtr<FJsonObject>& O, const TCHAR* K) { FString S; O->TryGetStringField(K, S); return S; };
	auto Num = [](const TSharedPtr<FJsonObject>& O, const TCHAR* K) { double D = 0; O->TryGetNumberField(K, D); return D; };
	for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("items")))
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		FAtlasLandmarkInfo I;
		I.Id = Str(O, TEXT("id"));
		I.Name = Str(O, TEXT("name"));
		I.Label = Str(O, TEXT("label"));
		I.Category = Str(O, TEXT("category"));
		I.Kind = Str(O, TEXT("kind"));
		I.Subtype = Str(O, TEXT("subtype"));
		I.Class = Str(O, TEXT("class"));
		I.HeightM = static_cast<float>(Num(O, TEXT("height_m")));
		O->TryGetBoolField(TEXT("height_known"), I.bHeightKnown);
		I.BaseAltitudeM = static_cast<float>(Num(O, TEXT("base_m")));
		I.LocalEastM = Num(O, TEXT("e"));
		I.LocalNorthM = Num(O, TEXT("n"));
		I.File = Str(O, TEXT("file"));
		const int32 Index = LandmarkInfos.Add(I);
		FPendingFile F;
		F.RelPath = I.File;
		F.bTerrain = false;
		F.LandmarkIndex = Index;
		Queue.Add(F);
		for (FAtlasLandmarkCategory& C : LandmarkCategories) { if (C.Name == I.Category) { ++C.Count; } }
	}
	TotalFiles = DoneFiles + Queue.Num();
}

void AAtlasTilePack::OnTileFile(const FPendingFile& File, const TArray<uint8>& Bytes)
{
	FAtlasMeshData Data;
	FString Error;
	if (!AtlasLoadGlb(Bytes, Data, Error))
	{
		UE_LOG(LogAtlasScape, Warning, TEXT("%s: %s"), *File.RelPath, *Error);
		return;
	}
	if (bFlipWinding)
	{
		for (int32 i = 0; i + 2 < Data.Indices.Num(); i += 3) { Swap(Data.Indices[i + 1], Data.Indices[i + 2]); }
	}
	if (File.LandmarkIndex >= 0 && LandmarkInfos.IsValidIndex(File.LandmarkIndex))
	{
		const FAtlasLandmarkInfo& I = LandmarkInfos[File.LandmarkIndex];
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (IsEditorPreviewWorld()) { Params.ObjectFlags |= RF_Transient | RF_DuplicateTransient; }
		AAtlasLandmark* L = GetWorld()->SpawnActor<AAtlasLandmark>(AAtlasLandmark::StaticClass(), GetActorTransform(), Params);
		if (!L) { return; }
		L->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
		L->Info = I;
		for (const FAtlasLandmarkCategory& C : LandmarkCategories) { if (C.Name == I.Category) { L->Color = C.Color; } }
#if WITH_EDITOR
		L->SetActorLabel(FString::Printf(TEXT("%s_%s"), *I.Category, *I.Label.Left(60)));
		L->SetFolderPath(*FString::Printf(TEXT("AtlasScape/Landmarks/%s"), *I.Category));
#endif
		L->SetMesh(Data, ResolveMaterial(BuildingMaterial, TEXT("/Game/AtlasScape/M_AtlasBuilding.M_AtlasBuilding")), bPickableBuildings);
		Landmarks.Add(L);
		for (const FAtlasLandmarkCategory& C : LandmarkCategories) { if (C.Name == I.Category) { L->SetLandmarkVisible(C.bVisible); } }
		return;
	}
	if (!File.RoadLayer.IsEmpty())
	{
		if (AAtlasRoadLayer* Layer = FindOrSpawnRoadLayer(File.RoadLayer))
		{
			Layer->AddTileMesh(Data, ResolveMaterial(BuildingMaterial, TEXT("/Game/AtlasScape/M_AtlasBuilding.M_AtlasBuilding")));
		}
		return;
	}
	FTile& Tile = Tiles[File.TileIndex];
	if (File.bTerrain && Data.HeightsM.Num() == Tile.GridN * Tile.GridN) { Tile.HeightsM = Data.HeightsM; }

	if (!File.bTerrain)
	{
		// Buildings of the tile: one actor, pickable building by building.
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (IsEditorPreviewWorld()) { Params.ObjectFlags |= RF_Transient | RF_DuplicateTransient; }
		AAtlasBuildingTile* B = GetWorld()->SpawnActor<AAtlasBuildingTile>(AAtlasBuildingTile::StaticClass(), GetActorTransform(), Params);
		if (!B) { return; }
		B->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
		B->TileName = Tile.Name;
#if WITH_EDITOR
		B->SetActorLabel(FString::Printf(TEXT("Buildings_%s"), *Tile.Name));
		B->SetFolderPath(TEXT("AtlasScape/Buildings"));
#endif
		B->SetMesh(Data, ResolveMaterial(BuildingMaterial, TEXT("/Game/AtlasScape/M_AtlasBuilding.M_AtlasBuilding")),
			BuildingColor, bPickableBuildings);
		if (!Tile.BuildingIndexFile.IsEmpty())
		{
			TWeakObjectPtr<AAtlasBuildingTile> Weak(B);
			ReadFileAsync(Tile.BuildingIndexFile, [Weak](bool bOk, const TArray<uint8>& Bytes)
			{
				if (bOk && Weak.IsValid()) { Weak->SetIndex(BytesToString(Bytes)); }
			});
		}
		BuildingTiles.Add(B);
		if (!bBuildingsVisible) { SetBuildingsVisible(false); }
		return;
	}
	// Ground tile: its own actor, pivot at the tile centre (lowest point), one mesh section per clutter class.
	FBox Box(Data.Positions);
	const FVector Pivot(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
	const FTransform PackXf = GetActorTransform();
	TMap<int32, TArray<int32>> ByClass;
	TMap<int32, double> AreaM2;
	for (int32 k = 0; k + 2 < Data.Indices.Num(); k += 3)
	{
		const FVector& A = Data.Positions[Data.Indices[k]];
		const FVector& B = Data.Positions[Data.Indices[k + 1]];
		const FVector& C = Data.Positions[Data.Indices[k + 2]];
		const int32 Code = ClutterAt(PackXf.TransformPosition((A + B + C) / 3.0));
		ByClass.FindOrAdd(Code).Append({Data.Indices[k], Data.Indices[k + 1], Data.Indices[k + 2]});
		AreaM2.FindOrAdd(Code) += FMath::Abs(FVector::CrossProduct(B - A, C - A).Z) * 0.5 / 1.0e4;
	}
	for (FVector& P : Data.Positions) { P -= Pivot; }

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (IsEditorPreviewWorld()) { Params.ObjectFlags |= RF_Transient | RF_DuplicateTransient; }
	AAtlasGroundTile* Ground = GetWorld()->SpawnActor<AAtlasGroundTile>(AAtlasGroundTile::StaticClass(), FTransform(Pivot) * PackXf, Params);
	if (!Ground) { return; }
	Ground->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
	Ground->TileName = Tile.Name;
	Ground->MinEastingM = Tile.MinE;
	Ground->MinNorthingM = Tile.MinN;
	Ground->SizeM = Tile.SizeM;
	Ground->MinAltitudeM = static_cast<float>(Box.Min.Z / 100.0);
	Ground->MaxAltitudeM = static_cast<float>(Box.Max.Z / 100.0);
#if WITH_EDITOR
	Ground->SetActorLabel(FString::Printf(TEXT("Ground_%s"), *Tile.Name));
	Ground->SetFolderPath(TEXT("AtlasScape/Ground"));
#endif
	GroundTiles.Add(Ground);
	UProceduralMeshComponent* Mesh = Ground->GetMesh();

	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(
		ResolveMaterial(TerrainMaterial, TEXT("/Game/AtlasScape/M_AtlasTerrain.M_AtlasTerrain")), Ground);
	if (Mid)
	{
		Mid->SetVectorParameterValue(TEXT("Color"), TerrainFallbackColor);
		if (Data.ImagePng.Num() > 0)
		{
			if (UTexture2D* Tex = FImageUtils::ImportBufferAsTexture2D(Data.ImagePng))
			{
				Tex->SRGB = true;
				Tex->AddressX = Tex->AddressY = TA_Clamp;   // the mesh goes slightly past the tile edge
				Tex->UpdateResource();
				Mid->SetTextureParameterValue(TEXT("BaseMap"), Tex);
				Ground->MapTexture = Tex;
				Ground->MapPng = MoveTemp(Data.ImagePng);
			}
		}
	}
	Ground->MapMaterial = Mid;
	if (const FAtlasCoverageLayer* Layer = GetActiveCoverage()) { Ground->ShowCoverage(Coverage, Layer, CoverageOpacity); }

	TArray<int32> Codes;
	ByClass.GetKeys(Codes);
	Codes.Sort();
	Ground->SectionClasses.Reset();
	for (int32 Code : Codes)
	{
		const int32 Section = Ground->SectionClasses.Add(Code);
		Mesh->CreateMeshSection_LinearColor(Section, Data.Positions, ByClass[Code], Data.Normals, Data.UVs,
			TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(Section, Mid);
		FAtlasClutterLayer& Layer = FindOrAddClutterLayer(Code);
		Layer.AreaKm2 += static_cast<float>(AreaM2[Code] / 1.0e6);
	}
	ApplyClutterLayers();
}

namespace
{
	// ESA WorldCover legend colours.
	FLinearColor DefaultClutterColor(int32 Code)
	{
		switch (Code)
		{
		case 10: return FLinearColor::FromSRGBColor(FColor(0, 100, 0));
		case 20: return FLinearColor::FromSRGBColor(FColor(255, 187, 34));
		case 30: return FLinearColor::FromSRGBColor(FColor(255, 255, 76));
		case 40: return FLinearColor::FromSRGBColor(FColor(240, 150, 255));
		case 50: return FLinearColor::FromSRGBColor(FColor(250, 0, 0));
		case 60: return FLinearColor::FromSRGBColor(FColor(180, 180, 180));
		case 70: return FLinearColor::FromSRGBColor(FColor(240, 240, 240));
		case 80: return FLinearColor::FromSRGBColor(FColor(0, 100, 200));
		case 90: return FLinearColor::FromSRGBColor(FColor(0, 150, 160));
		case 95: return FLinearColor::FromSRGBColor(FColor(0, 207, 117));
		case 100: return FLinearColor::FromSRGBColor(FColor(250, 230, 160));
		default: return FLinearColor::Gray;
		}
	}
}

FAtlasClutterLayer& AAtlasTilePack::FindOrAddClutterLayer(int32 Code)
{
	for (FAtlasClutterLayer& L : ClutterLayers) { if (L.Code == Code) { return L; } }
	FAtlasClutterLayer L;
	L.Code = Code;
	L.Name = FString::Printf(TEXT("%d - %s"), Code, *ClutterName(Code));
	L.Color = DefaultClutterColor(Code);
	ClutterLayers.Add(L);
	ClutterLayers.Sort([](const FAtlasClutterLayer& X, const FAtlasClutterLayer& Y) { return X.Code < Y.Code; });
	for (FAtlasClutterLayer& Found : ClutterLayers) { if (Found.Code == Code) { return Found; } }
	return ClutterLayers.Last();
}

void AAtlasTilePack::ApplyClutterLayers()
{
	UMaterialInterface* Flat = ResolveMaterial(BuildingMaterial, TEXT("/Game/AtlasScape/M_AtlasBuilding.M_AtlasBuilding"));
	for (const FAtlasClutterLayer& L : ClutterLayers)
	{
		UMaterialInterface* Override = nullptr;
		if (L.bUseColor && Flat)
		{
			UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(ClutterColorMaterials.FindRef(L.Code));
			if (!Mid)
			{
				Mid = UMaterialInstanceDynamic::Create(Flat, this);
				ClutterColorMaterials.Add(L.Code, Mid);
			}
			Mid->SetVectorParameterValue(TEXT("Color"), L.Color);
			Override = Mid;
		}
		for (AAtlasGroundTile* G : GroundTiles) { if (IsValid(G)) { G->ApplyClutterLayer(L.Code, L.bVisible, Override); } }
	}
}

void AAtlasTilePack::SetClutterLayerVisible(int32 Code, bool bVisible)
{
	FindOrAddClutterLayer(Code).bVisible = bVisible;
	ApplyClutterLayers();
}

void AAtlasTilePack::SetClutterLayerColor(int32 Code, bool bUseColor, FLinearColor Color)
{
	FAtlasClutterLayer& L = FindOrAddClutterLayer(Code);
	L.bUseColor = bUseColor;
	L.Color = Color;
	ApplyClutterLayers();
}

void AAtlasTilePack::ResetClutterLayers()
{
	for (FAtlasClutterLayer& L : ClutterLayers) { L.bVisible = true; L.bUseColor = false; L.Color = DefaultClutterColor(L.Code); }
	ApplyClutterLayers();
}

void AAtlasTilePack::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsEditorPreviewWorld())
	{
		// TickPreview does the loading.
		if (bLoaded) { UpdateEditorCursorInfo(); }
		return;
	}
	// One file per frame keeps the application responsive while loading.
	LoadNextFile();
	RepaintSome();
	StepShine(DeltaSeconds);
	// The terrain profiles are prepared once the map is there: the first change of model is then quick too.
	if (bLoaded && !bPrepared) { bPrepared = true; PrepareCompute(); }
}

bool AAtlasTilePack::LoadNextFile()
{
	if (!bStarted || bLoaded || bWaitingHttp || TotalFiles == 0) { return false; }
	if (Queue.Num() > 0)
	{
		const FPendingFile File = Queue[0];
		Queue.RemoveAt(0);
		ReadFileAsync(File.RelPath, [this, File](bool bOk, const TArray<uint8>& Bytes)
		{
			if (bOk && File.bRoadLines) { OnRoads(Bytes); }
			else if (bOk) { OnTileFile(File, Bytes); }
			++DoneFiles;
			Status = FString::Printf(TEXT("Loading %d / %d"), DoneFiles, TotalFiles);
		});
		return true;
	}
	bLoaded = true;
	Status = FString::Printf(TEXT("Map loaded: %d tiles"), Tiles.Num());
	if (bLoadSites && !SitesFile.IsEmpty())
	{
		ReadFileAsync(SitesFile, [this](bool bOk, const TArray<uint8>& Bytes)
		{
			if (!bOk) { return; }
			OnSites(Bytes);
			// Optional details: other bands, PCI, site names.
			const FString Cells = TEXT("cells.json");
			if (FPaths::FileExists(DiskPath(Cells)))
			{
				ReadFileAsync(Cells, [this](bool bCells, const TArray<uint8>& B) { if (bCells) { OnCells(B); } LoadAntennas(); });
			}
			else { LoadAntennas(); }
		});
	}
	return false;
}

void AAtlasTilePack::OnSites(const TArray<uint8>& Bytes)
{
	TArray<FString> Lines;
	BytesToString(Bytes).ParseIntoArrayLines(Lines);
	TArray<FString> Header;
	TArray<FString> Order;
	int32 Outside = 0;

	struct FRow { TArray<FString> F; };
	TArray<FRow> Rows;
	for (FString Line : Lines)
	{
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) { continue; }
		TArray<FString> F;
		Line.ParseIntoArray(F, Line.Contains(TEXT(";")) ? TEXT(";") : TEXT(","), false);
		for (FString& S : F) { S.TrimStartAndEndInline(); }
		if (Header.Num() == 0) { for (FString& H : F) { Header.Add(H.ToLower()); } continue; }
		Rows.Add({F});
	}
	auto Col = [&Header](const FRow& R, const TCHAR* Name) -> FString
	{
		const int32 I = Header.IndexOfByKey(FString(Name));
		return (I != INDEX_NONE && R.F.IsValidIndex(I)) ? R.F[I] : FString();
	};
	auto Num = [&Col](const FRow& R, const TCHAR* Name, double Def)
	{
		const FString S = Col(R, Name).Replace(TEXT(","), TEXT("."));
		return S.IsEmpty() ? Def : FCString::Atod(*S);
	};

	// Group sectors by site.
	TMap<FString, TArray<int32>> Groups;
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		const FString Id = Col(Rows[i], TEXT("site"));
		if (Id.IsEmpty()) { continue; }
		if (!Groups.Contains(Id)) { Order.Add(Id); }
		Groups.FindOrAdd(Id).Add(i);
	}
	UWorld* World = GetWorld();
	for (const FString& Id : Order)
	{
		const FRow& First = Rows[Groups[Id][0]];
		const double Lat = Num(First, TEXT("lat"), 0), Lon = Num(First, TEXT("lon"), 0);
		double E, N;
		AtlasGeo::LatLonToUtm(Lat, Lon, UtmZone, E, N);
		double Ground = 0;
		if (!HeightAtLocal(E - OriginEasting, N - OriginNorthing, Ground)) { ++Outside; continue; }

		const FTransform Xf(GeoToWorld(Lat, Lon, Ground));
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.bDeferConstruction = true;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (IsEditorPreviewWorld())
		{
			// Editor preview only: never saved in the level, not listed for selection-saving.
			Params.ObjectFlags |= RF_Transient | RF_DuplicateTransient;
		}
		AAtlasSite* Site = World->SpawnActor<AAtlasSite>(SiteClass ? SiteClass.Get() : AAtlasSite::StaticClass(), Xf, Params);
		if (!Site) { continue; }
		Site->SiteId = Id;
		Site->Latitude = Lat;
		Site->Longitude = Lon;
		Site->GroundAltitudeM = static_cast<float>(Ground);
		Site->MastHeightM = static_cast<float>(Num(First, TEXT("height_m"), 30));
		Site->VisualScale = SiteVisualScale;
		for (int32 RowIndex : Groups[Id])
		{
			const FRow& R = Rows[RowIndex];
			FAtlasSector S;
			S.Name = Col(R, TEXT("sector"));
			S.AzimuthDeg = static_cast<float>(Num(R, TEXT("azimuth_deg"), 0));
			S.MechTiltDeg = static_cast<float>(Num(R, TEXT("mech_tilt_deg"), 0));
			S.ElecTiltDeg = static_cast<float>(Num(R, TEXT("elec_tilt_deg"), 0));
			S.FreqMHz = static_cast<float>(Num(R, TEXT("freq_mhz"), 1800));
			S.PilotPowerDbm = static_cast<float>(Num(R, TEXT("pilot_power_dbm"), 15.2));
			const FString Ant = Col(R, TEXT("antenna"));
			if (!Ant.IsEmpty()) { S.Antenna = Ant; }
			S.KeepAsBase();
			Site->Sectors.Add(S);
		}
		Site->FinishSpawning(Xf);
		SiteActors.Add(Site);
	}
	Status = FString::Printf(TEXT("Map loaded: %d tiles, %d sites (%d outside the area)"), Tiles.Num(), SiteActors.Num(), Outside);
}

void AAtlasTilePack::OnCells(const TArray<uint8>& Bytes)
{
	TSharedPtr<FJsonObject> J;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(BytesToString(Bytes)), J) || !J.IsValid())
	{
		UE_LOG(LogAtlasScape, Warning, TEXT("invalid cells.json"));
		return;
	}
	auto FindSite = [this](const FString& Id) -> AAtlasSite*
	{
		for (AAtlasSite* S : SiteActors) { if (IsValid(S) && S->SiteId == Id) { return S; } }
		return nullptr;
	};
	const TArray<TSharedPtr<FJsonValue>>* Cells;
	if (J->TryGetArrayField(TEXT("cells"), Cells))
	{
		for (const TSharedPtr<FJsonValue>& V : *Cells)
		{
			const TSharedPtr<FJsonObject>* O;
			FString Id, Name;
			if (!V->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("site"), Id) || !(*O)->TryGetStringField(TEXT("name"), Name)) { continue; }
			AAtlasSite* Site = FindSite(Id);
			if (!Site || Site->Sectors.Num() == 0) { continue; }
			FAtlasSector* S = Site->Sectors.FindByPredicate([&Name](const FAtlasSector& X) { return X.Name == Name; });
			if (!S)
			{
				double Az = 0;
				(*O)->TryGetNumberField(TEXT("azimuth_deg"), Az);
				// Same panel, so same tilts, unless the file says otherwise.
				const FAtlasSector* Like = Site->Sectors.FindByPredicate([Az](const FAtlasSector& X) { return !X.bSharedPanel && FMath::IsNearlyEqual(X.AzimuthDeg, static_cast<float>(Az), 0.5f); });
				FAtlasSector New = Like ? *Like : Site->Sectors[0];
				New.Name = Name;
				New.AzimuthDeg = static_cast<float>(Az);
				New.bSharedPanel = Like != nullptr;
				S = &Site->Sectors[Site->Sectors.Add(New)];
			}
			// sites.csv is what the coverage was computed with.
			const bool bFromSites = CanCompute(Name);
			double Value = 0;
			(*O)->TryGetStringField(TEXT("band"), S->Band);
			if ((*O)->TryGetNumberField(TEXT("freq_mhz"), Value)) { S->FreqMHz = static_cast<float>(Value); }
			if (!bFromSites && (*O)->TryGetNumberField(TEXT("mech_tilt_deg"), Value)) { S->MechTiltDeg = static_cast<float>(Value); }
			if (!bFromSites && (*O)->TryGetNumberField(TEXT("elec_tilt_deg"), Value)) { S->ElecTiltDeg = static_cast<float>(Value); }
			if ((*O)->TryGetNumberField(TEXT("pci"), Value)) { S->Pci = static_cast<int32>(Value); }
			if ((*O)->TryGetNumberField(TEXT("sector"), Value)) { S->SectorNumber = static_cast<int32>(Value); }
			S->KeepAsBase();
		}
	}
	const TSharedPtr<FJsonObject>* Names;
	for (AAtlasSite* S : SiteActors)
	{
		if (!IsValid(S)) { continue; }
		const TSharedPtr<FJsonObject>* One;
		if (J->TryGetObjectField(TEXT("sites"), Names) && (*Names)->TryGetObjectField(S->SiteId, One)) { (*One)->TryGetStringField(TEXT("name"), S->DisplayName); }
		S->RebuildVisual();
	}
}

// ------------------------------------------------------------------ queries

AAtlasRoadLayer* AAtlasTilePack::FindOrSpawnRoadLayer(const FString& Name)
{
	for (AAtlasRoadLayer* Layer : RoadLayers) { if (IsValid(Layer) && Layer->LayerName == Name) { return Layer; } }
	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (IsEditorPreviewWorld()) { Params.ObjectFlags |= RF_Transient | RF_DuplicateTransient; }
	AAtlasRoadLayer* Layer = GetWorld()->SpawnActor<AAtlasRoadLayer>(AAtlasRoadLayer::StaticClass(), GetActorTransform(), Params);
	if (!Layer) { return nullptr; }
	Layer->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
	Layer->LayerName = Name;
	for (const FRoadLayerInfo& Info : RoadLayerInfos)
	{
		if (Info.Name == Name) { Layer->WidthM = Info.WidthM; Layer->Color = Info.Color; }
	}
#if WITH_EDITOR
	Layer->SetActorLabel(FString::Printf(TEXT("Roads_%s"), *Name));
	Layer->SetFolderPath(TEXT("AtlasScape/Roads"));
#endif
	RoadLayers.Add(Layer);
	Layer->SetLayerVisible(bRoadsVisible);
	return Layer;
}

void AAtlasTilePack::SetRoadsVisible(bool bVisible)
{
	bRoadsVisible = bVisible;
	for (AAtlasRoadLayer* Layer : RoadLayers) { if (IsValid(Layer)) { Layer->SetLayerVisible(bVisible); } }
}

FVector2D AAtlasTilePack::WorldToMap(const FVector& World) const
{
	FVector2D P;
	WorldToLocalM(World, P.X, P.Y);
	return P;
}

FVector AAtlasTilePack::MapToWorld(const FVector2D& Map, double DeckM) const
{
	double H = 0;
	if (!MeshHeightAtLocal(Map.X, Map.Y, H)) { H = FMath::Max(DeckM, 0.0); }
	return GetActorTransform().TransformPosition(FVector(Map.X, -Map.Y, FMath::Max(H, DeckM) + 1.5) * 100.0);
}

int32 AAtlasTilePack::TileAtLocal(double E, double N) const
{
	const int32* Index = TileLookup.Find(FIntPoint(FMath::FloorToInt((E - PackMinE) / TileSizeM), FMath::FloorToInt((N - PackMinN) / TileSizeM)));
	return Index && Tiles[*Index].HeightsM.Num() > 0 ? *Index : INDEX_NONE;
}

bool AAtlasTilePack::MeshHeightAtLocal(double E, double N, double& OutAlt) const
{
	// Height of the terrain triangle drawn at this place (HeightAtLocal is smoother, but not on the mesh).
	int32 Index = TileAtLocal(E, N);
	if (Index == INDEX_NONE) { Index = TileAtLocal(E - 0.2, N - 0.2); }
	if (Index == INDEX_NONE) { Index = TileAtLocal(E + 0.2, N + 0.2); }
	if (Index == INDEX_NONE) { return false; }
	const FTile& T = Tiles[Index];
	const double Fx = FMath::Clamp((E - T.MinE) / TerrainStepM, 0.0, T.GridN - 1.001);
	const double Fy = FMath::Clamp((N - T.MinN) / TerrainStepM, 0.0, T.GridN - 1.001);
	const int32 I = static_cast<int32>(Fx), J = static_cast<int32>(Fy);
	const double U = Fx - I, V = Fy - J;
	const float* H = T.HeightsM.GetData() + J * T.GridN + I;
	const double A = H[0], B = H[1], C = H[T.GridN], D = H[T.GridN + 1];
	OutAlt = U + V <= 1.0 ? A + (B - A) * U + (C - A) * V : D + (C - D) * (1.0 - U) + (B - D) * (1.0 - V);
	return true;
}

void AAtlasTilePack::TerrainCuts(const FVector2D& A, const FVector2D& B, TArray<double>& Out) const
{
	// Where a segment crosses the edges of the terrain triangles, as fractions of its length.
	Out.Reset();
	auto Cross = [&Out](double U0, double U1, double From, double To)
	{
		const double D = U1 - U0;
		if (FMath::Abs(D) < 1e-9) { return; }
		for (int64 K = FMath::CeilToInt64(FMath::Min(U0, U1)); K <= FMath::Max(U0, U1); ++K)
		{
			const double T = (K - U0) / D;
			if (T > From + 1e-6 && T < To - 1e-6) { Out.Add(T); }
		}
	};
	Cross((A.X - PackMinE) / TileSizeM, (B.X - PackMinE) / TileSizeM, 0, 1);
	Cross((A.Y - PackMinN) / TileSizeM, (B.Y - PackMinN) / TileSizeM, 0, 1);
	TArray<double> Parts = Out;
	Parts.Add(0);
	Parts.Add(1);
	Parts.Sort();
	for (int32 i = 1; i < Parts.Num(); ++i)
	{
		const FVector2D Mid = FMath::Lerp(A, B, (Parts[i - 1] + Parts[i]) / 2);
		const int32 Index = TileAtLocal(Mid.X, Mid.Y);
		if (Index == INDEX_NONE) { continue; }
		const FVector2D Min(Tiles[Index].MinE, Tiles[Index].MinN);
		const FVector2D P0 = (A - Min) / TerrainStepM, P1 = (B - Min) / TerrainStepM;
		Cross(P0.X, P1.X, Parts[i - 1], Parts[i]);
		Cross(P0.Y, P1.Y, Parts[i - 1], Parts[i]);
		Cross(P0.X + P0.Y, P1.X + P1.Y, Parts[i - 1], Parts[i]);
	}
	Out.Sort();
}

void AAtlasTilePack::OnRoads(const TArray<uint8>& Bytes)
{
	const double Start = FPlatformTime::Seconds();
	TSharedPtr<FJsonObject> J;
	const TArray<TSharedPtr<FJsonValue>>* Classes = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Roads = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(BytesToString(Bytes)), J) || !J.IsValid() ||
		!J->TryGetArrayField(TEXT("classes"), Classes) || !J->TryGetArrayField(TEXT("roads"), Roads))
	{
		UE_LOG(LogAtlasScape, Warning, TEXT("invalid roads.json"));
		return;
	}
	TArray<FRoadLayerInfo> Infos;
	TArray<double> Speeds;   // of a car, 0 = no cars
	Network = MakeShared<FAtlasRoadNetwork>();
	for (const TSharedPtr<FJsonValue>& V : *Classes)
	{
		const TSharedPtr<FJsonObject> C = V->AsObject();
		FRoadLayerInfo Info;
		Info.Name = C->GetStringField(TEXT("name"));
		Info.WidthM = static_cast<float>(C->GetNumberField(TEXT("width_m")));
		Info.Color = FLinearColor(FColor::FromHex(C->GetStringField(TEXT("color"))));
		Infos.Add(Info);
		double Kmh = 0;
		C->TryGetNumberField(TEXT("kmh"), Kmh);
		Speeds.Add(Kmh);
		RoadLayerInfos.Add(Info);
	}

	TMap<TPair<int32, int32>, FAtlasMeshData> Parts;   // (class, tile) -> ribbons
	struct FPoint { FVector2D At, Side; double Along; };
	TArray<FVector2D> Line, Sides;
	TArray<FVector> Dirs;   // direction, length
	TArray<FPoint> Points;
	TArray<double> Cuts;
	TArray<int32> Raw;
	int32 Drawn = 0;
	for (const TSharedPtr<FJsonValue>& V : *Roads)
	{
		const TSharedPtr<FJsonObject> R = V->AsObject();
		const int32 Class = static_cast<int32>(R->GetNumberField(TEXT("c")));
		const TArray<TSharedPtr<FJsonValue>>& P = R->GetArrayField(TEXT("p"));
		if (!Infos.IsValidIndex(Class) || P.Num() < 4) { continue; }
		const bool bTunnel = R->HasField(TEXT("t"));
		const double Half = Infos[Class].WidthM / 2.0;
		Line.Reset(); Dirs.Reset(); Sides.Reset(); Points.Reset(); Raw.Reset();
		double X = 0, Y = 0;
		for (int32 i = 0; i + 1 < P.Num(); i += 2)
		{
			X += P[i]->AsNumber();
			Y += P[i + 1]->AsNumber();
			Line.Add(FVector2D(X / 10, Y / 10));
			Raw.Append({FMath::RoundToInt32(X), FMath::RoundToInt32(Y)});
		}
		if (Speeds[Class] > 0)
		{
			double Z0 = 0, Z1 = 0;
			const bool bBridge = R->HasField(TEXT("b")) && MeshHeightAtLocal(Line[0].X, Line[0].Y, Z0) && MeshHeightAtLocal(Line.Last().X, Line.Last().Y, Z1);
			int32 OneWay = 0;
			R->TryGetNumberField(TEXT("o"), OneWay);
			Network->Add(Raw, Speeds[Class], OneWay, bTunnel, bBridge, Z0, Z1);
		}
		if (bTunnel) { continue; }
		const int32 End = Line.Num() - 1;
		for (int32 i = 0; i < End; ++i)
		{
			const FVector2D D = Line[i + 1] - Line[i];
			const double L = FMath::Max(D.Size(), 1e-6);
			Dirs.Add(FVector(D.X / L, D.Y / L, L));
		}
		// Direction across the road, longer in the bends.
		for (int32 i = 0; i <= End; ++i)
		{
			const FVector& A = Dirs[FMath::Max(i - 1, 0)];
			const FVector& B = Dirs[FMath::Min(i, End - 1)];
			const FVector2D S(-(A.Y + B.Y), A.X + B.X);
			const double L = S.Size();
			Sides.Add(L < 1e-6 ? FVector2D(-B.Y, B.X) * Half : S * (Half / FMath::Max(L / 2, 0.5) / L));
		}
		// The ends go a little further, to close the junctions.
		const FVector2D First = Line[0], Last = Line[End];
		Line[0] -= FVector2D(Dirs[0].X, Dirs[0].Y) * Half * 0.8;
		Line[End] += FVector2D(Dirs[End - 1].X, Dirs[End - 1].Y) * Half * 0.8;
		double Along = 0;
		Points.Add({Line[0], Sides[0], 0});
		for (int32 i = 0; i < End; ++i)
		{
			const FVector2D Across = FVector2D(-Dirs[i].Y, Dirs[i].X) * Half;
			const double L = FVector2D::Distance(Line[i], Line[i + 1]);
			TerrainCuts(Line[i], Line[i + 1], Cuts);
			for (const double T : Cuts) { Points.Add({FMath::Lerp(Line[i], Line[i + 1], T), Across, Along + L * T}); }
			Along += L;
			Points.Add({Line[i + 1], Sides[i + 1], Along});
		}
		double H0 = 0, H1 = 0;
		const bool bDeck = R->HasField(TEXT("b")) && MeshHeightAtLocal(First.X, First.Y, H0) && MeshHeightAtLocal(Last.X, Last.Y, H1);
		const double Lift = 0.9 + 0.2 * Class;
		const FVector2D Middle = Points[Points.Num() / 2].At;
		FAtlasMeshData& M = Parts.FindOrAdd({Class, TileAtLocal(Middle.X, Middle.Y)});
		bool bBefore = false;
		for (const FPoint& Pt : Points)
		{
			double Centre;
			if (!MeshHeightAtLocal(Pt.At.X, Pt.At.Y, Centre)) { bBefore = false; continue; }
			const double Deck = bDeck ? FMath::Lerp(H0, H1, Pt.Along / Along) : -1e9;
			const int32 K = M.Positions.Num();
			for (const double S : {1.0, -1.0})
			{
				const FVector2D Q = Pt.At + Pt.Side * S;
				double H = Centre;
				MeshHeightAtLocal(Q.X, Q.Y, H);
				M.Positions.Add(FVector(Q.X, -Q.Y, FMath::Max(H, Deck) + Lift) * 100.0);
				M.Normals.Add(FVector::UpVector);
				M.UVs.Add(FVector2D::ZeroVector);
			}
			if (bBefore) { M.Indices.Append({K - 2, K - 1, K, K - 1, K + 1, K}); }
			bBefore = true;
		}
		++Drawn;
	}
	UMaterialInterface* Material = ResolveMaterial(BuildingMaterial, TEXT("/Game/AtlasScape/M_AtlasBuilding.M_AtlasBuilding"));
	int32 Vertices = 0;
	for (const auto& Part : Parts)
	{
		if (Part.Value.Indices.Num() == 0) { continue; }
		Vertices += Part.Value.Positions.Num();
		if (AAtlasRoadLayer* Layer = FindOrSpawnRoadLayer(Infos[Part.Key.Key].Name)) { Layer->AddTileMesh(Part.Value, Material); }
	}
	if (Network->IsEmpty()) { Network.Reset(); }
	UE_LOG(LogAtlasScape, Log, TEXT("Roads: %d drawn, %d vertices, %.2f s"), Drawn, Vertices, FPlatformTime::Seconds() - Start);
}

void AAtlasTilePack::ApplyLandmarkCategories()
{
	for (AAtlasLandmark* L : Landmarks)
	{
		if (!IsValid(L)) { continue; }
		for (const FAtlasLandmarkCategory& C : LandmarkCategories)
		{
			if (C.Name != L->Info.Category) { continue; }
			L->Color = C.Color;
			L->ApplyColor();
			L->SetLandmarkVisible(C.bVisible);
		}
	}
}

void AAtlasTilePack::SetLandmarkCategoryVisible(const FString& Category, bool bVisible)
{
	for (FAtlasLandmarkCategory& C : LandmarkCategories) { if (C.Name == Category) { C.bVisible = bVisible; } }
	ApplyLandmarkCategories();
}

bool AAtlasTilePack::ShowLabelsFor(const FString& Category) const
{
	for (const FAtlasLandmarkCategory& C : LandmarkCategories) { if (C.Name == Category) { return C.bVisible && C.bShowLabels; } }
	return false;
}

TArray<AAtlasLandmark*> AAtlasTilePack::GetLandmarks() const
{
	TArray<AAtlasLandmark*> Out;
	for (AAtlasLandmark* L : Landmarks) { if (IsValid(L)) { Out.Add(L); } }
	return Out;
}

TArray<AAtlasBuildingTile*> AAtlasTilePack::GetBuildingTiles() const
{
	TArray<AAtlasBuildingTile*> Out;
	for (AAtlasBuildingTile* B : BuildingTiles) { if (IsValid(B)) { Out.Add(B); } }
	return Out;
}

TArray<AAtlasRoadLayer*> AAtlasTilePack::GetRoadLayers() const
{
	TArray<AAtlasRoadLayer*> Out;
	for (AAtlasRoadLayer* L : RoadLayers) { if (IsValid(L)) { Out.Add(L); } }
	return Out;
}

TArray<AAtlasGroundTile*> AAtlasTilePack::GetGroundTiles() const
{
	TArray<AAtlasGroundTile*> Out;
	for (AAtlasGroundTile* G : GroundTiles) { if (IsValid(G)) { Out.Add(G); } }
	return Out;
}

TArray<AAtlasSite*> AAtlasTilePack::GetSites() const
{
	TArray<AAtlasSite*> Out;
	for (const TObjectPtr<AAtlasSite>& S : SiteActors) { if (S) { Out.Add(S.Get()); } }
	return Out;
}

float AAtlasTilePack::GetLoadProgress() const
{
	return TotalFiles > 0 ? static_cast<float>(DoneFiles) / TotalFiles : 0.f;
}

FVector AAtlasTilePack::GetPackCenterWorld() const
{
	double Alt = 0;
	const FVector C = GetActorLocation();
	GroundAltitudeAt(C, Alt);
	return FVector(C.X, C.Y, GetActorLocation().Z + Alt * 100.0);
}

double AAtlasTilePack::GetPackSizeM() const
{
	FBox2D Box(ForceInit);
	for (const FTile& T : Tiles) { Box += FVector2D(T.MinE, T.MinN); Box += FVector2D(T.MinE + T.SizeM, T.MinN + T.SizeM); }
	return Box.bIsValid ? Box.GetSize().GetMax() : 0.0;
}

void AAtlasTilePack::WorldToLocalM(const FVector& World, double& E, double& N) const
{
	const FVector L = World - GetActorLocation();
	E = L.X / 100.0;
	N = -L.Y / 100.0;
}

FVector AAtlasTilePack::GeoToWorld(double Latitude, double Longitude, double AltitudeM) const
{
	double E, N;
	AtlasGeo::LatLonToUtm(Latitude, Longitude, UtmZone, E, N);
	return GetActorLocation() + FVector((E - OriginEasting) * 100.0, -(N - OriginNorthing) * 100.0, AltitudeM * 100.0);
}

void AAtlasTilePack::WorldToUtm(const FVector& World, double& Easting, double& Northing) const
{
	double E, N;
	WorldToLocalM(World, E, N);
	Easting = OriginEasting + E;
	Northing = OriginNorthing + N;
}

void AAtlasTilePack::WorldToGeo(const FVector& World, double& Latitude, double& Longitude, double& AltitudeM) const
{
	double E, N;
	WorldToUtm(World, E, N);
	AtlasGeo::UtmToLatLon(E, N, UtmZone, bUtmNorth, Latitude, Longitude);
	AltitudeM = (World.Z - GetActorLocation().Z) / 100.0;
}

bool AAtlasTilePack::HeightAtLocal(double E, double N, double& OutAlt) const
{
	if (Tiles.Num() == 0 || TileSizeM <= 0) { return false; }
	const int32 Ci = FMath::FloorToInt((E - PackMinE) / TileSizeM), Cj = FMath::FloorToInt((N - PackMinN) / TileSizeM);
	for (const FIntPoint Cell : {FIntPoint(Ci, Cj), FIntPoint(Ci - 1, Cj), FIntPoint(Ci, Cj - 1), FIntPoint(Ci - 1, Cj - 1)})
	{
		const int32* Index = TileLookup.Find(Cell);
		if (!Index) { continue; }
		const FTile& T = Tiles[*Index];
		if (E < T.MinE || N < T.MinN || E > T.MinE + T.SizeM || N > T.MinN + T.SizeM || T.HeightsM.Num() == 0) { continue; }
		const double Fx = FMath::Clamp((E - T.MinE) / TerrainStepM, 0.0, T.GridN - 1.001);
		const double Fy = FMath::Clamp((N - T.MinN) / TerrainStepM, 0.0, T.GridN - 1.001);
		const int32 I = static_cast<int32>(Fx), J = static_cast<int32>(Fy);
		const double Tx = Fx - I, Ty = Fy - J;
		auto H = [&T](int32 X, int32 Y) { return static_cast<double>(T.HeightsM[Y * T.GridN + X]); };
		OutAlt = (H(I, J) * (1 - Tx) + H(I + 1, J) * Tx) * (1 - Ty) + (H(I, J + 1) * (1 - Tx) + H(I + 1, J + 1) * Tx) * Ty;
		return true;
	}
	return false;
}

bool AAtlasTilePack::GroundAltitudeAt(const FVector& World, double& AltitudeM) const
{
	double E, N;
	WorldToLocalM(World, E, N);
	return HeightAtLocal(E, N, AltitudeM);
}

FAtlasLosResult AAtlasTilePack::LineOfSight(const FVector& Antenna, const FVector& Place, float FreqMHz) const
{
	const FVector Base = GetActorLocation();
	auto Local = [&Base](const FVector& W) { return FVector((W.X - Base.X) / 100.0, -(W.Y - Base.Y) / 100.0, (W.Z - Base.Z) / 100.0); };
	FAtlasLosPath Path(Local(Antenna), Local(Place), FreqMHz);
	Path.AddGround([this](double E, double N, double& Alt) { return MeshHeightAtLocal(E, N, Alt); });
	FBox Line(ForceInit);
	Line += Antenna;
	Line += Place;
	Line = Line.ExpandBy(FVector(0, 0, 1.0e7));
	for (const AAtlasBuildingTile* Tile : BuildingTiles)
	{
		if (IsValid(Tile)) { Tile->ForTrianglesIn(Line, [&Path, &Local](const FVector& A, const FVector& B, const FVector& C) { Path.AddTriangle(Local(A), Local(B), Local(C)); }); }
	}
	return Path.Result();
}

int32 AAtlasTilePack::ClutterAt(const FVector& World) const
{
	if (ClutterCodes.Num() == 0) { return 0; }
	double E, N;
	WorldToLocalM(World, E, N);
	const int32 C = FMath::FloorToInt((E - ClutterMinE) / ClutterRes);
	const int32 R = FMath::FloorToInt((ClutterMinN + ClutterRows * ClutterRes - N) / ClutterRes);  // row 0 = north
	if (C < 0 || R < 0 || C >= ClutterCols || R >= ClutterRows) { return 0; }
	return ClutterCodes[R * ClutterCols + C];
}

FString AAtlasTilePack::ClutterName(int32 Code) const
{
	if (const FString* Name = ClutterNames.Find(Code)) { return *Name; }
	return Code == 0 ? FString(TEXT("-")) : FString::FromInt(Code);
}

bool AAtlasTilePack::RaycastTerrain(const FVector& Start, const FVector& Direction, FVector& OutHit) const
{
	const FVector Dir = Direction.GetSafeNormal();
	if (Dir.IsNearlyZero()) { return false; }
	const double Base = GetActorLocation().Z;
	auto Above = [&](const FVector& P, bool& bKnown) -> double
	{
		double G = 0;
		bKnown = GroundAltitudeAt(P, G);
		return (P.Z - Base) / 100.0 - G;  // metres above ground
	};
	double T = 0, PrevT = 0;
	constexpr double MaxDistance = 6.0e6;  // 60 km
	for (int32 It = 0; It < 4000 && T < MaxDistance; ++It)
	{
		bool bKnown;
		const double H = Above(Start + Dir * T, bKnown);
		if (bKnown && H <= 0.0)
		{
			double Lo = PrevT, Hi = T;  // refine the crossing
			for (int32 k = 0; k < 20; ++k)
			{
				const double Mid = 0.5 * (Lo + Hi);
				bool bK;
				if (Above(Start + Dir * Mid, bK) > 0.0 || !bK) { Lo = Mid; } else { Hi = Mid; }
			}
			OutHit = Start + Dir * Hi;
			return true;
		}
		PrevT = T;
		T += bKnown ? FMath::Clamp(H * 100.0 * 0.5, 200.0, 50000.0) : 20000.0;
	}
	return false;
}
