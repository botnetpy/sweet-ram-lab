"""Interpret the entry object's narrow A64 instruction set with synthetic replies.

Read bytes as data only. There is no native execution, system register access,
firmware communication or memory model. Unknown encodings and edges fail.
"""
import os
from pathlib import Path
import struct
import sys


NAMES = ('pac_bootstrap','cpu_tunables','pac_switch','pac_enable_jop','pac_disable_jop')
MASK = (1 << 64)-1
UID = (0x5a4d6853,0xa64634bd,0x744e3497,0xf98cca0a)
THREAD, TOKEN, KEY = 0x123456789abcdef0,0x100000012,0x89abcdef01234567
REGS = {
    0xd5384240:'el', 0xd5380620:'isa', 0xd5380700:'mm',
    0xd53b0020:'ctr', 0xd5380000:'midr', 0xd53800a0:'mpidr',
    0xd5381000:'sctlr', 0xd5382040:'tcr', 0xd538d080:'thread',
}
DEFAULT = dict(el=4,isa=(1<<24)|(1<<4),mm=(1<<20)|2,ctr=(4<<16)|4,
               midr=0x51afdad1,mpidr=0x81000000,sctlr=0xc8002001,
               tcr=2<<32,thread=THREAD)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def parse(path):
    require(0 < path.stat().st_size <= 65536, 'Object size')
    data = path.read_bytes()
    magic,cpu,sub,kind,count,length = struct.unpack_from('<6I',data)
    require((magic,cpu,sub & 0xffffff,kind)==(0xfeedfacf,0x100000c,2,1),'ARM64e Mach-O required')
    at,end = 32,32+length
    code = sym = None
    for _ in range(count):
        cmd,size = struct.unpack_from('<II',data,at)
        require(size>=8 and at+size<=end<=len(data),'Command bounds')
        if cmd==0x19:
            require(code is None and size==152 and struct.unpack_from('<I',data,at+64)[0]==1,
                    'Expected only the entry section')
            sec,seg,base,n,off,_,_,nr = struct.unpack_from('<16s16sQQIIII',data,at+72)
            require((sec.rstrip(b'\0'),seg.rstrip(b'\0'),nr)==(b'__text',b'__TEXT',0)
                    and 0<n<=2048 and n%4==0,'Unexpected entry text or relocations')
            code = struct.unpack_from('<%dI'%(n//4),data,off)
        if cmd==2:
            require(sym is None and size==24,'Symbol command')
            sym = struct.unpack_from('<4I',data,at+8)
        at += size
    require(at==end and code and sym,'Incomplete Mach-O')
    start,count,strings,nstrings = sym
    labels = data[strings:strings+nstrings]
    entries = {}
    for i in range(count):
        ix,typ,sect,desc,va = struct.unpack_from('<IBBHQ',data,start+i*16)
        if not typ & 1:
            continue
        name = labels[ix:labels.index(b'\0',ix)].decode('ascii')
        require(typ==15 and sect==1 and not desc & 0xc0 and name not in entries and
                base<=va<base+n and (va-base)%4==0,'Nonlocal, weak or invalid symbol')
        entries[name]=(va-base)//4
    require(set(entries)=={'_sweet_vendor_'+v for v in NAMES},'Unexpected entry ABI')
    pcs = [entries['_sweet_vendor_'+v] for v in NAMES]
    require(pcs[0]==0 and pcs==sorted(set(pcs)) and all(code[i]==0xd503245f for i in pcs),
            'Expected ordered BTI entry points')
    return code,pcs


def displacement(word, shift, width):
    sign = 1<<(width-1)
    value = (word>>shift) & (2*sign-1)
    return (value^sign)-sign


def run(code, pcs, visited, index, initial, system, replies):
    x = list(initial)+[0]
    pc = pcs[index]
    flags = None
    calls = 0
    for _ in range(128):
        require(0<=pc<len(code) and (pc==pcs[index] or pc not in pcs),'Bad entry edge')
        visited.add(pc)
        op = code[pc]
        rd,rn,rm = op&31,(op>>5)&31,(op>>16)&31
        nxt = pc+1
        if op in (0xd503245f,0xd5033f9f,0xd5033fdf):  # hint, dsb sy, isb
            pass
        elif op==0xd65f03c0:
            return x,calls,'return'
        elif op==0xd4000002:  # HVC only consumes a scripted exchange
            require(calls<len(replies),'Unexpected firmware operation')
            request,response = replies[calls]
            require(tuple(x[:4])==request,'Incorrect register request')
            if x[0]!=0x8600ff01:
                require(code[pc-1]==0xd5033f9f and code[nxt]==0xd5033fdf,'Missing barriers')
            x[:4]=response
            calls += 1
            flags = None
        elif op & ~31 in REGS:
            x[rd] = system[REGS[op & ~31]]
        elif op & 0xffe0ffe0 == 0xaa0003e0:  # mov register
            x[rd]=x[rm]
        elif op & 0x7f800000 in (0x52800000,0x72800000):  # movz/movk
            shift = ((op>>21)&3)*16
            part = ((op>>5)&0xffff)<<shift
            keep = (x[rd] & ~(0xffff<<shift)) if op & (1<<29) else 0
            x[rd] = (part|keep) & (MASK if op>>31 else 0xffffffff)
        elif op & 0xffc00000 == 0xd3400000:
            low,high=(op>>16)&63,(op>>10)&63
            require(high>=low,'Unsupported bitfield wrap')
            x[rd]=(x[rn]>>low)&((1<<(high-low+1))-1)
        elif op & 0xfffffc00 == 0x92400c00:
            x[rd]=x[rn]&15
        elif op & 0xffc00000 == 0xd1000000:
            x[rd]=(x[rn]-((op>>10)&4095))&MASK
        elif op & 0xffc0001f == 0xf100001f:
            flags = (x[rn],(op>>10)&4095)
        elif op & 0x7fe0fc1f == 0x6b00001f:
            mask = MASK if op>>31 else 0xffffffff
            flags = (x[rn]&mask,x[rm]&mask)
        elif op & 0xff000010 == 0x54000000:
            require(flags is not None and op&15 in (1,8),'Unexpected condition')
            a,b = flags
            if (a!=b if op&15==1 else a>b):
                nxt = pc+displacement(op,5,19)
        elif op & 0xfe000000 == 0xb4000000:
            if bool(x[rd])==bool(op&(1<<24)):
                nxt = pc+displacement(op,5,19)
        elif op & 0x7f000000 == 0x36000000:
            bit = ((op>>31)<<5)|((op>>19)&31)
            if not x[rd] & (1<<bit):
                nxt = pc+displacement(op,5,14)
        elif op & 0xfc000000 == 0x14000000:
            nxt = pc+displacement(op,0,26)
            if nxt==pc:
                return x,calls,'stop'
        else:
            raise ValueError('Unrecognized instruction at word %d, %08x'%(pc,op))
        require(x[31]==0,'Unexpected register 31 write')
        pc=nxt
    raise ValueError('Entry instruction limit reached')


def verify(path):
    code,pcs=parse(path)
    visited=set()
    cases=0
    def check(i, stage='pass', patch=None, registers=None, bad=None):
        nonlocal cases
        cases += 1
        s = {**DEFAULT,**(patch or {})}
        initial=[0x1100000000+j for j in range(31)]
        initial[0],initial[1],initial[12],initial[14] = KEY,TOKEN,s['midr'],s['thread']
        for k,v in (registers or {}).items():
            initial[k]=v
        thread=s['thread']
        args = [(1,s['midr'],s['mpidr']), (s['midr'],s['sctlr'],s['tcr']),
                (thread,thread,1),(KEY,thread,1),(KEY,TOKEN,thread)][i]
        reply = [(0,1,127,TOKEN),(0,s['midr'],1,1),(0,thread,3,TOKEN),
                 (0,TOKEN,thread,1),(0,thread,1,0)][i]
        script=[]
        if i==0 and stage!='local':
            script.append(((0x8600ff01,0,0,0),bad if stage=='uid' else UID))
        if stage in ('pass','peer'):
            script.append(((0xc6005100+i,)+args,bad if stage=='peer' else reply))
        x,calls,flow = run(code,pcs,visited,i,initial,s,script)
        label = '%s case %d (%s)'%(NAMES[i],cases,stage)
        require(calls==len(script) and x[18:31]==initial[18:31],label+' call count or preserved registers')
        if i==2:
            require(x[:14]==initial[:14],label+' corrupted switch registers')
        if i<3:
            require(flow=='return' and x[(0,12,14)[i]]==int(stage!='pass'),label+' status')
        elif stage=='pass':
            require(flow=='return' and (i!=3 or x[0]==TOKEN),label+' saved state')
        else:
            require(flow=='stop',label+' denied operation returned')
        return reply

    for i in range(5):
        good = check(i)
        for k in range(4):
            changed=list(good)
            changed[k]=0 if good[k] else 1
            check(i,'peer',bad=tuple(changed))
        check(i,'peer',bad=(MASK,0,0,0))
    for k in range(4):
        wrong=list(UID)
        wrong[k]^=1
        check(0,'uid',bad=tuple(wrong))
    for el in (0,8,12):
        check(0,'local',dict(el=el))
    for shift in (4,24):
        for enc in range(256):
            if enc!=1:
                check(0,'local',dict(isa=(DEFAULT['isa'] & ~(255<<shift))|(enc<<shift)))
    for pa in range(16):
        for granule in range(16):
            valid = 2<=pa<=5 and granule in (1,2)
            check(0,'pass' if valid else 'local',dict(mm=pa|(granule<<20)))
    for line in range(16):
        if line!=4:
            check(0,'local',dict(ctr=(line<<16)|4))
    check(1,'local',dict(midr=0x41afdad1))
    check(1,'local',registers={12:DEFAULT['midr']^1})
    for bit in (0,13,27,30,31):
        check(1,'local',dict(sctlr=DEFAULT['sctlr']^(1<<bit)))
    for ips in range(8):
        if ips!=2:
            check(1,'local',dict(tcr=ips<<32))
    check(2,'local',registers={14:0})
    check(2,'local',registers={14:THREAD+1})
    check(3,'local',dict(thread=0))
    check(4,'local',dict(thread=0))
    check(4,'local',registers={1:0})
    require(visited==set(range(len(code))),'Untested entry instructions')
    print('SWEET interpreted',len(code),'ARM64e entry words across',cases,
          'synthetic register cases. No ARM execution or hardware authentication.')


if __name__=='__main__':
    if (os.environ.get('GITHUB_ACTIONS')!='true' or os.environ.get('RUNNER_OS')!='macOS'
            or os.uname().machine!='x86_64' or len(sys.argv)!=2):
        raise SystemExit('Temporary Intel macOS runner and one entry object required')
    verify(Path(sys.argv[1]))
