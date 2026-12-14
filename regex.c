/*
** Copyright 2025,2026 Thomas E. Dickey
**
** This file is part of TACK.
**
** TACK is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation, version 2.
**
** TACK is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with TACK; see the file COPYING.  If not, write to
** the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
** Boston, MA 02110-1301, USA
*/

#include <tack.h>
#include <regex.h>

MODULE_ID("$Id: regex.c,v 1.9 2026/12/14 09:22:24 tom Exp $")

typedef enum {
    ESCAPE = '\033',
    PERCENT = '%',
    BAKSLSH = '\\',
    L_BLOCK = '[',
    R_BLOCK = ']',
    ONETIME = '?',
    TWOTIME = '+'
} CHARS;

#define DPRINT if (debug_fp != NULL) fprintf

/*
**	Try to match a regular expression, reporting mismatches.
*/
int
compare_regex(const char *name, const char *terminfo, const char *actual)
{
    int rc = 0;
    int code;
    regex_t regex;
    char pattern[1024];
    char buffer[2 * sizeof(pattern)];

    /*
     * Transform the terminfo "pattern" into a regular expression:
     *
     * ncurses terminfo has several response patterns.  The point of this code
     * is to formalize the syntax.
     *
     * a) %[xxx] -> [xxx]+
     * b) meta -> \meta, e.g., "[" or "?" without preceding "%" or "\\"
     * c) trim %p[1-9] for now, possible use for substrings
     */
    if (terminfo == NULL || strlen(terminfo) >= (sizeof(pattern) / 2)) {
	rc = -1;
	DPRINT(debug_fp, "ABSENT %s\n", terminfo);
    } else {
	int escape = 0;
	int use_plus = 0;
	int nest_block = 0;
	const char *s = terminfo;
	char *d = pattern;
	char ch = '\0';
	char oldc = '\0';

	while (*s != '\0') {
	    oldc = ch;
	    ch = *s++;
	    if (escape) {
		escape = 0;
		*d++ = BAKSLSH;
	    } else if (ch == BAKSLSH) {
		escape = 1;
		continue;
	    } else if (ch == ONETIME) {
		*d++ = BAKSLSH;
	    } else if (ch == TWOTIME && (ch == oldc)) {
		continue;
	    } else if (ch == PERCENT) {
		if (*s == L_BLOCK) {
		    if (!nest_block++) {
			use_plus = 1;
			ch = *s++;
		    }
		} else if (*s == 'p' && isdigit(UChar(s[1]))) {
		    s += 2;
		    continue;
		} else if (*s == ONETIME) {
		    *d++ = ch;
		    ch = *s++;
		}
	    } else if (ch == L_BLOCK) {
		if ((s - terminfo) == 2
		    && *terminfo == ESCAPE
		    && (strchr(s + 1, L_BLOCK) != NULL
			|| strchr(s + 1, R_BLOCK) == NULL)) {
		    *d++ = BAKSLSH;
		} else if (!nest_block++) {
		    use_plus = 1;
		}
	    } else if (ch == R_BLOCK) {
		if (use_plus && --nest_block == 0) {
		    *d++ = ch;
		    ch = TWOTIME;
		}
	    } else if (nest_block == 0 && strchr("{}", ch) != NULL) {
		*d++ = BAKSLSH;
	    }
	    *d++ = ch;
	}
	*d = '\0';
    }

    if (rc < 0) {
	sprintf(buffer, "Unexpected pattern (%s): %.30s", name, terminfo);
	putln(expand(buffer));
	DPRINT(debug_fp, "Bad regex(%s): %s\n", name, expand(buffer));
	return rc;
    }

    /*
     * Now we can use POSIX regex.
     */
    DPRINT(debug_fp, "Regex(%s): %s\n", name, expand(pattern));

#define NPARAM 10
    if ((code = regcomp(&regex, pattern, REG_EXTENDED)) == 0) {
	if (actual != NULL) {
	    regmatch_t pmatch[NPARAM];
	    memset(pmatch, 0, sizeof(pmatch));
	    if ((code = regexec(&regex, actual, NPARAM, pmatch, 0)) == 0) {
		int want_1st = 0;
		int want_end = (int) strlen(actual);
		DPRINT(debug_fp, "regexec ok match %d..%d vs %d..%d\n",
		       (int) pmatch[0].rm_so, (int) pmatch[0].rm_eo,
		       want_1st, want_end);
		if (pmatch[0].rm_so == want_1st &&
		    pmatch[0].rm_eo == want_end) {
		    int argc;
		    rc = 1;
		    for (argc = 1; argc < NPARAM; ++argc) {
			size_t len;
			if (pmatch[argc].rm_so < 0)
			    continue;
			if (pmatch[argc].rm_eo < pmatch[argc].rm_so)
			    continue;
			sprintf(buffer, "  arg%d %d..%d = ",
				argc,
				(int) pmatch[argc].rm_so,
				(int) pmatch[argc].rm_eo);
			ptext(buffer);
			len = (size_t) (pmatch[argc].rm_eo - pmatch[argc].rm_so);
			strncpy(buffer, actual + pmatch[argc].rm_so, len);
			buffer[len] = '\0';
			putln(expand(buffer));
		    }
		} else {
		    sprintf(buffer, "Matched %d..%d vs %d..%d\n",
			    (int) pmatch[0].rm_so,
			    (int) pmatch[0].rm_eo,
			    want_1st,
			    want_end);
		    putln(buffer);
		}
	    } else {
		regerror(code, &regex, buffer, sizeof(buffer));
		DPRINT(debug_fp, "regerror %s\n", expand(buffer));
	    }
	} else {
	    rc = 1;
	}
    } else {
	regerror(code, &regex, buffer, sizeof(buffer));
	putln(expand(buffer));
	DPRINT(debug_fp, "regerror %s\n", expand(buffer));
    }
    regfree(&regex);
    DPRINT(debug_fp, "status:%d\n", rc);
    return rc;
}

