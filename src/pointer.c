#include "pointer.h"

#include <string.h>

static const char *const pointer_names[POINTER_SHAPES + 1] = {"",
                                                              "default",
                                                              "context-menu",
                                                              "help",
                                                              "pointer",
                                                              "progress",
                                                              "wait",
                                                              "cell",
                                                              "crosshair",
                                                              "text",
                                                              "vertical-text",
                                                              "alias",
                                                              "copy",
                                                              "move",
                                                              "no-drop",
                                                              "not-allowed",
                                                              "grab",
                                                              "grabbing",
                                                              "e-resize",
                                                              "n-resize",
                                                              "ne-resize",
                                                              "nw-resize",
                                                              "s-resize",
                                                              "se-resize",
                                                              "sw-resize",
                                                              "w-resize",
                                                              "ew-resize",
                                                              "ns-resize",
                                                              "nesw-resize",
                                                              "nwse-resize",
                                                              "col-resize",
                                                              "row-resize",
                                                              "all-scroll",
                                                              "zoom-in",
                                                              "zoom-out"};

static int pointer_find(const char *p, size_t n) {
	for (int i = 1; i <= POINTER_SHAPES; i++) {
		const char *s = pointer_names[i];
		size_t k = 0;

		while (k < n && s[k] && (p[k] == s[k] || (p[k] == '_' && s[k] == '-')))
			k++;
		if (k == n && !s[k])
			return i;
	}
	return -1;
}

int pointer_parse(const char *p, size_t n) {
	if (n && (*p == '=' || *p == '>')) {
		p++;
		n--;
	} else if (n && *p == '<') {
		return 0;
	} else if (n && *p == '?') {
		return -1;
	}
	if (!n)
		return 0;
	while (n) {
		const char *c = memchr(p, ',', n);
		size_t k = c ? (size_t)(c - p) : n;
		int s = pointer_find(p, k);

		if (s > 0)
			return s;
		n -= c ? k + 1 : k;
		p += c ? k + 1 : k;
	}
	return -1;
}

const char *pointer_name(int shape) {
	return shape > 0 && shape <= POINTER_SHAPES ? pointer_names[shape] : NULL;
}
