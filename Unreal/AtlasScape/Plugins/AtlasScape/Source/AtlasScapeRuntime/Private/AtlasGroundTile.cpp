// AtlasScape - one ground tile actor
#include "AtlasGroundTile.h"

#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

AAtlasGroundTile::AAtlasGroundTile()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Ground"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	SetRootComponent(Mesh);
}

void AAtlasGroundTile::SetTileVisible(bool bVisible)
{
	SetActorHiddenInGame(!bVisible);
#if WITH_EDITOR
	SetIsTemporarilyHiddenInEditor(!bVisible);
#endif
}

void AAtlasGroundTile::ApplyClutterLayer(int32 Code, bool bVisible, UMaterialInterface* Override)
{
	for (int32 i = 0; i < SectionClasses.Num(); ++i)
	{
		if (SectionClasses[i] != Code) { continue; }
		Mesh->SetMeshSectionVisible(i, bVisible);
		Mesh->SetMaterial(i, Override ? Override : MapMaterial.Get());
	}
}
