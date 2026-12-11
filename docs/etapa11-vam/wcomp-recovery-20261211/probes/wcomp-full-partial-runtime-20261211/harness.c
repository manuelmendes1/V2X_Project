#include "Base.h"
#include "FullRestricted.h"
#include "PartialRestricted.h"

#include <stdio.h>

static int failures = 0;

static void expect(const char *label, int actual, int expected)
{
    printf("%s actual=%d expected=%d %s\n",
           label, actual, expected,
           actual == expected ? "PASS" : "FAIL");
    if (actual != expected)
        failures++;
}

int main(void)
{
    long lane = 1;
    long connection = 2;
    Base_t base;

    base.laneId = &lane;
    base.connectionId = 0;
    base.requiredValue = 9;
    expect("FULL_ONLY_LANE_PRESENT",
           FullRestricted_constraint(&asn_DEF_FullRestricted, &base, 0, 0), 0);

    base.connectionId = &connection;
    expect("FULL_BOTH_PRESENT",
           FullRestricted_constraint(&asn_DEF_FullRestricted, &base, 0, 0), -1);
    expect("PARTIAL_BOTH_PRESENT",
           PartialRestricted_constraint(&asn_DEF_PartialRestricted, &base, 0, 0), 0);

    printf("WCOMP_FULL_PARTIAL_RUNTIME=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
