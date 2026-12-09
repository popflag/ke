/* POSIX terminal regressions. Build/run with ./nob test. */
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
typedef struct Bytes { const char *data; size_t size; } Bytes;
#define B(s) ((Bytes){(s), sizeof(s) - 1})
#define NONE ((Bytes){NULL, 0})
#define SAVE B("\030\023")
#define WRITE_FILE B("\030\027")
#define CODING B("\033xset-buffer-file-coding-system\r")
#define OVERWRITE B("\033[2~")
#define CHUNKS(...) .chunks = (Bytes[]){__VA_ARGS__}, \
                    .chunk_count = COUNT(((Bytes[]){__VA_ARGS__}))
typedef struct File { char *name; Bytes data; } File;
#define FILES(...) .files = (File[]){__VA_ARGS__}, \
                   .file_count = COUNT(((File[]){__VA_ARGS__}))
#define ARGS(...) .args = (const char *[]){__VA_ARGS__}, \
                  .arg_count = COUNT(((const char *[]){__VA_ARGS__}))
typedef struct Buffer { char *data; size_t size, capacity; } Buffer;
typedef struct Run {
    const Bytes *chunks;
    size_t chunk_count;
    const File *files;
    size_t file_count;
    const char **args;
    size_t arg_count;
    const char *lang;
    int wait_ms;
    bool no_file;
} Run;
typedef struct Result {
    bool alive;
    Buffer output;
    File *files;
    size_t file_count;
} Result;

static char qe[PATH_MAX];
static int failures, checks;
/* Test fixtures live until exit; run output and files are freed after each case. */
static void *fixtures[4096];
static size_t fixture_count;

static void die(const char *what)
{
    fprintf(stderr, "%s: %s\n", what, strerror(errno));
    exit(1);
}

static void *allocate(size_t size)
{
    void *p = malloc(size ? size : 1);
    if (!p) die("malloc");
    return p;
}

static void *fixture(size_t size)
{
    void *p = allocate(size);
    if (fixture_count == COUNT(fixtures)) {
        fprintf(stderr, "too many test fixtures\n");
        exit(1);
    }
    fixtures[fixture_count++] = p;
    return p;
}

static Bytes text(const char *s) { return (Bytes){s, strlen(s)}; }

static Bytes join(const Bytes *parts, size_t count)
{
    size_t size = 0, offset = 0;
    for (size_t i = 0; i < count; i++) size += parts[i].size;
    char *p = fixture(size + 1);
    for (size_t i = 0; i < count; i++) {
        if (parts[i].size) memcpy(p + offset, parts[i].data, parts[i].size);
        offset += parts[i].size;
    }
    p[size] = 0;
    return (Bytes){p, size};
}
#define JOIN(...) join((Bytes[]){__VA_ARGS__}, COUNT(((Bytes[]){__VA_ARGS__})))

static Bytes repeat(Bytes part, size_t count)
{
    char *p = fixture(part.size * count + 1);
    for (size_t i = 0; i < count; i++) memcpy(p + i * part.size, part.data, part.size);
    p[part.size * count] = 0;
    return (Bytes){p, part.size * count};
}

static void append(Buffer *b, const char *data, size_t size)
{
    if (b->size + size + 1 > b->capacity) {
        b->capacity = (b->size + size + 1) * 2;
        char *p = realloc(b->data, b->capacity);
        if (!p) die("realloc");
        b->data = p;
    }
    memcpy(b->data + b->size, data, size);
    b->size += size;
    b->data[b->size] = 0;
}

static bool equal(Bytes a, Bytes b)
{
    return a.data && b.data && a.size == b.size && !memcmp(a.data, b.data, a.size);
}

static bool contains(Bytes haystack, Bytes needle)
{
    for (size_t i = 0; needle.size <= haystack.size && i <= haystack.size - needle.size; i++)
        if (!memcmp(haystack.data + i, needle.data, needle.size)) return true;
    return false;
}

static bool ends_with(Bytes value, Bytes suffix)
{
    while (value.size && value.data[value.size - 1] != '\0' &&
           strchr(" \r\n\t\v\f", value.data[value.size - 1])) value.size--;
    return value.size >= suffix.size &&
           !memcmp(value.data + value.size - suffix.size, suffix.data, suffix.size);
}

static void check(const char *name, bool ok)
{
    printf("%-4s %s\n", ok ? "ok" : "FAIL", name);
    checks++;
    failures += !ok;
}

static void describe(Bytes data)
{
    fprintf(stderr, "  %zu bytes: ", data.size);
    for (size_t i = 0; i < data.size && i < 180; i++) {
        unsigned char c = (unsigned char)data.data[i];
        if (c >= 32 && c < 127) fputc(c, stderr);
        else fprintf(stderr, "\\x%02x", c);
    }
    fputc('\n', stderr);
}

static void write_all(int fd, Bytes data)
{
    while (data.size) {
        ssize_t n = write(fd, data.data, data.size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) die("write");
        data.data += n;
        data.size -= (size_t)n;
    }
}

static void path_join(char *out, size_t size, const char *dir, const char *name)
{
    int n = snprintf(out, size, "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= size) { errno = ENAMETOOLONG; die("path"); }
}

static void remove_tree(const char *path)
{
    struct stat st;
    if (lstat(path, &st)) die("lstat");
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(path);
        if (!dir) die("opendir");
        struct dirent *entry;
        while ((entry = readdir(dir))) {
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
            char child[PATH_MAX];
            path_join(child, sizeof(child), path, entry->d_name);
            remove_tree(child);
        }
        closedir(dir);
        if (rmdir(path)) die("rmdir");
    } else if (unlink(path)) die("unlink");
}

static int64_t milliseconds(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) die("clock_gettime");
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static bool write_pty(int fd, Bytes data)
{
    while (data.size) {
        ssize_t n = write(fd, data.data, data.size);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EIO) return false;
        if (n <= 0) die("pty write");
        data.data += n;
        data.size -= (size_t)n;
    }
    return true;
}

static void drain(int fd, Buffer *out, int delay)
{
    int64_t end = milliseconds() + delay;
    /* Recognize cursor queries even when split across reads. */
    static const char query[] = "\033[6n";
    size_t matched = 0;
    while (milliseconds() < end) {
        struct pollfd p = {fd, POLLIN, 0};
        int remain = (int)(end - milliseconds());
        if (remain <= 0) break;
        int ready = poll(&p, 1, remain > 50 ? 50 : remain);
        if (ready < 0) { if (errno == EINTR) continue; die("poll"); }
        if (!ready) continue;
        char data[65536];
        ssize_t n = read(fd, data, sizeof(data));
        if (n < 0) { if (errno == EINTR) continue; if (errno == EIO) return; die("pty read"); }
        if (!n) return;
        append(out, data, (size_t)n);
        for (ssize_t i = 0; i < n; i++) {
            if (data[i] == query[matched]) matched++;
            else matched = data[i] == query[0] ? 1 : 0;
            if (matched == sizeof(query) - 1) {
                if (!write_pty(fd, B("\033[24;80R"))) return;
                matched = 0;
            }
        }
    }
}

