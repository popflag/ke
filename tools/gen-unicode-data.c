/* Generate unicode_data.c from the official Unicode Character Database.
 *
 * Build: cc -std=c99 -Wall -Wextra -Werror -o /tmp/gen-unicode-data \
 *            tools/gen-unicode-data.c
 * Usage: /tmp/gen-unicode-data /path/to/ucd > unicode_data.c
 *
 * The directory must contain UnicodeData.txt, EastAsianWidth.txt, and
 * SpecialCasing.txt from the same UCD release. The latter two files supply
 * the version, so ReadMe.txt is not needed. Unicode 15.1.0 reproduces the
 * original tables, including full (rather than simple) one-character casing.
 * Only the C99 standard library is required.
 */
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LAST 0x10ffffU
#define LINE_SIZE 4096
#define VERSION_SIZE 32

enum Category {
    CN, LU, LL, LT, LM, LO, MN, MC, ME, ND, NL, NO,
    PC, PD, PS, PE, PI, PF, PO, SM, SC, SK, SO,
    ZS, ZL, ZP, CC, CF, CS, CO
};

static const char *const category_names[] = {
    "Cn", "Lu", "Ll", "Lt", "Lm", "Lo", "Mn", "Mc", "Me", "Nd", "Nl", "No",
    "Pc", "Pd", "Ps", "Pe", "Pi", "Pf", "Po", "Sm", "Sc", "Sk", "So",
    "Zs", "Zl", "Zp", "Cc", "Cf", "Cs", "Co"
};

typedef struct Character {
    unsigned int upper, lower;
    unsigned char category, east_asian_width, special;
} Character;

static Character characters[LAST + 1];

typedef struct Input {
    FILE *file;
    char *path;
    unsigned long number;
    char line[LINE_SIZE];
} Input;

static void fail(const Input *in, const char *format, ...)
{
    va_list ap;

    if (in && in->number)
        fprintf(stderr, "%s:%lu: ", in->path, in->number);
    else
        fprintf(stderr, "%s: ", in ? in->path : "gen-unicode-data");
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(EXIT_FAILURE);
}

static void open_input(Input *in, const char *directory, const char *name)
{
    size_t length = strlen(directory) + strlen(name) + 2;

    in->number = 0;
    in->path = malloc(length);
    if (!in->path)
        fail(NULL, "out of memory");
    snprintf(in->path, length, "%s/%s", directory, name);
    in->file = fopen(in->path, "rb");
    if (!in->file)
        fail(in, "%s", strerror(errno));
}

static void close_input(Input *in)
{
    if (fclose(in->file) != 0)
        fail(in, "cannot close input: %s", strerror(errno));
    free(in->path);
}

/* Read bounded lines, accepting CRLF and a final line without a newline. */
static int read_line(Input *in)
{
    size_t length = 0;
    int c = fgetc(in->file);

    if (c == EOF) {
        if (ferror(in->file))
            fail(in, "cannot read input: %s", strerror(errno));
        return 0;
    }
    in->number++;
    while (c != '\n' && c != EOF) {
        if (c == 0)
            fail(in, "NUL byte in input");
        if (length + 1 >= sizeof(in->line))
            fail(in, "line too long");
        in->line[length++] = (char)c;
        c = fgetc(in->file);
    }
    if (ferror(in->file))
        fail(in, "cannot read input: %s", strerror(errno));
    in->line[length] = '\0';
    return 1;
}

static char *trim(char *text)
{
    char *end;

    while (isspace((unsigned char)*text))
        text++;
    end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return text;
}

static char *uncomment(char *text)
{
    char *comment = strchr(text, '#');

    if (comment)
        *comment = '\0';
    return trim(text);
}

/* Unlike strtok(), retain empty fields, including a trailing empty field. */
static int split_fields(const Input *in, char *text, char **fields, int capacity)
{
    int count = 0;
    char *next;

    do {
        if (count == capacity)
            fail(in, "too many fields");
        next = strchr(text, ';');
        if (next)
            *next++ = '\0';
        fields[count++] = trim(text);
        text = next;
    } while (next);
    return count;
}

