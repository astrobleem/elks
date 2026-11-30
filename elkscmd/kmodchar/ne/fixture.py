#!/usr/bin/env python3
"""Independent test-fixture formatter for two 8086 .o code sections."""
import io
from pathlib import Path
import struct
import subprocess

def words(*n):
    return struct.pack("<" + "H"*len(n), *n)

def names(items):
    return b"".join(bytes([len(s)])+s.encode()+words(o) for s,o in items)+b"\0"

def align(f,shift):
    n=(1<<shift)-1
    f.write(bytes((-f.tell())&n))

def dll(mod,code,initial,exports,movable,imports,rels,filename):
    base=128
    segtab=64
    resnames=80
    restbl=names([(mod,0)]+exports[:1])
    mref=resnames+len(restbl)
    imp=mref+len(imports)*2
    ref=bytearray()
    impnames=bytearray(b"\0")
    def counted(s):
        at=len(impnames)
        impnames.extend(bytes([len(s)])+s.encode())
        return at
    for module in imports:
        ref.extend(words(counted(module)))
    data=words(initial)
    records=[]
    for ty,fl,place,index,name in rels:
        target=counted(name) if isinstance(name,str) else name
        records.append(bytes([ty,fl])+words(place,index,target))
    entry=bytes([1,1,1])+words(0)
    if movable is not None:
        entry+=bytes([1,255,1,0xcd,0x3f,1])+words(movable)
    entry+=bytes(2)
    ent=imp+len(impnames)
    f=io.BytesIO()
    mz=bytearray(base)
    mz[:2]=b"MZ"
    mz[8:10]=words(4)
    mz[10:14]=words(16,16)
    mz[16:18]=words(0x100)
    mz[24:26]=words(64)
    mz[60:64]=struct.pack("<I",base)
    mz[64:69]=b"\xb8\x01\x4c\xcd\x21"
    f.write(mz)
    f.write(bytes(80))
    f.write(restbl+ref+impnames+entry)
    nr=names(exports[1:])
    nrwhere=f.tell()
    f.write(nr)
    align(f,4)
    codewhere=f.tell()
    f.write(code+words(len(records))+b"".join(records))
    align(f,4)
    datawhere=f.tell()
    f.write(data)
    h=bytearray(64)
    h[:4]=b"NE\x05\x01"
    for off,val in {4:ent,6:len(entry),12:0x8001,14:2,28:2,30:len(imports),
                    32:len(nr),34:segtab,36:resnames,38:resnames,40:mref,
                    42:imp,48:int(movable is not None),50:4}.items():
        h[off:off+2]=words(val)
    h[44:48]=struct.pack("<I", nrwhere)
    h[54]=2
    end=f.tell()
    f.seek(2)
    f.write(words(end%512,(end+511)//512))
    f.seek(base)
    f.write(h)
    f.write(words(codewhere>>4,len(code),0x140,len(code),
                  datawhere>>4,len(data),0x41,4))
    Path(filename).write_bytes(f.getvalue())

syms={}
for line in subprocess.check_output(["ia16-elf-nm","-n","fixture.o"],text=True).splitlines():
    addr, typ, name=line.split()
    syms[name]=int(addr,16)
dll("PROVIDER",Path("provider.bin").read_bytes(),7,[("ADD",1)],None,[],
    [(2,0,syms["provider_dseg"],2,0)],"provider.dll")
dll("CONSUMER",Path("consumer.bin").read_bytes(),5,[("RUN",1),("VIEW",2)],
    syms["consumer_view"],["PROVIDER","ELKS"],
    [(3,1,syms["consumer_ord"],1,1),(3,2,syms["consumer_name"],1,"ADD"),
     (3,2,syms["consumer_host"],2,"INC")],"consumer.dll")

# Known small fixtures for the native dependency transaction tests.
consumer=Path("consumer.dll").read_bytes()
assert consumer.count(b"PROVIDER")==1 and consumer.count(b"\x03ADD")==1
Path("necycle.dll").write_bytes(consumer.replace(b"PROVIDER",b"CONSUMER"))
Path("neroll.dll").write_bytes(consumer.replace(b"\x03ADD",b"\x03BAD"))

# Same loaded segments and exports; append a large unused disk tail.
Path("nepad.dll").write_bytes(Path("provider.dll").read_bytes()+bytes(4096))
