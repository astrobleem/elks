/* Integration test: an open virtual mouse must not pin the printer module. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <kmodchar.h>

static struct kmodchar_upload img;
static int ctl;

static void check(int ok, const char *step)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s (errno %d)\n", step, errno);
        exit(1);
    }
}
static int load(const char *name)
{
    int fd = open(name, O_RDONLY);
    check(fd >= 0, name);
    int n = read(fd, img.image, sizeof(img.image));
    check(n > KMODCHAR_HEADER_LEN && n < (int)sizeof(img.image),
          "module read");
    img.bytes = n;
    close(fd);
    return ioctl(ctl, KMODCHAR_LOAD, &img);
}
static int printer(const char *msg)
{
    int fd = open("/dev/lp0", O_WRONLY);
    check(fd >= 0, "printer open");
    check(write(fd, msg, strlen(msg)) == (int)strlen(msg), "printer output");
    return fd;
}
int main(int argc, char **argv)
{
    int mouse, lp, demo;
    char c;
    if (argc != 3)
        return 2;
    ctl = open("/dev/kmodctl", O_RDWR);
    check(ctl >= 0, "module control open");
    check(!load("/root/hello.kmc"), "load legacy demo");
    demo = open("/dev/kmoddemo", O_RDONLY);
    check(demo >= 0 && read(demo, &c, 1) == 1, "legacy demo read");
    close(demo);
    check(ioctl(ctl, KMODCHAR_UNLOAD, 0) == 0, "legacy unload");
    check(!load("/root/vmkeys.kmc"), "load keyboard mouse");
    mouse = open("/dev/vmouse", O_RDONLY);
    check(mouse >= 0, "mouse open on console");
    check(load("/root/vmkeys.kmc") < 0 && errno == EBUSY,
          "second mouse module refused");
    check(load(argv[2]) < 0 && errno == ENODEV, "unadvertised LPT refused");
    check(!load(argv[1]), "load matching LPT alongside open mouse");
    check(ioctl(ctl, KMODCHAR_UNLOAD, 0) < 0 && errno == EINVAL,
          "ambiguous unload refused");
    check(open("/dev/lp0", O_RDONLY) < 0 && errno == EACCES,
          "printer is write-only");
    lp = printer("ELKS two modules active\r\n\f");
    check(open("/dev/lp0", O_WRONLY) < 0 && errno == EBUSY,
          "printer already in use");
    check(ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_MOUSE) < 0 && errno == EBUSY,
          "open mouse pins mouse module");
    check(ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_DEVICE) < 0 && errno == EBUSY,
          "open printer pins printer module");
    close(lp);
    check(!ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_DEVICE),
          "printer unloads with mouse open");
    check(open("/dev/lp0", O_WRONLY) < 0 && errno == ENODEV,
          "printer absent after unload");
    check(!load(argv[1]), "reload printer with mouse still open");
    lp = printer("ELKS printer reloaded\r\n\f");
    close(mouse);
    check(!ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_MOUSE),
          "mouse unloads with printer open");
    check(open("/dev/vmouse", O_RDONLY) < 0 && errno == ENODEV,
          "mouse absent after unload");
    close(lp);
    check(!ioctl(ctl, KMODCHAR_UNLOAD, 0), "legacy unload of sole module");
    close(ctl);
    puts("MODPAIR PASS");
    return 0;
}
