// SPDX-License-Identifier: Apache-2.0

#include "check.h"
#include "presence_sensor.h"

/** Short times, so the tests read as small numbers. */
#define AWAY_MS 5000u
#define WARMUP_MS 100u

/** Assert every field of one reading. */
#define EXPECT(got_reading, has_sensor, has_motion, expected_state, expected_arrived)                                  \
    do {                                                                                                               \
        presence_reading_t got = (got_reading);                                                                        \
        CHECK(got.sensor == (has_sensor));                                                                             \
        CHECK(got.motion == (has_motion));                                                                             \
        CHECK(got.state == (expected_state));                                                                          \
        CHECK(got.arrived == (expected_arrived));                                                                      \
    } while (0)

/** Assert a reading with no sensor: nothing else is reported with it. */
#define EXPECT_NO_SENSOR(got_reading) EXPECT((got_reading), false, false, PRESENCE_PRESENT, false)

/** One good read of a module in place. */
static presence_reading_t read_at(presence_sensor_t *sensor, bool motion, uint32_t now_ms)
{
    return presence_sensor_update(sensor, true, true, motion, now_ms);
}

/** One failed read of a module in place; the motion level passed must not count. */
static presence_reading_t fail_at(presence_sensor_t *sensor, uint32_t now_ms)
{
    return presence_sensor_update(sensor, true, false, true, now_ms);
}

/** A sensor whose first good read, with no motion, was at `now_ms`. No warm-up. */
static presence_sensor_t read_since(uint32_t now_ms)
{
    presence_sensor_t sensor;
    presence_sensor_init(&sensor, AWAY_MS, 0);
    EXPECT(read_at(&sensor, false, now_ms), true, false, PRESENCE_PRESENT, false);
    return sensor;
}

static void test_missing_module_never_reports_motion(void)
{
    presence_sensor_t sensor;
    presence_sensor_init(&sensor, AWAY_MS, 0);
    for (uint32_t now = 0; now <= 3 * AWAY_MS; now += 100) {
        EXPECT_NO_SENSOR(presence_sensor_update(&sensor, false, false, true, now));
    }
    CHECK(sensor.removed);
}

static void test_removed_module_stays_gone(void)
{
    presence_sensor_t sensor = read_since(0);
    EXPECT(read_at(&sensor, true, 100), true, true, PRESENCE_PRESENT, false);
    CHECK(!sensor.removed);
    /* Gone, even if this poll still claims a good read with motion. */
    EXPECT_NO_SENSOR(presence_sensor_update(&sensor, false, true, true, 200));
    CHECK(sensor.removed);
    /* Put back without a restart: still no sensor, and no arrival after the away time. */
    EXPECT_NO_SENSOR(read_at(&sensor, true, 300));
    EXPECT_NO_SENSOR(read_at(&sensor, true, 2 * AWAY_MS));
}

static void test_arrival_is_reported_once(void)
{
    presence_sensor_t sensor = read_since(0);
    EXPECT(read_at(&sensor, false, AWAY_MS), true, false, PRESENCE_AWAY, false);
    EXPECT(read_at(&sensor, true, AWAY_MS + 100), true, true, PRESENCE_PRESENT, true);
    EXPECT(read_at(&sensor, true, AWAY_MS + 200), true, true, PRESENCE_PRESENT, false);
}

static void test_warmup_starts_at_the_first_good_read(void)
{
    presence_sensor_t sensor;
    presence_sensor_init(&sensor, AWAY_MS, WARMUP_MS);
    /* Failed reads before the first good one are no sensor, however long. */
    EXPECT_NO_SENSOR(fail_at(&sensor, 0));
    EXPECT_NO_SENSOR(fail_at(&sensor, 2 * AWAY_MS));
    const uint32_t first = 2 * AWAY_MS + 100;
    EXPECT(read_at(&sensor, true, first), true, true, PRESENCE_PRESENT, false);
    /* Motion in the warm-up does not count: the away time runs from its end. */
    EXPECT(read_at(&sensor, false, first + WARMUP_MS + AWAY_MS - 1), true, false, PRESENCE_PRESENT, false);
    EXPECT(read_at(&sensor, false, first + WARMUP_MS + AWAY_MS), true, false, PRESENCE_AWAY, false);
}

