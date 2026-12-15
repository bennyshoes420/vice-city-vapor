# CityHash64 (v1.1) in pure python: a port of Google's CityHash (https://github.com/google/cityhash, MIT,
# Copyright (c) 2011 Google, Inc.)
M=(1<<64)-1
k0=0xc3a5c85c97cb3127; k1=0xb492b66fbe98f273; k2=0x9ae16a3b2f90404f
def f64(s,i): return int.from_bytes(s[i:i+8],'little')
def f32(s,i): return int.from_bytes(s[i:i+4],'little')
def rot(v,s): return v if s==0 else ((v>>s)|(v<<(64-s)))&M
def smix(v): return v^(v>>47)
def hl16(u,v,mul):
    a=((u^v)*mul)&M; a^=a>>47; b=((v^a)*mul)&M; b^=b>>47; return (b*mul)&M
def hl16k(u,v): return hl16(u,v,0x9ddfea08eb382d69)
def h0_16(s):
    n=len(s)
    if n>=8:
        mul=(k2+n*2)&M; a=(f64(s,0)+k2)&M; b=f64(s,n-8)
        c=(rot(b,37)*mul+a)&M; d=((rot(a,25)+b)*mul)&M; return hl16(c,d,mul)
    if n>=4:
        mul=(k2+n*2)&M; a=f32(s,0); return hl16((n+(a<<3))&M, f32(s,n-4), mul)
    if n>0:
        a=s[0]; b=s[n>>1]; c=s[n-1]; y=(a+(b<<8))&0xffffffff; z=(n+(c<<2))&0xffffffff
        return (smix(((y*k2)^(z*k0))&M)*k2)&M
    return k2
def h17_32(s):
    n=len(s); mul=(k2+n*2)&M
    a=(f64(s,0)*k1)&M; b=f64(s,8); c=(f64(s,n-8)*mul)&M; d=(f64(s,n-16)*k2)&M
    return hl16((rot((a+b)&M,43)+rot(c,30)+d)&M, (a+rot((b+k2)&M,18)+c)&M, mul)
def wh(w,x,y,z,a,b):
    a=(a+w)&M; b=rot((b+a+z)&M,21); c=a; a=(a+x)&M; a=(a+y)&M; b=(b+rot(a,44))&M; return ((a+z)&M,(b+c)&M)
def whs(s,i,a,b): return wh(f64(s,i),f64(s,i+8),f64(s,i+16),f64(s,i+24),a,b)
def h33_64(s):
    n=len(s); mul=(k2+n*2)&M
    a=(f64(s,0)*k2)&M; b=f64(s,8); c=f64(s,n-24); d=f64(s,n-32); e=(f64(s,16)*k2)&M; f=(f64(s,24)*9)&M; g=f64(s,n-8); h=(f64(s,n-16)*mul)&M
    u=(rot((a+g)&M,43)+(rot(b,30)+c)*9)&M; v=(((a+g)^d)+f+1)&M; w=(((u+v)*mul)&M).__index__()
    w=int.from_bytes(((u+v)*mul&M).to_bytes(8,'little')[::-1],'little')  # bswap
    x=(rot((e+f)&M,42)+c)&M
    y=(int.from_bytes((((v+w)*mul)&M).to_bytes(8,'little')[::-1],'little')+g)&M
    z=(e+f+c)&M
    a=int.from_bytes((((x+z)*mul+y)&M).to_bytes(8,'little')[::-1],'little')
    a=(a+b)&M
    b=(smix(((z+a)*mul+d+h)&M)*mul)&M
    return (b+x)&M
def city64(s):
    n=len(s)
    if n<=16: return h0_16(s)
    if n<=32: return h17_32(s)
    if n<=64: return h33_64(s)
    x=f64(s,n-40); y=(f64(s,n-16)+f64(s,n-56))&M; z=hl16k((f64(s,n-48)+n)&M, f64(s,n-24))
    v=whs(s,n-64,n,z); w=whs(s,n-32,(y+k1)&M,x)
    x=(x*k1+f64(s,0))&M
    nn=(n-1)&~63; i=0
    while True:
        x=(rot((x+y+v[0]+f64(s,i+8))&M,37)*k1)&M
        y=(rot((y+v[1]+f64(s,i+48))&M,42)*k1)&M
        x^=w[1]; y=(y+v[0]+f64(s,i+40))&M
        z=(rot((z+w[0])&M,33)*k1)&M
        v=whs(s,i,(v[1]*k1)&M,(x+w[0])&M)
        w=whs(s,i+32,(z+w[1])&M,(y+f64(s,i+16))&M)
        z,x=x,z
        i+=64; nn-=64
        if nn==0: break
    return hl16k((hl16k(v[0],w[0])+smix(y)*k1+z)&M, (hl16k(v[1],w[1])+x)&M)
if __name__=='__main__':
    # known vectors: CityHash64("") = 0x9ae16a3b2f90404f
    print(hex(city64(b'')))
