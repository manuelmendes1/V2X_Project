#include "Elem.h"
#include "Elems.h"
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
    Elem_t element;
    Elem_t *array[1];
    Elems_t value;

    value.list.count = 1;
    value.list.array = array;
    array[0] = &element;

    element.a = &a; element.b = 0;
    expect("SEQOF_A_PRESENT_B_ABSENT",
           Restricted_constraint(&asn_DEF_Restricted, &value, 0, 0), 0);
    element.a = 0; element.b = 0;
    expect("SEQOF_A_ABSENT_B_ABSENT",
           Restricted_constraint(&asn_DEF_Restricted, &value, 0, 0), -1);
    element.a = &a; element.b = &b;
    expect("SEQOF_A_PRESENT_B_PRESENT",
           Restricted_constraint(&asn_DEF_Restricted, &value, 0, 0), -1);
    element.a = 0; element.b = &b;
    expect("SEQOF_A_ABSENT_B_PRESENT",
           Restricted_constraint(&asn_DEF_Restricted, &value, 0, 0), -1);

    printf("WCOMP_SEQOF_RUNTIME=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
