/* Mock axk_mutex_lock for testing contract macros */
static int mock_mutex_lock(void *handle, unsigned int timeout) {
    (void)handle; (void)timeout;
    return 0;
}
#define axk_mutex_lock mock_mutex_lock

#include <stdio.h>
#include <assert.h>
#include "axk_pal/axk_pal_contract.h"

/* Test: AXK_RET_CHECK passes through 0 */
static axk_ret_t test_ret_check_pass(void) {
    #define mock_pal_ok() 0
    AXK_RET_CHECK(mock_pal_ok());
    #undef mock_pal_ok
    return 0;
}

/* Test: AXK_RET_CHECK catches -1 */
static axk_ret_t caller_ret_check_fail(void) {
    #define mock_pal_fail() (-1)
    AXK_RET_CHECK(mock_pal_fail());
    #undef mock_pal_fail
    return 0;
}

static axk_ret_t test_ret_check_fail(void) {
    axk_ret_t ret = caller_ret_check_fail();
    assert(ret == -1);
    return 0;
}

/* Test: AXK_CHECK_RANGE passes for in-range */
static axk_ret_t test_range_pass(void) {
    AXK_CHECK_RANGE(50, 0, 100);
    return 0;
}

/* Test: AXK_CHECK_RANGE fails for out-of-range */
static axk_ret_t caller_range_fail(void) {
    AXK_CHECK_RANGE(150, 0, 100);
    return 0;
}

static axk_ret_t test_range_fail(void) {
    axk_ret_t ret = caller_range_fail();
    assert(ret == -1);
    return 0;
}

/* Test: AXK_CHECK_NOT_NULL passes for non-NULL */
static axk_ret_t test_not_null_pass(void) {
    int x = 42;
    AXK_CHECK_NOT_NULL(&x);
    return 0;
}

/* Test: AXK_CHECK_NOT_NULL fails for NULL */
static axk_ret_t caller_not_null_fail(void) {
    AXK_CHECK_NOT_NULL((void*)0);
    return 0;
}

static axk_ret_t test_not_null_fail(void) {
    axk_ret_t ret = caller_not_null_fail();
    assert(ret == -1);
    return 0;
}

/* Test: AXK_MUTEX_LOCK_OR_RETURN passes when lock succeeds */
static axk_ret_t test_mutex_lock_pass(void) {
    AXK_MUTEX_LOCK_OR_RETURN(NULL, 0xFFFFFFFF);
    return 0;
}

int test_contract(void) {
    int failures = 0;

    printf("  AXK_RET_CHECK(0) ... ");
    if (test_ret_check_pass() != 0) { printf("FAIL\n"); failures++; }
    else { printf("PASS\n"); }

    printf("  AXK_RET_CHECK(-1) ... ");
    if (test_ret_check_fail() != 0) { printf("FAIL\n"); failures++; }
    else { printf("PASS\n"); }

    printf("  AXK_CHECK_RANGE(in) ... ");
    if (test_range_pass() != 0) { printf("FAIL\n"); failures++; }
    else { printf("PASS\n"); }

    printf("  AXK_CHECK_RANGE(out) ... ");
    if (test_range_fail() != 0) { printf("FAIL\n"); failures++; }
    else { printf("PASS\n"); }

    printf("  AXK_CHECK_NOT_NULL(non-null) ... ");
    if (test_not_null_pass() != 0) { printf("FAIL\n"); failures++; }
    else { printf("PASS\n"); }

    printf("  AXK_CHECK_NOT_NULL(null) ... ");
    if (test_not_null_fail() != 0) { printf("FAIL\n"); failures++; }
    else { printf("PASS\n"); }

    printf("  AXK_MUTEX_LOCK_OR_RETURN(ok) ... ");
    if (test_mutex_lock_pass() != 0) { printf("FAIL\n"); failures++; }
    else { printf("PASS\n"); }

    return failures;
}
