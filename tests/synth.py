"""Made-up ridges, for smoke tests without fingerprints: synth.py OUT seed swipes"""
import sys,math,struct,random,array
seed,n=int(sys.argv[2]),int(sys.argv[3]);r=random.Random(seed);k=[(r.uniform(.01,.03),r.uniform(.01,.03),r.uniform(0,6),r.uniform(2,5)) for _ in range(9)]
H,L=64,400
P=[[0]*L for _ in range(170)]
for y in range(170):
  for x in range(L):
    P[y][x]=int(600+500*math.sin(.7*x*math.cos(seed)+.7*y*math.sin(seed)+sum(a*math.sin(u*x+v*y+q) for u,v,q,a in k)))
q=random.Random(99+n)
with open(sys.argv[1],'wb') as f:
  f.write(struct.pack('i',n))
  for s in range(n):
    f.write(struct.pack('3i',0,0,13)+array.array('H',[6900]*(144*H)).tobytes());o=q.randrange(4,20)
    for i in range(13):
      f.write(struct.pack('d',i*.0585)+array.array('H',[6900+P[y+o][o+i*22+x]+q.randrange(60) for y in range(144) for x in range(H)]).tobytes())
