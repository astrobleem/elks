#!/usr/bin/env python3
"""Exercise the volume layer with regular disk-image copies; no device I/O."""
import argparse
import ctypes as C
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

class Volume(C.Structure):
    _fields_ = [('first', C.c_uint32), ('count', C.c_uint32),
                ('slot', C.c_ubyte), ('writable', C.c_ubyte)]

U8P = C.POINTER(C.c_ubyte)
IO = C.CFUNCTYPE(C.c_int, C.c_uint, C.c_uint32, C.c_int, U8P)
Buf = C.c_ubyte * 512

def run(archive):
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(archive) as z:
        lib = Path(tmp)/'volume.so'
        source = Path(__file__).resolve().parents[2]/'arch/i86/drivers/block/picomem-volume.c'
        subprocess.run(['cc', '-DPMDISK_HOST', '-std=c89', '-pedantic', '-Wall',
                        '-Wextra', '-Werror', '-fPIC', '-shared', str(source), '-o', str(lib)], check=True)
        d = C.CDLL(str(lib))
        d.pmd_open.argtypes = [C.POINTER(Volume), C.c_uint, C.c_uint32, C.c_int, IO, U8P]
        d.pmd_address.argtypes = [C.POINTER(Volume), C.c_uint32, C.c_uint, C.c_int, C.POINTER(C.c_uint32)]
        d.pmd_sector.argtypes = [C.POINTER(Volume), C.c_uint32, C.c_int, IO, U8P]
        tables = [z.read('PMMIRROR.IMG'), z.read('MIRDATA.IMG')]
        drives = [io.BytesIO(v) for v in tables]
        fail = []
        calls = []
        @IO
        def io_fn(slot, sector, writing, ptr):
            calls.append((slot, sector, writing))
            if sector in fail or -1 in fail or slot >= len(drives) or sector >= len(tables[slot])//512:
                return 0
            drives[slot].seek(512*sector)
            if writing:
                drives[slot].write(C.string_at(ptr, 512))
            else:
                C.memmove(ptr, drives[slot].read(512), 512)
            return 1
        v, work = Volume(), Buf()
        def op(slot, write, sectors=None):
            if sectors is None: sectors = len(tables[slot])//512
            return d.pmd_open(C.byref(v),slot,sectors,write,io_fn,work)
        def sector(lba,write):
            return d.pmd_sector(C.byref(v),lba,write,io_fn,work)
        def addr(lba,count,write):
            out=C.c_uint32(0xdeadbeef)
            ok=d.pmd_address(C.byref(v),lba,count,write,C.byref(out))
            if not ok: assert out.value==0xdeadbeef
            return bool(ok),out.value

        assert op(0,1) and not v.writable and (v.first,v.count)==(63,62433)
        assert not sector(1,1) and sector(0,0)
        assert op(1,0) and not v.writable and not sector(1,1)
        assert op(1,1) and v.writable and (v.first,v.count)==(63,8000)
        assert addr(7998,2,1)==(True,8061)
        for l,n in [(8000,1),(7999,2),(0xffffffff,2),(7999,0xffff),(4,0)]:
            assert not addr(l,n,1)[0]
        c = len(calls)
        assert not sector(0,1) and not sector(1,1) and not sector(8000,1) and len(calls)==c
        # Touch nonmetadata, sacrificial sectors only. Verify byte range and
        # isolation of both images, then discard the copies.
        start = 7967
        ref = bytearray(tables[1])
        for k in range(3):
            value = bytes(((k*3 + i) & 255) for i in range(512))
            work[:] = value; assert sector(start+k,1)
            at=(v.first+start+k)*512; ref[at:at+512] = value
        assert drives[0].getvalue()==tables[0] and drives[1].getvalue()==ref
        drives[1]=io.BytesIO(drives[1].getvalue())
        assert op(1,1)
        for k in range(3):
            assert sector(start+k,0) and bytes(work)==bytes(((k*3+i)&255) for i in range(512))
        # Old ELKS may flush an older FAT2 cache block after updating FAT1.
        # Change first, middle, and last sectors of both FATs on disposable
        # copies, then check the entirety of both disks after reopening.
        for k in (0,15,30):
            data = bytes((i+k+7) & 255 for i in range(512))
            work[:] = data
            assert sector(2+k,1)
            for rel in (2+k,33+k):
                at=(v.first+rel)*512; ref[at:at+512]=data
            work[:] = bytes([0x5a])*512
            c=len(calls)
            assert sector(33+k,1) and len(calls)==c
        drives[1]=io.BytesIO(drives[1].getvalue())
        assert op(1,1) and drives[0].getvalue()==tables[0] and drives[1].getvalue()==ref
        for k in range(31):
            assert sector(2+k,0); data=bytes(work)
            assert sector(33+k,0) and bytes(work)==data
        fail.append(v.first+33)
        assert not sector(2,1) and not v.count
        fail.clear()
        assert op(1,1)
        # Absent I/O/failed command closes the volume and cannot be retried.
        fail.append(-1); assert not sector(7967,1)
        c=len(calls); assert not sector(1,0) and len(calls)==c
        fail.clear()
        for offset, write_expected, mounts in [
            (0,False,True),(63*512+39,False,True),(63*512+43,False,True),
            (510,False,False),(63*512+510,False,False),
            (63*512+11,False,False),(63*512+28,False,False)]:
            changed=bytearray(tables[1]); changed[offset]^=1
            drives[1]=io.BytesIO(changed)
            assert bool(op(1,1))==mounts and bool(v.writable)==write_expected
            assert not sector(100,1)
        drives[1]=io.BytesIO(tables[1])
        assert not op(1,1,8062) and not sector(1,1)
        print("PASS: hardware-test image pair, FAT16 probe, read-only boot/foreign disks, bounds, 3-sector write/reopen/read, both FATs match after stale secondary writes, partial-mirror I/O-failure shutdown")
if __name__=='__main__':
    run(Path(sys.argv[1]))
