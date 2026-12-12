#include "Position.h"
#include "Both.h"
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
    long a = 1, b = 2;
    Position_t v;

    v.laneId = &a; v.connectionId = &b;
    expect("INTERSECTION_BOTH", Both_constraint(&asn_DEF_Both, &v, 0, 0), 0);
    v.connectionId = 0;
    expect("INTERSECTION_LANE_ONLY", Both_constraint(&asn_DEF_Both, &v, 0, 0), -1);
    v.laneId = 0; v.connectionId = &b;
    expect("INTERSECTION_CONNECTION_ONLY", Both_constraint(&asn_DEF_Both, &v, 0, 0), -1);
    v.connectionId = 0;
    expect("INTERSECTION_NONE", Both_constraint(&asn_DEF_Both, &v, 0, 0), -1);
    printf("WCOMP_INTERSECTION_RUNTIME=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
