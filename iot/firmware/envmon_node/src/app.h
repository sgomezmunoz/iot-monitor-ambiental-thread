#ifndef APP_H_
#define APP_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/devicetree.h>
#include <zephyr/net/coap.h>
#include <zephyr/sys/util_macro.h>

/* Which roles this build serves; CMakeLists.txt picks the sources the same way */
#define ENVMON_HAS_SENSOR (DT_HAS_ALIAS(temp_sensor) && !IS_ENABLED(CONFIG_ENVMON_SIMULATED))
#define ENVMON_HAS_AIR    (DT_HAS_ALIAS(temp_sensor) || IS_ENABLED(CONFIG_ENVMON_SIMULATED))
#define ENVMON_HAS_FAN    DT_HAS_ALIAS(fan_led)

void led_show_fan(bool on);

/* Start a response to req: piggybacked ACK for a CON request, NON otherwise */
int response_init(struct coap_packet *rsp, uint8_t *buf, size_t size,
		  const struct coap_packet *req, uint8_t code);

/* Peer address as text, for logs */
const char *peer_str(const struct net_sockaddr *addr, char *buf, size_t size);

/* Last reading that passed the plausibility checks */
struct reading {
	bool valid;     /* false until the first accepted reading */
	bool simulated; /* made up by the firmware, not measured */
	float t;        /* °C */
	float h;        /* %RH */
	int64_t at_ms;  /* uptime when it was taken */
	uint32_t seq;   /* increments with every accepted reading */
};

struct reading reading_get(void);

/* Name of the sensor in the devicetree, "simulated" or "none" */
const char *reading_sensor_name(void);

#endif