static Result run(Run spec)
{
    char cwd[] = "/tmp/qe-test-XXXXXX";
    if (!mkdtemp(cwd)) die("mkdtemp");
    for (size_t i = 0; i < spec.file_count; i++) {
        char path[PATH_MAX];
        path_join(path, sizeof(path), cwd, spec.files[i].name);
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd < 0) die("create fixture");
        write_all(fd, spec.files[i].data);
        if (close(fd)) die("close fixture");
    }
    int fd = posix_openpt(O_RDWR | O_NOCTTY);
    if (fd < 0 || grantpt(fd) || unlockpt(fd)) die("open pty");
    const char *slave_name = ptsname(fd);
    if (!slave_name) die("ptsname");
    char slave[PATH_MAX];
    snprintf(slave, sizeof(slave), "%s", slave_name);
    struct winsize size = {24, 80, 0, 0};
    if (ioctl(fd, TIOCSWINSZ, &size)) die("TIOCSWINSZ");
    pid_t pid = fork();
    if (pid < 0) die("fork");
    if (!pid) {
        if (setsid() < 0) die("setsid");
        int tty = open(slave, O_RDWR);
        if (tty < 0 || ioctl(tty, TIOCSCTTY, 0)) die("controlling tty");
        for (int i = 0; i < 3; i++) if (dup2(tty, i) < 0) die("dup2");
        if (tty > 2) close(tty);
        close(fd);
        if (chdir(cwd)) die("chdir");
        extern char **environ;
        for (size_t i = 0; environ[i];) {
            if (!strncmp(environ[i], "LC_", 3)) {
                char *key = strdup(environ[i]);
                if (!key) die("strdup");
                *strchr(key, '=') = 0;
                if (unsetenv(key)) die("unsetenv");
                free(key);
            } else i++;
        }
        unsetenv("DISPLAY");
        if (setenv("HOME", cwd, 1) || setenv("TERM", "xterm", 1) ||
            setenv("LANG", spec.lang ? spec.lang : "en_US.UTF-8", 1) ||
            setenv("SHELL", "/bin/bash", 1)) die("setenv");
        char **args = allocate((spec.arg_count + 5) * sizeof(*args));
        size_t count = 0;
        args[count++] = "qe";
        args[count++] = "-nw";
        if (spec.args) {
            for (size_t i = 0; i < spec.arg_count; i++) args[count++] = (char *)spec.args[i];
        } else if (!spec.no_file) args[count++] = "t.txt";
        args[count] = NULL;
        execv(qe, args);
        die("exec qe");
    }
    Result result = {0};
    drain(fd, &result.output, 800);
    for (size_t i = 0; i < spec.chunk_count; i++) {
        if (!write_pty(fd, spec.chunks[i])) break;
        drain(fd, &result.output, spec.wait_ms ? spec.wait_ms : 300);
    }
    int status;
    pid_t ended;
    do { ended = waitpid(pid, &status, WNOHANG); } while (ended < 0 && errno == EINTR);
    if (ended < 0) die("waitpid");
    result.alive = ended == 0;
    if (result.alive) {
        if (kill(pid, SIGKILL) && errno != ESRCH) die("kill");
        while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) die("waitpid");
    }
    close(fd);
    DIR *dir = opendir(cwd);
    if (!dir) die("opendir results");
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char path[PATH_MAX];
        struct stat st;
        path_join(path, sizeof(path), cwd, entry->d_name);
        if (stat(path, &st)) die("stat result");
        if (!S_ISREG(st.st_mode)) continue;
        Buffer content = {0};
        int input = open(path, O_RDONLY);
        if (input < 0) die("open result");
        char block[4096];
        ssize_t n;
        while ((n = read(input, block, sizeof(block))) != 0) {
            if (n < 0) { if (errno == EINTR) continue; die("read result"); }
            append(&content, block, (size_t)n);
        }
        close(input);
        if (!content.data) append(&content, "", 0);
        File *files = realloc(result.files, (result.file_count + 1) * sizeof(*files));
        if (!files) die("realloc results");
        result.files = files;
        char *name = strdup(entry->d_name);
        if (!name) die("strdup");
        result.files[result.file_count++] = (File){name, {content.data, content.size}};
    }
    closedir(dir);
    remove_tree(cwd);
    return result;
}

static Bytes output(Result r) { return (Bytes){r.output.data, r.output.size}; }

static Bytes saved(Result r, const char *name)
{
    for (size_t i = 0; i < r.file_count; i++)
        if (!strcmp(r.files[i].name, name)) return r.files[i].data;
    return NONE;
}

static void free_result(Result r)
{
    free(r.output.data);
    for (size_t i = 0; i < r.file_count; i++) {
        free(r.files[i].name);
        free((void *)r.files[i].data.data);
    }
    free(r.files);
}

static void check_edit(const char *name, Bytes initial, Run spec, Bytes expected)
{
    File file = {"t.txt", initial};
    Bytes *chunks = allocate((spec.chunk_count + 1) * sizeof(*chunks));
    if (spec.chunk_count) memcpy(chunks, spec.chunks, spec.chunk_count * sizeof(*chunks));
    chunks[spec.chunk_count++] = SAVE;
    spec.chunks = chunks;
    spec.files = initial.data ? &file : NULL;
    spec.file_count = initial.data ? 1 : 0;
    Result r = run(spec);
    Bytes got = saved(r, "t.txt");
    bool ok = r.alive && equal(got, expected);
    check(name, ok);
    if (!ok) { describe(got); fprintf(stderr, "  expected:\n"); describe(expected); }
    free_result(r);
    free(chunks);
}

/* A separate terminal model uses libc's Unicode widths, not qe's tables. */
typedef struct Cell { char text[64]; int fg, bg; } Cell;
typedef struct Screen { Cell cells[24][80]; int y, x; bool valid; } Screen;

static unsigned decode(Bytes text, size_t *offset, size_t *length)
{
    size_t start = (*offset)++;
    unsigned c = (unsigned char)text.data[start], value;
    unsigned count;
    if (c < 0x80) { *length = 1; return c; }
    if (c >= 0xc2 && c <= 0xdf) { count = 1; value = c & 31; }
    else if (c >= 0xe0 && c <= 0xef) { count = 2; value = c & 15; }
    else if (c >= 0xf0 && c <= 0xf4) { count = 3; value = c & 7; }
    else { *length = 1; return 0xfffd; }
    for (unsigned i = 0; i < count; i++) {
        if (*offset >= text.size || ((unsigned char)text.data[*offset] & 0xc0) != 0x80) {
            *offset = start + 1; *length = 1; return 0xfffd;
        }
        value = (value << 6) | ((unsigned char)text.data[(*offset)++] & 63);
    }
    if ((count == 1 && value < 0x80) || (count == 2 && value < 0x800) ||
        (count == 3 && value < 0x10000) || (value >= 0xd800 && value <= 0xdfff) ||
        value > 0x10ffff) { *offset = start + 1; *length = 1; return 0xfffd; }
    *length = *offset - start;
    return value;
}

