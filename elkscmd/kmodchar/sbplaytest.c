/* Check optional /dev/dsp playback and module lifetime through the user API. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linuxmt/audio.h>
#include <kmodchar.h>

static struct kmodchar_upload image;
static unsigned char wave[1024];

static void check(int ok, const char *label)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s (errno %d)\n", label, errno);
        exit(1);
    }
}

int main(int argc, char **argv)
{
    int ctl, fd, dsp, copy, n, i, j, k;
    __s32 rate;

    check(open("/dev/dsp", O_WRONLY) < 0 && errno == ENODEV, "before load");
    ctl = open("/dev/kmodctl", O_RDWR);
    fd = open("/root/sb220.kmc", O_RDONLY);
    check(ctl >= 0 && fd >= 0, "open kernel control and module");
    n = read(fd, image.image, sizeof(image.image));
    check(n > KMODCHAR_HEADER_LEN && n < (int)sizeof(image.image), "read module");
    image.bytes = n;
    close(fd);
    check(image.image[8] == KMOD_SB_ABI && image.image[9] == 0, "module ABI");
    image.image[8]--;
    check(ioctl(ctl, KMODCHAR_LOAD, &image) < 0 && errno == EINVAL,
          "reject old ABI");
    image.image[8]++;
    if (argc == 2 && !strcmp(argv[1], "absent")) {
        for (k = 0; k < 2; ++k) {
            check(ioctl(ctl, KMODCHAR_LOAD, &image) < 0 && errno == ENODEV,
                  "refuse missing DSP");
            check(open("/dev/dsp", O_WRONLY) < 0 && errno == ENODEV,
                  "no DSP endpoint after failed load");
            check(ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_SOUND) < 0 &&
                  errno == ENODEV, "slot empty after failed load");
        }
        close(ctl);
        puts("SBABSENT PASS");
        return 0;
    }
    for (k = 0; k < 2; ++k) {
        check(!ioctl(ctl, KMODCHAR_LOAD, &image), "load");
        dsp = open("/dev/dsp", O_WRONLY);
        check(dsp >= 0, "open DSP");
        rate = 8000;
        check(!ioctl(dsp, SNDCTL_DSP_SPEED, &rate) && rate == 8000, "sample rate");
        for (i = 0; i < (int)sizeof(wave); ++i)
            wave[i] = (i & (k ? 4 : 8)) ? 192 : 64;
        for (j = 0; j < 3; ++j)
            check(write(dsp, wave, sizeof(wave)) == sizeof(wave), "submit PCM");
        check(ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_SOUND) < 0 &&
              errno == EBUSY, "queued PCM pins module");
        copy = dup(dsp);
        check(copy >= 0 && !close(dsp), "duplicate DSP");
        check(ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_SOUND) < 0 &&
              errno == EBUSY, "duplicate pins module");
        check(!ioctl(copy, SNDCTL_DSP_SYNC, 0) && !close(copy), "drain and close");
        check(!ioctl(ctl, KMODCHAR_UNLOAD, KMOD_UNLOAD_SOUND), "unload");
        check(open("/dev/dsp", O_WRONLY) < 0 && errno == ENODEV, "after unload");
        printf("SBPLAY TONE %d DONE\n", k + 1);
    }
    close(ctl);
    puts("SBPLAY PASS");
    return 0;
}
