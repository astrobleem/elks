/* Select a mouse source for an app using the standard ELKS mouse variables.
 * Serial and PS/2 stay on their native device drivers; no resident router. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char tty0[] = "MOUSE_PORT=/dev/ttyS0";
static char tty1[] = "MOUSE_PORT=/dev/ttyS1";
static char psaux[] = "MOUSE_PORT=/dev/psaux";
static char virtual_port[] = "MOUSE_PORT=/dev/vmouse";
static char ms[] = "MOUSE_TYPE=ms";
static char wheel[] = "MOUSE_TYPE=mswheel";
static char ps2[] = "MOUSE_TYPE=ps2";

int main(int argc, char **argv)
{
    const char *source;
    char *type, *port;

    if (argc < 3)
        goto usage;
    source = argv[1];
    if (!strcmp(source, "com1") || !strcmp(source, "com1-wheel")) {
        port = tty0;
        type = source[4] ? wheel : ms;
    } else if (!strcmp(source, "com2") || !strcmp(source, "com2-wheel")) {
        port = tty1;
        type = source[4] ? wheel : ms;
    } else if (!strcmp(source, "ps2")) {
        port = psaux;
        type = ps2;
    } else if (!strcmp(source, "picomem")) {
        port = virtual_port;
        type = wheel;
    } else if (!strcmp(source, "keys")) {
        port = virtual_port;
        type = ms;
    } else {
        goto usage;
    }
    if (putenv(port) || putenv(type)) {
        perror("vmouse-run: environment");
        return 1;
    }
    execvp(argv[2], argv + 2);
    perror(argv[2]);
    return 1;
usage:
    fputs("usage: vmouse-run {com1|com2|com1-wheel|com2-wheel|ps2|picomem|keys} command [args]\n",
          stderr);
    return 2;
}
