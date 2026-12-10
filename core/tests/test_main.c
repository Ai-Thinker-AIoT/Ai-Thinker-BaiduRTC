#include <stdio.h>
#include <stdlib.h>

extern int test_contract(void);
extern int test_volume_type(void);
extern int test_wifi_fsm(void);

int main(void) {
    int failures = 0;
    printf("=== AXK Contract Tests ===\n");
    if (test_contract() != 0) failures++;
    printf("=== AXK Volume Type Tests ===\n");
    if (test_volume_type() != 0) failures++;
    printf("=== AXK WiFi FSM Tests ===\n");
    if (test_wifi_fsm() != 0) failures++;
    printf("\n=== Results: %s (%d failures) ===\n",
           failures == 0 ? "PASS" : "FAIL", failures);
    return failures;
}
