#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "asn_application.h"
#include "constraints.h"
#include "per_encoder.h"
#include "per_decoder.h"
#include "asn_SEQUENCE_OF.h"
#include "OCTET_STRING.h"

#include "RegionalExtension.h"
#include "RequestorDescription.h"

typedef int (*check_fn)(const RequestorDescription_t *);

static const uint8_t PROVIDER_COUNTRY_CODE[2] = {0xA5, 0xC0};

static RequestorDescription_t *new_base(void)
{
    RequestorDescription_t *rd =
        calloc(1, sizeof(*rd));

    if (!rd)
        return NULL;

    rd->id.present = VehicleID_PR_stationID;
    rd->id.choice.stationID = 0x12345678UL;

    return rd;
}

static int set_name(
    DescriptiveName_t **destination,
    const char *value)
{
    *destination = calloc(1, sizeof(**destination));

    if (!*destination)
        return -1;

    return OCTET_STRING_fromBuf(
        (OCTET_STRING_t *)*destination,
        value,
        (int)strlen(value));
}

static int add_root_optionals(RequestorDescription_t *rd)
{
    rd->type = calloc(1, sizeof(*rd->type));
    rd->position = calloc(1, sizeof(*rd->position));
    rd->transitStatus = calloc(1, sizeof(*rd->transitStatus));
    rd->transitOccupancy = calloc(1, sizeof(*rd->transitOccupancy));
    rd->transitSchedule = calloc(1, sizeof(*rd->transitSchedule));

    if (!rd->type || !rd->position || !rd->transitStatus ||
        !rd->transitOccupancy || !rd->transitSchedule)
        return -1;

    rd->type->role = 0;

    rd->position->position.lat = 0;
    rd->position->position.Long = 0;

    if (set_name(&rd->name, "BUS-01") != 0)
        return -1;

    if (set_name(&rd->routeName, "LINE-42") != 0)
        return -1;

    rd->transitStatus->buf = calloc(1, 1);

    if (!rd->transitStatus->buf)
        return -1;

    rd->transitStatus->buf[0] = 0x80;
    rd->transitStatus->size = 1;
    rd->transitStatus->bits_unused = 0;

    *rd->transitOccupancy = 0;
    *rd->transitSchedule = 37;

    return 0;
}

static int add_ocit(RequestorDescription_t *rd)
{
    rd->ocit = calloc(1, sizeof(*rd->ocit));

    if (!rd->ocit)
        return -1;

    rd->ocit->version = calloc(1, sizeof(*rd->ocit->version));

    if (!rd->ocit->version)
        return -1;

    *rd->ocit->version = 7;
    return 0;
}

static int add_provider(RequestorDescription_t *rd)
{
    rd->serviceProviderId =
        calloc(1, sizeof(*rd->serviceProviderId));

    if (!rd->serviceProviderId)
        return -1;

    rd->serviceProviderId->countryCode.buf =
        malloc(sizeof(PROVIDER_COUNTRY_CODE));

    if (!rd->serviceProviderId->countryCode.buf)
        return -1;

    memcpy(
        rd->serviceProviderId->countryCode.buf,
        PROVIDER_COUNTRY_CODE,
        sizeof(PROVIDER_COUNTRY_CODE));

    rd->serviceProviderId->countryCode.size = sizeof(PROVIDER_COUNTRY_CODE);
    rd->serviceProviderId->countryCode.bits_unused = 6;
    rd->serviceProviderId->providerIdentifier = 16383;

    return 0;
}

static int add_regional(RequestorDescription_t *rd)
{
    Reg_RequestorDescription_t *regional =
        calloc(1, sizeof(*regional));

    if (!regional)
        return -1;

    rd->regional = calloc(1, sizeof(*rd->regional));

    if (!rd->regional) {
        free(regional);
        return -1;
    }

    regional->regionId = 3;

    regional->regExtValue.present =
        Reg_RequestorDescription__regExtValue_PR_RequestorDescription_addGrpC;

    regional->regExtValue.choice.RequestorDescription_addGrpC.fuel =
        calloc(1, sizeof(FuelType_t));

    regional->regExtValue.choice.RequestorDescription_addGrpC.batteryStatus =
        calloc(1, sizeof(BatteryStatus_t));

    if (!regional->regExtValue.choice.RequestorDescription_addGrpC.fuel ||
        !regional->regExtValue.choice.RequestorDescription_addGrpC.batteryStatus) {
        ASN_STRUCT_FREE(asn_DEF_Reg_RequestorDescription, regional);
        return -1;
    }

    *regional->regExtValue.choice.RequestorDescription_addGrpC.fuel = 4;
    *regional->regExtValue.choice.RequestorDescription_addGrpC.batteryStatus = 3;

    if (ASN_SEQUENCE_ADD(&rd->regional->list, regional) != 0) {
        ASN_STRUCT_FREE(asn_DEF_Reg_RequestorDescription, regional);
        return -1;
    }

    return 0;
}

