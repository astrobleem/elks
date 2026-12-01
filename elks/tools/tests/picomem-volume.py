#!/usr/bin/env python3
"""Exercise the volume layer with regular disk-image copies; no device I/O."""
import ctypes as C
import io
import struct
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile
from contextlib import nullcontext

class Volume(C.Structure):
    _fields_ = [('first', C.c_uint32), ('count', C.c_uint32),
                ('partition_count', C.c_uint32), ('serial', C.c_uint32),
                ('reserved', C.c_uint), ('fat_sectors', C.c_uint),
                ('roots', C.c_uint), ('slot', C.c_ubyte),
                ('writable', C.c_ubyte), ('spc', C.c_ubyte)]

class Identity(C.Structure):
    _fields_ = [('first', C.c_uint32), ('count', C.c_uint32), ('serial', C.c_uint32)]

U8P = C.POINTER(C.c_ubyte)
IO = C.CFUNCTYPE(C.c_int, C.c_uint, C.c_uint32, C.c_int, U8P)
Buf = C.c_ubyte * 512

def fixture(slot):
    """Generate deterministic sector fixtures when no historical pair is supplied."""
    count = 8000 if slot else 62433
    image = bytearray(512 * (8064 if slot else 62496))
    bpb = 63 * 512
    marker = b'PicoMEM disposable data disk v01\0'
    if slot:
        image[:len(marker)] = marker
    image[450] = 6
    struct.pack_into('<II', image, 454, 63, count)
    image[510:512] = image[bpb+510:bpb+512] = b'\x55\xaa'
    struct.pack_into('<HBHBHHBH', image, bpb+11, 512, 1, 2, 2, 128,
                     count, 0xf8, 31 if slot else 245)
    struct.pack_into('<I', image, bpb+28, 63)
    image[bpb+38] = 0x29
    struct.pack_into('<I', image, bpb+39, 0x7b1da534)
    image[bpb+43:bpb+62] = b'PICOSCRATCHFAT16   '
    return bytes(image)

def run(archive=None):
    with tempfile.TemporaryDirectory() as tmp, (zipfile.ZipFile(archive) if archive else nullcontext()) as z:
        lib = Path(tmp)/'volume.so'
        source = Path(__file__).resolve().parents[2]/'arch/i86/drivers/block/picomem-volume.c'
        subprocess.run(['cc', '-DPMDISK_HOST', '-std=c89', '-pedantic', '-Wall',
                        '-Wextra', '-Werror', '-fPIC', '-shared', str(source), '-o', str(lib)], check=True)
        d = C.CDLL(str(lib))
        d.pmd_open.argtypes = [C.POINTER(Volume), C.c_uint, C.c_uint32, C.c_int, IO, U8P]
        d.pmd_select.argtypes = [C.POINTER(Volume), C.c_uint, C.c_uint32, C.POINTER(Identity), IO, U8P]
        d.pmd_bound_media.argtypes = [C.POINTER(Volume), IO, U8P]
        d.pmd_address.argtypes = [C.POINTER(Volume), C.c_uint32, C.c_uint, C.c_int, C.POINTER(C.c_uint32)]
        d.pmd_sector.argtypes = [C.POINTER(Volume), C.c_uint32, C.c_int, IO, U8P]
        d.pmd_close.argtypes = [C.POINTER(Volume)]
        d.pmd_close.restype = None
        tables = [z.read('PMMIRROR.IMG'), z.read('MIRDATA.IMG')] if z else [fixture(0), fixture(1)]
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
        c = len(calls)
        d.pmd_close(C.byref(v))
        d.pmd_close(C.byref(v))
        assert (v.first,v.count,v.slot,v.writable)==(0,0,0,0)
        assert not sector(0,0) and not sector(2,1) and len(calls)==c
        assert op(1,0) and sector(0,0) and not sector(2,1)
        assert op(1,1)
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
        # A non-scratch partition start, volume serial and FAT geometry.
        start, count, serial = 32, 7700, 0x41a53917
        ext = bytearray(8064*512)
        ext[450] = 0x0e
        struct.pack_into('<II', ext, 454, start, count)
        bpb = start*512
        ext[510:512] = ext[bpb+510:bpb+512] = b'\x55\xaa'
        struct.pack_into('<HBHBHHBH', ext, bpb+11, 512, 1, 1, 2, 256,
                         count, 0xf8, 32)
        struct.pack_into('<I', ext, bpb+28, start)
        ext[bpb+38] = 0x29
        struct.pack_into('<I', ext, bpb+39, serial)
        drives[1] = io.BytesIO(ext)
        assert op(1,1) and not v.writable

        def select(slot, identity):
            c = len(calls)
            ok = d.pmd_select(C.byref(v),slot,8064,C.byref(identity),io_fn,work)
            assert all(not wr for _,_,wr in calls[c:])
            return ok

        target = Identity(start,count,serial)
        assert not select(0,target) and not v.writable
        for bad in [Identity(start+1,count,serial), Identity(start,count-1,serial),
                    Identity(start,count,serial+1), Identity(start,count,0)]:
            assert not select(1,bad) and not v.count
        for pos,value in [(446,0x80),(462,1),(510,0),(bpb+16,1),(bpb+38,0)]:
            foreign=bytearray(ext); foreign[pos]=value
            drives[1]=io.BytesIO(foreign)
            assert not select(1,target) and not v.writable
        drives[1]=io.BytesIO(ext)
        assert select(1,target) and v.writable
        assert d.pmd_bound_media(C.byref(v),io_fn,work)
        assert not addr(0,1,1)[0]
        work[:] = b'Z'*512
        c=len(calls); assert sector(32,1)
        assert calls[c:] == [(1,start+32,1),(1,start+64,1)]
        assert drives[0].getvalue()==tables[0]
        c=len(calls); assert sector(64,1) and len(calls)==c
        changed=bytearray(drives[1].getvalue())
        changed[bpb+39]^=1
        drives[1]=io.BytesIO(changed)
        c=len(calls); assert not d.pmd_bound_media(C.byref(v),io_fn,work)
        assert len(calls)==c+2 and all(not wr for _,_,wr in calls[c:])
        drives[1]=io.BytesIO(ext)
        assert select(1,target)
        fail.append(start+63)
        work[:] = b'R'*512
        assert not sector(31,1) and not v.count
        fail.clear()
        assert drives[0].getvalue()==tables[0]
        print("PASS: selected HDD1 FAT16 geometry, wrong identity/slot/layout refusal, protected BPB, medium change detected, dynamic mirror writes")
        print("PASS: FAT16 image pair, detach/reprobe, read-only boot/foreign disks, bounds, 3-sector write/reopen/read, both FATs match after stale secondary writes, partial-mirror I/O-failure shutdown")
if __name__=='__main__':
    run(Path(sys.argv[1]) if len(sys.argv) > 1 else None)
