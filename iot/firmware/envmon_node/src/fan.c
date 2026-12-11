/* /act/fan: simulated fan (an external LED on the devicetree alias fan-led),
 * state as CBOR {"v": 0|1}. PUT sets it, GET reads it. The OpenThread shell
 * can't send binary payloads, so a request without a Content-Format may carry
 * the text "0" or "1" instead. The fan boots off; while it is on, the onboard
 * RGB LED turns white.
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/coap_service.h>
#include <zephyr/sys/util.h>
#include <zcbor_decode.h>
#include <zcbor_encode.h>

#include "app.h"

LOG_MODULE_REGISTER(fan, CONFIG_ENVMON_LOG_LEVEL);

static const struct gpio_dt_spec fan_led = GPIO_DT_SPEC_GET(DT_ALIAS(fan_led), gpios);

static bool fan_on;

/* A1 61 76 0X = {"v": X} */
static size_t encode_state(bool on, uint8_t *buf, size_t size)
{
	ZCBOR_STATE_E(zs, 1, buf, size, 1);

	if (!(zcbor_map_start_encode(zs, 1) && zcbor_tstr_put_lit(zs, "v") &&
	      zcbor_uint32_put(zs, on) && zcbor_map_end_encode(zs, 1))) {
		return 0;
	}

	return zs->payload - buf;
}

static int decode_command(const struct coap_packet *req, bool *on)
{
	uint16_t len;
	const uint8_t *p = coap_packet_get_payload(req, &len);
	int format = coap_get_option_int(req, COAP_OPTION_CONTENT_FORMAT);

	if (p == NULL || len == 0) {
		return -EINVAL;
	}

	if (format == COAP_CONTENT_FORMAT_APP_CBOR) {
		ZCBOR_STATE_D(zs, 1, p, len, 1, 0);
		uint32_t v;

		if (!(zcbor_map_start_decode(zs) && zcbor_tstr_expect_lit(zs, "v") &&
		      zcbor_uint32_decode(zs, &v) && zcbor_map_end_decode(zs)) || v > 1) {
			return -EINVAL;
		}
		*on = v;
		return 0;
	}

	if ((format < 0 || format == COAP_CONTENT_FORMAT_TEXT_PLAIN) && len == 1 &&
	    (p[0] == '0' || p[0] == '1')) {
		*on = p[0] == '1';
		return 0;
	}

	return -EINVAL;
}

static void fan_set(bool on)
{
	int r = gpio_pin_set_dt(&fan_led, on);

	if (r < 0) {
		LOG_ERR("Failed to drive the fan LED (%d)", r);
	}
	fan_on = on;
	led_show_fan(on);
}

static int reply_state(struct coap_resource *res, const struct coap_packet *req,
		       struct net_sockaddr *addr, net_socklen_t addr_len, uint8_t code,
		       uint16_t *size)
{
	uint8_t buf[CONFIG_COAP_SERVER_MESSAGE_SIZE];
	uint8_t cbor[4];
	size_t n = encode_state(fan_on, cbor, sizeof(cbor));
	struct coap_packet rsp;
	int r;

	r = response_init(&rsp, buf, sizeof(buf), req, code);
	if (r == 0) {
		r = coap_append_option_int(&rsp, COAP_OPTION_CONTENT_FORMAT,
					   COAP_CONTENT_FORMAT_APP_CBOR);
	}
	if (r == 0) {
		r = coap_packet_append_payload_marker(&rsp);
	}
	if (r == 0) {
		r = coap_packet_append_payload(&rsp, cbor, n);
	}
	if (r < 0) {
		return r;
	}
	*size = rsp.offset;

	return coap_resource_send(res, &rsp, addr, addr_len, NULL);
}

static int fan_put(struct coap_resource *res, struct coap_packet *req,
		   struct net_sockaddr *addr, net_socklen_t addr_len)
{
	char peer[NET_IPV6_ADDR_LEN];
	bool was_on = fan_on;
	bool on;
	uint16_t size = 0;
	int r;

	peer_str(addr, peer, sizeof(peer));

	if (decode_command(req, &on) < 0) {
		LOG_WRN("PUT /act/fan from %s: payload not {\"v\": 0|1} or \"0\"/\"1\" -> 4.00",
			peer);
		/* A positive return makes the server ACK a CON request with this code */
		return COAP_RESPONSE_CODE_BAD_REQUEST;
	}

	fan_set(on);
	r = reply_state(res, req, addr, addr_len, COAP_RESPONSE_CODE_CHANGED, &size);
	LOG_INF("PUT /act/fan from %s (%s): %s%s -> 2.04, CoAP %u B, request %u B", peer,
		coap_header_get_type(req) == COAP_TYPE_CON ? "CON" : "NON",
		on ? "ON" : "OFF", on == was_on ? ", no change" : "", size, req->max_len);

	return r;
}

static int fan_get(struct coap_resource *res, struct coap_packet *req,
		   struct net_sockaddr *addr, net_socklen_t addr_len)
{
	char peer[NET_IPV6_ADDR_LEN];
	uint16_t size = 0;
	int r = reply_state(res, req, addr, addr_len, COAP_RESPONSE_CODE_CONTENT, &size);

	LOG_INF("GET /act/fan from %s: %s -> 2.05, CoAP %u B, request %u B",
		peer_str(addr, peer, sizeof(peer)), fan_on ? "ON" : "OFF", size, req->max_len);

	return r;
}

static const char *const fan_path[] = { "act", "fan", NULL };
COAP_RESOURCE_DEFINE(fan, envmon, {
	.get = fan_get,
	.put = fan_put,
	.path = fan_path,
});

/* The fan boots off */
static int fan_init(void)
{
	int r = gpio_is_ready_dt(&fan_led) ? gpio_pin_configure_dt(&fan_led, GPIO_OUTPUT_INACTIVE)
					   : -ENODEV;

	if (r < 0) {
		LOG_ERR("Fan LED GPIO not available (%d)", r);
	}
	return 0;
}

SYS_INIT(fan_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
