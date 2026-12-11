#include "Position.h"
#include "MapPosition.h"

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
    Position_t value;

    value.laneId = 0;
    value.connectionId = 0;
    value.requiredValue = 9;
    expect("MAP_ABSENT_ABSENT",
           MapPosition_constraint(&asn_DEF_MapPosition, &value, 0, 0), -1);

    value.laneId = &lane;
    value.connectionId = 0;
    expect("MAP_PRESENT_ABSENT",
           MapPosition_constraint(&asn_DEF_MapPosition, &value, 0, 0), 0);

    value.laneId = 0;
    value.connectionId = &connection;
    expect("MAP_ABSENT_PRESENT",
           MapPosition_constraint(&asn_DEF_MapPosition, &value, 0, 0), 0);

    value.laneId = &lane;
    value.connectionId = &connection;
    expect("MAP_PRESENT_PRESENT",
           MapPosition_constraint(&asn_DEF_MapPosition, &value, 0, 0), -1);

    printf("WCOMP_MAP_POSITION_RUNTIME=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