static int check_text(
    const DescriptiveName_t *value,
    const char *expected)
{
    size_t length = strlen(expected);

    return value &&
        value->size == length &&
        memcmp(value->buf, expected, length) == 0;
}

static int check_base(const RequestorDescription_t *rd)
{
    return rd &&
        rd->id.present == VehicleID_PR_stationID &&
        rd->id.choice.stationID == 0x12345678UL;
}

static int check_minimal(const RequestorDescription_t *rd)
{
    return check_base(rd) &&
        !rd->type &&
        !rd->position &&
        !rd->name &&
        !rd->routeName &&
        !rd->transitStatus &&
        !rd->transitOccupancy &&
        !rd->transitSchedule &&
        !rd->regional &&
        !rd->ocit &&
        !rd->serviceProviderId;
}

static int check_root(const RequestorDescription_t *rd)
{
    return check_base(rd) &&
        rd->type &&
        rd->type->role == 0 &&
        rd->position &&
        rd->position->position.lat == 0 &&
        rd->position->position.Long == 0 &&
        check_text(rd->name, "BUS-01") &&
        check_text(rd->routeName, "LINE-42") &&
        rd->transitStatus &&
        rd->transitStatus->size == 1 &&
        rd->transitStatus->bits_unused == 0 &&
        rd->transitStatus->buf[0] == 0x80 &&
        rd->transitOccupancy &&
        *rd->transitOccupancy == 0 &&
        rd->transitSchedule &&
        *rd->transitSchedule == 37;
}

static int check_ocit(const RequestorDescription_t *rd)
{
    return check_base(rd) &&
        rd->ocit &&
        rd->ocit->version &&
        *rd->ocit->version == 7 &&
        !rd->serviceProviderId;
}

static int check_provider(const RequestorDescription_t *rd)
{
    return check_base(rd) &&
        rd->serviceProviderId &&
        rd->serviceProviderId->countryCode.size == sizeof(PROVIDER_COUNTRY_CODE) &&
        rd->serviceProviderId->countryCode.bits_unused == 6 &&
        memcmp(
            rd->serviceProviderId->countryCode.buf,
            PROVIDER_COUNTRY_CODE,
            sizeof(PROVIDER_COUNTRY_CODE)) == 0 &&
        rd->serviceProviderId->providerIdentifier == 16383 &&
        !rd->ocit;
}

static int check_both_extensions(const RequestorDescription_t *rd)
{
    return check_base(rd) &&
        rd->ocit &&
        rd->ocit->version &&
        *rd->ocit->version == 7 &&
        rd->serviceProviderId &&
        rd->serviceProviderId->countryCode.size == sizeof(PROVIDER_COUNTRY_CODE) &&
        rd->serviceProviderId->countryCode.bits_unused == 6 &&
        memcmp(
            rd->serviceProviderId->countryCode.buf,
            PROVIDER_COUNTRY_CODE,
            sizeof(PROVIDER_COUNTRY_CODE)) == 0 &&
        rd->serviceProviderId->providerIdentifier == 16383;
}

static int check_regional(const RequestorDescription_t *rd)
{
    if (!check_base(rd) || !rd->regional)
        return 0;

    if (rd->regional->list.count != 1)
        return 0;

    Reg_RequestorDescription_t *regional =
        rd->regional->list.array[0];

    if (!regional || regional->regionId != 3)
        return 0;

    if (regional->regExtValue.present !=
        Reg_RequestorDescription__regExtValue_PR_RequestorDescription_addGrpC)
        return 0;

    RequestorDescription_addGrpC_t *extension =
        &regional->regExtValue.choice.RequestorDescription_addGrpC;

    return extension->fuel &&
        *extension->fuel == 4 &&
        extension->batteryStatus &&
        *extension->batteryStatus == 3;
}

static int check_combined(const RequestorDescription_t *rd)
{
    return check_root(rd) &&
        rd->ocit &&
        rd->ocit->version &&
        *rd->ocit->version == 7 &&
        rd->serviceProviderId &&
        rd->serviceProviderId->providerIdentifier == 16383 &&
        check_regional(rd);
}

