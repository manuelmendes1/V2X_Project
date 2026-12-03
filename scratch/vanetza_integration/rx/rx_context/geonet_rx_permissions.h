#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ns3 {
namespace detail {

// Copy the optional permissions sequence carried by a GeoNetworking
// DataIndication into a neutral RX data object. Presence is kept separately
// from length so that absent and present-but-empty values remain distinct.
// The copied bytes are untrusted metadata, not an authorization or security
// verification result.
template <typename OptionalBytes, typename Target>
void CaptureRawGeoNetPermissions(
    const OptionalBytes& source,
    Target& target)
{
    target.hasPermissions = false;
    target.permissionsSize = 0;
    target.receivedPermissions.clear();

    if (source)
    {
        target.hasPermissions = true;
        target.receivedPermissions.assign(
            source->begin(),
            source->end());
        target.permissionsSize = target.receivedPermissions.size();
    }
}

// Preserve the complete neutral permission metadata when crossing an adapter
// boundary or entering the shared GeoNetRxContext in PacketContext.
template <typename Source, typename Target>
void CopyRawGeoNetPermissions(
    const Source& source,
    Target& target)
{
    target.hasPermissions = source.hasPermissions;
    target.permissionsSize = source.permissionsSize;
    target.receivedPermissions = source.receivedPermissions;
}

} // namespace detail
} // namespace ns3

