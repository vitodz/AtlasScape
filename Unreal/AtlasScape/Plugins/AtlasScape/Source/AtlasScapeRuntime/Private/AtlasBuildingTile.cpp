// AtlasScape - building tile actor
#include "AtlasBuildingTile.h"

#include "AtlasGlb.h"
#include "Dom/JsonObject.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

AAtlasBuildingTile::AAtlasBuildingTile()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Buildings"));
	Mesh->bUseAsyncCooking = true;
	Mesh->SetCastShadow(true);
	SetRootComponent(Mesh);
}

void AAtlasBuildingTile::SetMesh(const FAtlasMeshData& Data, UMaterialInterface* Material, const FLinearColor& Color, bool bCollision)
{
	Positions = Data.Positions;
	Indices = Data.Indices;
	Normals = Data.Normals;
	LocalBounds = FBox(Positions);
	BaseMaterial = Material;
	if (bCollision)
	{
		// Only answers visibility traces (mouse picking); nothing collides with it.
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	else
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	Mesh->CreateMeshSection_LinearColor(0, Data.Positions, Data.Indices, Data.Normals, Data.UVs,
		TArray<FLinearColor>(), TArray<FProcMeshTangent>(), bCollision);
	if (Material)
	{
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Material, Mesh);
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		Mesh->SetMaterial(0, Mid);
	}
	ComputeBounds();
}

void AAtlasBuildingTile::SetIndex(const FString& Json)
{
	Buildings.Reset();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()) { return; }
	TMap<FString, int32> Col;
	const TArray<TSharedPtr<FJsonValue>>& Fields = Root->GetArrayField(TEXT("fields"));
	for (int32 i = 0; i < Fields.Num(); ++i) { Col.Add(Fields[i]->AsString(), i); }
	auto Str = [&Col](const TArray<TSharedPtr<FJsonValue>>& R, const TCHAR* Name) -> FString
	{
		const int32* I = Col.Find(Name);
		if (!I || !R.IsValidIndex(*I) || R[*I]->IsNull()) { return FString(); }
		FString S;
		return R[*I]->TryGetString(S) ? S : FString();
	};
	auto Num = [&Col](const TArray<TSharedPtr<FJsonValue>>& R, const TCHAR* Name) -> double
	{
		const int32* I = Col.Find(Name);
		if (!I || !R.IsValidIndex(*I) || R[*I]->IsNull()) { return 0.0; }
		double D = 0;
		return R[*I]->TryGetNumber(D) ? D : 0.0;
	};
	for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("rows")))
	{
		const TArray<TSharedPtr<FJsonValue>>& R = V->AsArray();
		FAtlasBuildingInfo B;
		B.Id = Str(R, TEXT("id"));
		B.Class = Str(R, TEXT("class"));
		B.Source = Str(R, TEXT("source"));
		B.HeightM = static_cast<float>(Num(R, TEXT("height_m")));
		const int32* K = Col.Find(TEXT("height_known"));
		bool bKnown = false;
		if (K && R.IsValidIndex(*K)) { R[*K]->TryGetBool(bKnown); }
		B.bHeightKnown = bKnown;
		B.Levels = static_cast<int32>(Num(R, TEXT("levels")));
		B.BaseAltitudeM = static_cast<float>(Num(R, TEXT("base_m")));
		B.LocalEastM = Num(R, TEXT("e"));
		B.LocalNorthM = Num(R, TEXT("n"));
		B.FirstTriangle = static_cast<int32>(Num(R, TEXT("tri0")));
		B.NumTriangles = static_cast<int32>(Num(R, TEXT("ntri")));
		Buildings.Add(B);
	}
	BuildingCount = Buildings.Num();
	ComputeBounds();
}

void AAtlasBuildingTile::ForTrianglesIn(const FBox& World, TFunctionRef<void(const FVector&, const FVector&, const FVector&)> Use) const
{
	const FTransform Xf = GetActorTransform();
	if (!LocalBounds.IsValid || !LocalBounds.TransformBy(Xf).Intersect(World)) { return; }
	TArray<FVector> Points;
	Points.Reserve(Positions.Num());
	for (const FVector& P : Positions) { Points.Add(Xf.TransformPosition(P)); }
	for (int32 k = 0; k + 2 < Indices.Num(); k += 3)
	{
		if (Points.IsValidIndex(Indices[k]) && Points.IsValidIndex(Indices[k + 1]) && Points.IsValidIndex(Indices[k + 2])) { Use(Points[Indices[k]], Points[Indices[k + 1]], Points[Indices[k + 2]]); }
	}
}

void AAtlasBuildingTile::ComputeBounds()
{
	if (Positions.Num() == 0) { return; }
	const FTransform Xf = GetActorTransform();
	for (FAtlasBuildingInfo& B : Buildings)
	{
		B.Bounds = FBox(ForceInit);
		const int32 End = FMath::Min((B.FirstTriangle + B.NumTriangles) * 3, Indices.Num());
		for (int32 k = B.FirstTriangle * 3; k < End; ++k)
		{
			if (Positions.IsValidIndex(Indices[k])) { B.Bounds += Xf.TransformPosition(Positions[Indices[k]]); }
		}
	}
}

