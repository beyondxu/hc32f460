"""Run the ARM binary with a synthetic clock. No physical timing claims."""
import sys
from struct import pack
from unicorn import *
from unicorn.arm_const import *
from elftools.elf.elffile import ELFFile

u = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
for base, size in [(0,0x80000),(0x1fff8000,0x30000),(0x40053000,0x2000),(0xe0000000,0x10000)]:
    u.mem_map(base,size)
with open(sys.argv[1],"rb") as f:
    elf=ELFFile(f)
    for s in elf.iter_sections():
        if s['sh_flags']&2 and s['sh_type']!='SHT_NOBITS' and s['sh_size']:
            u.mem_write(s['sh_addr'],s.data())
    sy={s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
for name in ('printf','puts'):
    u.mem_write(sy[name]&~1,b'\x70\x47')
def call(name,*args):
    u.reg_write(UC_ARM_REG_SP,0x20025500)
    u.reg_write(UC_ARM_REG_LR,0x70001)
    for i,v in enumerate(args):
        u.reg_write(UC_ARM_REG_R0+i,v)
    u.emu_start(sy[name]|1,0x70000,count=5000000)
    assert u.reg_read(UC_ARM_REG_PC)==0x70000,name
    return u.reg_read(UC_ARM_REG_R0)

g=0x40053800
def read(off):
    return int.from_bytes(u.mem_read(g+off,2),'little')
def write(off,v):
    u.mem_write(g+off,pack('<H',v))
def clock(u,access,a,size,value,_):
    global now,index
    now+=steps[index%2]
    index+=1
    u.mem_write(a,pack('<I',now))
def port(u,access,a,size,v,_):
    off=a-g
    if off in (8,10,24,26):
        p=off//16*16+4
        write(p,read(p)&~v if off&2 else read(p)|v)
    if off in (42,90):
        edges.append((off,v,read(4),read(20)))
u.hook_add(UC_HOOK_MEM_READ,clock,begin=0xe0001004,end=0xe0001007)
u.hook_add(UC_HOOK_MEM_WRITE,port,begin=g,end=g+95)
u.mem_write(sy['SystemCoreClock'],pack('<I',200000000))
edges=[]
for steps,ok in [((40,80),0),((30,70),0),((34,76),1),((35,76),0),((25,75),0),((20,80),1)]:
    now=index=0
    call('TPH_M0333N_Init')
    assert call('TPH_BoardReady')==ok,(steps,index)
# Inject synthetic duration proportional to the compiled delay at each entry.
# The first candidate is too short, the last too long for either profile.
def enter(u,pc,size,total):
    global steps
    steps=(18,total+22)
for name,addr in sy.items():
    if name.startswith(('normal_','spray_')) and name.split('_')[1].isdigit():
        total=int(name.split('_')[1])+(8 if name.startswith('spray_') else 0)
        u.hook_add(UC_HOOK_CODE,enter,total,begin=addr&~1,end=addr&~1)
u.ctl_flush_tb()
now=index=0
call('TPH_M0333N_Init')
assert call('TPH_BoardReady')==1
assert u.mem_read(sy['selected'],8)==pack('<II',sy['normal_60'],sy['spray_56'])
print('PASS timing gate and synthetic profile selection')
assert read(0x400)&0x8002==0x8000 and read(0x460)&2,(hex(read(0x400)),hex(read(0x460)))
u.mem_write(sy['s_bHeadPowered'],b'\1')
addr=bytes.fromhex('07 0B 13 0D 15 19 0E 16 26 1A 2A 32 1C 2C 4C 34 54 64 38 58 68 70 23 43 25')
def bits(d,pins):
    return sum(((d>>i)&1)<<p for i,p in enumerate(pins))
buf=0x20021000
for mode,first,n in [('OneColumn',0,25),('OneColumn_Prespray',0,25),('short',0,13),('short',13,12)]:
    for seed in range(64):
        edges.clear()
        write(4,0x8001)
        write(20,0x8260)
        col=bytes((seed+i)%64 for i in range(100))
        u.mem_write(buf,col)
        u.mem_write(sy['s_bHaveStopTime'],b'\0')
        if mode=='short':
            assert call('TPH_PreparePresprayShort',buf,first,n)
            assert call('TPH_FirePresprayShort',now,now+10000,buf+128)
        else:
            call('TPH_Fire'+mode,buf)
        expected=[]
        for r in range(n+2):
            a=addr[first+min(r,n-1)] if r<=n else 0
            for k,(off,v) in enumerate([(42,32768),(90,2),(90,1),(42,16384)]):
                d=col[(first+r)*4+k] if r<n else 0
                expected.append((off,v,0x8001|bits(d>>1,[2,1,10,8,3]),
                                 0x8260|bits(a,[2,10,1,12,14,13,0])|((d&1)<<8)))
        assert edges==expected,(mode,len(edges),edges[:4],expected[:4],edges[-4:])
    print('PASS',mode,first,n)
