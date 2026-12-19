"""Converts the open-source models used by FACE B into one compact weights file.
  - Spleeter 4 stems (Deezer, MIT)      : pass the unpacked checkpoint prefix
  - Basic Pitch ICASSP 2022 (Spotify, Apache-2.0) : pass nmp.onnx
usage: convert_models.py <spleeter/model> <nmp.onnx> <out.fbw>
"""
import sys,struct,re,numpy as np,tensorflow as tf,onnx
def wr(f,name,a,quant):
    a=np.ascontiguousarray(a,dtype=np.float32); n=name.encode()
    f.write(struct.pack('<I',len(n))+n+struct.pack('<II',1 if quant else 0,a.ndim)+struct.pack('<%dI'%a.ndim,*a.shape))
    if quant: # int8, one scale per last-axis channel
        s=np.abs(a).reshape(-1,a.shape[-1]).max(0)/127; s[s==0]=1
        f.write(s.astype('<f4').tobytes()); f.write(np.clip(np.round(a/s),-127,127).astype(np.int8).tobytes())
    else: f.write(a.astype('<f4').tobytes())
r=tf.train.load_checkpoint(sys.argv[1]); out=[]
g=lambda base,i,v: r.get_tensor(base+(f'_{i}' if i else '')+'/'+v)
for k,st in enumerate(['vocals','drums','bass','other']):
    for j in range(7):
        out+=[(f'{st}/c{j}/k',g('conv2d',7*k+j,'kernel'),1),(f'{st}/c{j}/b',g('conv2d',7*k+j,'bias'),0)]
    for j in range(6):
        out+=[(f'{st}/d{j}/k',g('conv2d_transpose',6*k+j,'kernel'),1),(f'{st}/d{j}/b',g('conv2d_transpose',6*k+j,'bias'),0)]
    for j in range(12):
        b=lambda v:g('batch_normalization',12*k+j,v)
        s=b('gamma')/np.sqrt(b('moving_variance')+1e-3)
        out+=[(f'{st}/n{j}/s',s,0),(f'{st}/n{j}/o',b('beta')-b('moving_mean')*s,0)]
m=onnx.load(sys.argv[2]); ini={i.name:onnx.numpy_helper.to_array(i) for i in m.graph.initializer}
convs=[n for n in m.graph.node if n.op_type=='Conv']
def w(shape): 
    for n in convs:
        if ini[n.input[1]].shape==shape: yield n
cq=[n for n in convs if ini[n.input[1]].shape==(36,1,1,256)]
out+=[('bp/cqA',ini[cq[0].input[1]].reshape(36,256),0),('bp/cqB',ini[cq[1].input[1]].reshape(36,256),0)]
out+=[('bp/lp',ini[next(w((1,1,1,256))).input[1]].reshape(256),0)]
mul=[n for n in m.graph.node if n.op_type=='Mul' and n.input[1] in ini and ini[n.input[1]].shape==(309,1,1)][0]
out+=[('bp/len',ini[mul.input[1]].reshape(309),0)]
for nm,sh in [('a',(32,8,5,5)),('b',(8,8,3,39)),('contour',(1,8,5,5)),('c',(32,1,7,7)),('note',(1,32,7,3)),('onset',(1,33,3,3))]:
    n=next(w(sh)); k=ini[n.input[1]].transpose(2,3,1,0) # -> kh kw cin cout
    out+=[(f'bp/{nm}/k',k,0),(f'bp/{nm}/b',ini[n.input[2]].reshape(-1),0)]
with open(sys.argv[3],'wb') as f:
    f.write(b'FBW1'+struct.pack('<I',len(out)))
    for n,a,q in out: wr(f,n,a,q)
