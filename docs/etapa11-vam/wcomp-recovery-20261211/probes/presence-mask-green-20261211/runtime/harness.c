#include "Base.h"
#include "ValidPresent.h"
#include "ValidAbsent.h"
#include "ValidOptional.h"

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
    long value = 7;
    Base_t base;
    int rc;

    base.optionalValue = &value;
    base.defaultValue = 0;
    base.requiredValue = 1;
    rc = ValidPresent_constraint(&asn_DEF_ValidPresent, &base, 0, 0);
    expect("PRESENT_WITH_VALUE", rc, 0);

    base.optionalValue = 0;
    rc = ValidPresent_constraint(&asn_DEF_ValidPresent, &base, 0, 0);
    expect("PRESENT_WITHOUT_VALUE", rc, -1);

    base.optionalValue = 0;
    rc = ValidAbsent_constraint(&asn_DEF_ValidAbsent, &base, 0, 0);
    expect("ABSENT_WITHOUT_VALUE", rc, 0);

    base.optionalValue = &value;
    rc = ValidAbsent_constraint(&asn_DEF_ValidAbsent, &base, 0, 0);
    expect("ABSENT_WITH_VALUE", rc, -1);

    base.optionalValue = 0;
    rc = ValidOptional_constraint(&asn_DEF_ValidOptional, &base, 0, 0);
    expect("OPTIONAL_WITHOUT_VALUE", rc, 0);

    base.optionalValue = &value;
    rc = ValidOptional_constraint(&asn_DEF_ValidOptional, &base, 0, 0);
    expect("OPTIONAL_WITH_VALUE", rc, 0);

    printf("WCOMP_PRESENCE_RUNTIME=%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
