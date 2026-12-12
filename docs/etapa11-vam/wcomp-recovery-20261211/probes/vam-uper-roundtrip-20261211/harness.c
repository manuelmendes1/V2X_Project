#include "ItsPduHeaderVam.h"
#include "uper_encoder.h"
#include "uper_decoder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void expect(const char *label, int ok)
{
    printf("%s %s\n", label, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

int main(void)
{
    ItsPduHeaderVam_t *value = calloc(1, sizeof(*value));
    ItsPduHeaderVam_t *decoded = 0;
    void *buffer = 0;
    ssize_t size;
    asn_dec_rval_t decoded_result;

    value->protocolVersion = 3;
    value->messageId = MessageId_vam;
    value->stationId = 1234;

    expect("VALID_CONSTRAINT",
           asn_DEF_ItsPduHeaderVam.encoding_constraints.general_constraints(
               &asn_DEF_ItsPduHeaderVam, value, 0, 0) == 0);

    size = uper_encode_to_new_buffer(
        &asn_DEF_ItsPduHeaderVam, 0, value, &buffer);
    expect("UPER_ENCODE", size > 0 && buffer != 0);

    decoded_result = uper_decode_complete(
        0, &asn_DEF_ItsPduHeaderVam, (void **)&decoded, buffer, (size_t)size);
    expect("UPER_DECODE", decoded_result.code == RC_OK && decoded != 0);

    expect("SEMANTIC_VERSION", decoded && decoded->protocolVersion == 3);
    expect("SEMANTIC_MESSAGE_ID", decoded && decoded->messageId == MessageId_vam);
    expect("SEMANTIC_STATION_ID", decoded && decoded->stationId == 1234);

    /* Constraint violation: protocolVersion must be 3. */
    value->protocolVersion = 2;
    expect("INVALID_VERSION_REJECTED",
           asn_DEF_ItsPduHeaderVam.encoding_constraints.general_constraints(
               &asn_DEF_ItsPduHeaderVam, value, 0, 0) != 0);

    /* Truncated payload must not decode. */
    decoded = 0;
    decoded_result = uper_decode_complete(
        0, &asn_DEF_ItsPduHeaderVam, (void **)&decoded, buffer, 1);
    expect("TRUNCATED_REJECTED", decoded_result.code != RC_OK);

    free(buffer);
    ASN_STRUCT_FREE(asn_DEF_ItsPduHeaderVam, value);
    ASN_STRUCT_FREE(asn_DEF_ItsPduHeaderVam, decoded);

    printf("VAM_UPER_ROUNDTRIP=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
