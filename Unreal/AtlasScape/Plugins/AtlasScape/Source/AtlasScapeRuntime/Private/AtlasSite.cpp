// AtlasScape - radio site actor
#include "AtlasSite.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

AAtlasSite::AAtlasSite()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (Cylinder.Succeeded()) { MastMesh = Cylinder.Object; }
	if (Cube.Succeeded()) { PanelMesh = Cube.Object; }
	if (ShapeMat.Succeeded()) { ShapeMaterial = ShapeMat.Object; }
}

void AAtlasSite::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildVisual();
}

UStaticMeshComponent* AAtlasSite::AddPart(UStaticMesh* Mesh, const FTransform& Relative, const FLinearColor& Color)
{
	if (!Mesh) { return nullptr; }
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	C->SetStaticMesh(Mesh);
	C->SetupAttachment(Root);
	C->SetRelativeTransform(Relative);
	C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	C->SetCollisionResponseToAllChannels(ECR_Block);
	C->SetCastShadow(false);
	if (ShapeMaterial)
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(ShapeMaterial, C);
		M->SetVectorParameterValue(TEXT("Color"), Color);
		C->SetMaterial(0, M);
	}
	C->RegisterComponent();
	Parts.Add(C);
	return C;
}

void AAtlasSite::RebuildVisual()
{
	for (UStaticMeshComponent* C : Parts) { if (C) { C->DestroyComponent(); } }
	Parts.Reset();
	Root->SetRelativeScale3D(FVector(VisualScale));

	// Engine basic shapes are 100 cm: cylinder centred on its pivot, cube centred.
	const float H = FMath::Max(MastHeightM, 2.f) * 100.f;
	AddPart(MastMesh, FTransform(FRotator::ZeroRotator, FVector(0, 0, H * 0.5f), FVector(0.5f, 0.5f, H / 100.f)), MastColor);

	const FLinearColor Panel = bIsSelected ? SelectedColor : PanelColor;
	for (const FAtlasSector& S : Sectors)
	{
		// Unreal yaw turns from +X (east) towards +Y (south): azimuth 0 (north) is yaw -90.
		const FRotator Facing(-(S.MechTiltDeg + S.ElecTiltDeg), S.AzimuthDeg - 90.f, 0.f);
		const FVector Dir = FRotator(0.f, S.AzimuthDeg - 90.f, 0.f).Vector();
		const FVector At = Dir * 110.f + FVector(0, 0, H - 120.f);
		AddPart(PanelMesh, FTransform(Facing, At, FVector(0.2f, 0.4f, 2.4f)), Panel);
	}
	OnSiteDataChanged();
}

void AAtlasSite::SetSelected(bool bSelected)
{
	if (bIsSelected != bSelected)
	{
		bIsSelected = bSelected;
		RebuildVisual();
	}
}
