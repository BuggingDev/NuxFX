// SPDX-License-Identifier: GPL-3.0-or-later
// Compare one preferences file in one pass. Only the existing shell writers
// make changes. Ambiguous, missing and unreadable settings take that path.
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int preferences_current(int argc, char **argv)
{
    if (argc < 4 || (argc - 1) % 3 || argc > 97) return 2;
    int fd = open(*argv, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return 1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 16 * 1024 * 1024) {
        close(fd);
        return 1;
    }
    FILE *f = fdopen(fd, "r");
    if (!f) { close(fd); return 1; }
    char *line = NULL;
    size_t cap = 0;
    ssize_t n;
    int found[32] = {0}, active[32] = {0}, result = 1;
    int rules = (argc - 1) / 3;
    while ((n = getline(&line, &cap, f)) > 0) {
        if (memchr(line, 0, n)) goto done;
        while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        if (!n) continue;
        if (line[0] == '[') {
            for (int i = 0; i < rules; i++)
                active[i] = !strcmp(line, argv[1 + 3*i]);
            continue;
        }
        for (int i = 0; i < rules; i++) {
            const char *section = argv[1 + 3*i], *key = argv[2 + 3*i], *val = argv[3 + 3*i];
            int db = !strcmp(section, "db") || !strcmp(section, "optional");
            if (!db && !active[i]) continue;
            size_t len = strlen(key);
            char *value;
            if (db) {
                if (strncmp(line, key, len) || line[len] != '\t') continue;
                value = line + len + 1;
                value[strcspn(value, "\t")] = 0;
            } else {
                if (strncmp(line, "\t\"", 2) || strncmp(line+2, key, len) ||
                    strncmp(line+2+len, "\" = ", 4)) continue;
                value = line+2+len+4;
            }
            if (found[i] || strcmp(value, val)) goto done;
            found[i] = 1;
        }
    }
    if (!feof(f) || ferror(f)) goto done;
    for (int i = 0; i < rules; i++)
        if (!found[i] && strcmp(argv[1 + 3*i], "optional")) goto done;
    result = 0;
done:
    free(line);
    fclose(f);
    return result;
}