static void test_short_failures_repeat_the_last_reading(void)
{
    presence_sensor_t sensor = read_since(0);
    EXPECT(read_at(&sensor, false, AWAY_MS), true, false, PRESENCE_AWAY, false);
    EXPECT(read_at(&sensor, true, AWAY_MS + 100), true, true, PRESENCE_PRESENT, true);
    /* The level is held and the arrival is not repeated. */
    EXPECT(fail_at(&sensor, AWAY_MS + 200), true, true, PRESENCE_PRESENT, false);
    EXPECT(fail_at(&sensor, AWAY_MS + 100 + PRESENCE_SENSOR_GAP_MS - 1), true, true, PRESENCE_PRESENT, false);
    /* The rules were not restarted: the away time still counts from the last motion. */
    EXPECT(read_at(&sensor, false, 2 * AWAY_MS + 100), true, false, PRESENCE_AWAY, false);
    EXPECT(read_at(&sensor, true, 2 * AWAY_MS + 200), true, true, PRESENCE_PRESENT, true);
}

static void test_long_failure_is_no_sensor_and_never_an_arrival(void)
{
    presence_sensor_t sensor;
    presence_sensor_init(&sensor, AWAY_MS, WARMUP_MS);
    EXPECT(read_at(&sensor, false, 0), true, false, PRESENCE_PRESENT, false);
    EXPECT(read_at(&sensor, false, WARMUP_MS + AWAY_MS), true, false, PRESENCE_AWAY, false);
    const uint32_t gap = WARMUP_MS + AWAY_MS + PRESENCE_SENSOR_GAP_MS;
    EXPECT_NO_SENSOR(fail_at(&sensor, gap));
    EXPECT_NO_SENSOR(fail_at(&sensor, gap + AWAY_MS));
    CHECK(!sensor.removed);
    /* It works again, from present and warming up. */
    const uint32_t back = gap + AWAY_MS + 100;
    EXPECT(read_at(&sensor, true, back), true, true, PRESENCE_PRESENT, false);
    EXPECT(read_at(&sensor, false, back + WARMUP_MS + AWAY_MS - 1), true, false, PRESENCE_PRESENT, false);
    EXPECT(read_at(&sensor, false, back + WARMUP_MS + AWAY_MS), true, false, PRESENCE_AWAY, false);
}

static void test_counter_wraps_around(void)
{
    const uint32_t start = UINT32_MAX - 100;
    presence_sensor_t sensor = read_since(start);
    /* Before the counter wraps: the gap is a difference, not a later time. */
    EXPECT(fail_at(&sensor, start + 50), true, false, PRESENCE_PRESENT, false);
    EXPECT(fail_at(&sensor, start + PRESENCE_SENSOR_GAP_MS - 1), true, false, PRESENCE_PRESENT, false);
    EXPECT_NO_SENSOR(fail_at(&sensor, start + PRESENCE_SENSOR_GAP_MS));
}

static void test_failures_keep_away_and_drop_motion_with_the_sensor(void)
{
    presence_sensor_t away = read_since(0);
    EXPECT(read_at(&away, false, AWAY_MS), true, false, PRESENCE_AWAY, false);
    EXPECT(fail_at(&away, AWAY_MS + 100), true, false, PRESENCE_AWAY, false);

    presence_sensor_t moving = read_since(0);
    EXPECT(read_at(&moving, true, 100), true, true, PRESENCE_PRESENT, false);
    EXPECT_NO_SENSOR(fail_at(&moving, 100 + PRESENCE_SENSOR_GAP_MS));
}

static void test_times_that_would_break_the_readings_are_rejected(void)
{
    /* Reads are further apart than the poll, so the gap needs room for two of them. */
    CHECK(presence_sensor_times_ok(PRESENCE_SENSOR_GAP_MS / 2, AWAY_MS));
    CHECK(!presence_sensor_times_ok(PRESENCE_SENSOR_GAP_MS / 2 + 1, AWAY_MS));
    CHECK(!presence_sensor_times_ok(PRESENCE_SENSOR_GAP_MS, AWAY_MS));
    /* Reads that fail can leave the rules without an update for longer than the gap. */
    CHECK(presence_sensor_times_ok(100, 2 * PRESENCE_SENSOR_GAP_MS));
    CHECK(!presence_sensor_times_ok(100, 2 * PRESENCE_SENSOR_GAP_MS - 1));
    CHECK(!presence_sensor_times_ok(100, 101));
}

int main(void)
{
    test_times_that_would_break_the_readings_are_rejected();
    test_missing_module_never_reports_motion();
    test_removed_module_stays_gone();
    test_arrival_is_reported_once();
    test_warmup_starts_at_the_first_good_read();
    test_short_failures_repeat_the_last_reading();
    test_long_failure_is_no_sensor_and_never_an_arrival();
    test_counter_wraps_around();
    test_failures_keep_away_and_drop_motion_with_the_sensor();
    puts("test_presence_sensor: all passed");
    return 0;
}
