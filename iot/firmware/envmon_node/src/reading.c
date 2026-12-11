/* The sensor side of /env/air. A thread reads the sensor every SAMPLE_MS,
 * rejects values that can't be real, and keeps the last good reading plus the
 * counters printed by "envmon stats". The sensor is whatever the devicetree
 * alias temp-sensor points at (sensors/dht22.overlay); with
 * CONFIG_ENVMON_SIMULATED (roles/simulated.conf) a made-up reading is served
 * instead. With neither (the coordinator) no sampler thread runs.
 */
#include <math.h>
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/shell/shell.h>

#include "app.h"

LOG_MODULE_REGISTER(reading, CONFIG_ENVMON_LOG_LEVEL);

#define SAMPLE_MS     2000
#define T_MIN_C       (-40.0f)
#define T_MAX_C       85.0f   /* exclusive: a DS18B20 reports exactly 85.0 at power-on */
#define MAX_STEP_C    5.0f    /* between two samples; no air warms that fast */
#define STEP_CHECK_MS 10000   /* the step check only applies against a recent value */
#define H_MIN         0.0f    /* %RH, inclusive */
#define H_MAX         100.0f
#define LOST_AFTER    3       /* consecutive failed reads before the sensor counts as lost */

#if ENVMON_HAS_SENSOR
static const struct device *const sensor = DEVICE_DT_GET(DT_ALIAS(temp_sensor));
#endif

static struct k_spinlock lock;
static struct reading last;
static bool log_samples;

static struct {
	uint32_t reads;
	uint32_t failed;
	uint32_t rejected;
	uint32_t in_a_row;
	uint32_t read_us_min;
	uint32_t read_us_max;
	uint64_t read_us_sum;
	int64_t since_ms;
} stats;

struct reading reading_get(void)
{
	struct reading r;

	K_SPINLOCK(&lock) {
		r = last;
	}

	return r;
}

const char *reading_sensor_name(void)
{
#if IS_ENABLED(CONFIG_ENVMON_SIMULATED)
	return "simulated";
#elif ENVMON_HAS_SENSOR
	return sensor->name;
#else
	return "none";
#endif
}

/* Why (t, h) can't be a real reading, or NULL if it is plausible */
static const char *implausible(float t, float h, int64_t now, char *buf, size_t size)
{
	if (!(t >= T_MIN_C && t < T_MAX_C)) {
		snprintk(buf, size, "T outside %.0f..%.0f C", (double)T_MIN_C, (double)T_MAX_C);
		return buf;
	}
	if (!(h >= H_MIN && h <= H_MAX)) {
		snprintk(buf, size, "RH outside %.0f..%.0f %%", (double)H_MIN, (double)H_MAX);
		return buf;
	}
	if (last.valid && now - last.at_ms < STEP_CHECK_MS && fabsf(t - last.t) > MAX_STEP_C) {
		snprintk(buf, size, "jumped %+.1f C in one sample", (double)(t - last.t));
		return buf;
	}

	return NULL;
}

static void check_and_store(float t, float h, bool simulated, const char *source)
{
	int64_t now = k_uptime_get();
	char buf[40];
	const char *why;

	K_SPINLOCK(&lock) {
		why = implausible(t, h, now, buf, sizeof(buf));
		if (why == NULL) {
			last.valid = true;
			last.simulated = simulated;
			last.t = t;
			last.h = h;
			last.at_ms = now;
			last.seq++;
		} else {
			stats.rejected++;
		}
	}

	if (why != NULL) {
		LOG_WRN("Rejected %.2f C, %.1f %%RH from %s: %s", (double)t, (double)h, source,
			why);
	} else if (log_samples) {
		LOG_INF("%s: %.2f C, %.1f %%RH", source, (double)t, (double)h);
	}
}

#if ENVMON_HAS_SENSOR
static void read_sensor(void)
{
	struct sensor_value v, h;
	uint32_t c0, us, in_a_row = 0;
	int rc;

	c0 = k_cycle_get_32();
	rc = device_is_ready(sensor) ? sensor_sample_fetch(sensor) : -ENODEV;
	us = k_cyc_to_us_floor32(k_cycle_get_32() - c0);
	if (rc == 0) {
		rc = sensor_channel_get(sensor, SENSOR_CHAN_AMBIENT_TEMP, &v);
	}
	/* The DHT22 always gives humidity: a read without it is a failed read */
	if (rc == 0) {
		rc = sensor_channel_get(sensor, SENSOR_CHAN_HUMIDITY, &h);
	}

	K_SPINLOCK(&lock) {
		stats.reads++;
		stats.read_us_sum += us;
		stats.read_us_min = MIN(stats.read_us_min, us);
		stats.read_us_max = MAX(stats.read_us_max, us);
		if (rc < 0) {
			stats.failed++;
			in_a_row = ++stats.in_a_row;
		} else {
			in_a_row = stats.in_a_row;
			stats.in_a_row = 0;
		}
	}

	if (rc < 0) {
		if (rc == -ENODEV && in_a_row == 1) {
			LOG_ERR("%s was not found at boot; fix the wiring, then reset the board",
				sensor->name);
		} else if (in_a_row < LOST_AFTER) {
			LOG_WRN("Read failed (%d) after %u us", rc, us);
		} else if (in_a_row == LOST_AFTER) {
			LOG_ERR("Sensor lost: %u failed reads in a row; retrying every %d s",
				in_a_row, SAMPLE_MS / MSEC_PER_SEC);
		}
		return;
	}

	if (in_a_row >= LOST_AFTER) {
		LOG_INF("Sensor back after %u failed reads", in_a_row);
	}
	check_and_store(sensor_value_to_float(&v), sensor_value_to_float(&h), false,
			sensor->name);
}
#elif IS_ENABLED(CONFIG_ENVMON_SIMULATED)
/* Simulated air: 24.5 °C ± 1 °C over 60 s (Lab 3) and 45 %RH ± 6 %RH over
 * 120 s, so the fan rule (on above 50 %RH, off below 47 %RH) gets exercised;
 * plus ±0.1 °C and ±0.3 %RH noise.
 */
