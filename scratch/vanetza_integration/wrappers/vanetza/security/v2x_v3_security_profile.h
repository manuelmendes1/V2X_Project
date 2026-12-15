#pragma once

#include <cstdint>

namespace ns3
{

enum class V2xV3SecurityProfile : std::uint8_t
{
    Unsupported = 0,
    VehicleCamDenm,
    VamVru,
    SpatemRsu,
    CpmRsu,
    SremVehicle,
    SsemVehicle
};

constexpr V2xV3SecurityProfile
ClassifyV2xV3SecurityProfile(std::uint32_t aid) noexcept
{
    switch (aid)
    {
    case 36:
    case 37:
        return V2xV3SecurityProfile::VehicleCamDenm;
    case 638:
        return V2xV3SecurityProfile::VamVru;
    case 137:
        return V2xV3SecurityProfile::SpatemRsu;
    case 639:
        return V2xV3SecurityProfile::CpmRsu;
    case 140:
        return V2xV3SecurityProfile::SremVehicle;
    case 637:
        return V2xV3SecurityProfile::SsemVehicle;
    default:
        return V2xV3SecurityProfile::Unsupported;
    }
}

} // namespace ns3
