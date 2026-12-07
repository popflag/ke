/* Check the development build in a temporary source copy; --x11 also tests X11.
 * cc -std=c99 -Wall -Wextra -Werror -O2 -o build/test-build tests/test-build.c
 */
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#define NOB_IMPLEMENTATION
#define NOB_UNSTRIP_PREFIX
#define NOB_NO_ECHO
#include "../vendor/nob.h"
#include <fnmatch.h>
#include <ftw.h>
#include <stdarg.h>

static char *temporary;
static Nob_String_Builder output;

static void fail(const char *format, ...)
{
    va_list args;
    fputs("test-build: ", stderr);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    exit(EXIT_FAILURE);
}

#define CHECK(condition, ...) do { if (!(condition)) fail(__VA_ARGS__); } while (0)
#define RUN(ok, ...) run_command(ok, (char *const[]){__VA_ARGS__, NULL})

static int remove_entry(const char *path, const struct stat *info,
                        int type, struct FTW *walk)
{
    (void)info;
    (void)type;
    (void)walk;
    return remove(path);
}

static void cleanup(void)
{
    if (temporary) {
        /* Leave the working directory before removing it. Never follow links. */
        if (chdir("/") < 0 || nftw(temporary, remove_entry, 32, FTW_DEPTH | FTW_PHYS) < 0)
            fprintf(stderr, "test-build: cannot remove %s: %s\n", temporary, strerror(errno));
        free(temporary);
    }
    nob_sb_free(output);
}

static bool contains(Nob_File_Paths names, const char *name)
{
    for (size_t i = 0; i < names.count; ++i)
        if (!strcmp(names.items[i], name)) return true;
    return false;
}

static bool ignored(const char *name)
{
    static const char *patterns[] = {
        ".", "..", ".git", ".pi", "build", "*.o", "*.a",
        "*.cmd", "*~", "nob", "nob.old", "qe",
    };
    for (size_t i = 0; i < NOB_ARRAY_LEN(patterns); ++i)
        if (fnmatch(patterns[i], name, 0) == 0) return true;
    return false;
}

static struct timespec modification_time(const struct stat *info)
{
#ifdef __APPLE__
    return info->st_mtimespec;
#else
    return info->st_mtim;
#endif
}

static void copy_tree(const char *source, const char *destination)
{
    struct stat info;
    CHECK(stat(source, &info) == 0, "stat %s: %s", source, strerror(errno));
    if (S_ISDIR(info.st_mode)) {
        CHECK(mkdir(destination, 0700) == 0, "mkdir %s: %s", destination, strerror(errno));
        Nob_File_Paths entries = {0};
        CHECK(nob_read_entire_dir(source, &entries), "cannot read %s", source);
        for (size_t i = 0; i < entries.count; ++i) {
            const char *name = entries.items[i];
            if (!ignored(name))
                copy_tree(nob_temp_sprintf("%s/%s", source, name),
                          nob_temp_sprintf("%s/%s", destination, name));
        }
        nob_da_free(entries);
    } else {
        CHECK(S_ISREG(info.st_mode), "unsupported source file: %s", source);
        CHECK(nob_copy_file(source, destination), "cannot copy %s", source);
    }
    CHECK(chmod(destination, info.st_mode & 0777) == 0,
          "chmod %s: %s", destination, strerror(errno));
    /* Like copytree/copy2, preserve mtimes rather than making every input new. */
    struct timespec times[2] = {{0, UTIME_OMIT}, modification_time(&info)};
    CHECK(utimensat(AT_FDCWD, destination, times, 0) == 0,
          "set mtime %s: %s", destination, strerror(errno));
}

static bool is_source_root(const char *path)
{
    return access(nob_temp_sprintf("%s/nob.c", path), R_OK) == 0 &&
           access(nob_temp_sprintf("%s/vendor/nob.h", path), R_OK) == 0;
}

static char *source_root(const char *program)
{
    /* __FILE__ works for absolute compiler input or invocation from the repo.
     * The executable path also permits running build/test-build from elsewhere. */
    const char *candidates[] = {__FILE__, program};
    for (size_t i = 0; i < NOB_ARRAY_LEN(candidates); ++i) {
        char *path = realpath(candidates[i], NULL);
        if (!path) continue;
        for (int parent = 0; parent < 2; ++parent) {
            char *slash = strrchr(path, '/');
            if (slash) slash[slash == path ? 1 : 0] = '\0';
        }
        if (is_source_root(path)) return path;
        free(path);
    }
    char *path = realpath(".", NULL);
    CHECK(path && is_source_root(path),
          "cannot locate source tree; run from the repo or compile into build/");
    return path;
}

