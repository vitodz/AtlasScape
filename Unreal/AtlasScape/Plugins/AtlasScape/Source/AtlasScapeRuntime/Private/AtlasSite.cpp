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
	PartSectors.Add(INDEX_NONE);
	return C;
}

void AAtlasSite::RebuildVisual()
{
	for (UStaticMeshComponent* C : Parts) { if (C) { C->DestroyComponent(); } }
	Parts.Reset();
	PartSectors.Reset();
	Root->SetRelativeScale3D(FVector(GetDrawScale()));

	// Engine basic shapes are 100 cm: cylinder centred on its pivot, cube centred.
	const float H = FMath::Max(MastHeightM, 2.f) * 100.f;
	AddPart(MastMesh, FTransform(FRotator::ZeroRotator, FVector(0, 0, (H + 130.f) * 0.5f), FVector(0.5f, 0.5f, (H + 130.f) / 100.f)), MastColor);

	for (int32 i = 0; i < Sectors.Num(); ++i)
	{
		const FAtlasSector& S = Sectors[i];
		if (S.bSharedPanel) { continue; }
		const bool bLit = bIsSelected && (!Sectors.IsValidIndex(SelectedSector) || SelectedSector == i
			|| PanelOf(SelectedSector) == i);
		// Unreal yaw turns from +X (east) towards +Y (south): azimuth 0 (north) is yaw -90.
		const FRotator Facing(-(S.MechTiltDeg + S.ElecTiltDeg), S.AzimuthDeg - 90.f, 0.f);
		const FVector Dir = FRotator(0.f, S.AzimuthDeg - 90.f, 0.f).Vector();
		const FVector At = Dir * 110.f + FVector(0, 0, H)   /* centre of the antenna at the mast height, as in the calculation */;
		if (AddPart(PanelMesh, FTransform(Facing, At, FVector(0.2f, 0.4f, 2.4f)), bLit ? SelectedColor : PanelColor)) { PartSectors.Last() = i; }
	}
	OnSiteDataChanged();
}

int32 AAtlasSite::PanelOf(int32 Index) const
{
	if (!Sectors.IsValidIndex(Index) || !Sectors[Index].bSharedPanel) { return Index; }
	const float Azimuth = Sectors[Index].BaseAzimuthDeg;
	const int32 Panel = Sectors.IndexOfByPredicate([Azimuth](const FAtlasSector& S) { return !S.bSharedPanel && FMath::IsNearlyEqual(S.BaseAzimuthDeg, Azimuth, 0.5f); });
	return Panel == INDEX_NONE ? Index : Panel;
}

FVector AAtlasSite::GetCellEye(int32 Index) const
{
	const int32 Panel = PanelOf(Index);
	if (!Sectors.IsValidIndex(Panel)) { return GetAntennaWorld(); }
	const float Yaw = Sectors[Panel].AzimuthDeg - 90.f;
	return GetAntennaWorld() + FRotator(0.f, Yaw, 0.f).Vector() * 110.0 + FRotator(-Sectors[Panel].TotalTiltDeg(), Yaw, 0.f).Vector() * 10.0;
}

float AAtlasSite::ScaleFrom(const FVector& Camera) const
{
	if (bRealSize) { return 1.f; }
	return FMath::Clamp(static_cast<float>(FVector::Dist(Camera, GetAntennaWorld()) / 20000.0), 1.f, FMath::Max(VisualScale, 1.f));
}

void AAtlasSite::ScaleForCamera(const FVector& Camera)
{
	const float Largest = FMath::Max(VisualScale, 1.f);
	const float End = bRealSize ? 0.f : 1.f;
	Enlarge = FMath::Abs(End - Enlarge) < 0.01f ? End : FMath::Lerp(Enlarge, End, 0.15f);
	const float Big = FMath::Clamp(static_cast<float>(FVector::Dist(Camera, GetAntennaWorld()) / 20000.0), 1.f, Largest);
	const float Wanted = 1.f + (Big - 1.f) * Enlarge;
	const float Now = GetDrawScale();
	const bool bLimit = Wanted == 1.f || Wanted == Largest;
	if (Now == Wanted || (!bLimit && FMath::Abs(Wanted - Now) < 0.005f * Now)) { return; }
	DrawScale = Wanted;
	Root->SetRelativeScale3D(FVector(Wanted));
}

void AAtlasSite::SetSelected(bool bSelected)
{
	if (bIsSelected != bSelected)
	{
		bIsSelected = bSelected;
		SelectedSector = INDEX_NONE;
		RebuildVisual();
	}
}

void AAtlasSite::SetSelectedSector(int32 Index)
{
	if (SelectedSector == Index) { return; }
	SelectedSector = Index;
	RebuildVisual();
}

int32 AAtlasSite::SectorOfComponent(const UActorComponent* Component) const
{
	const int32 I = Parts.IndexOfByPredicate([Component](const TObjectPtr<UStaticMeshComponent>& P) { return P.Get() == Component; });
	return PartSectors.IsValidIndex(I) ? PartSectors[I] : INDEX_NONE;
}