static int cell_width(unsigned c, int variant)
{
    if (variant == 1 && (c == 0x201c || c == 0x201d || c == 0x2026)) return 2;
    if (variant == 2 && c == 0x1f600) return 1;
    if (variant == 3 && c == 0x2764) return 2;
    int width = wcwidth((wchar_t)c);
    return width < 0 ? 1 : width;
}

static Screen screen(Bytes data, int variant)
{
    Screen s = {.valid = true};
    int fg = -1, bg = -1;
    for (int y = 0; y < 24; y++) for (int x = 0; x < 80; x++) {
        strcpy(s.cells[y][x].text, " ");
        s.cells[y][x].fg = s.cells[y][x].bg = -1;
    }
    for (size_t i = 0; i < data.size;) {
        if (data.data[i] == '\033' && i + 1 < data.size && data.data[i + 1] == '[') {
            size_t end = i + 2;
            while (end < data.size && data.data[end] && strchr("0123456789;?", data.data[end])) end++;
            if (end < data.size && ((data.data[end] >= 'A' && data.data[end] <= 'Z') ||
                                    (data.data[end] >= 'a' && data.data[end] <= 'z'))) {
                int values[32] = {0};
                size_t count = 1;
                for (size_t j = i + 2; j < end; j++) {
                    if (data.data[j] == ';') { if (count < COUNT(values)) count++; }
                    else if (data.data[j] >= '0' && data.data[j] <= '9' && values[count - 1] < 10000)
                        values[count - 1] = values[count - 1] * 10 + data.data[j] - '0';
                }
                if (data.data[end] == 'H') {
                    s.y = values[0] ? values[0] - 1 : 0;
                    s.x = values[1] ? values[1] - 1 : 0;
                    if (s.y > 23) s.y = 23;
                    if (s.x > 79) s.x = 79;
                } else if (data.data[end] == 'm') {
                    for (size_t j = 0; j < count; j++) {
                        if (!values[j]) fg = bg = -1;
                        else if (values[j] >= 30 && values[j] <= 37) fg = values[j] - 30;
                        else if (values[j] >= 40 && values[j] <= 47) bg = values[j] - 40;
                    }
                }
                i = end + 1;
                continue;
            }
        }
        size_t start = i, length;
        unsigned c = decode(data, &i, &length);
        if (c < 32) continue;
        int width = cell_width(c, variant);
        if (!width) {
            int base = s.x > 0 ? s.x - 1 : 0;
            while (base > 0 && !s.cells[s.y][base].text[0]) base--;
            char *target = s.cells[s.y][base].text;
            size_t used = strlen(target);
            if (used + length >= sizeof(s.cells[0][0].text)) { s.valid = false; return s; }
            memcpy(target + used, data.data + start, length);
            target[used + length] = 0;
            continue;
        }
        if (s.x + width > 80) { s.valid = false; return s; }
        if (!s.cells[s.y][s.x].text[0] && s.x > 0) strcpy(s.cells[s.y][s.x - 1].text, " ");
        if (s.x + width < 80 && !s.cells[s.y][s.x + width].text[0])
            strcpy(s.cells[s.y][s.x + width].text, " ");
        for (int j = 0; j < width; j++) {
            Cell *cell = &s.cells[s.y][s.x + j];
            cell->text[0] = 0;
            cell->fg = fg; cell->bg = bg;
        }
        memcpy(s.cells[s.y][s.x].text, data.data + start, length);
        s.cells[s.y][s.x].text[length] = 0;
        s.x += width;
    }
    return s;
}

typedef struct Range { int row, start, end; } Range;
/* Check that exactly the cells in ranges are drawn with the fg/bg pair. */
static void check_colored(const char *kind, int fg, int bg, const char *name,
                          Bytes initial, Run spec, const Range *ranges, size_t range_count)
{
    File files[] = {{"t.txt", initial}, {"other", B("xyz\n")}};
    spec.files = files;
    spec.file_count = COUNT(files);
    Result r = run(spec);
    Screen s = screen(output(r), 0);
    bool ok = r.alive && s.valid;
    for (int y = 0; y < 24; y++) for (int x = 0; x < 80; x++) {
        bool expected = false;
        for (size_t i = 0; i < range_count; i++)
            if (ranges[i].row == y && ranges[i].start <= x && x < ranges[i].end) expected = true;
        bool colored = s.cells[y][x].fg == fg && s.cells[y][x].bg == bg;
        if (expected != colored) {
            if (ok) fprintf(stderr, "  %s differs at row %d column %d\n", kind, y, x);
            ok = false;
        }
    }
    char label[160];
    snprintf(label, sizeof(label), "%s: %s", kind, name);
    check(label, ok);
    free_result(r);
}

static void check_selection(const char *name, Bytes initial, Run spec,
                            const Range *ranges, size_t range_count)
{
    check_colored("selection", 7, 4, name, initial, spec, ranges, range_count);
}

static void check_isearch(const char *name, Bytes initial, Run spec,
                          const Range *ranges, size_t range_count)
{
    check_colored("isearch", 0, 3, name, initial, spec, ranges, range_count);
}

static void check_screen(const char *name, Bytes initial, Run spec,
                         const char **expected, size_t count, int cursor)
{
    Bytes *chunks = allocate((spec.chunk_count + 1) * sizeof(*chunks));
    chunks[0] = B("");
    if (spec.chunk_count) memcpy(chunks + 1, spec.chunks, spec.chunk_count * sizeof(*chunks));
    spec.chunks = chunks;
    spec.chunk_count++;
    File file = {"t.txt", initial};
    spec.files = &file;
    spec.file_count = 1;
    Result r = run(spec);
    Screen s = screen(output(r), 0);
    bool ok = s.valid && (cursor < 0 || (s.y == 0 && s.x == cursor));
    for (size_t i = 0; i < count; i++) if (strcmp(s.cells[0][i].text, expected[i])) ok = false;
    check(name, ok);
    if (!ok) {
        fprintf(stderr, "  cursor: %d,%d; first cells:", s.y, s.x);
        for (size_t i = 0; i < count; i++) fprintf(stderr, " [%s]", s.cells[0][i].text);
        fputc('\n', stderr);
    }
    free_result(r);
    free(chunks);
}
#define CELLS(...) (const char *[]){__VA_ARGS__}, COUNT(((const char *[]){__VA_ARGS__}))

