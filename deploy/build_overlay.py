#!/usr/bin/env python3
# Build a plain JFFS2 overlay image (little-endian, 4K erase) for the V833 overlay
# partition (0x80000). Lays out overlayfs upperdir/ + workdir/ with our files.
# JFFS2 crc = reflected CRC32 poly 0xEDB88320, seed 0, no inversion (verified).
# Node types: DIRENT=0xE001, INODE=0xE002 (verified vs stock 'upperdir' dirent).
import struct, os, sys
HERE=os.path.dirname(os.path.abspath(__file__))
ROOTDIR=os.path.join(HERE,"..","firmware","overlay")  # contains upperdir/...
TAB=[]
for n in range(256):
    c=n
    for _ in range(8): c=(c>>1)^0xEDB88320 if (c&1) else (c>>1)
    TAB.append(c)
def jcrc(b):
    c=0
    for x in b: c=(c>>8)^TAB[(c^x)&0xff]
    return c&0xffffffff
MAGIC=0x1985; DIRENT=0xE001; INODE=0xE002; DT_DIR=4; DT_REG=8
S_DIR=0x41ED; S_REG=0x81ED
def a4(b): return b+b"\x00"*((-len(b))&3)
def inode_node(ino,mode,data=b"",version=1,mtime=0):
    csize=len(data); dsize=len(data); isize=len(data); offset=0; totlen=68+csize
    hdr=struct.pack("<HHI",MAGIC,INODE,totlen); hdr+=struct.pack("<I",jcrc(hdr))
    fields=struct.pack("<IIIHHIIIII",ino,version,mode,0,0,isize,mtime,mtime,mtime,offset)
    fields+=struct.pack("<IIBBH",csize,dsize,0,0,0)
    head60=hdr+fields; assert len(head60)==60
    node=head60+struct.pack("<I",jcrc(data))+struct.pack("<I",jcrc(head60))+data
    return a4(node)
def dirent_node(pino,ino,name,dtype,version=1,mtime=0):
    name=name.encode(); nsize=len(name); totlen=40+nsize
    hdr=struct.pack("<HHI",MAGIC,DIRENT,totlen); hdr+=struct.pack("<I",jcrc(hdr))
    fields=struct.pack("<IIIIBBH",pino,version,ino,mtime,nsize,dtype,0)
    head32=hdr+fields; assert len(head32)==32
    node=head32+struct.pack("<I",jcrc(head32))+struct.pack("<I",jcrc(name))+name
    return a4(node)

# Walk firmware/overlay/ and build the jffs2 tree. Root of jffs2 = ino 1 = the
# overlay partition root (which contains upperdir/ and workdir/).
img=bytearray(); ino_counter=[1]
def newino(): ino_counter[0]+=1; return ino_counter[0]
def emit_dir(fs_path, jffs_ino):
    """emit children of directory fs_path (already has inode jffs_ino)."""
    global img
    for name in sorted(os.listdir(fs_path)):
        p=os.path.join(fs_path,name); cino=newino()
        if os.path.isdir(p):
            img+=dirent_node(jffs_ino,cino,name,DT_DIR)
            img+=inode_node(cino,S_DIR)
            emit_dir(p,cino)
        else:
            data=open(p,"rb").read()
            if len(data)>=4096: sys.exit("file %s too big for single node"%name)
            img+=dirent_node(jffs_ino,cino,name,DT_REG)
            img+=inode_node(cino,S_REG,data)

img+=inode_node(1,S_DIR)                 # root
# ensure workdir exists even if empty on disk
emit_dir(ROOTDIR,1)
# add workdir/ if not already present
have_workdir=os.path.isdir(os.path.join(ROOTDIR,"workdir"))
if not have_workdir:
    wino=newino(); img+=dirent_node(1,wino,"workdir",DT_DIR); img+=inode_node(wino,S_DIR)

PART=0x80000
if len(img)>PART: sys.exit("image too big: %d > %d"%(len(img),PART))
out=os.path.join(HERE,"overlay_diag.jffs2")
open(out,"wb").write(bytes(img)+b"\xff"*(PART-len(img)))
print("built %s: %d node bytes -> padded 0x%x"%(out,len(img),PART))
# list what we included
def show(fs_path,ind=""):
    for name in sorted(os.listdir(fs_path)):
        p=os.path.join(fs_path,name)
        print("  "+ind+name+("/" if os.path.isdir(p) else " (%d B)"%os.path.getsize(p)))
        if os.path.isdir(p): show(p,ind+"  ")
print("overlay tree:"); show(ROOTDIR)
