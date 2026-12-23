// AtlasScape Core - Antenna patterns (Planet / MSI format + 3GPP default)
#pragma once

#include <array>
#include <string>

namespace atlasscape {

class AntennaPattern {
public:
    std::string name = "Default 65deg 17dBi";
    double gainDbi = 17.0;
    double frequencyMhz = 0.0;
    double electricalTiltDeg = 0.0;  // informative: already baked into the vertical pattern

    // Attenuation in dB (>= 0), one value per degree.
    // Horizontal: 0 = boresight, clockwise.
    // Vertical: 0 = horizon, 90 = straight down, 270 = straight up (MSI convention).
    std::array<double, 360> horizontal{};
    std::array<double, 360> vertical{};

    // Generic sector antenna following 3GPP TR 36.814 (65 deg / 10 deg beamwidths).
    static AntennaPattern makeDefault(double gainDbi = 17.0, double hBeamwidth = 65.0, double vBeamwidth = 10.0,
                                      double electricalTiltDeg = 0.0);

    // Planet / NSMA ".msi" (also ".pln", ".txt") text format.
    static AntennaPattern loadMsi(const std::string& path);

    // Attenuation (dB, >= 0) for a direction relative to the antenna:
    //   azimuthOffsetDeg   : horizontal angle from boresight (any range)
    //   depressionDeg      : angle below the horizon (negative = above)
    //   mechanicalTiltDeg  : downtilt applied by the mounting bracket
    double attenuationDb(double azimuthOffsetDeg, double depressionDeg, double mechanicalTiltDeg) const;

    double gainTowardsDbi(double azimuthOffsetDeg, double depressionDeg, double mechanicalTiltDeg) const {
        return gainDbi - attenuationDb(azimuthOffsetDeg, depressionDeg, mechanicalTiltDeg);
    }

    // Front-to-back cap applied to the combined H+V attenuation.
    double maxAttenuationDb() const;
};

}  // namespace atlasscape
