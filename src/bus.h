#ifndef FROST_BUS_H
#define FROST_BUS_H

int bus_open(void);
int bus_fd(void);
short bus_events(void);
void bus_process(void);
int bus_notify(const char *summary, const char *body, int urgent);
void bus_close(void);

#endif
