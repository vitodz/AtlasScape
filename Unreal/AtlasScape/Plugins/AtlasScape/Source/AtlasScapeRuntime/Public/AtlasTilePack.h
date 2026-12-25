// AtlasScape - loads an offline tile pack (terrain + map texture + grey-box buildings),
// provides the WGS84 <-> world conversion and spawns the radio sites.
//
// Unreal frame: X = East, Y = South, Z = Up, centimetres. The pack origin
// (georef.json) is at this actor's location; Z = 0 is sea level.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameFramework/Actor.h"
#include "AtlasCoverage.h"
#include "AtlasLandmark.h"
#include "AtlasRadioSession.h"
#include "AtlasTilePack.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
class AAtlasSite;
class AAtlasGroundTile;
class AAtlasRoadLayer;
class AAtlasBuildingTile;
class AAtlasLandmark;

// Which calculation is shown once an antenna has been changed.
UENUM(BlueprintType)
enum class EAtlasCompare : uint8 { After, Before, Difference };

USTRUCT(BlueprintType)
struct ATLASSCAPERUNTIME_API FAtlasClutterLayer
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") int32 Code = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Name;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") float AreaKm2 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bVisible = true;
	// Paint this class in a flat colour instead of the map texture.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bUseColor = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FLinearColor Color = FLinearColor::Gray;
};

USTRUCT(BlueprintType)
struct ATLASSCAPERUNTIME_API FAtlasLandmarkCategory
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") FString Name;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape") int32 Count = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bVisible = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bShowLabels = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FLinearColor Color = FLinearColor::White;
};

UCLASS(Config = Game)
class ATLASSCAPERUNTIME_API AAtlasTilePack : public AActor
{
	GENERATED_BODY()

public:
	AAtlasTilePack();

	// Folder of the tile pack, relative to the project's Content folder. The default is set in
	// Config/DefaultGame.ini; the command line -AtlasPack=<name> has priority.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString PackDirectory = TEXT("TilePack/tlemcen");
	// Optional: base URL used when a file is not found on disk (e.g. http://localhost:8080/alger/).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString BaseUrl;
	// Sites CSV, relative to PackDirectory (AtlasScape format, see samples/alger_demo/sites.csv).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") FString SitesFile = TEXT("sites.csv");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bLoadBuildings = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bLoadSites = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bLoadRoads = true;
	// Lets the mouse pick single buildings (collision for traces only). Costs memory on large packs.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bPickableBuildings = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") TSubclassOf<AAtlasSite> SiteClass;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") float SiteVisualScale = 6.f;

	// Terrain material: a Texture parameter named "BaseMap" (map texture). Unlit is fine: the relief shading is in the texture.
	// Left empty: /Game/AtlasScape/M_AtlasTerrain if it exists, else a plain colour.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") TObjectPtr<UMaterialInterface> TerrainMaterial;
	// Building material: a Vector parameter named "Color". Left empty: /Game/AtlasScape/M_AtlasBuilding, else the engine's BasicShapeMaterial.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") TObjectPtr<UMaterialInterface> BuildingMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") FLinearColor TerrainFallbackColor = FLinearColor(0.55f, 0.6f, 0.45f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") FLinearColor BuildingColor = FLinearColor(0.72f, 0.73f, 0.76f);
	// Set if faces show inside out after a change of engine version.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Look") bool bFlipWinding = false;

