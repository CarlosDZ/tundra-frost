#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bus.c"

static int hints(sd_bus_message *m) {
	int r = sd_bus_message_enter_container(m, 'a', "{sv}"), first = 1;
	while (r >= 0 && (r = sd_bus_message_enter_container(m, 'e', "sv")) > 0) {
		const char *key, *contents;
		char type;
		if ((r = sd_bus_message_read(m, "s", &key)) < 0 ||
		    (r = sd_bus_message_peek_type(m, &type, &contents)) < 0 ||
		    (r = sd_bus_message_enter_container(m, 'v', contents)) < 0)
			return r;
		printf("%s%s=", first ? "" : " ", key);
		first = 0;
		if (!strcmp(contents, "y")) {
			uint8_t y;
			r = sd_bus_message_read(m, "y", &y);
			printf("%u", y);
		} else if (!strcmp(contents, "i")) {
			int32_t i;
			r = sd_bus_message_read(m, "i", &i);
			printf("%d", i);
		} else if (!strcmp(contents, "s")) {
			const char *s;
			r = sd_bus_message_read(m, "s", &s);
			printf("%s", s);
		} else {
			r = sd_bus_message_skip(m, contents);
		}
		if (r < 0 || (r = sd_bus_message_exit_container(m)) < 0 ||
		    (r = sd_bus_message_exit_container(m)) < 0)
			return r;
	}
	return r < 0 ? r : sd_bus_message_exit_container(m);
}

static int serve(int want, const char *ready) {
	sd_bus *s = NULL;
	if (sd_bus_open_user(&s) < 0 ||
	    sd_bus_request_name(s, "org.freedesktop.Notifications", 0) < 0)
		return 1;
	FILE *f = fopen(ready, "w");
	if (f)
		fclose(f);
	time_t end = time(NULL) + 10;
	int got = 0;
	while (got < want && time(NULL) < end) {
		sd_bus_message *m = NULL;
		int r = sd_bus_process(s, &m);
		if (r < 0)
			break;
		if (r == 0) {
			sd_bus_wait(s, 1000000);
			continue;
		}
		if (m && sd_bus_message_is_method_call(
		             m, "org.freedesktop.Notifications", "Notify")) {
			const char *app, *icon, *summary, *body;
			uint32_t replaces;
			int32_t expire;
			if (sd_bus_message_read(m, "susss", &app, &replaces, &icon,
			                        &summary, &body) >= 0 &&
			    sd_bus_message_skip(m, "as") >= 0) {
				printf("%s|%u|%s|%s|", app, replaces, summary, body);
				if (hints(m) >= 0 && sd_bus_message_read(m, "i", &expire) >= 0)
					printf("|%d\n", expire);
				fflush(stdout);
				got++;
			}
		}
		sd_bus_message_unref(m);
	}
	sd_bus_flush_close_unref(s);
	return got == want ? 0 : 1;
}

int main(int argc, char **argv) {
	if (argc == 4 && !strcmp(argv[1], "serve"))
		return serve(atoi(argv[2]), argv[3]);
	if (argc != 5 || strcmp(argv[1], "send"))
		return 2;
	if (bus_open() < 0 || bus_notify(argv[2], argv[3], argv[4][0] == '1') < 0)
		return 1;
	bus_close();
	return 0;
}
