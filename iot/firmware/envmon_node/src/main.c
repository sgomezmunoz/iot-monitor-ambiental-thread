#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/led_strip.h>
#include <zephyr/net/coap_service.h>
#include <openthread.h>
#include <openthread/dataset.h>
#include <openthread/ip6.h>
#include <openthread/link.h>
#include <openthread/thread.h>

#include "app.h"

LOG_MODULE_REGISTER(envmon_node, CONFIG_ENVMON_LOG_LEVEL);

static uint16_t coap_port = 5683;

/* Starts at boot on every board. On the board where you run "ot coap start",
 * OpenThread binds port 5683 itself and keeps the traffic, so that board acts
 * as the client and this server stays silent.
 */
COAP_SERVICE_DEFINE(envmon, NULL, &coap_port, COAP_SERVICE_AUTOSTART);

static const struct device *const strip = DEVICE_DT_GET(DT_ALIAS(led_strip));

/* Thread role → LED colour, indexed by otDeviceRole */
static const struct led_rgb role_colors[] = {
	[OT_DEVICE_ROLE_DISABLED] = { .r = 0x00, .g = 0x00, .b = 0x00 },
	[OT_DEVICE_ROLE_DETACHED] = { .r = 0x20, .g = 0x00, .b = 0x00 },
	[OT_DEVICE_ROLE_CHILD]    = { .r = 0x20, .g = 0x18, .b = 0x00 },
	[OT_DEVICE_ROLE_ROUTER]   = { .r = 0x00, .g = 0x20, .b = 0x00 },
	[OT_DEVICE_ROLE_LEADER]   = { .r = 0x00, .g = 0x00, .b = 0x20 },
};
static const struct led_rgb fan_on_color = { .r = 0x30, .g = 0x30, .b = 0x30 };

static atomic_t role = ATOMIC_INIT(OT_DEVICE_ROLE_DISABLED);
static atomic_t fan_on;

/* The OpenThread callback runs with the stack locked; drive the LED from the system workqueue */
static void led_work_handler(struct k_work *work)
{
	struct led_rgb pixel = atomic_get(&fan_on) ? fan_on_color
						   : role_colors[atomic_get(&role)];

	if (led_strip_update_rgb(strip, &pixel, 1) != 0) {
		LOG_ERR("Failed to drive LED");
	}
}

static K_WORK_DEFINE(led_work, led_work_handler);

void led_show_fan(bool on)
{
	atomic_set(&fan_on, on);
	k_work_submit(&led_work);
}

static void ot_state_changed(otChangedFlags flags, void *user_data)
{
	if (!(flags & OT_CHANGED_THREAD_ROLE)) {
		return;
	}

	otDeviceRole r = otThreadGetDeviceRole(openthread_get_default_instance());

	LOG_INF("Thread role: %s", otThreadDeviceRoleToString(r));
	atomic_set(&role, r);
	k_work_submit(&led_work);
}

static struct openthread_state_changed_callback ot_state_cb = {
	.otCallback = ot_state_changed,
};

int response_init(struct coap_packet *rsp, uint8_t *buf, size_t size,
		  const struct coap_packet *req, uint8_t code)
{
	uint8_t token[COAP_TOKEN_MAX_LEN];
	uint8_t tkl = coap_header_get_token(req, token);
	bool con = coap_header_get_type(req) == COAP_TYPE_CON;

	return coap_packet_init(rsp, buf, size, COAP_VERSION_1,
				con ? COAP_TYPE_ACK : COAP_TYPE_NON_CON, tkl, token, code,
				con ? coap_header_get_id(req) : coap_next_id());
}

const char *peer_str(const struct net_sockaddr *addr, char *buf, size_t size)
{
	return net_addr_ntop(NET_AF_INET6, &net_sin6(addr)->sin6_addr, buf, size);
}

/* Rejoin after a reset or power cut: if a dataset was committed to flash
 * before, bring the interface up and start Thread, like "ot ifconfig up" and
 * "ot thread start". A board without one waits for those commands
 * (CONFIG_OPENTHREAD_MANUAL_START). Writes a one-line status into buf.
 */
static void thread_autostart(char *buf, size_t size)
{
	struct otInstance *ot = openthread_get_default_instance();
	otError err = OT_ERROR_NONE;
	bool commissioned;
	char name[OT_NETWORK_NAME_MAX_SIZE + 1] = "";
	uint8_t channel = 0;

	openthread_mutex_lock();
	commissioned = otDatasetIsCommissioned(ot);
	if (commissioned) {
		snprintk(name, sizeof(name), "%s", otThreadGetNetworkName(ot));
		channel = otLinkGetChannel(ot);
		err = otIp6SetEnabled(ot, true);
		if (err == OT_ERROR_NONE) {
			err = otThreadSetEnabled(ot, true);
		}
	}
	openthread_mutex_unlock();

	if (!commissioned) {
		snprintk(buf, size, "no dataset in flash, waiting for \"ot\" commands");
		LOG_INF("No Thread dataset in flash: form or join a network with \"ot\" commands");
	} else if (err != OT_ERROR_NONE) {
		snprintk(buf, size, "auto-join of \"%s\" failed (%d)", name, err);
		LOG_ERR("Dataset in flash but Thread did not start (%d)", err);
	} else {
		snprintk(buf, size, "auto-join \"%s\" on channel %u", name, channel);
		LOG_INF("Dataset in flash: joining \"%s\" on channel %u", name, channel);
	}
}

int main(void)
{
	char thread_status[80];

	if (!device_is_ready(strip)) {
		LOG_ERR("LED strip device not ready");
	} else {
		k_work_submit(&led_work);
		openthread_state_changed_callback_register(&ot_state_cb);
	}

	thread_autostart(thread_status, sizeof(thread_status));

	/* printk, not LOG: the banner shows even where logs are limited to warnings */
	printk("envmon node ready: sensor: %s, CoAP on UDP %u:%s%s%s, Thread: %s. "
	       "OpenThread commands start with \"ot\".\n",
	       reading_sensor_name(), coap_port,
	       ENVMON_HAS_AIR ? " /env/air" : "", ENVMON_HAS_FAN ? " /act/fan" : "",
	       ENVMON_HAS_AIR || ENVMON_HAS_FAN ? "" : " no resources", thread_status);

	return 0;
}
