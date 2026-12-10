#include <stdio.h>
#include <assert.h>
#include "axk_pal/axk_pal_volume_type.h"
#include "axk_rtc_volume_internal.h"

/* Test-local implementations of the conversion functions.
 * The real implementations live in axk_rtc_volume.c but cannot link
 * in host tests due to platform dependencies (axk_pal, vb6824, etc.).
 * These are identical copies to verify the conversion math. */

axk_vb_volume_t axk_pct_to_vb(axk_pct_volume_t pct) {
    uint8_t p = pct.pct;
    if (p > 100) p = 100;
    uint8_t level = (uint8_t)((uint16_t)p * (AXK_VB6824_VOL_MAX - AXK_VB6824_VOL_MIN) / 100
                              + AXK_VB6824_VOL_MIN);
    return AXK_VB(level);
}

axk_pct_volume_t axk_vb_to_pct(axk_vb_volume_t vol) {
    uint8_t lvl = vol.level;
    if (lvl < AXK_VB6824_VOL_MIN) lvl = AXK_VB6824_VOL_MIN;
    if (lvl > AXK_VB6824_VOL_MAX) lvl = AXK_VB6824_VOL_MAX;
    uint8_t pct = (uint8_t)((uint16_t)(lvl - AXK_VB6824_VOL_MIN) * 100
                            / (AXK_VB6824_VOL_MAX - AXK_VB6824_VOL_MIN));
    return AXK_PCT(pct);
}

static void test_axk_pct_macro(void) {
    axk_pct_volume_t v = AXK_PCT(80);
    assert(v.pct == 80);
    printf("  PASS: AXK_PCT(80).pct == 80\n");
}

static void test_axk_vb_macro(void) {
    axk_vb_volume_t v = AXK_VB(26);
    assert(v.level == 26);
    printf("  PASS: AXK_VB(26).level == 26\n");
}

/* 80% -> 80*26/100+5 = 25, VB25 -> (25-5)*100/26 = 76.
 * This verifies the conversion math (not a clean roundtrip:
 * the truncation shows up as 76% vs 80%). */
static void test_roundtrip_80pct(void) {
    axk_pct_volume_t pct = AXK_PCT(80);
    axk_vb_volume_t vb = axk_pct_to_vb(pct);
    assert(vb.level == 25);
    axk_pct_volume_t back = axk_vb_to_pct(vb);
    assert(back.pct == 76);
    printf("  PASS: 80%% -> VB25 -> 76%% (known truncation)\n");
}

/* 50% -> 50*26/100+5 = 18, VB18 -> (18-5)*100/26 = 50.
 * Clean roundtrip at this value. */
static void test_roundtrip_50pct(void) {
    axk_pct_volume_t pct = AXK_PCT(50);
    axk_vb_volume_t vb = axk_pct_to_vb(pct);
    assert(vb.level == 18);
    axk_pct_volume_t back = axk_vb_to_pct(vb);
    assert(back.pct == 50);
    printf("  PASS: 50%% -> VB18 -> 50%%\n");
}

/* VB26 -> (26-5)*100/26 = 80, 80% -> 80*26/100+5 = 25.
 * Verifies the reverse direction. */
static void test_roundtrip_vb26(void) {
    axk_vb_volume_t vb = AXK_VB(26);
    axk_pct_volume_t pct = axk_vb_to_pct(vb);
    assert(pct.pct == 80);
    axk_vb_volume_t back = axk_pct_to_vb(pct);
    assert(back.level == 25);
    printf("  PASS: VB26 -> 80%% -> VB25 (known truncation)\n");
}

static void test_boundary_values(void) {
    /* 0% -> VB5 */
    axk_pct_volume_t p0 = AXK_PCT(0);
    axk_vb_volume_t v0 = axk_pct_to_vb(p0);
    assert(v0.level == 5);

    /* 100% -> VB31 */
    axk_pct_volume_t p100 = AXK_PCT(100);
    axk_vb_volume_t v100 = axk_pct_to_vb(p100);
    assert(v100.level == 31);

    /* VB5 -> 0% */
    axk_pct_volume_t back0 = axk_vb_to_pct(AXK_VB(5));
    assert(back0.pct == 0);

    /* VB31 -> 100% */
    axk_pct_volume_t back100 = axk_vb_to_pct(AXK_VB(31));
    assert(back100.pct == 100);

    printf("  PASS: 0%%<->VB5, 100%%<->VB31\n");
}

/* Clamping: pct > 100 should clamp to VB31 */
static void test_clamp_pct_over_100(void) {
    axk_pct_volume_t over = AXK_PCT(120);
    axk_vb_volume_t vb = axk_pct_to_vb(over);
    assert(vb.level == 31);
    printf("  PASS: 120%% clamps to VB31\n");
}

/* Clamping: vb level < 5 should clamp to 0% */
static void test_clamp_vb_under_min(void) {
    axk_vb_volume_t low = AXK_VB(2);
    axk_pct_volume_t pct = axk_vb_to_pct(low);
    assert(pct.pct == 0);
    printf("  PASS: VB2 clamps to 0%%\n");
}

/* Clamping: vb level > 31 should clamp to 100% */
static void test_clamp_vb_over_max(void) {
    axk_vb_volume_t high = AXK_VB(40);
    axk_pct_volume_t pct = axk_vb_to_pct(high);
    assert(pct.pct == 100);
    printf("  PASS: VB40 clamps to 100%%\n");
}

int test_volume_type(void) {
    test_axk_pct_macro();
    test_axk_vb_macro();
    test_roundtrip_80pct();
    test_roundtrip_50pct();
    test_roundtrip_vb26();
    test_boundary_values();
    test_clamp_pct_over_100();
    test_clamp_vb_under_min();
    test_clamp_vb_over_max();
    return 0;
}