static unsigned int read_number(const Input *in, const char **cursor,
                                int base, unsigned int limit)
{
    const char *text = *cursor;
    char *end;
    unsigned long value;

    if (!(base == 16 ? isxdigit((unsigned char)*text)
                    : isdigit((unsigned char)*text)) ||
        (base == 16 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')))
        fail(in, "invalid number '%s'", text);
    errno = 0;
    value = strtoul(text, &end, base);
    if (errno || value > limit)
        fail(in, "out-of-range number '%s'", text);
    *cursor = end;
    return (unsigned int)value;
}

static unsigned int number(const Input *in, const char *text,
                           int base, unsigned int limit)
{
    const char *end = text;
    unsigned int value = read_number(in, &end, base, limit);

    if (*end)
        fail(in, "invalid number '%s'", text);
    return value;
}

static int category(const Input *in, const char *name)
{
    size_t i;

    for (i = 0; i < sizeof(category_names) / sizeof(category_names[0]); i++) {
        if (strcmp(name, category_names[i]) == 0)
            return (int)i;
    }
    fail(in, "invalid general category '%s'", name);
    return CN;
}

/* Validate a code point sequence. Return identity for non-singleton mappings,
 * matching the old generator's exclusion of len(str.upper/lower(c)) != 1. */
static unsigned int mapping(const Input *in, const char *text, unsigned int source)
{
    unsigned int first = source;
    unsigned int count = 0;

    while (*text) {
        unsigned int value = read_number(in, &text, 16, LAST);

        if (count == 0)
            first = value;
        count++;
        if (*text && !isspace((unsigned char)*text))
            fail(in, "invalid code point sequence");
        while (isspace((unsigned char)*text))
            text++;
    }
    return count == 1 ? first : source;
}

static void read_version(Input *in, const char *name, char *version)
{
    char prefix[64];
    char *text, *p;
    size_t length;
    int i;

    snprintf(prefix, sizeof(prefix), "# %s-", name);
    if (!read_line(in) || strncmp(in->line, prefix, strlen(prefix)) != 0)
        fail(in, "missing %s version header", name);
    text = trim(in->line + strlen(prefix));
    length = strlen(text);
    if (length < 4 || strcmp(text + length - 4, ".txt") != 0)
        fail(in, "invalid version header");
    text[length - 4] = '\0';
    if (strlen(text) >= VERSION_SIZE)
        fail(in, "version too long");
    p = text;
    for (i = 0; i < 3; i++) {
        if (!isdigit((unsigned char)*p))
            fail(in, "invalid Unicode version '%s'", text);
        while (isdigit((unsigned char)*p))
            p++;
        if (i < 2 && *p == '.')
            p++;
        else if (i < 2 || *p)
            fail(in, "invalid Unicode version '%s'", text);
    }
    strcpy(version, text);
}

static int ends_with(const char *text, const char *suffix)
{
    size_t length = strlen(text), suffix_length = strlen(suffix);

    return length >= suffix_length &&
           strcmp(text + length - suffix_length, suffix) == 0;
}

static void validate_properties(const Input *in, char **fields)
{
    static const char *const bidi_names[] = {
        "L", "R", "AL", "EN", "ES", "ET", "AN", "CS", "NSM", "BN",
        "B", "S", "WS", "ON", "LRE", "LRO", "RLE", "RLO", "PDF",
        "LRI", "RLI", "FSI", "PDI"
    };
    size_t i;
    char *text;

    if (!*fields[1])
        fail(in, "empty character name");
    (void)number(in, fields[3], 10, 255);
    for (i = 0; i < sizeof(bidi_names) / sizeof(bidi_names[0]); i++) {
        if (strcmp(fields[4], bidi_names[i]) == 0)
            break;
    }
    if (i == sizeof(bidi_names) / sizeof(bidi_names[0]))
        fail(in, "invalid bidi class '%s'", fields[4]);
    text = fields[5];
    if (*text == '<') {
        char *end = strchr(text, '>');
        if (!end || end == text + 1 || !isspace((unsigned char)end[1]))
            fail(in, "invalid decomposition tag");
        text = trim(end + 1);
        if (!*text)
            fail(in, "missing decomposition mapping");
    }
    (void)mapping(in, text, 0);
    for (i = 6; i <= 7; i++) {
        if (*fields[i])
            (void)number(in, fields[i], 10, 9);
    }
    text = fields[8];
    if (*text) {
        if (*text == '-')
            text++;
        if (!isdigit((unsigned char)*text))
            fail(in, "invalid numeric value");
        while (isdigit((unsigned char)*text))
            text++;
        if (*text == '/') {
            int nonzero = 0;
            text++;
            while (isdigit((unsigned char)*text)) {
                if (*text != '0')
                    nonzero = 1;
                text++;
            }
            if (!nonzero)
                fail(in, "invalid numeric denominator");
        }
        if (*text)
            fail(in, "invalid numeric value");
    }
    if (strcmp(fields[9], "Y") != 0 && strcmp(fields[9], "N") != 0)
        fail(in, "invalid mirrored flag");
    for (i = 12; i <= 14; i++) {
        if (*fields[i])
            (void)number(in, fields[i], 16, LAST);
    }
}

static void read_unicode_data(const char *directory)
{
    Input in;
    char first_line[LINE_SIZE], *first_fields[15], *fields[15];
    unsigned int previous = 0, start = 0, c;
    int have_previous = 0, pending = 0;

    open_input(&in, directory, "UnicodeData.txt");
    while (read_line(&in)) {
        char *text = trim(in.line);
        unsigned int code, upper, lower;
        int cat, is_first, is_last, i;

        if (!*text)
            continue;
        /* Keep an unmodified copy for checking every First/Last property. */
        if (!pending)
            strcpy(first_line, text);
        if (split_fields(&in, text, fields, 15) != 15)
            fail(&in, "expected 15 UnicodeData fields");
        code = number(&in, fields[0], 16, LAST);
        if (have_previous && code <= previous)
            fail(&in, "code points must be strictly increasing");
        have_previous = 1;
        previous = code;
        cat = category(&in, fields[2]);
        validate_properties(&in, fields);
        upper = *fields[12] ? number(&in, fields[12], 16, LAST) : code;
        lower = *fields[13] ? number(&in, fields[13], 16, LAST) : code;
        is_first = ends_with(fields[1], ", First>");
        is_last = ends_with(fields[1], ", Last>");
        if (pending) {
            size_t length = strlen(first_fields[1]) - strlen(", First>");
            if (!is_last || strlen(fields[1]) != length + strlen(", Last>") ||
                strncmp(first_fields[1], fields[1], length) != 0)
                fail(&in, "mismatched First/Last range name");
            for (i = 2; i < 15; i++) {
                if (strcmp(first_fields[i], fields[i]) != 0)
                    fail(&in, "mismatched First/Last range properties");
            }
            pending = 0;
        } else {
            if (is_last)
                fail(&in, "Last record without First record");
            if (is_first) {
                if (*fields[12] || *fields[13] || *fields[14])
                    fail(&in, "case mapping on a First/Last range");
                (void)split_fields(&in, first_line, first_fields, 15);
                start = code;
                pending = 1;
                continue;
            }
            start = code;
        }
        for (c = start; c <= code; c++) {
            characters[c].category = (unsigned char)cat;
            characters[c].upper = start == code ? upper : c;
            characters[c].lower = start == code ? lower : c;
        }
    }
    if (!have_previous || pending)
        fail(&in, pending ? "unterminated First/Last range" : "no UnicodeData records");
    close_input(&in);
}

static void read_east_asian_width(const char *directory, char *version)
{
    Input in;
    unsigned int previous = 0, c;
    int have_previous = 0;

    open_input(&in, directory, "EastAsianWidth.txt");
    read_version(&in, "EastAsianWidth", version);
    while (read_line(&in)) {
        char *text = uncomment(in.line), *fields[2], *separator;
        unsigned int first, last;

        if (!*text)
            continue;
        if (split_fields(&in, text, fields, 2) != 2)
            fail(&in, "expected two EastAsianWidth fields");
        separator = strstr(fields[0], "..");
        if (separator) {
            *separator = '\0';
            last = number(&in, separator + 2, 16, LAST);
        } else {
            last = number(&in, fields[0], 16, LAST);
        }
        first = number(&in, fields[0], 16, LAST);
        if (last < first || (have_previous && first <= previous))
            fail(&in, "reversed, overlapping, or unsorted width range");
        if (strcmp(fields[1], "A") != 0 && strcmp(fields[1], "F") != 0 &&
            strcmp(fields[1], "H") != 0 && strcmp(fields[1], "N") != 0 &&
            strcmp(fields[1], "Na") != 0 && strcmp(fields[1], "W") != 0)
            fail(&in, "invalid East_Asian_Width '%s'", fields[1]);
        for (c = first; c <= last; c++)
            characters[c].east_asian_width = (unsigned char)fields[1][0];
        previous = last;
        have_previous = 1;
    }
    if (!have_previous)
        fail(&in, "no EastAsianWidth records");
    for (c = 0; c <= LAST; c++) {
        if (characters[c].category != CN && !characters[c].east_asian_width)
            fail(&in, "missing EastAsianWidth record for U+%04X", c);
    }
    close_input(&in);
}

static void read_special_casing(const char *directory, const char *version)
{
    Input in;
    char actual_version[VERSION_SIZE];
    unsigned int count = 0;

    open_input(&in, directory, "SpecialCasing.txt");
    read_version(&in, "SpecialCasing", actual_version);
    if (strcmp(version, actual_version) != 0)
        fail(&in, "Unicode version %s differs from EastAsianWidth %s",
             actual_version, version);
    while (read_line(&in)) {
        char *text = uncomment(in.line), *fields[6];
        unsigned int code, upper, lower;
        int n;

        if (!*text)
            continue;
        n = split_fields(&in, text, fields, 6);
        if (n < 5 || *fields[n - 1] || (n == 6 && !*fields[4]))
            fail(&in, "invalid SpecialCasing fields");
        code = number(&in, fields[0], 16, LAST);
        if (characters[code].category == CN)
            fail(&in, "special casing for unassigned U+%04X", code);
        lower = mapping(&in, fields[1], code);
        (void)mapping(&in, fields[2], code);
        upper = mapping(&in, fields[3], code);
        /* Single-character Python casing has neither a language nor the
         * surrounding cased letters needed by Final_Sigma. Ignore conditions. */
        if (*fields[4]) {
            const char *p;
            for (p = fields[4]; *p; p++) {
                if (!isalnum((unsigned char)*p) && !isspace((unsigned char)*p) &&
                    *p != '_' && *p != '-')
                    fail(&in, "invalid casing condition");
            }
            continue;
        }
        if (characters[code].special)
            fail(&in, "duplicate unconditional casing for U+%04X", code);
        characters[code].special = 1;
        characters[code].lower = lower;
        characters[code].upper = upper;
        count++;
    }
    if (!count)
        fail(&in, "no unconditional SpecialCasing records");
    close_input(&in);
}

static int visible_format(unsigned int c)
{
    return (c >= 0x600 && c <= 0x605) || c == 0xad || c == 0x6dd ||
           c == 0x70f || c == 0x890 || c == 0x891 || c == 0x8e2 ||
           c == 0x110bd || c == 0x110cd;
}

static int width(unsigned int c)
{
    int cat = characters[c].category;
    int east = characters[c].east_asian_width;

    if (c < 0x300 || visible_format(c))
        return 1;
    if (cat == MN || cat == ME || cat == CF ||
        (c >= 0x1160 && c <= 0x11ff) ||
        (c >= 0xd7b0 && c <= 0xd7ff && cat == LO))
        return 0;
    /* Missing UCD entries default to N. Explicit reserved W ranges are
     * retained; this reproduces the existing 15.1.0 tables without imposing
     * older Python versions' blanket F value for unassigned characters. */
    return east == 'W' || east == 'F' ? 2 : 1;
}

static int varies(unsigned int c)
{
    int cat = characters[c].category;

    return c >= 0x80 && !(cat >= LU && cat <= LO) &&
           (characters[c].east_asian_width == 'A' ||
            cat == MC || cat == CF || cat == CO ||
            (c >= 0x2630 && c <= 0x268f) ||
            (c >= 0x4dc0 && c <= 0x4dff) ||
            (c >= 0x1d300 && c <= 0x1d37f) ||
            (c >= 0x1f000 && c <= 0x1faff));
}

static void dump_ranges(const char *name, int kind)
{
    unsigned int c, first = 0;
    int active = 0;

    printf("static const UnicodeRange %s[] = {\n", name);
    for (c = 0; c <= LAST + 1; c++) {
        int matches = c <= LAST && (kind == 3 ? varies(c) : width(c) == kind);
        if (matches && !active) {
            first = c;
            active = 1;
        } else if (!matches && active) {
            printf("    { 0x%04x, 0x%04x },\n", first, c - 1);
            active = 0;
        }
    }
    fputs("};\n\n", stdout);
}

static void dump_case(const char *name, int upper)
{
    unsigned int c, first = 0, last = 0;
    int step = 1, delta = 0, active = 0;

    printf("static const CaseRange %s[] = {\n", name);
    for (c = 0x80; c <= LAST; c++) {
        unsigned int target = upper ? characters[c].upper : characters[c].lower;
        int difference = (int)target - (int)c;
        unsigned int gap = c - last;

        if (!difference)
            continue;
        if (active && difference == delta && gap <= 2 &&
            (first == last || gap == (unsigned int)step)) {
            last = c;
            step = (int)gap;
            continue;
        }
        if (active)
            printf("    { 0x%04x, 0x%04x, %d, %d },\n", first, last, step, delta);
        first = last = c;
        step = 1;
        delta = difference;
        active = 1;
    }
    if (active)
        printf("    { 0x%04x, 0x%04x, %d, %d },\n", first, last, step, delta);
    fputs("};\n\n", stdout);
}

static const char output_header[] =
    "#include \"qe.h\"\n"
    "\n"
    "typedef struct UnicodeRange {\n"
    "    unsigned int first, last;\n"
    "} UnicodeRange;\n"
    "\n"
    "typedef struct CaseRange {\n"
    "    unsigned int first, last;\n"
    "    int step, delta;\n"
    "} CaseRange;\n"
    "\n";

static const char output_functions[] =
    "#define COUNT(table) (sizeof(table) / sizeof((table)[0]))\n"
    "\n"
    "static int in_ranges(const UnicodeRange *table, int count, unsigned int c)\n"
    "{\n"
    "    int a, b, m;\n"
    "\n"
    "    a = 0;\n"
    "    b = count - 1;\n"
    "    while (a <= b) {\n"
    "        m = (a + b) / 2;\n"
    "        if (c < table[m].first)\n"
    "            b = m - 1;\n"
    "        else if (c > table[m].last)\n"
    "            a = m + 1;\n"
    "        else\n"
    "            return 1;\n"
    "    }\n"
    "    return 0;\n"
    "}\n"
    "\n"
    "static unsigned int convert_case(const CaseRange *table, int count,\n"
    "                                 unsigned int c)\n"
    "{\n"
    "    int a, b, m;\n"
    "\n"
    "    a = 0;\n"
    "    b = count - 1;\n"
    "    while (a <= b) {\n"
    "        m = (a + b) / 2;\n"
    "        if (c < table[m].first)\n"
    "            b = m - 1;\n"
    "        else if (c > table[m].last)\n"
    "            a = m + 1;\n"
    "        else if ((c - table[m].first) % table[m].step == 0)\n"
    "            return c + table[m].delta;\n"
    "        else\n"
    "            break;\n"
    "    }\n"
    "    return c;\n"
    "}\n"
    "\n"
    "/* Number of terminal columns of a char. It is 0 if the char is drawn\n"
    "   on the previous one. */\n"
    "int unicode_char_width(unsigned int c)\n"
    "{\n"
    "    if (c < 0x300)\n"
    "        return 1;\n"
    "    if (in_ranges(zero_width, COUNT(zero_width), c))\n"
    "        return 0;\n"
    "    return 1 + in_ranges(double_width, COUNT(double_width), c);\n"
    "}\n"
    "\n"
    "/* true if some terminals do not use unicode_char_width() columns */\n"
    "int unicode_width_varies(unsigned int c)\n"
    "{\n"
    "    return c >= 0x80 && in_ranges(variable_width, COUNT(variable_width), c);\n"
    "}\n"
    "\n"
    "unsigned int unicode_toupper(unsigned int c)\n"
    "{\n"
    "    if (c < 0x80)\n"
    "        return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c;\n"
    "    return convert_case(to_upper, COUNT(to_upper), c);\n"
    "}\n"
    "\n"
    "unsigned int unicode_tolower(unsigned int c)\n"
    "{\n"
    "    if (c < 0x80)\n"
    "        return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;\n"
    "    return convert_case(to_lower, COUNT(to_lower), c);\n"
    "}\n";

int main(int argc, char **argv)
{
    char version[VERSION_SIZE];
    unsigned int c;

    if (argc != 2) {
        fprintf(stderr, "usage: %s UCD_DIRECTORY > unicode_data.c\n", argv[0]);
        return EXIT_FAILURE;
    }
    for (c = 0; c <= LAST; c++)
        characters[c].upper = characters[c].lower = c;
    read_unicode_data(argv[1]);
    read_east_asian_width(argv[1], version);
    read_special_casing(argv[1], version);

    /* All input is checked before writing any output. */
    printf("/* Generated by tools/gen-unicode-data.c from Unicode %s: do not edit */\n",
           version);
    fputs(output_header, stdout);
    dump_ranges("zero_width", 0);
    dump_ranges("double_width", 2);
    dump_ranges("variable_width", 3);
    dump_case("to_upper", 1);
    dump_case("to_lower", 0);
    fputs(output_functions, stdout);
    if (fflush(stdout) == EOF || ferror(stdout))
        fail(NULL, "cannot write output: %s", strerror(errno));
    return EXIT_SUCCESS;
}