static Result shell_buffer(Run spec)
{
    Bytes *chunks = allocate((spec.chunk_count + 4) * sizeof(*chunks));
    chunks[0] = B("\033xshell\r");
    chunks[1] = B("");
    if (spec.chunk_count) memcpy(chunks + 2, spec.chunks, spec.chunk_count * sizeof(*chunks));
    chunks[spec.chunk_count + 2] = WRITE_FILE;
    chunks[spec.chunk_count + 3] = B("saved\r");
    spec.chunk_count += 4;
    spec.chunks = chunks;
    spec.no_file = true;
    spec.wait_ms = 600;
    Result r = run(spec);
    free(chunks);
    return r;
}

static int mode_line_column(Bytes data, bool rendered)
{
    Screen s;
    char row[24][512];
    if (rendered) {
        s = screen(data, 0);
        if (!s.valid) return -1;
        for (int y = 0; y < 24; y++) {
            row[y][0] = 0;
            for (int x = 0; x < 80; x++) {
                if (strlen(row[y]) + strlen(s.cells[y][x].text) + 1 >= sizeof(row[y])) return -1;
                strcat(row[y], s.cells[y][x].text);
            }
        }
    }
    int found = -1;
    for (int y = 0; y < (rendered ? 24 : 1); y++) {
        Bytes line = rendered ? text(row[y]) : data;
        for (size_t i = 0; i < line.size; i++) {
            if (line.data[i] != 'L') continue;
            size_t j = i + 1;
            if (j == line.size || line.data[j] < '0' || line.data[j] > '9') continue;
            while (j < line.size && line.data[j] >= '0' && line.data[j] <= '9') j++;
            if (j + 3 >= line.size || memcmp(line.data + j, "--C", 3)) continue;
            j += 3;
            if (line.data[j] < '0' || line.data[j] > '9') continue;
            int value = 0;
            while (j < line.size && line.data[j] >= '0' && line.data[j] <= '9')
                value = value * 10 + line.data[j++] - '0';
            if (!rendered || (j + 1 < line.size && !memcmp(line.data + j, "--", 2))) found = value;
        }
    }
    return found;
}

static size_t char_count(Bytes data)
{
    size_t count = 0, i = 0, length;
    while (i < data.size) { decode(data, &i, &length); count++; }
    return count;
}