int32 AAtlasBuildingTile::FindBuildingAt(const FVector& WorldHit, int32 FaceIndex) const
{
	// 1) The triangle that was hit, if the physics kept the original order.
	if (FaceIndex >= 0)
	{
		int32 Lo = 0, Hi = Buildings.Num() - 1;
		while (Lo <= Hi)
		{
			const int32 Mid = (Lo + Hi) / 2;
			const FAtlasBuildingInfo& B = Buildings[Mid];
			if (FaceIndex < B.FirstTriangle) { Hi = Mid - 1; }
			else if (FaceIndex >= B.FirstTriangle + B.NumTriangles) { Lo = Mid + 1; }
			else
			{
				if (B.Bounds.ExpandBy(50.0).IsInside(WorldHit)) { return Mid; }
				break;
			}
		}
	}
	// 2) Otherwise the smallest building whose box contains the hit point.
	int32 Best = INDEX_NONE;
	double BestArea = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Buildings.Num(); ++i)
	{
		const FBox& Box = Buildings[i].Bounds;
		if (!Box.IsValid || !Box.ExpandBy(20.0).IsInside(WorldHit)) { continue; }
		const FVector S = Box.GetSize();
		if (S.X * S.Y < BestArea) { BestArea = S.X * S.Y; Best = i; }
	}
	return Best;
}

int32 AAtlasBuildingTile::FindBuildingById(const FString& Id) const
{
	return Buildings.IndexOfByPredicate([&Id](const FAtlasBuildingInfo& B) { return B.Id == Id; });
}

bool AAtlasBuildingTile::GetBuilding(int32 Index, FAtlasBuildingInfo& Out) const
{
	if (!Buildings.IsValidIndex(Index)) { return false; }
	Out = Buildings[Index];
	return true;
}

FVector AAtlasBuildingTile::GetBuildingTopCenter(int32 Index) const
{
	if (!Buildings.IsValidIndex(Index) || !Buildings[Index].Bounds.IsValid) { return GetActorLocation(); }
	const FBox& B = Buildings[Index].Bounds;
	return FVector(B.GetCenter().X, B.GetCenter().Y, B.Max.Z);
}

void AAtlasBuildingTile::Highlight(int32 Index)
{
	ClearHighlight();
	if (!Buildings.IsValidIndex(Index)) { return; }
	const FAtlasBuildingInfo& B = Buildings[Index];
	// A copy of the building's triangles, slightly enlarged so it shows over the grey box.
	const FVector Center = GetActorTransform().InverseTransformPosition(B.Bounds.GetCenter());
	TArray<FVector> P, N;
	TArray<int32> I;
	TMap<int32, int32> Remap;
	const int32 End = FMath::Min((B.FirstTriangle + B.NumTriangles) * 3, Indices.Num());
	for (int32 k = B.FirstTriangle * 3; k < End; ++k)
	{
		const int32 Src = Indices[k];
		int32* Dst = Remap.Find(Src);
		if (!Dst)
		{
			Dst = &Remap.Add(Src, P.Num());
			P.Add(Center + (Positions[Src] - Center) * 1.01 + FVector(0, 0, 5));
			N.Add(Normals.IsValidIndex(Src) ? Normals[Src] : FVector::UpVector);
		}
		I.Add(*Dst);
	}
	HighlightMesh = NewObject<UProceduralMeshComponent>(this, NAME_None, RF_Transient);
	HighlightMesh->SetupAttachment(Mesh);
	HighlightMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HighlightMesh->SetCastShadow(false);
	HighlightMesh->RegisterComponent();
	HighlightMesh->CreateMeshSection_LinearColor(0, P, I, N, TArray<FVector2D>(),
		TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(BaseMaterial, HighlightMesh);
		Mid->SetVectorParameterValue(TEXT("Color"), HighlightColor);
		HighlightMesh->SetMaterial(0, Mid);
	}
}

void AAtlasBuildingTile::ClearHighlight()
{
	if (HighlightMesh) { HighlightMesh->DestroyComponent(); HighlightMesh = nullptr; }
}

void AAtlasBuildingTile::SelectBuilding()
{
	const int32 Index = FindBuildingById(BuildingIdToSelect.TrimStartAndEnd());
	SelectedBuilding = FAtlasBuildingInfo();
	if (Index == INDEX_NONE) { ClearHighlight(); return; }
	GetBuilding(Index, SelectedBuilding);
	Highlight(Index);
}

void AAtlasBuildingTile::SetTileVisible(bool bVisible)
{
	SetActorHiddenInGame(!bVisible);
#if WITH_EDITOR
	SetIsTemporarilyHiddenInEditor(!bVisible);
#endif
}
