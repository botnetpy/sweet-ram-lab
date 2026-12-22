"""Check the compiled Mach-O routines independently of disassembler syntax."""
from pathlib import Path
from struct import unpack_from
import sys

def require(ok, problem):
    if not ok:
        raise ValueError(problem)

data=Path(sys.argv[1]).read_bytes()
magic,cpu,subtype,kind,count,length=unpack_from("<6I",data)
require((magic,cpu,subtype,kind)==(0xfeedfacf,0x100000c,0,1),"expected plain arm64 Mach-O object")
end=32+length
pos=32
symbols=None
text=None
index=0
for _ in range(count):
    cmd,size=unpack_from("<II",data,pos)
    require(size>=8 and pos+size<=end,"bad load command")
    if cmd==2:
        symbols=unpack_from("<4I",data,pos+8)
    if cmd==25:
        sections=unpack_from("<I",data,pos+64)[0]
        for j in range(sections):
            index+=1
            name,segment,base,n,offset,align,reloc,nrel=unpack_from("<16s16s2Q4I",data,pos+72+80*j)
            if name.rstrip(b"\0")==b"__text":
                require(text is None and segment.rstrip(b"\0")==b"__TEXT" and nrel==0,
                        "not self-contained")
                text=data[offset:offset+n]
                text_index=index
                text_base=base
    pos+=size
require(pos==end and text and symbols,"missing text or symbols")
start,count,strings,strlen=symbols
offsets={}
for i in range(count):
    ix,t,section,desc,value=unpack_from("<IBBHQ",data,start+i*16)
    if t & 0xe0 or not (t & 1):
        continue
    require(t==0xf and section==text_index,"unexpected imported or data symbol")
    stop=data.find(b"\0",strings+ix,strings+strlen)
    require(stop>=0,"invalid symbol")
    symbol=data[strings+ix:stop].decode("ascii")
    require(symbol not in offsets,"duplicate export")
    offsets[symbol]=value-text_base
require(set(offsets)==set(Path("exported.txt").read_text().splitlines()),"exports")
ret=bytes.fromhex("c0035fd6")
deny=bytes.fromhex("c0008052")+ret
zero=[bytes.fromhex(x)+ret for x in ("e0031f2a","e0031faa","00008052","000080d2")]
cursor=0
for name,offset in sorted(offsets.items(),key=lambda item:item[1]):
    require(offset==cursor,"non-contiguous code")
    if name.startswith("_sweet_ufs_"):
        choices=[deny]
    elif name in ("_sweet_log_position","_sweet_log_copy"):
        choices=zero
    else:
        choices=[ret]
    code=next((x for x in choices if text.startswith(x,offset)),None)
    require(code is not None,"unexpected instructions for "+name)
    cursor+=len(code)
require(cursor==len(text),"unreviewed trailing text")
print("Eight constant-return or no-op functions checked.",len(text),"text bytes.")
