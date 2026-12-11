#include "Position.h"
#include "Restricted.h"
#include <stdio.h>

static int failures;
static void expect(const char *label, int actual, int wanted)
{
    printf("%s actual=%d expected=%d %s\n", label, actual, wanted,
           actual == wanted ? "PASS" : "FAIL");
    if (actual != wanted) failures++;
}

int main(void)
{
    long lane = 6, badLane = 9, connection = 2, badConnection = 5;
    Position_t v;

    v.laneId = &lane; v.connectionId = 0;
    expect("VALUE_LANE_IN_RANGE", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), 0);
    v.laneId = &badLane;
    expect("VALUE_LANE_OUT_OF_RANGE", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), -1);
    v.laneId = 0; v.connectionId = &connection;
    expect("VALUE_CONNECTION_IN_RANGE", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), 0);
    v.connectionId = &badConnection;
    expect("VALUE_CONNECTION_OUT_OF_RANGE", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), -1);
    v.laneId = 0; v.connectionId = 0;
    expect("VALUE_NONE_PRESENT", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), -1);
    v.laneId = &lane; v.connectionId = &connection;
    expect("VALUE_BOTH_IN_RANGE", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), 0);
    printf("WCOMP_VALUE_UNION_RUNTIME=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
