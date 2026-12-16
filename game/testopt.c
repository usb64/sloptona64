/* Runtime test switches (game/testopt.h, tools/test_opts.py). */
#include <libdragon.h>
#include <stdlib.h>
#include <string.h>
#include "testopt.h"

#define TESTOPT_SIZE 256   /* tools/test_opts.py SIZE, the Makefile's test.opt */
static char text[TESTOPT_SIZE + 1];

void testopt_load(void) {
    FILE *f = fopen("rom:/test.opt", "r");
    if (!f) return;
    const size_t n = fread(text, 1, TESTOPT_SIZE, f);
    fclose(f);
    text[n] = 0;
    if (strncmp(text, "TESTOPT1 ", 9)) { text[0] = 0; return; }
    for (char *p = text + n - 1; p >= text && (*p == ' ' || *p == '\n'); --p) *p = 0;
    if (text[9]) debugf("TESTOPT %s\n", text + 9);
}

int testopt(const char *name, int fallback) {
    const size_t len = strlen(name);
    for (const char *p = text[0] ? text + 9 : ""; *p; ) {
        if (!strncmp(p, name, len) && p[len] == '=') return atoi(p + len + 1);
        p = strchr(p, ' ');
        if (!p) break;
        ++p;
    }
    return fallback;
}
