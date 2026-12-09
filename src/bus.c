#include "bus.h"

#include <stdint.h>
#include <systemd/sd-bus.h>

static sd_bus *bus;

int bus_open(void) {
	if (sd_bus_open_user(&bus) < 0) {
		bus = NULL;
		return -1;
	}
	return 0;
}

int bus_fd(void) { return bus ? sd_bus_get_fd(bus) : -1; }

short bus_events(void) {
	int e = bus ? sd_bus_get_events(bus) : 0;
	return (short)(e > 0 ? e : 0);
}

void bus_process(void) {
	int r = 0;
	while (bus && (r = sd_bus_process(bus, NULL)) > 0)
		;
	if (bus && r < 0)
		bus_close();
}

int bus_notify(const char *summary, const char *body, int urgent) {
	sd_bus_message *m = NULL;
	if (!bus && bus_open() < 0)
		return -1;
	int r = sd_bus_message_new_method_call(
	    bus, &m, "org.freedesktop.Notifications",
	    "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
	    "Notify");
	if (r >= 0)
		r = sd_bus_message_append(m, "susssas", "frost", (uint32_t)0, "",
		                          summary, body, 0);
	if (r >= 0)
		r = urgent ? sd_bus_message_append(m, "a{sv}", 3, "urgency", "y",
		                                   (uint8_t)2, "x-tundra-weight", "i",
		                                   (int32_t)0, "x-tundra-color", "s",
		                                   "accent")
		           : sd_bus_message_append(m, "a{sv}", 1, "urgency", "y",
		                                   (uint8_t)1);
	if (r >= 0)
		r = sd_bus_message_append(m, "i", (int32_t)-1);
	if (r >= 0)
		r = sd_bus_message_set_expect_reply(m, 0);
	if (r >= 0)
		r = sd_bus_send(bus, m, NULL);
	sd_bus_message_unref(m);
	return r < 0 ? -1 : 0;
}

void bus_close(void) {
	if (bus)
		sd_bus_flush_close_unref(bus);
	bus = NULL;
}
