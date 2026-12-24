// SPDX-License-Identifier: Apache-2.0

#include "check.h"
#include "presence_model.h"

/** Short times, so the tests read as small numbers. */
#define AWAY_MS 1000u
#define WARMUP_MS 100u

/** Assert the state and the arrival flag of one update. */
#define EXPECT(model, motion, now_ms, expected_state, expected_arrived)                                                \
    do {                                                                                                               \
        presence_update_t got = presence_model_update(&(model), (motion), (now_ms));                                   \
        CHECK(got.state == (expected_state));                                                                          \
        CHECK(got.arrived == (expected_arrived));                                                                      \
    } while (0)

/** A model started at `now_ms` with no warm-up, so only the away rules apply. */
static presence_model_t started_at(uint32_t now_ms)
{
    presence_model_t model;
    presence_model_init(&model, AWAY_MS, 0, now_ms);
    return model;
}

static void test_arrival(void)
{
    presence_model_t model = started_at(0);
    EXPECT(model, false, 999, PRESENCE_PRESENT, false);
    EXPECT(model, false, 1000, PRESENCE_AWAY, false);
    EXPECT(model, false, 5000, PRESENCE_AWAY, false);
    EXPECT(model, true, 5100, PRESENCE_PRESENT, true);
}

static void test_repeated_motion_only_refreshes(void)
{
    presence_model_t model = started_at(0);
    EXPECT(model, false, 2000, PRESENCE_AWAY, false);
    EXPECT(model, true, 2000, PRESENCE_PRESENT, true);
    EXPECT(model, true, 2100, PRESENCE_PRESENT, false);
    EXPECT(model, false, 2200, PRESENCE_PRESENT, false);
    EXPECT(model, true, 2900, PRESENCE_PRESENT, false);
    /* The away time counts from the last motion, not from the arrival. */
    EXPECT(model, false, 3899, PRESENCE_PRESENT, false);
    EXPECT(model, false, 3900, PRESENCE_AWAY, false);
}

static void test_motion_around_the_limit(void)
{
    presence_model_t before = started_at(0);
    EXPECT(before, true, AWAY_MS - 1, PRESENCE_PRESENT, false);
    EXPECT(before, false, 2 * AWAY_MS - 2, PRESENCE_PRESENT, false);

    /* At the limit it is an arrival, even without an update in between. */
    presence_model_t at = started_at(0);
    EXPECT(at, true, AWAY_MS, PRESENCE_PRESENT, true);
}

static void test_restart_is_not_an_arrival(void)
{
    presence_model_t model = started_at(0);
    EXPECT(model, false, 5000, PRESENCE_AWAY, false);

    presence_model_init(&model, AWAY_MS, 0, 6000);
    EXPECT(model, true, 6000, PRESENCE_PRESENT, false);
    EXPECT(model, false, 6999, PRESENCE_PRESENT, false);
}

static void test_motion_during_warmup_is_ignored(void)
{
    presence_model_t model;
    presence_model_init(&model, AWAY_MS, WARMUP_MS, 0);
    EXPECT(model, true, 0, PRESENCE_PRESENT, false);
    EXPECT(model, true, WARMUP_MS - 1, PRESENCE_PRESENT, false);
    /* Had that motion counted, the model would still be present here. */
    EXPECT(model, false, WARMUP_MS + AWAY_MS - 1, PRESENCE_PRESENT, false);
    EXPECT(model, false, WARMUP_MS + AWAY_MS, PRESENCE_AWAY, false);
}

static void test_motion_at_the_end_of_warmup_counts(void)
{
    presence_model_t model;
    presence_model_init(&model, AWAY_MS, WARMUP_MS, 0);
    EXPECT(model, true, WARMUP_MS, PRESENCE_PRESENT, false);
    EXPECT(model, false, WARMUP_MS + AWAY_MS - 1, PRESENCE_PRESENT, false);
    EXPECT(model, false, WARMUP_MS + AWAY_MS, PRESENCE_AWAY, false);
}

