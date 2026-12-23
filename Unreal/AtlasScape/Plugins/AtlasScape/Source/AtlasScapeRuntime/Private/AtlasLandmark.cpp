// AtlasScape - landmark actor
#include "AtlasLandmark.h"

#include "AtlasGlb.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

AAtlasLandmark::AAtlasLandmark()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->bUseAsyncCooking = true;
	SetRootComponent(Mesh);
}

void AAtlasLandmark::SetMesh(const FAtlasMeshData& Data, UMaterialInterface* Material, bool bCollision)
{
	if (bCollision)
	{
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
	if (Material) { Mesh->SetMaterial(0, UMaterialInstanceDynamic::Create(Material, Mesh)); }
	ApplyColor();
}

void AAtlasLandmark::ApplyColor()
{
	if (UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
	{
		Mid->SetVectorParameterValue(TEXT("Color"), bSelected ? FLinearColor(1.f, 0.36f, 0.05f) : Color);
	}
}

void AAtlasLandmark::SetSelected(bool bInSelected)
{
	bSelected = bInSelected;
	ApplyColor();
}

void AAtlasLandmark::SetLandmarkVisible(bool bVisible)
{
	bShown = bVisible;
	SetActorHiddenInGame(!bVisible);
	SetActorEnableCollision(bVisible);
#if WITH_EDITOR
	SetIsTemporarilyHiddenInEditor(!bVisible);
#endif
}

FVector AAtlasLandmark::GetTopCenter() const
{
	const FBox Box = Mesh->Bounds.GetBox();
	return Box.IsValid ? FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Max.Z) : GetActorLocation();
}
