// AtlasScape - road layer actor
#include "AtlasRoadLayer.h"

#include "AtlasGlb.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

AAtlasRoadLayer::AAtlasRoadLayer()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AAtlasRoadLayer::AddTileMesh(const FAtlasMeshData& Data, UMaterialInterface* BaseMaterial)
{
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, NAME_None, RF_Transient);
	Mesh->SetupAttachment(Root);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->RegisterComponent();
	Mesh->CreateMeshSection_LinearColor(0, Data.Positions, Data.Indices, Data.Normals, Data.UVs,
		TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(BaseMaterial, Mesh);
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		Mesh->SetMaterial(0, Mid);
	}
	AddInstanceComponent(Mesh);
	Meshes.Add(Mesh);
}

void AAtlasRoadLayer::ApplyColor()
{
	for (UProceduralMeshComponent* Mesh : Meshes)
	{
		if (UMaterialInstanceDynamic* Mid = Mesh ? Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)) : nullptr)
		{
			Mid->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}
}

void AAtlasRoadLayer::SetLayerVisible(bool bVisible)
{
	SetActorHiddenInGame(!bVisible);
#if WITH_EDITOR
	SetIsTemporarilyHiddenInEditor(!bVisible);
#endif
}
