// AtlasScape - WGS84 <-> UTM (same formulas as AtlasScape Core, sub-metre accuracy)
#pragma once

#include "CoreMinimal.h"

namespace AtlasGeo
{
	ATLASSCAPERUNTIME_API int32 UtmZoneForLon(double LonDeg);
	ATLASSCAPERUNTIME_API void LatLonToUtm(double LatDeg, double LonDeg, int32 Zone, double& OutEasting, double& OutNorthing);
	ATLASSCAPERUNTIME_API void UtmToLatLon(double Easting, double Northing, int32 Zone, bool bNorth, double& OutLatDeg, double& OutLonDeg);
}
