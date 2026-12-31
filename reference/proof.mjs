import { create, globals } from 'webgpu';
import { UpscalerCore } from '@pmndrs/upscaler/core';
import { PNG } from 'pngjs';
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { createHash } from 'node:crypto';
import assert from 'node:assert/strict';

Object.assign(globalThis, globals);
const [width=960, percent=67] = process.argv.slice(2).map(Number);
assert([960,2560,3840].includes(width) && [50,67,77].includes(percent));
const height=width*9/16, n=width*height, bytes=12*n;
const rw=Math.round(width*percent/100), rh=Math.round(height*percent/100);
const dir='out/'+width+'-'+percent;
mkdirSync(dir,{recursive:true});
const gpu=create(['backend=vulkan']);
const adapter=await gpu.requestAdapter();
assert(adapter,'Missing WebGPU Vulkan adapter');
const dev=await adapter.requestDevice();
const info=adapter.info;
const log={adapter:info.description,device:info.device,vendor:info.vendor,width,height,rw,rh,percent,frames:[]};
console.log(JSON.stringify(log));
const errors=[];
dev.addEventListener('uncapturederror', e=>{console.error(e.error.message);errors.push(e.error.message)});
dev.pushErrorScope('validation');
// Count texture/buffer payload requested from this device, excluding pipeline/driver allocations.
const allocations=[];
for (const method of ['createTexture','createBuffer']) {
  const fn=dev[method].bind(dev);
  dev[method]=(d)=>{
    const obj=fn(d);
    let size=0;
    if(method==='createTexture') {
      const bpp={r8unorm:1,r16float:2,rg16float:4,r32float:4,r32uint:4,rgba8unorm:4,rgba16float:8,rgba32uint:16,rg32float:8,rgba32float:16}[obj.format];
      assert(bpp,obj.format);
      for (let l=0;l<obj.mipLevelCount;l++) size+=Math.max(1,obj.width>>l)*Math.max(1,obj.height>>l)*bpp*obj.depthOrArrayLayers*obj.sampleCount;
    } else size=obj.size;
    allocations.push({name:d.label||method,bytes:size});
    return obj;
  };
}
const core=new UpscalerCore({device:dev});
assert(UpscalerCore.isSupported(dev));
core.configure({displayWidth:width,displayHeight:height,renderWidth:rw,renderHeight:rh,depthMode:'linear',path:'temporal'});
core.settings.autoExposure=false;
core.settings.exposure=1;
core.settings.sharpness=0;
await core.prepare();
assert(core.isReady);
const coreEnd=allocations.length;
const tex=format=>dev.createTexture({size:[rw,rh],format,usage:GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.STORAGE_BINDING});
const color=tex('rgba16float'),depth=tex('r32float'),velocity=tex('rgba16float');
const params=dev.createBuffer({size:32,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST});
const result=dev.createBuffer({size:bytes,usage:GPUBufferUsage.STORAGE|GPUBufferUsage.COPY_SRC});
const read=dev.createBuffer({size:bytes,usage:GPUBufferUsage.COPY_DST|GPUBufferUsage.MAP_READ});
const module=dev.createShaderModule({code:readFileSync('scene.wgsl','utf8')});
for (const m of (await module.getCompilationInfo()).messages) console.error(m.lineNum,m.message);
const pipeline=entryPoint=>dev.createComputePipelineAsync({layout:'auto',compute:{module,entryPoint}});
const scene=await pipeline('render'),compare=await pipeline('compare');
const group=(pipe,slots)=>dev.createBindGroup({layout:pipe.getBindGroupLayout(0),entries:[{binding:0,resource:{buffer:params}},...slots.map(([binding,resource])=>({binding,resource}))]});
const src=group(scene,[[1,color.createView()],[2,depth.createView()],[3,velocity.createView()]]);
const dst=group(compare,[[4,core.output.createView()],[5,{buffer:result}]]);
function pass(enc,pipe,g,w,h){
  const p=enc.beginComputePass(); p.setPipeline(pipe); p.setBindGroup(0,g);
  p.dispatchWorkgroups(Math.ceil(w/8),Math.ceil(h/8)); p.end();
}
const initError=await dev.popErrorScope(); if(initError)throw Error(initError.message);
function measure(data) {
  let basic=0,temporal=0,bRev=0,tRev=0,revealed=0;
  for(let i=0;i<4*n;i+=4){
    const mask=data[i+3]>0;
    if(mask)revealed++;
    for(let c=i;c<i+3;c++){
      const a=Math.abs(data[c]-data[c+4*n]),b=Math.abs(data[c]-data[c+8*n]);
      basic+=a;temporal+=b;
      if(mask){bRev+=a;tRev+=b;}
    }
  }
  return {basic:basic/(n*3),temporal:temporal/(n*3),revealed,
    revealBasic:revealed?bRev/(3*revealed):null,revealTemporal:revealed?tRev/(3*revealed):null};
}
function save(data,f) {
  for (const [i,name] of ['native','basic','temporal'].entries()){
    const rgba=Buffer.from(data.subarray(i*n*4,(i+1)*n*4));
    for(let k=3;k<rgba.length;k+=4) rgba[k]=255;
    writeFileSync(dir+'/'+f+'-'+name+'.png',PNG.sync.write({width,height,data:rgba}));
  }
}
const detailed=width===960;
// Full clip has static convergence, dolly, stationary recovery and a cut.
const frames=detailed?[...Array(12).fill(0),...Array.from({length:12},(_,i)=>5.75*(i+1)),...Array(5).fill(69),224]:[0,0,0,0,0,5.75];
const samples=new Set(detailed?frames.map((_,i)=>i):[0,4,5]);
let previous=0;
for(let f=0;f<frames.length;f++){
  const camera=frames[f];
  if(f===29){core.resetHistory();previous=camera;}
  const j=core.beginFrame();
  const enc=dev.createCommandEncoder();
  dev.queue.writeBuffer(params,0,new Float32Array([width,height,j.x,j.y,camera,previous,rw,rh]));
  pass(enc,scene,src,rw,rh);
  core.encode(enc,{color,depth,velocity,deltaTime:1/60},{near:1,far:100,perspective:true});
  if(samples.has(f)){
    pass(enc,compare,dst,width,height);
    enc.copyBufferToBuffer(result,0,read,0,bytes);
  }
  dev.queue.submit([enc.finish()]);
  await dev.queue.onSubmittedWorkDone();
  assert(!errors.length);
  if(samples.has(f)){
    await read.mapAsync(GPUMapMode.READ);
    const data=new Uint8Array(read.getMappedRange());
    const row={f,camera,jx:j.x,jy:j.y,...measure(data),sha256:createHash('sha256').update(data).digest('hex')};
    console.log(JSON.stringify(row));
    log.frames.push(row);
    if(detailed || f===5)save(data,f);
    if(detailed && f===16) writeFileSync(dir+'/probe.rgba',data);
    read.unmap();
  }
  previous=camera;
}
log.allocations=allocations;
log.coreBytes=allocations.slice(0,coreEnd).reduce((a,b)=>a+b.bytes,0);
log.totalBytes=allocations.reduce((a,b)=>a+b.bytes,0);
console.log({coreBytes:log.coreBytes,totalBytes:log.totalBytes});
assert(log.frames.at(-1).basic>0 && log.frames.some(r=>r.revealed>0));
assert(log.frames.every(r=>Number.isFinite(r.temporal) && r.temporal<35));
writeFileSync(dir+'/metrics.json',JSON.stringify(log,null,2)+'\n');
core.dispose();
dev.destroy();
