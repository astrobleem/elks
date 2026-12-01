#!/usr/bin/env python3
"""Developer tool: wrap a cfa-enabled PM RAM-root kernel in the old test fixture."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import zipfile

def build(kernel, archive, output, mcopy):
    if output.exists():
        raise FileExistsError(output)
    kernel = kernel.read_bytes()
    root_at, root_size = 0x35000, 256*1024  # BIOS FAT loader starts at 0000:1000
    if not 2048 < len(kernel) <= root_at:
        raise ValueError("kernel does not fit below the protected-mode RAM root")
    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        boot = tmp / "PMFIX1.IMG"
        with zipfile.ZipFile(archive) as z:
            boot.write_bytes(z.read("PMMIRROR.IMG"))
            scratch = z.read("MIRDATA.IMG")
        if len(scratch)!=8064*512 or not scratch.startswith(b'PicoMEM disposable data disk v01\0'):
            raise ValueError("wrong scratch fixture")
        def copy(fs, src, dst):
            subprocess.run([mcopy, "-o", "-i", str(fs), str(src), str(dst)], check=True)
        fat = str(boot) + "@@32256"
        old = tmp/"old"; copy(fat, "::LINUX", old)
        original = old.read_bytes()
        root = tmp/"root"
        if len(original)!=root_at+root_size or original[root_at+510:root_at+512]!=b'\x55\xaa':
            raise ValueError("old 256K RAM root not at expected position")
        root.write_bytes(original[root_at:])
        rc = tmp/"rc.sys"
        rc.write_text("#!/bin/sh\nPATH=/bin\nexport PATH\n"
                      "echo PicoMEM protected-mode storage test\n"
                      "echo First run: pdata write\n"
                      "echo After power off and reboot: pdata\n"
                      "exec /bin/sh -i </dev/tty1 >/dev/tty1 2>&1\n")
        copy(root,rc,"::etc/rc.sys")
        new = tmp/"linux"
        new.write_bytes(kernel.ljust(root_at,b'\0')+root.read_bytes())
        opts = tmp/"bootopts"; copy(fat,"::BOOTOPTS",opts)
        options = opts.read_bytes().splitlines()
        if b'disable=cfa' not in options: raise ValueError("unexpected old boot options")
        opts.write_bytes(b'\n'.join(v for v in options if v!=b'disable=cfa')+b'\n')
        copy(fat,new,"::LINUX"); copy(fat,opts,"::BOOTOPTS")
        check=tmp/'readback'; copy(fat,"::LINUX",check)
        if check.read_bytes()!=new.read_bytes(): raise ValueError("kernel readback differs")
        with zipfile.ZipFile(output,'x',zipfile.ZIP_DEFLATED) as z:
            z.write(boot, boot.name)
            z.writestr('PMDAT1.IMG', scratch)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('kernel','archive','output'): p.add_argument(key,type=Path)
    p.add_argument('--mcopy',default='mcopy')
    a=p.parse_args(); build(a.kernel,a.archive,a.output,a.mcopy)