static int check_constraints(
    const char *name,
    const RequestorDescription_t *rd,
    const char *stage)
{
    char error[512] = {0};
    size_t error_size = sizeof(error);

    if (asn_check_constraints(
            &asn_DEF_RequestorDescription,
            rd,
            error,
            &error_size) != 0) {

        fprintf(
            stderr,
            "CONSTRAINTS_FAILED=%s STAGE=%s ERROR=%s\n",
            name,
            stage,
            error);

        return -1;
    }

    printf("CONSTRAINTS_%s=PASS\n", stage);
    return 0;
}

static int roundtrip(
    const char *name,
    RequestorDescription_t *source,
    check_fn checker)
{
    void *encoded = NULL;
    void *decoded = NULL;

    if (check_constraints(name, source, "SOURCE") != 0)
        return -1;

    ssize_t encoded_size = uper_encode_to_new_buffer(
        &asn_DEF_RequestorDescription,
        NULL,
        source,
        &encoded);

    if (encoded_size < 0 || !encoded) {
        fprintf(stderr, "UPER_ENCODE_FAILED=%s\n", name);
        return -1;
    }

    asn_dec_rval_t result = uper_decode_complete(
        NULL,
        &asn_DEF_RequestorDescription,
        &decoded,
        encoded,
        (size_t)encoded_size);

    if (result.code != RC_OK || !decoded) {
        fprintf(
            stderr,
            "UPER_DECODE_FAILED=%s CODE=%d CONSUMED=%zu\n",
            name,
            result.code,
            result.consumed);

        free(encoded);
        return -1;
    }

    RequestorDescription_t *recovered = decoded;

    if (check_constraints(name, recovered, "DECODED") != 0) {
        ASN_STRUCT_FREE(asn_DEF_RequestorDescription, recovered);
        free(encoded);
        return -1;
    }

    if (!checker(recovered)) {
        fprintf(stderr, "FIELD_COMPARISON_FAILED=%s\n", name);
        ASN_STRUCT_FREE(asn_DEF_RequestorDescription, recovered);
        free(encoded);
        return -1;
    }

    printf("VECTOR %s=", name);

    for (ssize_t i = 0; i < encoded_size; ++i)
        printf("%02x", ((const uint8_t *)encoded)[i]);

    putchar('\n');

    printf("ROUNDTRIP_%s=PASS\n", name);

    ASN_STRUCT_FREE(asn_DEF_RequestorDescription, recovered);
    free(encoded);

    return 0;
}

static int run_case(
    const char *name,
    int root,
    int ocit,
    int provider,
    int regional,
    check_fn checker)
{
    RequestorDescription_t *rd = new_base();

    if (!rd) {
        fprintf(stderr, "ALLOCATION_FAILED=%s\n", name);
        return -1;
    }

    if ((root && add_root_optionals(rd) != 0) ||
        (ocit && add_ocit(rd) != 0) ||
        (provider && add_provider(rd) != 0) ||
        (regional && add_regional(rd) != 0)) {

        fprintf(stderr, "FIXTURE_BUILD_FAILED=%s\n", name);
        ASN_STRUCT_FREE(asn_DEF_RequestorDescription, rd);
        return -1;
    }

    int result = roundtrip(name, rd, checker);

    ASN_STRUCT_FREE(asn_DEF_RequestorDescription, rd);

    return result;
}

int main(void)
{
    int failures = 0;

#define RUN_CASE(name, root, ocit, provider, regional, checker) \
    do { \
        if (run_case(name, root, ocit, provider, regional, checker) != 0) \
            failures++; \
    } while (0)

    RUN_CASE("minimal", 0, 0, 0, 0, check_minimal);
    RUN_CASE("root_optionals", 1, 0, 0, 0, check_root);
    RUN_CASE("ocit_extension", 0, 1, 0, 0, check_ocit);
    RUN_CASE("provider_extension", 0, 0, 1, 0, check_provider);
    RUN_CASE("both_extensions", 0, 1, 1, 0, check_both_extensions);
    RUN_CASE("regional_addGrpC", 0, 0, 0, 1, check_regional);
    RUN_CASE("combined", 1, 1, 1, 1, check_combined);

#undef RUN_CASE

    printf("REQUESTOR_DESCRIPTION_FAILURES=%d\n", failures);

    if (failures != 0)
        return 1;

    puts("REQUESTOR_DESCRIPTION_UPER=PASS");
    return 0;
}
