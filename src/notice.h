#ifndef FROST_NOTICE_H
#define FROST_NOTICE_H

#include <stddef.h>
#include <stdint.h>

#define NOTICE_TITLE 128
#define NOTICE_BODY 512
#define NOTICE_ID 64
#define NOTICE_GAP_MS 1000
#define NOTICE_SUMMARY 32
#define NOTICE_TEXT (NOTICE_TITLE + NOTICE_BODY + 2)

enum notice_when { NOTICE_ALWAYS, NOTICE_UNFOCUSED, NOTICE_INVISIBLE };

struct notice {
	uint8_t urgent, when;
	char title[NOTICE_TITLE], body[NOTICE_BODY];
};

struct notice_parts {
	struct notice n;
	char id[NOTICE_ID];
	int open;
};

int notice_osc(struct notice_parts *s, unsigned num, const char *p, size_t len,
               struct notice *out);
int notice_due(uint64_t *last, uint64_t now);
void notice_text(const struct notice *n, unsigned tab, char *summary,
                 char *body);

#endif
