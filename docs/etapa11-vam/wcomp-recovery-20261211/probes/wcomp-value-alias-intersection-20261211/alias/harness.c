#include "Position.h"
#include "PositionAlias.h"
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
    long a = 1, b = 2;
    Position_t v;

    v.laneId = 0; v.connectionId = 0;
    expect("ALIAS_NONE", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), -1);
    v.laneId = &a; v.connectionId = 0;
    expect("ALIAS_LANE", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), 0);
    v.laneId = 0; v.connectionId = &b;
    expect("ALIAS_CONNECTION", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), 0);
    v.laneId = &a; v.connectionId = &b;
    expect("ALIAS_BOTH", Restricted_constraint(&asn_DEF_Restricted, &v, 0, 0), -1);
    printf("WCOMP_ALIAS_UNION_RUNTIME=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
