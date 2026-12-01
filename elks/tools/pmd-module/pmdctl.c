/* ELKS command for the optional protected-mode PicoMEM HDD1 module. */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <pmdmodule.h>

static struct {
    struct pmd_selection selection;
    struct pmdmod_header header;
    unsigned char body[PMDMOD_MAX+1];
} mod;

static int positive(const char *s, int base, unsigned long *value)
{
    char *end;
    if (!(base == 10 ? isdigit((unsigned char)*s) :
                      isxdigit((unsigned char)*s))) return 0;
    errno = 0;
    *value = strtoul(s, &end, base);
    return !errno && !*end && *value;
}

int main(int argc, char **argv)
{
    unsigned int cmd;
    int f, n, boot;
    const char *path;
    void *arg = 0;
    if (argc == 2 && !strcmp(argv[1], "detach"))
        cmd = PMD_DATA_DETACH;
    else {
        if (argc == 3 && !strcmp(argv[1], "attach")) {
            cmd = PMD_DATA_ATTACH;
        } else if (argc == 3 && !strcmp(argv[1], "attach-scratch-rw")) {
            cmd = PMD_DATA_ATTACH_RW;
        } else if (argc == 6 && !strcmp(argv[1], "attach-rw")) {
            cmd = PMD_DATA_ATTACH_SELECTED;
            if (!positive(argv[3], 10, &mod.selection.first) ||
                !positive(argv[4], 10, &mod.selection.count) ||
                !positive(argv[5], 16, &mod.selection.serial)) {
                fputs("pmdctl: expected decimal start/count and hex FAT serial\n", stderr);
                return 2;
            }
        } else {
            fputs("usage: pmdctl attach FILE | detach\n"
                  "       pmdctl attach-rw FILE START COUNT SERIAL\n"
                  "       pmdctl attach-scratch-rw FILE\n", stderr);
            return 2;
        }
        path = argv[2];
        /* This is trusted kernel code, not a media or application format. */
        f = open(path, O_RDONLY);
        if (f < 0) { perror(path); return 1; }
        n = read(f, &mod.header, sizeof(mod.header) + sizeof(mod.body));
        close(f);
        if (n < 0) { perror(path); return 1; }
        if (n <= (int)sizeof(mod.header) ||
            mod.header.magic != PMDMOD_MAGIC ||
            mod.header.version != PMDMOD_VERSION ||
            mod.header.bytes > PMDMOD_MAX ||
            n != (int)(sizeof(mod.header) + mod.header.bytes)) {
            fputs("pmdctl: invalid PMD1 module\n", stderr);
            return 1;
        }
        arg = cmd == PMD_DATA_ATTACH_SELECTED ? (void *)&mod : (void *)&mod.header;
    }
    boot = open("/dev/cfa", O_RDONLY);
    if (boot < 0) { perror("/dev/cfa"); return 1; }
    if (ioctl(boot, cmd, arg) < 0) {
        perror(argv[1]);
        close(boot);
        return 1;
    }
    close(boot);
    puts(cmd == PMD_DATA_ATTACH_SELECTED ? "/dev/cfb1 attached selected read/write" :
         cmd == PMD_DATA_ATTACH_RW ? "/dev/cfb1 attached scratch read/write" :
         arg ? "/dev/cfb1 attached read-only" : "/dev/cfb1 detached");
    return 0;
}