#ifdef TEST_DRIVER

FILE *debug_fp;

char *
expand(const char *s)
{				/* convert the string to printable form */
    static char buf[4096];
    char *d = buf;

    if (s != NULL) {
	int ch;
	while ((ch = (0xff & *s++)) != '\0') {
	    switch (ch) {
	    case '\\':
		*d++ = '\\';
		if ((ch = *s) != '\0') {
		    if (ch == ' ')
			ch = 's';
		    ++s;
		} else {
		    ch = '\\';
		}
		*d++ = (char) ch;
		break;
	    case '\177':
		*d++ = '^';
		*d++ = '?';
		break;
	    case '\033':
		*d++ = '\\';
		*d++ = 'E';
		break;
	    case '\n':
		*d++ = '\\';
		*d++ = 'n';
		break;
	    case '\r':
		*d++ = '\\';
		*d++ = 'r';
		break;
	    case '\t':
		*d++ = '\\';
		*d++ = 't';
		break;
	    default:
		if (ch < ' ') {
		    *d++ = '^';
		    *d++ = (char) (ch + '@');
		} else if (ch > 127) {
		    sprintf(d, "\\%03o", ch);
		    d += strlen(d);
		} else {
		    *d++ = (char) ch;
		}
		break;
	    }
	}
    }
    *d = '\0';
    return buf;
}

void
ptext(const char *s)
{
    for (; *s; putchar(*s++)) ;
}

void
putln(const char *s)
{
    ptext(s);
    putchar('\n');
}

static void
failed(const char *msg)
{
    perror(msg);
    exit(EXIT_FAILURE);
}

static int
prefix_is(const char *input, const char *prefix)
{
    const char *base = input;
    int result = 0;
    while (*input != '\0' && *prefix != '\0' && *input++ == *prefix++) ;
    if (isspace(UChar(*input)))
	result = (int) (input - base);
    return result;
}

