#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <kmodchar.h>

static struct kmodchar_upload image;
static int serial;
static void say(const char *m) { write(serial, m, strlen(m)); }

static void check(int yes, const char *name)
{
    if (yes)
        return;
    say("CALLBACK FAIL: ");
    say(name);
    say("\n");
    exit(1);
}

static void sequence(int ctl, const unsigned char *want)
{
    unsigned char b[4];
    int f = open("/dev/kmoddemo", O_RDONLY);
    check(f >= 0, "open");
    check(read(f, b, 1) == 1 && read(f, b + 1, 3) == 3 &&
        !memcmp(b, want, 4) && read(f, b, 1) == 0, "state and callback");
    check(ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_DEVICE) < 0 &&
        errno == EBUSY, "open pins state");
    check(close(f) == 0, "close");
}

int main(void)
{
    static const unsigned char first[] = {42, 85, 129, 174};
    static const unsigned char second[] = {216, 3, 47, 92};
    int file, ctl, n;
    serial = open("/dev/ttyS0", O_WRONLY | O_NOCTTY);
    if (serial < 0)
        return 2;
    ctl = open("/dev/kmodctl", O_RDWR);
    check(ctl >= 0, "control");
    file = open("/lib/kmod/native.kmc", O_RDONLY);
    check(file >= 0, "image");
    n = read(file, image.image, sizeof(image.image));
    check(n > KMODCHAR_HEADER_LEN && !close(file), "read image");
    image.bytes = n;
    image.image[8] ^= 0x80;
    check(ioctl(ctl, KMODCHAR_LOAD, &image) < 0 && errno == EINVAL, "version");
    image.image[8] ^= 0x80;
    check(!ioctl(ctl, KMODCHAR_LOAD, &image), "load");
    check(ioctl(ctl, KMODCHAR_LOAD, &image) < 0 && errno == EBUSY, "second load");
    sequence(ctl, first);
    sequence(ctl, second);
    check(!ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_DEVICE), "unload");
    check(open("/dev/kmoddemo", O_RDONLY) < 0 && errno == ENODEV, "absent");
    check(!ioctl(ctl, KMODCHAR_LOAD, &image), "reload");
    sequence(ctl, first);
    check(!ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_DEVICE), "unload again");
    say("CALLBACK PASS\n");
    return 0;
}