/* Retain combined stdout/stderr until the next command, and print it on failure.
 * A temporary file avoids pipe buffer limits during a complete editor build. */
static const char *run_command(bool success, char *const argv[])
{
    FILE *log = tmpfile();
    CHECK(log, "tmpfile: %s", strerror(errno));
    pid_t child = fork();
    CHECK(child >= 0, "fork: %s", strerror(errno));
    if (child == 0) {
        int fd = fileno(log);
        if (dup2(fd, STDOUT_FILENO) < 0 || dup2(fd, STDERR_FILENO) < 0)
            _exit(127);
        if (fd > STDERR_FILENO) close(fd);
        execvp(argv[0], argv);
        dprintf(STDERR_FILENO, "exec %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    CHECK(waited == child, "waitpid: %s", strerror(errno));
    CHECK(fseek(log, 0, SEEK_SET) == 0, "rewind command output: %s", strerror(errno));
    output.count = 0;
    char buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), log)) != 0)
        nob_sb_append_buf(&output, buffer, count);
    CHECK(!ferror(log), "read command output: %s", strerror(errno));
    CHECK(fclose(log) == 0, "close command output: %s", strerror(errno));
    nob_sb_append_null(&output);
    if ((WIFEXITED(status) && WEXITSTATUS(status) == 0) != success) {
        fputs("test-build: command", stderr);
        for (size_t i = 0; argv[i]; ++i) fprintf(stderr, " <%s>", argv[i]);
        if (WIFEXITED(status)) fprintf(stderr, ": exit %d\n", WEXITSTATUS(status));
        else if (WIFSIGNALED(status)) fprintf(stderr, ": signal %d\n", WTERMSIG(status));
        fputs(output.items, stderr);
        fail("unexpected command result");
    }
    return output.items;
}

static bool exists(const char *path)
{
    struct stat info;
    if (stat(path, &info) == 0) return true;
    CHECK(errno == ENOENT, "stat %s: %s", path, strerror(errno));
    return false;
}

static bool is_file(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0 && S_ISREG(info.st_mode);
}

static struct timespec stamp(const char *path)
{
    struct stat info;
    CHECK(stat(path, &info) == 0, "stat %s: %s", path, strerror(errno));
    return modification_time(&info);
}

static int compare(struct timespec a, struct timespec b)
{
    if (a.tv_sec != b.tv_sec) return a.tv_sec > b.tv_sec ? 1 : -1;
    return (a.tv_nsec > b.tv_nsec) - (a.tv_nsec < b.tv_nsec);
}

static void touch(const char *path)
{
    CHECK(utimensat(AT_FDCWD, path, NULL, 0) == 0,
          "touch %s: %s", path, strerror(errno));
}