static void test_selection(void)
{
#define REGION B("\000"), B("\006\006")
    struct Selection {
        const char *name;
        Run spec;
        Range range;
    } cases[] = {
        {"inactive mark", {CHUNKS(B("\006\006"))}, {0, 0, 0}},
        {"empty region", {CHUNKS(B("\000"))}, {0, 0, 0}},
        {"forward", {CHUNKS(REGION)}, {0, 0, 2}},
        {"shrink", {CHUNKS(REGION, B("\002"))}, {0, 0, 1}},
        {"backward", {CHUNKS(B("\005"), B("\000"), B("\002\002"))}, {0, 4, 6}},
        {"cross mark", {CHUNKS(B("\006\006"), B("\000"), B("\002\002"), B("\006\006\006"))}, {0, 2, 3}},
        {"exchange endpoints", {CHUNKS(REGION, B("\030\030"), B("\006"))}, {0, 1, 2}},
        {"reset mark", {CHUNKS(REGION, B("\000"), B("\006"))}, {0, 2, 3}},
        {"cancel", {CHUNKS(REGION, B("\007"), B("\006"))}, {0, 0, 0}},
        {"copy ends highlight", {CHUNKS(REGION, B("\033w"), B("\006"))}, {0, 0, 0}},
        {"cut ends highlight", {CHUNKS(REGION, B("\027"), B("\006"))}, {0, 0, 0}},
        {"insert ends highlight", {CHUNKS(REGION, B("X"), B("\006"))}, {0, 0, 0}},
        {"delete ends highlight", {CHUNKS(REGION, B("\004"), B("\006"))}, {0, 0, 0}},
        {"backspace ends highlight", {CHUNKS(REGION, B("\177"), B("\006"))}, {0, 0, 0}},
        {"search ends highlight", {CHUNKS(REGION, B("\023"), B("d\r"), B("\006"))}, {0, 0, 0}},
        {"read-only edit keeps highlight", {CHUNKS(B("\030\021"), REGION, B("X"))}, {0, 0, 2}},
        {"switch buffer", {CHUNKS(REGION, B("\030\006"), B("other\r"), B("\006"))}, {0, 0, 0}},
        {"switch back", {CHUNKS(REGION, B("\030\006"), B("other\r"), B("\030b"), B("t.txt\r"), B("\006"))}, {0, 0, 0}},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        check_selection(cases[i].name, B("abcdef\n"), cases[i].spec, &cases[i].range, 1);
    Range multiline[] = {{0, 1, 3}, {1, 0, 2}}, wide[] = {{0, 1, 6}}, tab[] = {{0, 1, 8}};
    check_selection("multiline", B("abc\ndef\nghi\n"),
                    (Run){CHUNKS(B("\006"), B("\000"), B("\016"), B("\006"))}, multiline, COUNT(multiline));
    check_selection("wide and combining chars", B("a中é😀z"),
                    (Run){CHUNKS(B("\006"), B("\000"), B("\006\006\006"))}, wide, COUNT(wide));
    check_selection("tab", B("a\tb"), (Run){CHUNKS(B("\006"), B("\000"), B("\006"))}, tab, COUNT(tab));
    check_selection("edit from another window", B("abcdef\n"),
                    (Run){CHUNKS(REGION, B("\0302"), B("\030o"), B("X"))}, NULL, 0);
    check_selection("close a window then edit", B("abcdef\n"),
                    (Run){CHUNKS(REGION, B("\0302"), B("\030o"), B("\0300"), B("X"))}, NULL, 0);
    check_edit("copy active region and yank", B("abcdef\n"),
               (Run){CHUNKS(REGION, B("\033w"), B("\005"), B("\031"))}, B("abcdefab\n"));
    check_edit("cut active Unicode region and yank", B("a中é😀z\n"),
               (Run){CHUNKS(B("\006"), B("\000"), B("\006\006\006"), B("\027"), B("\005"), B("\031"))}, B("az中é😀\n"));
#undef REGION
}

static void test_isearch_highlight(void)
{
#define SEARCH B("\023"), B("bc")
    struct Highlight {
        const char *name;
        Run spec;
        Range range;
        size_t range_count;
    } cases[] = {
        {"current match", {CHUNKS(SEARCH)}, {0, 1, 3}, 1},
        {"next match", {CHUNKS(SEARCH, B("\023"))}, {0, 4, 6}, 1},
        {"backward", {CHUNKS(B("\005"), B("\022"), B("bc"))}, {0, 4, 6}, 1},
        {"shrink with backspace", {CHUNKS(SEARCH, B("\177"))}, {0, 1, 2}, 1},
        {"failing search", {CHUNKS(B("\023"), B("zz"))}, {0, 0, 0}, 0},
        {"return clears", {CHUNKS(SEARCH, B("\r"))}, {0, 0, 0}, 0},
        {"quit clears", {CHUNKS(SEARCH, B("\007"))}, {0, 0, 0}, 0},
        {"exit key clears", {CHUNKS(SEARCH, B("\006"))}, {0, 0, 0}, 0},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        check_isearch(cases[i].name, B("abcabc\n"), cases[i].spec,
                      &cases[i].range, cases[i].range_count);
    Range wide[] = {{0, 1, 4}};
    check_isearch("wide chars", B("a中b中\n"),
                  (Run){CHUNKS(B("\023"), B("中b"))}, wide, COUNT(wide));
#undef SEARCH
}

static void test_editing(void)
{
    Bytes input = B("中é😀"), old = B("已有\n");
    check_edit("new file", NONE, (Run){CHUNKS(input)}, input);
    check_edit("ascii file", B("abc\n"), (Run){CHUNKS(input)}, JOIN(input, B("abc\n")));
    check_edit("utf-8 file", old, (Run){CHUNKS(input)}, JOIN(input, old));
    Bytes single[32];
    for (size_t i = 0; i < input.size; i++) single[i] = (Bytes){input.data + i, 1};
    check_edit("one byte per write", old, (Run){.chunks = single, .chunk_count = input.size}, JOIN(input, old));
    check_edit("locale not installed", old, (Run){CHUNKS(input), .lang = "xx_YY.utf8@mod"}, JOIN(input, old));
    check_edit("backspace", old, (Run){CHUNKS(B("中文"), B("\177"))}, JOIN(B("中"), old));
    check_edit("truncated sequence keeps next chars", old, (Run){CHUNKS(B("\344"), B("abcd"))}, JOIN(B("�abcd"), old));
    check_edit("truncated sequence keeps escape keys", old,
               (Run){CHUNKS(B("\344\270"), B("\033[C"), B("x"))}, B("�已x有\n"));
    check_edit("keyboard macro", old,
               (Run){CHUNKS(B("\030("), B("中😀"), B("\030)"), B("\030e"))}, JOIN(B("中😀中😀"), old));
    check_edit("latin-1 file stays latin-1", B("\351t\351\n"), (Run){CHUNKS(B("é"))}, B("\351\351t\351\n"));
    check_edit("latin-1 file with a utf-8 like sequence", B("\351 \303\251\n"),
               (Run){CHUNKS(B("é"))}, B("\351\351 \303\251\n"));
    check_edit("latin-1 terminal", B("\351\n"),
               (Run){CHUNKS(B("\350")), .lang = "en_US.ISO-8859-1"}, B("\350\351\n"));

    Bytes ascii = JOIN(repeat(B("x"), 78), B("\n"));
    Bytes prefix = repeat(ascii, 60);
    struct Tail { const char *name; Bytes tail, expected; } tails[] = {
        {"stray byte", B("a\240"), B("a")},
        {"run of stray bytes", JOIN(B("a"), repeat(B("\240"), 8)), JOIN(B("a"), repeat(B("\240"), 7))},
        {"truncated char", B("a\344"), B("a")},
        {"valid char", B("a中"), B("a")},
    };
    for (size_t i = 0; i < COUNT(tails); i++) {
        char label[128];
        snprintf(label, sizeof(label), "backspace after %s", tails[i].name);
        check_edit(label, JOIN(prefix, tails[i].tail), (Run){CHUNKS(B("\033>"), B("\177"))}, JOIN(prefix, tails[i].expected));
    }
    Result r = run((Run){CHUNKS(B("\030\006"), B("中.txt\r"), B("x"), SAVE), .no_file = true});
    check("minibuffer file name", r.alive && equal(saved(r, "中.txt"), B("x")));
    free_result(r);
    check_edit("query replace", B("中a中\n"),
               (Run){CHUNKS(B("\033%"), B("中\r"), B("文\r"), B("!"))}, B("文a文\n"));
    check_edit("query replace in latin-1", B("\351a\351\n"),
               (Run){CHUNKS(B("\033%"), B("é\r"), B("è\r"), B("!"), B("\001"), B("x"))}, B("x\350a\350\n"));
    check_edit("query replace refuses unencodable chars", B("\351 a?b\n"),
               (Run){CHUNKS(B("\033%"), B("中\r"), B("z\r"), B("!"))}, B("!\351 a?b\n"));
    check_edit("query replace refuses an unencodable replacement", B("\351 a?b\n"),
               (Run){CHUNKS(B("\033%"), B("é\r"), B("中\r"), B("!"))}, B("!\351 a?b\n"));
    check_edit("query replace of a long string", JOIN(repeat(B("中"), 40), B("a")),
               (Run){CHUNKS(B("\033%"), JOIN(repeat(B("中"), 40), B("\r")), JOIN(repeat(B("文"), 40), B("\r")), B("!"))},
               JOIN(repeat(B("文"), 40), B("a")));
    check_edit("isearch folds the case of non ascii chars", B("xÉCOLE y\n"),
               (Run){CHUNKS(B("\023"), B("école"), B("\r"), B("!"))}, B("xÉCOLE! y\n"));
    check_edit("isearch smart case with non ascii chars", B("éa Éa\n"),
               (Run){CHUNKS(B("\023"), B("Éa"), B("\r"), B("!"))}, B("éa Éa!\n"));
    check_edit("isearch forward twice", B("中a中b中c"),
               (Run){CHUNKS(B("\023"), B("中"), B("\023"), B("\r"), B("!"))}, B("中a中!b中c"));
    check_edit("isearch backward twice", B("中a中b中c"),
               (Run){CHUNKS(B("\033>"), B("\022"), B("中"), B("\022"), B("\r"), B("!"))}, B("中a中!b中c"));
    check_edit("upcase word keeps invalid bytes", JOIN(prefix, B("caf\351 z")),
               (Run){CHUNKS(B("\033>"), B("\001"), B("\033u"))}, JOIN(prefix, B("CAF\351 z")));
    struct Invalid { const char *name; Bytes data; } invalid[] = {
        {"lone lead byte", B("\357")}, {"two of three", B("\357\277")},
        {"surrogate", B("\355\262\200")}, {"overlong", B("\300\257")},
        {"six bytes", B("\375\277\277\277\277\277")}, {"too big", B("\364\220\200\200")},
        {"replacement char", B("\357\277\275")},
    };
    for (size_t i = 0; i < COUNT(invalid); i++) {
        char label[128];
        snprintf(label, sizeof(label), "utf-8 round trip: %s", invalid[i].name);
        check_edit(label, JOIN(prefix, B("a"), invalid[i].data, B("z")),
                   (Run){CHUNKS(B("\033xconvert-buffer-file-coding-system\r"), B("8859-1\r"), CODING, B("utf-8\r"))},
                   JOIN(prefix, B("a"), i + 1 == COUNT(invalid) ? B("?") : invalid[i].data, B("z")));
    }
    check_edit("kill and yank keep invalid bytes", JOIN(prefix, B("\357\351\377")),
               (Run){CHUNKS(B("\033>"), B("\001"), B("\013"), B("\031"), B("\031"))},
               JOIN(prefix, repeat(B("\357\351\377"), 2)));
    r = run((Run){CHUNKS(B("\033>")), FILES({"t.txt", JOIN(prefix, B("a\351z"))})});
    check("display of invalid bytes", contains(output(r), B("a\\xe9z")));
    free_result(r);
    check_edit("query replace of an invalid byte", JOIN(prefix, B("a\351z\n")),
               (Run){CHUNKS(B("\033>"), B("\020"), B("\006"), B("\000"), B("\006"), B("\033w"), B("\033<"),
                             B("\033%"), B("\031\r"), B("!!\r"), B("!"))}, JOIN(prefix, B("a!!z\n")));
    check_edit("upcase non ascii word", B("éß中ж x\n"), (Run){CHUNKS(B("\033u"))}, B("Éß中Ж x\n"));
    check_edit("upcase latin-1 word", B("\351\377\265 x\n"), (Run){CHUNKS(B("\033u"))}, B("\311\377\265 x\n"));
    check_edit("short latin-1 file ending with a lead byte", B("caf\351"), (Run){CHUNKS(B("é"))}, B("\351caf\351"));
    check_edit("latin-1 char after the first 1024 bytes", JOIN(repeat(ascii, 20), B("\351")),
               (Run){CHUNKS(B("é"))}, JOIN(B("\351"), repeat(ascii, 20), B("\351")));
    check_edit("utf-8 file with an emoji", B("😀b"), (Run){CHUNKS(B("é"))}, B("é😀b"));
    for (size_t shift = 0; shift < 3; shift++) {
        Bytes data = JOIN(repeat(B("x"), shift), repeat(B("中"), 1500));
        char label[128];
        snprintf(label, sizeof(label), "detection window cuts a char (%zu)", shift);
        check_edit(label, data, (Run){CHUNKS(B("é"))}, JOIN(B("é"), data));
    }
    r = run((Run){CHUNKS(B("\013"), B("\030\006"), B("latin1\r"), B("\031"), SAVE),
                  FILES({"t.txt", B("é中\n")}, {"latin1", B("\350\n")})});
    check("yank converts to latin-1", r.alive && equal(saved(r, "latin1"), B("\351?\350\n")));
    free_result(r);
    r = run((Run){CHUNKS(B("\013"), B("\030\006"), B("utf8\r"), B("\031"), SAVE),
                  FILES({"t.txt", B("\351\n")}, {"utf8", old})});
    check("yank converts to utf-8", r.alive && equal(saved(r, "utf8"), JOIN(B("é"), old)));
    free_result(r);

    Bytes wide_line = repeat(B("中"), 5000);
    r = run((Run){CHUNKS(B("\033>")), FILES({"t.txt", wide_line}), .wait_ms = 500});
    int col = mode_line_column(output(r), false);
    check("column of a char split between pages", col == 5000);
    free_result(r);
    r = run((Run){CHUNKS(B("\033>"), CODING, B("8859-1\r"), B("\033<"), B("\033>")),
                  FILES({"t.txt", wide_line}), .wait_ms = 500});
    col = mode_line_column(output(r), false);
    check("column after a charset change", col == 15000);
    free_result(r);
    r = run((Run){CHUNKS(B("\030\006"), B("pre"), B("\t"), B("\t"), B("\033[B"), B("\r"), B("X"), SAVE),
                  .no_file = true, .wait_ms = 500,
                  FILES({"pre文件1", B("one\n")}, {"pre文件2", B("two\n")})});
    size_t count = 0;
    for (size_t i = 0; i < r.file_count; i++) {
        size_t n = strlen(r.files[i].name);
        if (n && r.files[i].name[n - 1] != '~') count++;
    }
    check("select a non ascii file name", r.alive && equal(saved(r, "pre文件2"), B("Xtwo\n")) && count == 2);
    free_result(r);
    r = run((Run){CHUNKS(B("\033xcompile\r"), B("\001\013printf '%s:2: error\\n' $(ls err*)\r"), B(""), B("\030\016"), B("X"), SAVE),
                  .no_file = true, .wait_ms = 800, FILES({"err文件", B("one\ntwo\n")})});
    check("next-error with a non ascii file name", r.alive && equal(saved(r, "err文件"), B("one\nXtwo\n")));
    free_result(r);
    Bytes long_text = repeat(B("中"), 80);
    r = run((Run){CHUNKS(B("\023"), long_text, B("\023")), FILES({"t.txt", JOIN(B("x"), long_text, B("\n"))}), .wait_ms = 800});
    check("80 wide chars in isearch", r.alive && !contains(output(r), B("Failing")));
    free_result(r);
}

static void test_display(void)
{
    Result r = run((Run){CHUNKS(B("\005")), FILES({"t.txt", B("《a》中\n")})});
    check("display", contains(output(r), B("《a》中")));
    Screen s = screen(output(r), 0);
    check("cursor after wide chars", s.valid && s.y == 0 && s.x == 7);
    free_result(r);
    check_screen("emoji cells", B("a😀b"), (Run){CHUNKS(B("\005"))}, CELLS("a", "😀", "", "b"), 4);
    check_screen("combining char cells", B("xéy"), (Run){CHUNKS(B("\005"))}, CELLS("x", "é", "y", " "), 3);
    check_screen("several combining chars", B("ẹ́z"), (Run){CHUNKS(B("\005"))}, CELLS("ẹ́", "z"), 2);
    check_screen("combining char on a wide char", B("中́b"), (Run){CHUNKS(B("\005"))}, CELLS("中́", "", "b"), 3);
    check_screen("combining char after a space", B("a ́b"), (Run){CHUNKS(B("\005"))}, CELLS("a", " ́", "b"), 3);
    check_screen("combining char at the start of a line", B("́a"), (Run){0}, CELLS("\\", "u", "0", "3", "0", "1", "a"), -1);
    check_screen("combining char after a tab", B("\t́a"), (Run){0},
                 CELLS(" ", " ", " ", " ", " ", " ", " ", " ", "\\", "u", "0", "3", "0", "1", "a"), -1);
    check_screen("too many combining chars", JOIN(B("e"), repeat(B("́"), 9), B("z")), (Run){0},
                 CELLS("é́́́́́́́", "\\", "u", "0", "3", "0", "1", "z"), -1);
    r = run((Run){CHUNKS(B("\030\rb")), FILES({"t.txt", B("אָב")})});
    s = screen(output(r), 0);
    check("right to left combining chars", s.valid && !strcmp(s.cells[0][77].text, " ") &&
          !strcmp(s.cells[0][78].text, "ב") && !strcmp(s.cells[0][79].text, "אָ"));
    free_result(r);
    check_screen("forward char skips combining chars", B("xéy"), (Run){CHUNKS(B("\006"), B("\006"))}, CELLS("x", "é", "y"), 2);
    check_screen("backward char skips combining chars", B("xéy"), (Run){CHUNKS(B("\005"), B("\002"), B("\002"))}, CELLS("x", "é", "y"), 1);
    check_screen("private use plane 16", B("\U00100000a"), (Run){0}, CELLS("\\", "U", "0", "0", "1", "0", "0", "0", "0", "0", "a"), -1);
    struct Width { const char *name; Bytes data; int variant; } widths[] = {
        {"ambiguous", B("“a”…b"), 1}, {"narrow emoji", B("😀b"), 2}, {"variation selector", B("❤️b"), 3},
    };
    for (size_t k = 0; k < COUNT(widths); k++) {
        Bytes data = widths[k].data;
        r = run((Run){CHUNKS(B("")), FILES({"t.txt", data})});
        s = screen(output(r), widths[k].variant);
        size_t i = 0, length;
        int expected = -1;
        while (i < data.size) expected += cell_width(decode(data, &i, &length), 0);
        char label[128];
        snprintf(label, sizeof(label), "resynchronization: %s", widths[k].name);
        check(label, s.valid && expected >= 0 && expected < 80 && !strcmp(s.cells[0][expected].text, "b"));
        free_result(r);
    }
    struct Wrap { const char *name; Bytes last; } wraps[] = {
        {"wide char", B("中")}, {"emoji", B("😀")}, {"cluster", B("中́")},
    };
    for (size_t i = 0; i < COUNT(wraps); i++) {
        r = run((Run){CHUNKS(B("")), FILES({"t.txt", JOIN(repeat(B("x"), 78), wraps[i].last, B("y"))})});
        s = screen(output(r), 0);
        char label[128];
        snprintf(label, sizeof(label), "wrap before a %s", wraps[i].name);
        check(label, s.valid && !strcmp(s.cells[0][77].text, "x") && !strcmp(s.cells[0][78].text, " ") &&
              equal(text(s.cells[1][0].text), wraps[i].last) && !strcmp(s.cells[1][1].text, "") && !strcmp(s.cells[1][2].text, "y"));
        free_result(r);
    }
    /* Overflow the editor's cluster table, then revisit the first page. */
    Buffer clusters = {0};
    size_t cluster_count = 0;
    for (unsigned n = 0x300; n < 0x304; n++) for (unsigned m = 0x300; m < 0x340; m++) {
        if (n == m) continue;
        for (char a = 'a'; a <= 'z'; a++) {
            if (cluster_count && cluster_count % 70 == 0) append(&clusters, "\n", 1);
            char cluster[] = {a, (char)(0xc0 | (m >> 6)), (char)(0x80 | (m & 63)),
                             (char)(0xc0 | (n >> 6)), (char)(0x80 | (n & 63))};
            append(&clusters, cluster, sizeof(cluster));
            cluster_count++;
        }
    }
    r = run((Run){CHUNKS(B("\033>"), B("\033<"), B("\033>"), B("\033<")),
                  FILES({"t.txt", ((Bytes){clusters.data, clusters.size})}), .wait_ms = 600});
    s = screen(output(r), 0);
    bool ok = s.valid;
    for (int y = 0; y < 20; y++) {
        Buffer line = {0};
        for (int x = 0; x < 70; x++) append(&line, s.cells[y][x].text, strlen(s.cells[y][x].text));
        if (!equal((Bytes){line.data, line.size}, (Bytes){clusters.data + y * 351, 350})) ok = false;
        free(line.data);
    }
    check("reuse of the cluster table", ok);
    free_result(r);
    free(clusters.data);
    Bytes cluster = JOIN(B("e"), repeat(B("́"), 8));
    Bytes zalgo = repeat(cluster, 400);
    r = run((Run){CHUNKS(B("\033>"), B("\002"), B("!"), SAVE), FILES({"t.txt", zalgo}), .wait_ms = 600});
    check("long line of clusters", r.alive && equal(saved(r, "t.txt"),
          JOIN(((Bytes){zalgo.data, zalgo.size - cluster.size}), B("!"), cluster)));
    free_result(r);
    check_edit("delete char with its combining chars", B("éx"), (Run){CHUNKS(B("\004"))}, B("x"));
    check_edit("backspace only deletes the combining char", B("éx"), (Run){CHUNKS(B("\006"), B("\177"))}, B("ex"));
    check_edit("overwrite a combined char", B("éxy"), (Run){CHUNKS(OVERWRITE, B("a"))}, B("axy"));
    check_edit("overwrite a wide char", B("中xy"), (Run){CHUNKS(OVERWRITE, B("a"))}, B("a xy"));
    check_edit("overwrite with a wide char", B("abc"), (Run){CHUNKS(OVERWRITE, B("中"))}, B("中c"));
    check_edit("combining char in overwrite mode", B("abc"), (Run){CHUNKS(OVERWRITE, B("é"))}, B("ébc"));
    r = run((Run){CHUNKS(B("")), ARGS("-charset", "8859-1", "t.txt"), FILES({"t.txt", B("é中\n")})});
    check("-charset 8859-1", contains(output(r), B("\351\\u4e2d")));
    free_result(r);
    r = run((Run){CHUNKS(B("")), ARGS("-charset", "utf-8", "t.txt"), FILES({"t.txt", B("中\n")}), .lang = "C"});
    check("-charset utf-8", contains(output(r), B("中")));
    free_result(r);
    r = run((Run){CHUNKS(B("")), ARGS("-charset", "cp1252", "t.txt")});
    check("-charset with an unsupported charset", !r.alive && contains(output(r), B("Unsupported terminal charset")));
    free_result(r);
}

static void test_shell(void)
{
    Result r = shell_buffer((Run){CHUNKS(B("printf %s '中é😀' > out.bin\r"))});
    check("shell input", r.alive && equal(saved(r, "out.bin"), B("中é😀")));
    free_result(r);
    r = shell_buffer((Run){CHUNKS(B("cat in.txt\r")), FILES({"in.txt", B("输出中文\n")})});
    check("shell output", r.alive && contains(saved(r, "saved"), B("\n输出中文\n")));
    free_result(r);
    r = shell_buffer((Run){CHUNKS(B("printf '<\\xe4'; sleep 0.2; printf '\\xb8\\xad>\\n'\r"), B(""))});
    check("shell output split between reads", r.alive && contains(saved(r, "saved"), B("\n<中>")));
    free_result(r);
    r = shell_buffer((Run){CHUNKS(B("echo ab中文"), B("\177"), B("\177"))});
    check("shell backspace at end of line", r.alive && ends_with(saved(r, "saved"), B("echo ab")));
    free_result(r);
    r = shell_buffer((Run){CHUNKS(B("echo 中文cd"), B("\033[D"), B("\033[D"), B("\177"))});
    check("shell backspace inside line", r.alive && ends_with(saved(r, "saved"), B("echo 中cd")));
    free_result(r);
    r = shell_buffer((Run){CHUNKS(B("echo cd"), B("\033[D"), B("\033[D"), B("中"))});
    check("shell insert inside line", r.alive && ends_with(saved(r, "saved"), B("echo 中cd")));
    free_result(r);
    struct ShellCase { const char *name; Bytes format, expected; } cases[] = {
        {"combining char", B("e\\xcc\\x81x"), B("éx")},
        {"overwrite a combined char", B("e\\xcc\\x81x\\rab"), B("ab")},
        {"backspace over an emoji", B("a\\xf0\\x9f\\x98\\x80\\b\\bz"), B("az ")},
        {"backspace over a combined char", B("ae\\xcc\\x81\\bz"), B("az")},
        {"write on the right half", B("\\xe4\\xb8\\xadx\\r\\x1b[Cz"), B(" zx")},
        {"write on the left half", B("\\xe4\\xb8\\xadx\\rz"), B("z x")},
        {"wide char over two halves", B("\\xe4\\xb8\\xad\\xe6\\x96\\x87x\\r\\x1b[C\\xe5\\xad\\x97"), B(" 字 x")},
        {"keep the cursor when colors change", B("\\xe4\\xb8\\xadx\\b\\b\\x1b[31mz\\x1b[m"), B(" zx")},
        {"cursor right, left and column", B("\\xe4\\xb8\\xadabc\\x1b[4D.\\x1b[2C!\\x1b[1Gz"), B("z.ab!")},
        {"erase from the right half", B("\\xe4\\xb8\\xadxy\\r\\x1b[C\\x1b[K."), B(" .")},
        {"delete half of a wide char", B("a\\xe4\\xb8\\xadxy\\r\\x1b[2P"), B(" xy")},
        {"insert in a wide char", B("\\xe4\\xb8\\xadx\\r\\x1b[C\\x1b[@."), B(" . x")},
        {"move after the end of line", B("a\\r\\x1b[4Gb"), B("a  b")},
        {"move into a tab", B("a\\tb\\r\\x1b[3Cz"), B("a  z    b")},
        {"write over a tab", B("a\\tb\\r\\x1b[Cz"), B("az      b")},
        {"backspace after column 80", JOIN(repeat(B("x"), 100), B("\\bz")), JOIN(repeat(B("x"), 99), B("z"))},
    };
    for (size_t i = 0; i < COUNT(cases); i++) {
        Bytes command = JOIN(B("printf '\\n"), cases[i].format, B("\\n'\r"));
        r = shell_buffer((Run){CHUNKS(command, B(""))});
        char label[128];
        snprintf(label, sizeof(label), "shell: %s", cases[i].name);
        bool ok = r.alive && contains(saved(r, "saved"), JOIN(B("\n"), cases[i].expected, B("\n")));
        check(label, ok);
        if (!ok) describe(saved(r, "saved"));
        free_result(r);
    }
    r = shell_buffer((Run){CHUNKS(B("printf 'X\\377\\344\\270Y\\n'\r"), B(""))});
    check("shell keeps invalid bytes", r.alive && contains(saved(r, "saved"), B("X\377\344\270Y\n")));
    free_result(r);
}

static void test_page_boundaries(void)
{
    check_edit("fill paragraph keeps non ascii chars", B("中文字符 文本 a😀b\n"),
               (Run){CHUNKS(B("\033q"))}, B("中文字符 文本 a😀b\n"));
    Bytes word = repeat(B("中文字符"), 4);
    check_edit("fill paragraph counts the columns of wide chars", JOIN(word, B(" "), word, B(" "), word, B("\n")),
               (Run){CHUNKS(B("\033q"))}, JOIN(word, B(" "), word, B("\n"), word, B("\n")));
    check_edit("private use chars are not keys", B("已有\n"), (Run){CHUNKS(B(""))}, B("已有\n"));
    check_edit("meta with a non ascii char", B("已有\n"), (Run){CHUNKS(B("\033中"), B("x"))}, B("x已有\n"));
    Bytes pad = repeat(JOIN(repeat(B("x"), 78), B("\n")), 51);
    for (size_t shift = 0; shift < 4; shift++) {
        Bytes tail = JOIN(repeat(B("y"), 4096 - pad.size - shift), B("中\200\344\270z"));
        Bytes data = JOIN(pad, tail);
        Result r = run((Run){CHUNKS(B("\033>")), FILES({"t.txt", data})});
        int got = mode_line_column(output(r), true);
        int want = (int)char_count(tail);
        char label[128];
        snprintf(label, sizeof(label), "column with invalid bytes (%zu)", shift);
        check(label, got == want);
        if (got != want) fprintf(stderr, "  got %d, expected %d\n", got, want);
        free_result(r);
        char position[32];
        snprintf(position, sizeof(position), "%zu\r", char_count(data) - 1);
        snprintf(label, sizeof(label), "goto char after invalid bytes (%zu)", shift);
        check_edit(label, data, (Run){CHUNKS(B("\033xgoto-char\r"), text(position), B("!"))},
                   JOIN(((Bytes){data.data, data.size - 1}), B("!z")));
    }
    Bytes tail = JOIN(repeat(B("y"), 4096 - pad.size - 2), B("\344\270Q\255z"));
    Result r = run((Run){CHUNKS(B("\023Q\r"), B("\177"), B("\005")), FILES({"t.txt", JOIN(pad, tail)})});
    check("column when a char is joined across pages", mode_line_column(output(r), true) == (int)char_count(tail) - 3);
    free_result(r);
}

int main(int argc, char **argv)
{
    if (argc > 2) { fprintf(stderr, "Usage: %s [path to qe]\n", argv[0]); return 1; }
    if (!realpath(argc > 1 ? argv[1] : "./qe", qe)) die("qe path");
    if (!setlocale(LC_CTYPE, "C.UTF-8") && !setlocale(LC_CTYPE, "en_US.UTF-8")) {
        fprintf(stderr, "terminal tests need a UTF-8 locale (C.UTF-8 or en_US.UTF-8)\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    test_selection();
    test_isearch_highlight();
    test_editing();
    test_display();
    test_shell();
    test_page_boundaries();
    for (size_t i = 0; i < fixture_count; i++) free(fixtures[i]);
    printf("%d check(s), %d failure(s)\n", checks, failures);
    return failures != 0;
}
