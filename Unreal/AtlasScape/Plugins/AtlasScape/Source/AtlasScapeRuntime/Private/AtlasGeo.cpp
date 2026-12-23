// AtlasScape - WGS84 <-> UTM (Snyder / USGS formulas)
#include "AtlasGeo.h"

namespace
{
	constexpr double WgsA = 6378137.0;
	constexpr double WgsF = 1.0 / 298.257223563;
	constexpr double UtmK0 = 0.9996;
	constexpr double WgsE2 = WgsF * (2.0 - WgsF);
	constexpr double WgsEP2 = WgsE2 / (1.0 - WgsE2);
	constexpr double D2R = UE_DOUBLE_PI / 180.0;

	double CentralMeridianRad(int32 Zone) { return (-183.0 + 6.0 * Zone) * D2R; }

	double MeridionalArc(double Phi)
	{
		const double E4 = WgsE2 * WgsE2, E6 = E4 * WgsE2;
		return WgsA * ((1 - WgsE2 / 4 - 3 * E4 / 64 - 5 * E6 / 256) * Phi
			- (3 * WgsE2 / 8 + 3 * E4 / 32 + 45 * E6 / 1024) * FMath::Sin(2 * Phi)
			+ (15 * E4 / 256 + 45 * E6 / 1024) * FMath::Sin(4 * Phi)
			- (35 * E6 / 3072) * FMath::Sin(6 * Phi));
	}
}

int32 AtlasGeo::UtmZoneForLon(double LonDeg)
{
	return FMath::Clamp(static_cast<int32>(FMath::FloorToDouble((LonDeg + 180.0) / 6.0)) + 1, 1, 60);
}

void AtlasGeo::LatLonToUtm(double LatDeg, double LonDeg, int32 Zone, double& OutE, double& OutN)
{
	const double Phi = LatDeg * D2R;
	const double S = FMath::Sin(Phi), C = FMath::Cos(Phi), T0 = FMath::Tan(Phi);
	const double N = WgsA / FMath::Sqrt(1 - WgsE2 * S * S);
	const double T = T0 * T0;
	const double Cc = WgsEP2 * C * C;
	const double Aa = C * (LonDeg * D2R - CentralMeridianRad(Zone));
	const double A2 = Aa * Aa, A3 = A2 * Aa, A4 = A3 * Aa, A5 = A4 * Aa, A6 = A5 * Aa;
	OutE = 500000.0 + UtmK0 * N * (Aa + (1 - T + Cc) * A3 / 6 + (5 - 18 * T + T * T + 72 * Cc - 58 * WgsEP2) * A5 / 120);
	OutN = UtmK0 * (MeridionalArc(Phi) + N * T0 * (A2 / 2 + (5 - T + 9 * Cc + 4 * Cc * Cc) * A4 / 24
		+ (61 - 58 * T + T * T + 600 * Cc - 330 * WgsEP2) * A6 / 720));
	if (LatDeg < 0) { OutN += 10000000.0; }
}

void AtlasGeo::UtmToLatLon(double Easting, double Northing, int32 Zone, bool bNorth, double& OutLat, double& OutLon)
{
	const double X = Easting - 500000.0;
	const double Y = bNorth ? Northing : Northing - 10000000.0;
	const double E4 = WgsE2 * WgsE2, E6 = E4 * WgsE2;
	const double Mu = Y / UtmK0 / (WgsA * (1 - WgsE2 / 4 - 3 * E4 / 64 - 5 * E6 / 256));
	const double E1 = (1 - FMath::Sqrt(1 - WgsE2)) / (1 + FMath::Sqrt(1 - WgsE2));
	const double Phi1 = Mu + (3 * E1 / 2 - 27 * FMath::Pow(E1, 3) / 32) * FMath::Sin(2 * Mu)
		+ (21 * E1 * E1 / 16 - 55 * FMath::Pow(E1, 4) / 32) * FMath::Sin(4 * Mu)
		+ (151 * FMath::Pow(E1, 3) / 96) * FMath::Sin(6 * Mu)
		+ (1097 * FMath::Pow(E1, 4) / 512) * FMath::Sin(8 * Mu);
	const double S1 = FMath::Sin(Phi1), C1 = FMath::Cos(Phi1), T1 = FMath::Tan(Phi1);
	const double Cc1 = WgsEP2 * C1 * C1, Tt1 = T1 * T1;
	const double N1 = WgsA / FMath::Sqrt(1 - WgsE2 * S1 * S1);
	const double R1 = WgsA * (1 - WgsE2) / FMath::Pow(1 - WgsE2 * S1 * S1, 1.5);
	const double D = X / (N1 * UtmK0);
	const double D2 = D * D, D3 = D2 * D, D4 = D3 * D, D5 = D4 * D, D6 = D5 * D;
	OutLat = (Phi1 - (N1 * T1 / R1) * (D2 / 2 - (5 + 3 * Tt1 + 10 * Cc1 - 4 * Cc1 * Cc1 - 9 * WgsEP2) * D4 / 24
		+ (61 + 90 * Tt1 + 298 * Cc1 + 45 * Tt1 * Tt1 - 252 * WgsEP2 - 3 * Cc1 * Cc1) * D6 / 720)) / D2R;
	OutLon = (CentralMeridianRad(Zone) + (D - (1 + 2 * Tt1 + Cc1) * D3 / 6
		+ (5 - 2 * Cc1 + 28 * Tt1 - 3 * Cc1 * Cc1 + 8 * WgsEP2 + 24 * Tt1 * Tt1) * D5 / 120) / C1) / D2R;
}
