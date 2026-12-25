// AtlasScape - one ground tile actor
#include "AtlasGroundTile.h"

#include "AtlasCoverage.h"
#include "Engine/Texture2D.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Modules/ModuleManager.h"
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

void AAtlasGroundTile::ShowCoverage(const FAtlasCoverage& Coverage, const FAtlasCoverageLayer* Layer, float Opacity)
{
	UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(MapMaterial.Get());
	if (!Mid || !MapTexture) { return; }
	if (!Layer)
	{
		Mid->SetTextureParameterValue(TEXT("BaseMap"), MapTexture);
		CoverageTexture = nullptr;
		return;
	}
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	const TSharedPtr<IImageWrapper> W = Module.CreateImageWrapper(EImageFormat::PNG);
	TArray<uint8> Raw;
	if (!W.IsValid() || !W->SetCompressed(MapPng.GetData(), MapPng.Num()) || !W->GetRaw(ERGBFormat::BGRA, 8, Raw)) { return; }
	const int32 Width = static_cast<int32>(W->GetWidth()), Height = static_cast<int32>(W->GetHeight());
	if (Raw.Num() != Width * Height * static_cast<int32>(sizeof(FColor))) { return; }
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(Width * Height);
	FMemory::Memcpy(Pixels.GetData(), Raw.GetData(), Raw.Num());
	Coverage.Blend(*Layer, Pixels, Width, Height, MinEastingM, MinNorthingM, SizeM, Opacity);

	UTexture2D* Tex = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Tex) { return; }
	Tex->SRGB = true;
	Tex->AddressX = Tex->AddressY = TA_Clamp;   // the mesh goes slightly past the tile edge
	FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
	FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Pixels.GetData(), Raw.Num());
	Mip.BulkData.Unlock();
	Tex->UpdateResource();
	CoverageTexture = Tex;
	Mid->SetTextureParameterValue(TEXT("BaseMap"), Tex);
}

void AAtlasGroundTile::SetShine(UTexture2D* Map, const FAtlasCoverage& Coverage, const FVector2D& From, float RadiusM, float Light)
{
	UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(MapMaterial.Get());
	if (!Mid) { return; }
	if (Map)
	{
		Mid->SetTextureParameterValue(TEXT("ShineMap"), Map);
		Mid->SetVectorParameterValue(TEXT("ShineTile"), FLinearColor(MinEastingM, MinNorthingM, SizeM));
		Mid->SetVectorParameterValue(TEXT("ShineGrid"), FLinearColor(Coverage.MinE, Coverage.MinN + Coverage.Rows * Coverage.ResM, Coverage.Cols * Coverage.ResM));
		Mid->SetScalarParameterValue(TEXT("ShineHeight"), Coverage.Rows * Coverage.ResM);
	}
	Mid->SetVectorParameterValue(TEXT("ShineFrom"), FLinearColor(From.X, From.Y, RadiusM));
	Mid->SetScalarParameterValue(TEXT("ShineLight"), Light);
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