	// Ground split by clutter class: show, hide or colour each class (kept with the level).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Clutter", meta = (TitleProperty = "Name"))
	TArray<FAtlasClutterLayer> ClutterLayers;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Clutter") void SetClutterLayerVisible(int32 Code, bool bVisible);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Clutter") void SetClutterLayerColor(int32 Code, bool bUseColor, FLinearColor Color);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Clutter") void ApplyClutterLayers();
	// Every class shown with the map texture again.
	UFUNCTION(CallInEditor, Category = "AtlasScape|Clutter") void ResetClutterLayers();

	// Radio coverage draped on the ground (coverage/ folder of the pack): "rsrp", "sinr", "best_server"; empty = off.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Coverage") FString CoverageLayer = TEXT("rsrp");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Coverage", meta = (ClampMin = "0", ClampMax = "1")) float CoverageOpacity = 0.7f;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void SetCoverageLayer(const FString& Id);
	// Next layer of the pack, then off.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void CycleCoverageLayer();
	// Value of the layer shown under a world position, as text ("-93.5 dBm", a sector name...). Empty if no layer is shown.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") FString CoverageTextAt(const FVector& World) const;
	// Best-server area (km2) and mean RSRP of a sector in the computed coverage. False if it was not computed.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") bool ServedArea(const FString& SectorName, float& AreaKm2, float& MeanRsrpDbm) const;
	// Layer shown now, or nullptr.
	const FAtlasCoverageLayer* GetActiveCoverage() const;
	// Cell that covers a place and its colour on the best server layer; Site stays null if it is not on the map. False: no service.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") bool ServerAt(const FVector& World, FString& Cell, FLinearColor& Color, AAtlasSite*& Site) const;
	// The area served by a site (Sector = -1) or by one of its cells shines; the rest of the map does not change.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void ShineSite(const AAtlasSite* Site, int32 Sector = -1);
	void ShineCells(const TArray<FString>& Cells, const FVector& From);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void StopShine();
	// Cells whose area shines; empty = none.
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") TArray<FString> GetShiningCells() const { return Shining; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") float GetShineLight() const { return ShineLight; }

	// ---- new calculation when an antenna is turned or tilted (coverage/compute.json of the pack)
	// True if the coverage of this sector can be computed again.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") bool CanCompute(const FString& SectorName) const;
	// Loads the calculation data in the background, so that the first change is quick.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void PrepareCompute();
	// Changes the antenna of a cell and computes the coverage again in the background.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void SetAntenna(AAtlasSite* Site, int32 Sector, float AzimuthDeg, float MechTiltDeg, float ElecTiltDeg);
	// Propagation model. The whole map is computed again, "before" too: Before / After only shows the antennas.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void SetModel(const FString& Id);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void NextModel();
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") FString GetModel() const { return Model; }
	// Models to choose from; empty if this map cannot be computed again.
	const TArray<FAtlasRadioModel>& GetModels() const { return Models; }
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") void SetCompare(EAtlasCompare Mode);
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") EAtlasCompare GetCompare() const { return Compare; }
	// True once a new calculation differs from the one of the pack.
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") bool HasNewCoverage() const { return bNewCoverage; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") bool IsComputing() const { return bComputing; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") FString GetComputeError() const { return ComputeError; }
	// Computed levels under a world position (dBm, dB) and the best cell there. bBefore: with the antennas of the pack.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") bool LevelsAt(const FVector& World, bool bBefore, float& RsrpDbm, float& SinrDb, FString& BestCell) const;
	// Level of one cell alone there, whatever the best one is. False if it is not known (band not computed, or busy).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") bool CellRsrpAt(const FString& SectorName, const FVector& World, float& RsrpDbm) const;
	// Seconds of the last calculation.
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") float GetComputeSeconds() const { return ComputeSeconds; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") int32 GetCoverageVersion() const { return CoverageVersion; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") bool IsRepainting() const { return RepaintQueue.Num() > 0; }
	// Best-server area of a sector and area with at least -115 dBm, before and after (km2).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") bool CompareAreas(const FString& SectorName, float& CellBefore, float& CellAfter, float& MapBefore, float& MapAfter) const;
	// Number of cells of the grid whose value differs from the coverage of the pack (for tests).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") int32 CountChangedPixels(const FString& LayerId) const;
	// Keeps the azimuth and tilt of every changed cell for the next time (Saved/AtlasScape/<pack>_antennas.csv).
	// The files of the pack are not changed, so "before" and "undo" still work. -AtlasSettings=<file> uses another file.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Coverage") bool SaveAntennas();
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") bool HasUnsavedAntennas() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Coverage") FString GetSaveError() const { return SaveError; }
	bool HasCoverage() const { return Coverage.Layers.Num() > 0; }
	// Value of one layer at a place, with its code in the file. False outside the map, without service or without this layer.
	bool LayerValueAt(const FString& Id, const FVector& World, float& Value, uint8& Code) const;
	const FAtlasCoverageLayer* FindCoverageLayer(const FString& Id) const { return Coverage.Find(Id); }
	// Roads that a car can use, or nullptr. Positions of the map: metres east and north of its origin.
	class FAtlasRoadNetwork* GetRoads() const { return Network.Get(); }
	FVector2D WorldToMap(const FVector& World) const;
	// On the road, or on the deck of a bridge if it is higher (altitude in metres).
	FVector MapToWorld(const FVector2D& Map, double DeckM) const;

	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetBuildingsVisible(bool bVisible);
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool AreBuildingsVisible() const { return bBuildingsVisible; }

	// Editor: GPS / altitude / clutter under the mouse in the level viewport (top left).
	UPROPERTY(EditAnywhere, Category = "AtlasScape|Editor") bool bShowCursorInfoInEditor = true;
	UPROPERTY(VisibleAnywhere, Transient, Category = "AtlasScape|Editor") FString EditorCursorInfo;

	// Important buildings and infrastructure (landmarks.json), one actor each, by category (kept with the level).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape") bool bLoadLandmarks = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Landmarks", meta = (TitleProperty = "Name"))
	TArray<FAtlasLandmarkCategory> LandmarkCategories;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Landmarks") void ApplyLandmarkCategories();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape|Landmarks") void SetLandmarkCategoryVisible(const FString& Category, bool bVisible);
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Landmarks") TArray<AAtlasLandmark*> GetLandmarks() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape|Landmarks") bool ShowLabelsFor(const FString& Category) const;

	// Show the map in the editor viewport too (not saved in the level: rebuilt each time the level opens).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AtlasScape|Editor") bool bPreviewInEditor = true;
	// Rebuild the editor preview, e.g. after changing PackDirectory or the materials.
	UFUNCTION(CallInEditor, Category = "AtlasScape|Editor") void ReloadPreview();

	// ---- georeference (read from georef.json)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape|Georef") double OriginLatitude = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape|Georef") double OriginLongitude = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape|Georef") double OriginEasting = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape|Georef") double OriginNorthing = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape|Georef") int32 UtmZone = 31;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AtlasScape|Georef") bool bUtmNorth = true;

	UFUNCTION(BlueprintCallable, Category = "AtlasScape") FVector GeoToWorld(double Latitude, double Longitude, double AltitudeM) const;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void WorldToGeo(const FVector& World, double& Latitude, double& Longitude, double& AltitudeM) const;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void WorldToUtm(const FVector& World, double& Easting, double& Northing) const;
	// Ground altitude (m AMSL) under a world position, from the terrain tiles.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") bool GroundAltitudeAt(const FVector& World, double& AltitudeM) const;
	// Land-cover class under a world position (0 = unknown) and its name.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") int32 ClutterAt(const FVector& World) const;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") FString ClutterName(int32 Code) const;
	// Intersects a ray with the terrain (no collision needed). Returns false if it misses.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") bool RaycastTerrain(const FVector& Start, const FVector& Direction, FVector& OutHit) const;

	// Does the antenna see the place, past the terrain and the 3D buildings (hidden or not)?
	struct FAtlasLosResult LineOfSight(const FVector& Antenna, const FVector& Place, float FreqMHz) const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool IsLoaded() const { return bLoaded; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") float GetLoadProgress() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") FString GetStatus() const { return Status; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") FString GetAttribution() const { return Attribution; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") TArray<AAtlasSite*> GetSites() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") TArray<AAtlasGroundTile*> GetGroundTiles() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") TArray<AAtlasRoadLayer*> GetRoadLayers() const;
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetRoadsVisible(bool bVisible);
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool AreRoadsVisible() const { return bRoadsVisible; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool HasRoads() const { return RoadLayers.Num() > 0; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") TArray<AAtlasBuildingTile*> GetBuildingTiles() const;
	UFUNCTION(BlueprintPure, Category = "AtlasScape") FVector GetPackCenterWorld() const;
	// Largest side of the map, in metres.
	UFUNCTION(BlueprintPure, Category = "AtlasScape") double GetPackSizeM() const;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override;
	virtual void Destroyed() override;
	virtual void BeginDestroy() override;
#if WITH_EDITOR
	virtual void PostRegisterAllComponents() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

private:
	// Reads the next pending file, or finishes the loading. Returns false when there is nothing to do now.
	bool LoadNextFile();
	// The editor preview loads from the core ticker: the editor stops ticking the actors of its
	// world while its window is in the background, which would freeze the loading.
	void StartPreviewTicker();
	void StopPreviewTicker();
	bool TickPreview();
	FTSTicker::FDelegateHandle PreviewTicker;

	struct FTile
	{
		FString Name, TerrainFile, BuildingsFile, BuildingIndexFile;
		TMap<FString, FString> RoadFiles;   // layer -> file
		double MinE = 0, MinN = 0, SizeM = 0;
		int32 GridN = 0;            // vertices per side
		TArray<float> HeightsM;     // GridN x GridN, row 0 = south
	};
	struct FPendingFile { FString RelPath; int32 TileIndex = -1; bool bTerrain = true; FString RoadLayer; int32 LandmarkIndex = -1; bool bRoadLines = false; };
	TArray<struct FAtlasLandmarkInfo> LandmarkInfos;
	void OnLandmarks(const TArray<uint8>& Bytes);
	struct FRoadLayerInfo { FString Name; float WidthM = 0.f; FLinearColor Color = FLinearColor::White; };
	TArray<FRoadLayerInfo> RoadLayerInfos;

	TArray<FTile> Tiles;
	TArray<FPendingFile> Queue;
	int32 TotalFiles = 0, DoneFiles = 0;
	bool bWaitingHttp = false, bLoaded = false, bStarted = false;
	double TileSizeM = 2000, TerrainStepM = 30, PackMinE = 0, PackMinN = 0;
	int32 TilesPerSide = 0;
	TMap<FIntPoint, int32> TileLookup;   // (column, row) from the pack min corner -> tile index
	FString Status = TEXT("Idle"), Attribution;

	TArray<uint8> ClutterCodes;
	int32 ClutterCols = 0, ClutterRows = 0;
	double ClutterMinE = 0, ClutterMinN = 0, ClutterRes = 10;
	TMap<int32, FString> ClutterNames;

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;
	UPROPERTY(Transient) TArray<TObjectPtr<AAtlasSite>> SiteActors;
	UPROPERTY(Transient) TArray<TObjectPtr<AAtlasGroundTile>> GroundTiles;
	UPROPERTY(Transient) TArray<TObjectPtr<AAtlasRoadLayer>> RoadLayers;
	UPROPERTY(Transient) TArray<TObjectPtr<AAtlasBuildingTile>> BuildingTiles;
	UPROPERTY(Transient) TArray<TObjectPtr<AAtlasLandmark>> Landmarks;
	AAtlasRoadLayer* FindOrSpawnRoadLayer(const FString& Name);

	FString DiskPath(const FString& Rel) const;
	void ReadFileAsync(const FString& Rel, TFunction<void(bool, const TArray<uint8>&)> Done);
	void StartLoading();
	void UpdateEditorCursorInfo();
	FAtlasClutterLayer& FindOrAddClutterLayer(int32 Code);
	UPROPERTY(Transient) TMap<int32, TObjectPtr<UMaterialInterface>> ClutterColorMaterials;
	void ClearLoaded();
	bool IsEditorPreviewWorld() const;
	void OnGeoref(const TArray<uint8>& Bytes);
	void OnClutter(const TArray<uint8>& Bytes);
	void OnCoverageIndex(const TArray<uint8>& Bytes);
	void ApplyCoverage();
	const FAtlasCoverage& ShownCoverage() const { return bNewCoverage && Compare == EAtlasCompare::Before ? BaseCoverage : Coverage; }
	TArray<FString> Shining;
	FVector2D ShineFrom = FVector2D::ZeroVector;   // start of the wave, metres in the pack
	float ShineLight = 0.f, ShineTime = 0.f;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ShineTexture;
	void PaintShine();
	void StepShine(float DeltaSeconds);
	FAtlasCoverage Coverage;
	FAtlasCoverage BaseCoverage;            // the one of the pack ("before")
	FAtlasCoverageLayer DifferenceLayer;
	EAtlasCompare Compare = EAtlasCompare::After;
	void UpdateDifference();
	// Ground tiles to paint again, a few per frame, the closest to the camera first.
	UPROPERTY(Transient) TArray<TObjectPtr<AAtlasGroundTile>> RepaintQueue;
	void RepaintSome();
	TMap<FString, FString> ComputeOptions;
	TSharedPtr<FAtlasRadioSession, ESPMode::ThreadSafe> Radio;
	bool bComputing = false, bComputeAgain = false, bNewCoverage = false;
	FString ComputeError;
	TArray<FAtlasRadioModel> Models;
	FString Model, ShownModel;   // asked for, and the one of the coverage on the map
	bool bPrepared = false;
	float ComputeSeconds = 0.f;
	int32 CoverageVersion = 0, LoadSerial = 0;
	TMap<FString, FVector3f> SavedAntennas;   // cell -> azimuth, mechanical tilt, electrical tilt
	FString SaveError;
	FString SettingsPath() const;
	void LoadAntennas();
	void StartCompute();
	// Base: with the antennas of the pack, when the model has changed; otherwise empty.
	void OnComputed(const FAtlasRadioResult& Result, const FAtlasRadioResult& Base, const FString& UsedModel, bool bChanged);
	static bool ServedAreaIn(const FAtlasCoverage& In, const FString& SectorName, float& AreaKm2, float& MeanRsrpDbm);
	bool bBuildingsVisible = true;
	bool bRoadsVisible = true;
	TSharedPtr<class FAtlasRoadNetwork> Network;
	// roads.json (build_roads.py): lines laid on the triangles of the terrain.
	void OnRoads(const TArray<uint8>& Bytes);
	int32 TileAtLocal(double E, double N) const;
	bool MeshHeightAtLocal(double E, double N, double& OutAlt) const;
	void TerrainCuts(const FVector2D& A, const FVector2D& B, TArray<double>& Out) const;
	void OnTileFile(const FPendingFile& File, const TArray<uint8>& Bytes);
	void OnSites(const TArray<uint8>& Bytes);
	void OnCells(const TArray<uint8>& Bytes);
	UMaterialInterface* ResolveMaterial(UMaterialInterface* Explicit, const TCHAR* DefaultPath) const;
	// Local metres (east, north) of a world position, relative to the pack origin.
	void WorldToLocalM(const FVector& World, double& E, double& N) const;
	bool HeightAtLocal(double E, double N, double& OutAlt) const;
};
