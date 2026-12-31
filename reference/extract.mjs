// Intercept module creation only. All shaders go through the real core and Dawn.
import {create,globals} from 'webgpu';
import {UpscalerCore} from '@pmndrs/upscaler/core';
import {writeFileSync} from 'node:fs';
Object.assign(globalThis,globals);
const gpu=create(['backend=vulkan']);
const device=await (await gpu.requestAdapter()).requestDevice();
const createModule=device.createShaderModule.bind(device);
device.createShaderModule=(d)=>{
 console.log(d.label);
 if(['reconstruct-linear','depth-clip','exposure','shading-change','accumulate','blit'].includes(d.label.slice(8)))
   writeFileSync('out/'+d.label.slice(8)+'.wgsl',d.code);
 return createModule(d);
};
const core=new UpscalerCore({device});
core.configure({displayWidth:960,displayHeight:540,renderWidth:643,renderHeight:362,depthMode:'linear',path:'temporal'});
core.settings.autoExposure=false; core.settings.sharpness=0; core.settings.exposure=1;
await core.prepare();console.log(core.settings,core.jitterPhaseCount);
core.dispose();device.destroy();
