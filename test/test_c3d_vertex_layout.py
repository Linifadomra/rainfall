from pathlib import Path
import re,json,sys
root=Path(__file__).resolve().parents[1]
source=Path(sys.argv[1]) if len(sys.argv)>1 else root/'src/rainfall/render/c3d/gpu_pipeline_c3d.cpp'
src=source.read_text()
loaders=re.findall(r'AttrInfo_AddLoader\(attrInfo, (\d+), (GPU_\w+), (\d+)\)',src)
formats={int(i):(dict(GPU_FLOAT=4,GPU_UNSIGNED_BYTE=1)[typ],int(n)) for i,typ,n in loaders}
m=re.search(r'BufInfo_Add\(bufInfo, drawVertexBase, RF_GPU_FIXED_VERTEX_STRIDE, (\d+), (0x[0-9a-fA-F]+)\)',src)
assert m
count=int(m[1]);perm=int(m[2],16);offset=0;attrs=[];padding=[]
for i in range(count):
 component=(perm>>(4*i))&15
 if component>=12:
  offset=(offset+3)&~3;n=(component-11)*4;padding.append((offset,n));offset+=n
 else:
  size,n=formats[component];offset=(offset+size-1)//size*size;attrs.append((component,offset));offset+=size*n
stride=int(re.search(r'#define RF_GPU_FIXED_VERTEX_STRIDE (\d+)',(root/'include/rainfall/render/gpu/gpu.h').read_text())[1])
print(json.dumps(dict(declared_stride=stride,described_bytes=offset,attributes=attrs,padding=padding,components=count,permutation=hex(perm))))
assert attrs==[(0,0),(1,12),(2,24),(3,28),(4,32),(5,40),(6,48)],'shader input offsets changed'
assert offset==stride, 'vertex loader consumes %d bytes but stride is %d'%(offset,stride)
