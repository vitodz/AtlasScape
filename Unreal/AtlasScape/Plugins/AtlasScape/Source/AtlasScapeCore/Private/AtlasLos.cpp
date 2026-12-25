// AtlasScape - line of sight: conversions between the engine and Unreal
#include "AtlasLos.h"

#include "atlasscape/los.h"

namespace
{
	atlasscape::Point3 ToPoint(const FVector& V) { return {V.X, V.Y, V.Z}; }
}

struct FAtlasLosPath::FImpl
{
	atlasscape::LosPath Path;
	FImpl(const FVector& A, const FVector& B, double F) : Path(ToPoint(A), ToPoint(B), F) {}
};

FAtlasLosPath::FAtlasLosPath(const FVector& Antenna, const FVector& Place, double FreqMHz) : Impl(MakeUnique<FImpl>(Antenna, Place, FreqMHz)) {}
FAtlasLosPath::~FAtlasLosPath() = default;

void FAtlasLosPath::AddGround(TFunctionRef<bool(double, double, double&)> Ground)
{
	Impl->Path.addGround([&Ground](double X, double Y, double& Z) { return Ground(X, Y, Z); });
}

void FAtlasLosPath::AddTriangle(const FVector& A, const FVector& B, const FVector& C)
{
	Impl->Path.addTriangle(ToPoint(A), ToPoint(B), ToPoint(C));
}

FAtlasLosResult FAtlasLosPath::Result() const
{
	const atlasscape::LosResult R = Impl->Path.result();
	FAtlasLosResult Out;
	Out.State = R.state == atlasscape::LosState::Blocked ? EAtlasLos::Blocked : R.state == atlasscape::LosState::Partial ? EAtlasLos::Partial : EAtlasLos::Clear;
	Out.bBuilding = R.building;
	Out.DistanceM = R.distanceM;
	Out.OverM = R.overM;
	Out.Fresnel = R.fresnel;
	Out.LengthM = Impl->Path.lengthM();
	return Out;
}
