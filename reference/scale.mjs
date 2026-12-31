// Independent Dawn host. Dispatch the unchanged published core with the same
// moving-boat input as sample/main.blood. No visibility hint or scene readback
// goes into the core. The Blood runner compares every packed frame hash.
import {create,globals} from 'webgpu';
import {UpscalerCore} from '@pmndrs/upscaler/core';
import {readFileSync} from 'node:fs';
import {createHash} from 'node:crypto';
import assert from 'node:assert/strict';
Object.assign(globalThis,globals);
const x=Number(process.argv[2]),y=x*9/16,w=Math.round(.67*x),h=Math.round(.67*y);
assert([960,1920,2560,3840].includes(x));
const gpu=create(['backend=vulkan']);
const adapter=await gpu.requestAdapter();
const d=await adapter.requestDevice();
console.error(adapter.info.description);
d.pushErrorScope('validation');
let bytes=0;
for(const method of ['createTexture','createBuffer']){
  const create=d[method].bind(d);
  d[method]=desc=>{
    const o=create(desc);
    if(method==='createBuffer')bytes+=o.size;
    else {
      assert.equal(o.mipLevelCount*o.depthOrArrayLayers*o.sampleCount,1);
      const bpp={r8unorm:1,r32float:4,rgba16float:8,rgba8unorm:4,rgba32uint:16}[o.format];
      assert(bpp,o.format);
      bytes+=o.width*o.height*bpp;
    }
    return o;
  };
}
const core=new UpscalerCore({device:d});
core.configure({displayWidth:x,displayHeight:y,renderWidth:w,renderHeight:h,depthMode:'linear',path:'temporal'});
Object.assign(core.settings,{autoExposure:false,exposure:1,sharpness:0});
await core.prepare();
const payload=bytes, n=x*y*12;
const texture=format=>d.createTexture({size:[w,h],format,usage:GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.STORAGE_BINDING});
const color=texture('rgba16float'),depth=texture('r32float'),velocity=texture('rgba16float'),dummy=texture('rgba8unorm');
const params=d.createBuffer({size:48,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST});
const result=d.createBuffer({size:n,usage:GPUBufferUsage.STORAGE|GPUBufferUsage.COPY_SRC});
const read=d.createBuffer({size:n,usage:GPUBufferUsage.COPY_DST|GPUBufferUsage.MAP_READ});
const module=d.createShaderModule({code:readFileSync('../sample/scene.wgsl','utf8')});
function pass(entryPoint,inputs,width,height){
  const p=d.createComputePipeline({layout:'auto',compute:{module,entryPoint}});
  const entries=[{binding:0,resource:{buffer:params}},...inputs.map(([binding,resource])=>({binding,resource}))];
  const g=d.createBindGroup({layout:p.getBindGroupLayout(0),entries});
  return e=>{
    const c=e.beginComputePass();c.setPipeline(p);c.setBindGroup(0,g);
    c.dispatchWorkgroups(Math.ceil(width/8),Math.ceil(height/8));c.end();
  };
}
const scene=pass('render',[[1,color.createView()],[2,depth.createView()],[3,velocity.createView()],[6,dummy.createView()]],w,h);
const compare=pass('compare',[[4,core.output.createView()],[5,{buffer:result}]],x,y);
let previous=0,old=208;
console.log('width,frame,core_bytes,host_bytes,sha256');
for(let f=0;f<14;f++){
  const camera=f===13?224:Math.max(0,Math.min(6,f-3))*5.75;
  const boat=208+camera*7;
  if(f===13){core.resetHistory();previous=camera;old=boat;}
  const j=core.beginFrame();
  d.queue.writeBuffer(params,0,new Float32Array([x,y,j.x,j.y,camera,previous,w,h,boat,old,0,0]));
  const e=d.createCommandEncoder();
  scene(e);
  core.encode(e,{color,depth,velocity,deltaTime:1/60},{near:1,far:100,perspective:true});
  compare(e);e.copyBufferToBuffer(result,0,read,0,n);d.queue.submit([e.finish()]);
  await read.mapAsync(GPUMapMode.READ);
  console.log([x,f,payload,bytes-payload,createHash('sha256').update(new Uint8Array(read.getMappedRange())).digest('hex')].join(','));
  read.unmap();previous=camera;old=boat;
}
const error=await d.popErrorScope();if(error)throw Error(error.message);
core.dispose();d.destroy();
