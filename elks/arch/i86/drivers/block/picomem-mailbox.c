#include "picomem-mailbox.h"

static pmd_lba PMD_FAR wire_pointer(unsigned int off)
{
    unsigned int low = pmd_get(off);
    unsigned int high = pmd_get(off + 2);
    low |= (unsigned int)pmd_get(off + 1) << 8;
    high |= (unsigned int)pmd_get(off + 3) << 8;
    return ((pmd_lba)high << 4) + low;
}

/* Use the board's INT 13h service, not the real-mode BIOS. Only the fixed
 * 512-byte transfer and EndCommand callbacks needed by HDD I/O are accepted.
 * An uncertain completion must never be retried automatically. */
int PMD_FAR pmd_mailbox(pmd_lba dpram, pmd_lba bounce, unsigned int slot,
                unsigned int cyl, unsigned int head, unsigned int sect,
                int write, unsigned char *buf, pmd_lba polls)
{
    unsigned int i, copied = 0;
    pmd_lba win = dpram + PMD_WINDOW;
    if (!buf || !polls || slot > 1 || (write && slot != 1) || cyl > 1023 ||
        head > 255 || !sect || sect > 63 || dpram < 0xc4000UL ||
        dpram > 0xef000UL || (dpram & 2047) || bounce < 0x500 ||
        bounce > 0x9fe00UL || pmd_get(0) != 0x12 || pmd_get(26) ||
        pmd_get(PMD_PC) || pmd_get(PMD_PM) || pmd_status()) return 0;
    for (i = 0x40; i < 0x52; i++) pmd_put(i, 0);
    pmd_put(0x40, 1);
    pmd_put(0x41, write ? 3 : 2);
    pmd_put(0x42, bounce & 15);
    pmd_put(0x44, sect | ((cyl >> 2) & 0xc0));
    pmd_put(0x45, cyl);
    pmd_put(0x46, 0x80 + slot);
    pmd_put(0x47, head);
    pmd_put(0x4c, (unsigned char)(bounce >> 4));
    pmd_put(0x4d, (unsigned char)(bounce >> 12));
    pmd_put(0x50, 3);  /* carry initially set, as for BIOS calls */
    pmd_put(PMD_PC, 1);
    pmd_issue();

    while (polls) {
        unsigned int cmd;
        polls--;
        if (pmd_get(PMD_PM) != 1) continue;
        cmd = pmd_get(PMD_COMMAND);
        pmd_put(PMD_PM, 0);
        pmd_put(PMD_PC, 2);
        if (cmd == 0) {
            pmd_put(PMD_PC, 0);
            while (polls) {
                polls--;
                if (!pmd_status())
                    return !(pmd_get(0x50) & 1) && !pmd_get(0x41) &&
                        /* Reads into Pico-backed RAM may finish directly. */
                        (!write || copied);
            }
            break;
        }
        if (cmd != 8 || copied ||
            wire_pointer(PMD_PARAM) != (write ? bounce : win) ||
            wire_pointer(PMD_PARAM + 4) != (write ? win : bounce)) break;
        pmd_copy(write, buf);
        copied = 1;
        pmd_put(PMD_PC, 3);
        while (polls) {
            polls--;
            if (pmd_get(PMD_PM) == 2) break;
        }
        if (!polls) break;
        pmd_put(PMD_PC, 1);
    }
    pmd_put(PMD_PC, 0x20); /* abandon only our in-flight command */
    return 0;
}