static void test_warmup_longer_than_away_is_not_an_arrival(void)
{
    presence_model_t model;
    presence_model_init(&model, AWAY_MS, 3 * AWAY_MS, 0);
    EXPECT(model, true, 3 * AWAY_MS - 1, PRESENCE_PRESENT, false);
    EXPECT(model, true, 3 * AWAY_MS, PRESENCE_PRESENT, false);
}

static void test_signal_stuck_high(void)
{
    /* High from the start: present for ever, never an arrival. */
    presence_model_t model;
    presence_model_init(&model, AWAY_MS, WARMUP_MS, 0);
    for (uint32_t now = 0; now <= 10 * AWAY_MS; now += 100) {
        EXPECT(model, true, now, PRESENCE_PRESENT, false);
    }

    /* Sticks high while away: one arrival, then present for ever. */
    model = started_at(0);
    EXPECT(model, false, AWAY_MS, PRESENCE_AWAY, false);
    EXPECT(model, true, AWAY_MS + 100, PRESENCE_PRESENT, true);
    for (uint32_t now = AWAY_MS + 200; now <= 10 * AWAY_MS; now += 100) {
        EXPECT(model, true, now, PRESENCE_PRESENT, false);
    }
}

static void test_counter_wraps_around(void)
{
    const uint32_t start = UINT32_MAX - 500;
    const uint32_t motion_at = UINT32_MAX - 100;

    presence_model_t model = started_at(start);
    EXPECT(model, true, motion_at, PRESENCE_PRESENT, false);
    EXPECT(model, false, motion_at + AWAY_MS - 1, PRESENCE_PRESENT, false);
    EXPECT(model, false, motion_at + AWAY_MS, PRESENCE_AWAY, false);
    EXPECT(model, true, motion_at + AWAY_MS + 1, PRESENCE_PRESENT, true);

    presence_model_init(&model, AWAY_MS, WARMUP_MS, UINT32_MAX - 10);
    EXPECT(model, true, UINT32_MAX - 10 + WARMUP_MS - 1, PRESENCE_PRESENT, false);
    EXPECT(model, false, UINT32_MAX - 10 + WARMUP_MS + AWAY_MS, PRESENCE_AWAY, false);
}

static void test_away_and_warmup_survive_a_whole_wrap(void)
{
    presence_model_t model;
    presence_model_init(&model, AWAY_MS, WARMUP_MS, 0);
    EXPECT(model, false, WARMUP_MS + AWAY_MS, PRESENCE_AWAY, false);
    /* Keep updating until the counter is back where it was just after the start. */
    for (uint32_t step = 1; step <= 4; step++) {
        EXPECT(model, false, step * 0x40000000u, PRESENCE_AWAY, false);
    }
    /* Just past where the away time was last counted from: a state worked out from the elapsed time
     * alone would be present again here. */
    presence_model_t later = model;
    EXPECT(later, true, WARMUP_MS + 1, PRESENCE_PRESENT, true);
    /* Not warming up again either: motion at the start of the counter is one arrival. */
    EXPECT(model, true, 1, PRESENCE_PRESENT, true);
    EXPECT(model, true, 2, PRESENCE_PRESENT, false);
}

static void test_default_times(void)
{
    CHECK(PRESENCE_AWAY_MS_DEFAULT == 300000u);
    CHECK(PRESENCE_WARMUP_MS_DEFAULT < PRESENCE_AWAY_MS_DEFAULT);
}

int main(void)
{
    test_arrival();
    test_repeated_motion_only_refreshes();
    test_motion_around_the_limit();
    test_restart_is_not_an_arrival();
    test_motion_during_warmup_is_ignored();
    test_motion_at_the_end_of_warmup_counts();
    test_warmup_longer_than_away_is_not_an_arrival();
    test_signal_stuck_high();
    test_counter_wraps_around();
    test_away_and_warmup_survive_a_whole_wrap();
    test_default_times();
    puts("test_presence: all passed");
    return 0;
}