static void passed(const char *message)
{
    printf("ok %s\n", message);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    bool x11 = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--x11")) x11 = true;
        else fail("usage: %s [--x11]", argv[0]);
    }
    char *root = source_root(argv[0]);
    temporary = strdup("/tmp/qe-build-test-XXXXXX");
    CHECK(temporary, "out of memory");
    if (!mkdtemp(temporary)) {
        free(temporary);
        temporary = NULL;
        fail("mkdtemp: %s", strerror(errno));
    }
    CHECK(atexit(cleanup) == 0, "cannot register temporary directory cleanup");
    const char *work = nob_temp_sprintf("%s/src with spaces \"quoted\"", temporary);
    copy_tree(root, work);
    free(root);
    Nob_File_Paths original_names = {0};
    CHECK(nob_read_entire_dir(work, &original_names), "cannot list temporary source tree");
    CHECK(chdir(work) == 0, "chdir %s: %s", work, strerror(errno));
    CHECK(setenv("CC", "cc", 1) == 0, "setenv CC: %s", strerror(errno));

    RUN(true, "cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-O2", "-o", "nob", "nob.c");
    RUN(true, "./nob", "--help");
    RUN(false, "./nob", "--unknown");
    CHECK(!exists("build"), "help or invalid options started a build");
    RUN(true, "./nob");
    CHECK(is_file("qe") && !exists("qe_g"), "default build did not produce only qe");
    CHECK(!exists("config.h"), "generated configuration escaped build/");
    CHECK(!strstr(RUN(true, "./nob"), "CMD:"), "unchanged build ran commands");
    passed("default debug build and no-op rebuild");

    struct timespec qe_obj = stamp("build/obj/qe.o");
    struct timespec hex_obj = stamp("build/obj/hex.o");
    touch("hex.c");
    RUN(true, "./nob");
    CHECK(compare(stamp("build/obj/hex.o"), hex_obj) > 0, "source change was missed");
    CHECK(compare(stamp("build/obj/qe.o"), qe_obj) == 0, "unrelated source rebuilt");
    touch("cutils.h");
    RUN(true, "./nob");
    CHECK(compare(stamp("build/obj/qe.o"), qe_obj) > 0, "header change was missed");
    qe_obj = stamp("build/obj/qe.o");
    static const char version[] = "0.0-build-test\n";
    CHECK(nob_write_entire_file("VERSION", version, sizeof(version) - 1), "cannot write VERSION");
    RUN(true, "./nob");
    CHECK(compare(stamp("build/obj/qe.o"), qe_obj) > 0,
          "generated configuration change was missed");
    passed("source, header and generated configuration dependencies");

    Nob_String_Builder original = {0};
    CHECK(nob_read_entire_file("hex.c", &original), "cannot read hex.c");
    Nob_String_Builder broken = {0};
    nob_sb_append_buf(&broken, original.items, original.count);
    nob_sb_append_cstr(&broken, "\n#error deliberate build failure\n");
    CHECK(nob_write_entire_file("hex.c", broken.items, broken.count), "cannot break hex.c");
    RUN(false, "./nob");
    CHECK(nob_write_entire_file("hex.c", original.items, original.count), "cannot restore hex.c");
    nob_sb_free(broken);
    nob_sb_free(original);
    RUN(true, "./nob");
    CHECK(!strstr(RUN(true, "./nob"), "CMD:"), "recovered build ran commands");
    passed("recovery after compiler failure");

    qe_obj = stamp("build/obj/qe.o");
    RUN(true, "./nob", "--release");
    CHECK(compare(stamp("build/obj/qe.o"), qe_obj) > 0, "release build reused debug objects");
    CHECK(!strstr(RUN(true, "./nob", "--release"), "CMD:"), "unchanged release build ran commands");
    qe_obj = stamp("build/obj/qe.o");
    RUN(true, "./nob");
    CHECK(compare(stamp("build/obj/qe.o"), qe_obj) > 0, "default build reused optimized objects");
    CHECK(strstr(RUN(false, "./nob", "run", "--", "-h"), "QEmacs version 0.0-build-test"),
          "editor arguments were not forwarded");
    passed("debug/optimized mode switching and run argument forwarding");

    if (x11) {
        RUN(true, "./nob", "--x11");
        CHECK(is_file("build/obj/x11.o"), "X11 object is missing");
        CHECK(!strstr(RUN(true, "./nob", "--x11"), "CMD:"), "unchanged X11 build ran commands");
        RUN(true, "./nob");
        Nob_String_Builder modules = {0};
        CHECK(nob_read_entire_file("build/qe_modules.c", &modules), "cannot read generated modules");
        nob_sb_append_null(&modules);
        CHECK(!strstr(modules.items, "qe_module_x11_init"), "terminal build retained the X11 module");
        nob_sb_free(modules);
        passed("optional X11 backend and return to terminal build");
    }

    RUN(true, "./nob", "clean");
    CHECK(!exists("build") && !exists("qe"), "clean left build products behind");
    CHECK(exists("kmaps") && exists("ligatures"), "clean removed shipped resources");
    CHECK(exists("qe-doc.html"), "clean removed shipped documentation");
    RUN(true, "./nob");
    CHECK(!strstr(RUN(true, "./nob"), "CMD:"), "unchanged build after clean ran commands");
    Nob_File_Paths entries = {0};
    CHECK(nob_read_entire_dir(".", &entries), "cannot list root artifacts");
    for (size_t i = 0; i < entries.count; ++i) {
        const char *name = entries.items[i];
        CHECK(contains(original_names, name) || !strcmp(name, "build") ||
              !strcmp(name, "qe") || !strcmp(name, "nob") || !strcmp(name, "nob.old"),
              "unexpected root artifact: %s", name);
    }
    nob_da_free(entries);
    nob_da_free(original_names);
    passed("clean and rebuild");
    return 0;
}
