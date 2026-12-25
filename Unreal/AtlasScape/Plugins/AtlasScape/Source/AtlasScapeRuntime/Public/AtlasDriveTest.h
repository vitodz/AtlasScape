// AtlasScape - simulated drive test: click a start and an arrival, a car follows the roads with a phone
// in idle mode and notes the predicted level, the cell it camps on, the reselections and the places without a clear cell. Values are predicted, not measured.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AtlasDrive.h"
#include "AtlasDriveTest.generated.h"

class AAtlasTilePack;
class AAtlasSite;
class UStaticMeshComponent;

UCLASS(NotPlaceable, Transient)
class ATLASSCAPERUNTIME_API AAtlasDriveTest : public AActor
{
	GENERATED_BODY()

public:
	AAtlasDriveTest();
	void Init(AAtlasTilePack* InPack);

	UPROPERTY(BlueprintReadWrite, Category = "AtlasScape") bool bFollow = true;
	UPROPERTY(BlueprintReadWrite, Category = "AtlasScape") float Speed = 20.f;      // times the real speed
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") bool bPlaying = false;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") float TimeS = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "AtlasScape") FString Message;

	// Idle mode: Qrxlevmin (dBm), Qhyst (dB) and Treselection (s). The route is measured again.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetIdleSettings(float MinRsrpDbm, float HysteresisDb, float ReselectionS);
	const FAtlasIdleSettings& GetIdleSettings() const { return Idle; }

	// Adds the start, the arrival, or one more stop. False if there is no road or no way.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") bool AddStop(const FVector& World);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void ClearRoute();
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetPlaying(bool bOn);
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") void SetTime(float Seconds);
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool HasRoute() const { return Route.IsValid(); }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") bool HasResult() const { return Result.Samples.Num() > 0; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") float GetDurationS() const { return Route ? static_cast<float>(Route->DurationS()) : 0.f; }
	UFUNCTION(BlueprintPure, Category = "AtlasScape") float GetLengthM() const { return Route ? static_cast<float>(Route->LengthM()) : 0.f; }
	// Writes the log; returns the path of the file, or an empty text.
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") FString SaveCsv();
	// One line with the figures of the whole route (for tests).
	UFUNCTION(BlueprintCallable, Category = "AtlasScape") FString Summary() const;

	const FAtlasDriveResult& GetResult() const { return Result; }
	const FAtlasRoute* GetRoute() const { return Route.Get(); }
	FString CellName(int32 Cell) const { return Cells.IsValidIndex(Cell) ? Cells[Cell] : FString(); }
	const FAtlasDriveSample* Current() const;
	int32 CurrentIndex() const;
	// Site of the serving cell now, or null.
	AAtlasSite* CurrentSite() const;
	FLinearColor SampleColor(const FAtlasDriveSample& S) const;   // colour of the coverage layer shown
	const TArray<FVector>& GetSamplePlaces() const { return SamplePlaces; }
	const TArray<FVector>& GetReselectionPlaces() const { return ReselectionPlaces; }
	const TArray<FVector>& GetStopPlaces() const { return StopPlaces; }
	FVector PlaceAt(double Seconds) const;
	// Moves the car; also measures again after a new calculation of the coverage.
	void Step(float DeltaSeconds, bool bWait, const FVector& Camera);

private:
	UPROPERTY() TObjectPtr<AAtlasTilePack> Pack;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	TSharedPtr<FAtlasRoute> Route;
	FAtlasDriveResult Result;
	FAtlasIdleSettings Idle;
	TArray<FString> Cells;
	TArray<FVector2D> Stops;
	TArray<FVector> SamplePlaces, ReselectionPlaces, StopPlaces;
	int32 SeenVersion = -1;
	bool bWaiting = false;   // the levels of the cells are not ready
	void Measure();
};
