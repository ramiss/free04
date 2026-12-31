# SPDX-License-Identifier: AGPL-3.0-or-later
# reads the metadata track of a DJI video (protobuf without a schema): python3 pb.py <video> <stream> <packet numbers ...>. Needs ffprobe
import struct,sys,subprocess
def vi(b,i):
    r=s=0
    while 1:
        c=b[i]; i+=1; r|=(c&127)<<s; s+=7
        if c<128: return r,i
def parse(b):
    i=0; o=[]
    while i<len(b):
        k,i=vi(b,i); f,w=k>>3,k&7
        if f==0: raise ValueError
        if w==0: v,i=vi(b,i)
        elif w==1: v=("d",struct.unpack("<d",b[i:i+8])[0]); i+=8
        elif w==5: v=("f",struct.unpack("<f",b[i:i+4])[0]); i+=4
        elif w==2:
            n,i=vi(b,i)
            if i+n>len(b): raise ValueError
            v=b[i:i+n]; i+=n
        else: raise ValueError
        o.append((f,v))
    return o
def dump(b,p="",out=None,lim=None):
    for f,v in parse(b):
        q=p+"."+str(f)
        if isinstance(v,bytes):
            try: x=parse(v) if v else None
            except Exception: x=None
            if x: dump(v,q)
            else: print(q,repr(v[:60]))
        else: print(q,v)
def packets(path,stream):
    r=subprocess.run(["ffprobe","-v","error","-select_streams",str(stream),"-show_entries","packet=size,pos","-of","csv=p=0",path],capture_output=True,text=True).stdout
    f=open(path,"rb")
    for l in r.split():
        a=l.split(","); f.seek(int(a[1])); yield f.read(int(a[0]))
if __name__=="__main__":
    k=packets(sys.argv[1],int(sys.argv[2])); want=set(map(int,sys.argv[3:]))
    for i,b in enumerate(k):
        if i in want: print("---",i,len(b)); dump(b)
        if i>=max(want): break
