#include "base64.c"
#include "notice.c"
#include "test.h"

static struct notice_parts parts;
static struct notice n;

static int osc(unsigned num, const char *p) {
	return notice_osc(&parts, num, p, strlen(p), &n);
}

int main(void) {
	CHECK(osc(9, "build done") && !n.title[0] &&
	          !strcmp(n.body, "build done") && !n.urgent &&
	          n.when == NOTICE_ALWAYS,
	      "OSC 9: the text is the body");
	CHECK(!osc(9, "1;500") && !osc(9, "12") && !osc(9, ""),
	      "OSC 9 with a number first is ConEmu's, not a notice");
	CHECK(osc(777, "notify;make;all built") && !strcmp(n.title, "make") &&
	          !strcmp(n.body, "all built"),
	      "OSC 777: notify, title and body");
	CHECK(osc(777, "notify;only;a;b") && !strcmp(n.body, "a;b"),
	      "the body keeps its semicolons");
	CHECK(!osc(777, "precmd") && !osc(777, "notify;;"),
	      "777 that is not a notice, or empty, gives none");

	CHECK(osc(99, ";hello") && !strcmp(n.title, "hello") && !n.body[0],
	      "OSC 99: the payload is the title by default");
	CHECK(!osc(99, "i=a:d=0;Title") && osc(99, "i=a:p=body;the body") &&
	          !strcmp(n.title, "Title") && !strcmp(n.body, "the body"),
	      "chunks with d=0 wait for the last of the same id");
	CHECK(!osc(99, "i=a:d=0;lost") && osc(99, "i=b;new") &&
	          !strcmp(n.title, "new"),
	      "another id drops what was waiting");
	CHECK(osc(99, "u=2;urgent") && n.urgent, "u=2 is urgent");
	CHECK(osc(99, "u=1;normal") && !n.urgent, "u=1 is not");
	CHECK(osc(99, "e=1:p=body;aGVsbG8=") && !strcmp(n.body, "hello"),
	      "e=1 is base64");
	CHECK(osc(99, "o=invisible;x") && n.when == NOTICE_INVISIBLE &&
	          osc(99, "o=unfocused;x") && n.when == NOTICE_UNFOCUSED,
	      "o says when it is wanted");
	CHECK(!osc(99, "p=close;") && !osc(99, "p=?;") && !osc(99, "nometa"),
	      "close, queries and no metadata give none");
	CHECK(osc(99, "u=2;ssh to h: not using post-quantum key exchange") &&
	          n.urgent &&
	          !strcmp(n.title, "ssh to h: not using post-quantum "
	                           "key exchange"),
	      "the notice of ssh");

	CHECK(osc(9, "a\x1b]0;x\x07z\tb\nc") && !strcmp(n.body, "a ]0;x z b c"),
	      "control letters become spaces");
	CHECK(osc(9, "caf\xc3\xa9 \xff\xc0\xaf ok") && !strcmp(n.body, "café  ok"),
	      "bad and overlong UTF-8 is dropped");
	CHECK(osc(9, "\xed\xa0\x80x") && !strcmp(n.body, "x"),
	      "surrogates are dropped");
	char big[2000];
	memset(big, 'a', sizeof(big));
	memcpy(big + NOTICE_BODY - 2, "\xc3\xa9", 2);
	big[sizeof(big) - 1] = '\0';
	CHECK(osc(9, big) && strlen(n.body) == NOTICE_BODY - 2,
	      "a long body is cut before a letter that does not fit");

	uint64_t last = 0;
	CHECK(notice_due(&last, 5000) && !notice_due(&last, 5999) &&
	          notice_due(&last, 6000),
	      "at most one notice a second");

	char summary[NOTICE_SUMMARY], body[NOTICE_TEXT];
	osc(777, "notify;make;all built");
	notice_text(&n, 3, summary, body);
	CHECK(!strcmp(summary, "frost · tab 3") && !strcmp(body, "make: all built"),
	      "flare gets the tab and title: body");
	osc(9, "only body");
	notice_text(&n, 1, summary, body);
	CHECK(!strcmp(body, "only body"), "or the one there is");
	return test_summary();
}