static void read_sensor(void)
{
	const float two_pi = 2.0f * 3.14159265f;
	int64_t now = k_uptime_get();
	float t_noise = (int32_t)(sys_rand32_get() % 201 - 100) / 1000.0f;
	float h_noise = (int32_t)(sys_rand32_get() % 61 - 30) / 100.0f;
	float t_phase = (float)(now % 60000) / 60000.0f;
	float h_phase = (float)(now % 120000) / 120000.0f;

	K_SPINLOCK(&lock) {
		stats.reads++;
	}
	check_and_store(24.5f + sinf(two_pi * t_phase) + t_noise,
			45.0f + 6.0f * sinf(two_pi * h_phase) + h_noise, true, "simulated");
}
#endif

static void reset_stats(void)
{
	K_SPINLOCK(&lock) {
		memset(&stats, 0, sizeof(stats));
		stats.read_us_min = UINT32_MAX;
		stats.since_ms = k_uptime_get();
	}
}

#if ENVMON_HAS_AIR
static void sampler(void *p1, void *p2, void *p3)
{
	int64_t next = k_uptime_get();

	reset_stats();
	LOG_INF("Reading %s every %d s", reading_sensor_name(), SAMPLE_MS / MSEC_PER_SEC);

	while (true) {
		read_sensor();
		next += SAMPLE_MS;
		k_sleep(K_TIMEOUT_ABS_MS(next));
	}
}

/* Below the OpenThread thread (8): the radio may interrupt a sensor read */
K_THREAD_DEFINE(sampler_tid, 2048, sampler, NULL, NULL, NULL, 10, 0, 0);
#endif

static int cmd_stats(const struct shell *sh, size_t argc, char **argv)
{
	struct reading r;
	typeof(stats) s;
	int64_t now = k_uptime_get();

	K_SPINLOCK(&lock) {
		r = last;
		s = stats;
	}

	shell_print(sh, "sensor:    %s", reading_sensor_name());
	if (!ENVMON_HAS_AIR) {
		shell_print(sh, "no sensor on this node: /env/air is not served");
		return 0;
	}
	if (r.valid) {
		shell_print(sh, "last good: %.2f C, %.1f %%RH%s, %lld s ago (#%u)", (double)r.t,
			    (double)r.h, r.simulated ? " (simulated)" : "",
			    (now - r.at_ms) / MSEC_PER_SEC, r.seq);
	} else {
		shell_print(sh, "last good: none yet");
	}
	shell_print(sh, "reads:     %u in %lld s: %u failed (%.1f %%), %u rejected", s.reads,
		    (now - s.since_ms) / MSEC_PER_SEC, s.failed,
		    s.reads ? 100.0 * s.failed / s.reads : 0.0, s.rejected);
	if (s.reads > 0 && s.read_us_max > 0) {
		shell_print(sh, "read time: min %u us, avg %llu us, max %u us", s.read_us_min,
			    s.read_us_sum / s.reads, s.read_us_max);
	}
	if (s.in_a_row > 0) {
		shell_print(sh, "now:       %u failed reads in a row", s.in_a_row);
	}

	return 0;
}

static int cmd_reset(const struct shell *sh, size_t argc, char **argv)
{
	reset_stats();
	shell_print(sh, "Counters zeroed");
	return 0;
}

static int cmd_log(const struct shell *sh, size_t argc, char **argv)
{
	if (strcmp(argv[1], "on") == 0) {
		log_samples = true;
	} else if (strcmp(argv[1], "off") == 0) {
		log_samples = false;
	} else {
		shell_error(sh, "Usage: envmon log on|off");
		return -EINVAL;
	}

	return 0;
}

static bool parse_float(const char *s, float *out)
{
	char *end;

	*out = strtof(s, &end);
	return end != s && *end == '\0';
}

/* A made-up reading through the same checks; RH defaults to the last accepted one.
 * It is marked simulated only on a simulated build, so on the DHT22 node it can
 * drive the fan rule at the gateway during tests.
 */
static int cmd_inject(const struct shell *sh, size_t argc, char **argv)
{
	struct reading r = reading_get();
	float t, h = r.h;

	if (!ENVMON_HAS_AIR) {
		shell_error(sh, "No sensor on this node: /env/air is not served");
		return -ENOTSUP;
	}
	if (!parse_float(argv[1], &t) || (argc > 2 && !parse_float(argv[2], &h))) {
		shell_error(sh, "Usage: envmon inject <C> [<RH>]");
		return -EINVAL;
	}
	if (argc == 2 && !r.valid) {
		shell_error(sh, "No reading yet to take the humidity from: envmon inject <C> <RH>");
		return -EINVAL;
	}

	check_and_store(t, h, IS_ENABLED(CONFIG_ENVMON_SIMULATED), "inject");
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(envmon_cmds,
	SHELL_CMD_ARG(stats, NULL, "Last reading, failure counts and read time", cmd_stats, 1, 0),
	SHELL_CMD_ARG(reset, NULL, "Zero the counters", cmd_reset, 1, 0),
	SHELL_CMD_ARG(log, NULL, "Print every reading: log on|off", cmd_log, 2, 0),
	SHELL_CMD_ARG(inject, NULL,
		      "Pass one made-up reading through the checks: inject <C> [<RH>]",
		      cmd_inject, 2, 1),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(envmon, &envmon_cmds, "envmon node sensor tools", NULL);