static char *
content_of(const char *input)
{
    char buffer[BUFSIZ];
    char *d = buffer;
    int ch;

    while (!isspace(UChar(*input)))
	input++;
    while (isspace(UChar(*input)))
	input++;

    while ((ch = (0xff & *input++)) != '\0') {
	if (ch == '\\') {
	    if ((ch = (0xff & *input++)) == '\0') {
		*d++ = '\\';
		break;
	    } else if (ch == '\\') {
		*d++ = '\\';
	    } else if (ch == 'E') {
		*d++ = (char) 033;
	    } else if (ch == 'n') {
		*d++ = '\n';
	    } else if (ch == 'r') {
		*d++ = '\r';
	    } else if (ch == 't') {
		*d++ = '\t';
	    } else if (ch >= '0' && ch <= '7') {
		int value = 0;
		int limit = 3;
		while (limit-- > 0) {
		    value = (value * 8) + (ch - '0');
		    ch = 0xff & *input;
		    if (ch < '0' || ch > '7')
			break;
		}
		*d++ = (char) value;
	    } else if (ch != '\0') {
		*d++ = '\\';
		*d++ = (char) ch;
	    } else {
		*d++ = '\\';
		*d++ = '\\';
	    }
	} else if (ch == '^') {
	    if (*input == '\0') {
		break;
	    } else if (*input == '?') {
		*d++ = '\177';
	    } else {
		*d++ = (char) (*input & 0x1f);
	    }
	    ++input;
	} else {
	    *d++ = (char) ch;
	}
    }
    *d = '\0';
    DPRINT(debug_fp, "======>>%s\n", buffer);
    return strdup(buffer);
}

/*
 */
static void
run_tests(const char *testcases)
{
    FILE *fp = fopen(testcases, "r");
    char buffer[BUFSIZ];
    char *sector = NULL;	/* terminfo name */
    char *source = NULL;	/* terminfo string */
    char *target = NULL;	/* terminal response */

    if (fp == NULL)
	failed(testcases);
    while (fgets(buffer, sizeof(buffer), fp) != NULL) {
	char *s = buffer + strlen(buffer);
	while (s != buffer && s[-1] < ' ') {
	    *--s = '\0';
	}
	if (buffer[0] == '#' || buffer[0] == 0)
	    continue;
	printf("%s%s\n", !strncmp(buffer, "name:", 5) ? "" : "\t", buffer);
	DPRINT(debug_fp, ">>%s\n", buffer);
	if (prefix_is(buffer, "name:")) {
	    free(target);
	    free(source);
	    free(sector);
	    sector = content_of(buffer);
	    source = target = NULL;
	} else if (prefix_is(buffer, "regex")) {
	    free(target);
	    free(source);
	    source = content_of(buffer);
	    DPRINT(debug_fp, "regex->>%s\n", expand(source));
	    target = NULL;
	} else if (prefix_is(buffer, "match")) {
	    free(target);
	    target = content_of(buffer);
	    DPRINT(debug_fp, "match->>%s\n", expand(target));
	} else {
	    fprintf(stderr, "unexpected: %s\n", buffer);
	    break;
	}
	if (source != NULL && target != NULL) {
	    int rc = compare_regex(sector, source, target);
	    printf("status:%d\n", rc);
	} else if (target != NULL) {
	    fprintf(stderr, "regex must come before match\n");
	}
	free(target);
	target = NULL;
    }
    free(source);
    fclose(fp);
}

int
main(int argc, char *argv[])
{
    int n;

    for (n = 1; n < argc; ++n) {
	if (!strcmp(argv[n], "-d"))
	    debug_fp = fopen("debug.log", "w");
	else
	    run_tests(argv[n]);
    }

    return EXIT_SUCCESS;
}
#endif
