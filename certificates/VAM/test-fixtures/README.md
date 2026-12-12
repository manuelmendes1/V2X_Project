# VAM test PKI fixtures

The validated VAM E2E does not version credentials. It generates a
throw-away `vehicle-vam` PKI with the project issuer in a temporary
directory and deletes it after evidence collection:

```text
build/scratch/v2x_test_pki_issuer \
  --output <temporary-directory>/pki \
  --profile vehicle-vam --vehicles 2 \
  --crl-validity-seconds 86400 --execute
```

The credential map binds synthetic SUMO person IDs to the issued tickets.
The E2E artifacts record the issuer manifest, the map, the number of
signatures with `contains_certificate=1`, verification successes and the
hash of the temporary PKI path; they never reproduce key material.

Known scope: pseudonym rotation is delegated to the credential provider;
the local fixture uses one ticket per synthetic VRU for the duration of a
short run. Rotation with successive tickets is documented as a limitation
until a dedicated multi-ticket fixture is approved. The production
stationId is explicitly assigned by the scenario identity authority and is
never derived from a SUMO person ID, ns-3 node ID or MAC address.
