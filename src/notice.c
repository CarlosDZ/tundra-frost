#include "notice.h"

#include <stdio.h>
#include <string.h>

#include "base64.h"

static size_t letter(const unsigned char *p, size_t n, unsigned *cp) {
	static const unsigned least[] = {0, 0, 0x80, 0x800, 0x10000};
	size_t len = p[0] < 0x80       ? 1
	             : p[0] >> 5 == 6  ? 2
	             : p[0] >> 4 == 14 ? 3
	             : p[0] >> 3 == 30 ? 4
	                               : 0;
	if (!len || len > n)
		return 0;
	*cp = len == 1 ? p[0] : p[0] & (0x7F >> len);
	for (size_t i = 1; i < len; i++) {
		if ((p[i] & 0xC0) != 0x80)
			return 0;
		*cp = *cp << 6 | (p[i] & 0x3F);
	}
	if (*cp < least[len] || *cp > 0x10FFFF || (*cp >= 0xD800 && *cp <= 0xDFFF))
		return 0;
	return len;
}

static void append(char *dst, size_t size, const char *src, size_t n) {
	const unsigned char *p = (const unsigned char *)src;
	size_t o = strlen(dst);
	for (size_t i = 0; i < n;) {
		unsigned cp;
		size_t len = letter(p + i, n - i, &cp);
		if (!len) {
			i++;
			continue;
		}
		int ctl = cp < 0x20 || (cp >= 0x7F && cp < 0xA0);
		if (o + (ctl ? 1 : len) >= size)
			break;
		if (ctl)
			dst[o++] = ' ';
		else
			memcpy(dst + o, p + i, len), o += len;
		i += len;
	}
	dst[o] = '\0';
}

static int is(const char *v, size_t n, const char *word) {
	return n == strlen(word) && !memcmp(v, word, n);
}

static int osc9(const char *p, size_t len, struct notice *out) {
	size_t d = 0;
	while (d < len && p[d] >= '0' && p[d] <= '9')
		d++;
	if (d && (d == len || p[d] == ';'))
		return 0;
	memset(out, 0, sizeof(*out));
	append(out->body, sizeof(out->body), p, len);
	return out->body[0] != '\0';
}

static int osc777(const char *p, size_t len, struct notice *out) {
	if (len < 7 || memcmp(p, "notify;", 7))
		return 0;
	p += 7, len -= 7;
	const char *semi = memchr(p, ';', len);
	size_t tn = semi ? (size_t)(semi - p) : len;
	memset(out, 0, sizeof(*out));
	append(out->title, sizeof(out->title), p, tn);
	if (semi)
		append(out->body, sizeof(out->body), semi + 1, len - tn - 1);
	return out->title[0] || out->body[0];
}

static int osc99(struct notice_parts *s, const char *p, size_t len,
                 struct notice *out) {
	const char *end = memchr(p, ';', len);
	if (!end)
		return 0;
	char id[NOTICE_ID] = "";
	int done = 1, body = 0, b64 = 0, urgency = -1, when = -1;
	for (const char *m = p; m < end;) {
		const char *colon = memchr(m, ':', (size_t)(end - m));
		const char *stop = colon ? colon : end;
		if (stop - m >= 2 && m[1] == '=') {
			const char *v = m + 2;
			size_t vn = (size_t)(stop - v);
			switch (m[0]) {
			case 'i':
				if (vn < sizeof(id))
					memcpy(id, v, vn), id[vn] = '\0';
				break;
			case 'd':
				done = !is(v, vn, "0");
				break;
			case 'p':
				if (!is(v, vn, "title") && !is(v, vn, "body"))
					return 0;
				body = is(v, vn, "body");
				break;
			case 'e':
				b64 = is(v, vn, "1");
				break;
			case 'u':
				if (vn == 1 && v[0] >= '0' && v[0] <= '2')
					urgency = v[0] - '0';
				break;
			case 'o':
				when = is(v, vn, "unfocused")   ? NOTICE_UNFOCUSED
				       : is(v, vn, "invisible") ? NOTICE_INVISIBLE
				                                : NOTICE_ALWAYS;
				break;
			}
		}
		m = colon ? colon + 1 : end;
	}
	if (!s->open || strcmp(s->id, id)) {
		memset(&s->n, 0, sizeof(s->n));
		memcpy(s->id, id, sizeof(id));
		s->open = 1;
	}
	if (urgency >= 0)
		s->n.urgent = urgency == 2;
	if (when >= 0)
		s->n.when = (uint8_t)when;
	const char *text = end + 1;
	size_t tn = len - (size_t)(text - p);
	char dec[NOTICE_BODY];
	if (b64) {
		if (tn > sizeof(dec) / 3 * 4)
			tn = sizeof(dec) / 3 * 4;
		long k = base64_decode(text, tn, dec);
		text = dec, tn = k > 0 ? (size_t)k : 0;
	}
	if (body)
		append(s->n.body, sizeof(s->n.body), text, tn);
	else
		append(s->n.title, sizeof(s->n.title), text, tn);
	if (!done)
		return 0;
	*out = s->n;
	s->open = 0;
	return out->title[0] || out->body[0];
}

int notice_osc(struct notice_parts *s, unsigned num, const char *p, size_t len,
               struct notice *out) {
	return num == 9     ? osc9(p, len, out)
	       : num == 99  ? osc99(s, p, len, out)
	       : num == 777 ? osc777(p, len, out)
	                    : 0;
}

int notice_due(uint64_t *last, uint64_t now) {
	if (*last && now < *last + NOTICE_GAP_MS)
		return 0;
	*last = now;
	return 1;
}

void notice_text(const struct notice *n, unsigned tab, char *summary,
                 char *body) {
	snprintf(summary, NOTICE_SUMMARY, "frost · tab %u", tab);
	if (n->title[0] && n->body[0])
		snprintf(body, NOTICE_TEXT, "%s: %s", n->title, n->body);
	else
		snprintf(body, NOTICE_TEXT, "%s", n->title[0] ? n->title : n->body);
}
