// Headless test adapter. No window or presentation surface.
#ifndef __APPLE__
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <sys/stat.h>
#include <webgpu/wgpu.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <string.h>
static WGPUInstance instance;
static WGPUAdapter adapter;
static WGPUDevice device;
static WGPUQueue queue;
static WGPUTexture inputs[4];
static WGPUComputePipeline pipes[2];
static WGPUBuffer params,packed,readback;
static size_t n;
static unsigned iw,ih,ow,oh;
static void error(WGPUDevice const *d,WGPUErrorType t,WGPUStringView m,void*u,void*v){
 fprintf(stderr,"Device error %u: %.*s\n",t,(int)m.length,m.data);abort();
}
static void gotAdapter(WGPURequestAdapterStatus s,WGPUAdapter a,WGPUStringView msg,void*u,void*v){
 assert(s==WGPURequestAdapterStatus_Success);adapter=a;
}
static void gotDevice(WGPURequestDeviceStatus s,WGPUDevice d,WGPUStringView msg,void*u,void*v){
 assert(s==WGPURequestDeviceStatus_Success);device=d;
}
static WGPUBuffer buffer(size_t size,WGPUBufferUsage usage){
 WGPUBufferDescriptor b=WGPU_BUFFER_DESCRIPTOR_INIT;b.size=size;b.usage=usage;
 return wgpuDeviceCreateBuffer(device,&b);
}
static void open_device(void){
 const char *expected=getenv("BU_LIBRARY");
 Dl_info infoLib={0};
 struct stat linked,selected;
 if(expected && (!dladdr((const void*)&wgpuGetVersion,&infoLib) ||
    stat(expected,&selected) || stat(infoLib.dli_fname,&linked) ||
    linked.st_ino!=selected.st_ino || linked.st_dev!=selected.st_dev)){
    fprintf(stderr,"Loaded WebGPU library does not match BU_LIBRARY. Use dev or fresh.\n");exit(2);
 }
 if(expected)fprintf(stderr,"Loaded %s\n",infoLib.dli_fname);
#ifdef __APPLE__
 const WGPUBackendType backend=WGPUBackendType_Metal;
 const char *backendName="Metal";
#else
 const WGPUBackendType backend=WGPUBackendType_Vulkan;
 const char *backendName="Vulkan";
#endif
 instance=wgpuCreateInstance(NULL);
 WGPURequestAdapterOptions o=WGPU_REQUEST_ADAPTER_OPTIONS_INIT;o.backendType=backend;
 WGPURequestAdapterCallbackInfo ac=WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
 ac.callback=gotAdapter;ac.mode=WGPUCallbackMode_AllowSpontaneous;
 wgpuInstanceRequestAdapter(instance,&o,ac);assert(adapter);
 WGPUAdapterInfo info=WGPU_ADAPTER_INFO_INIT;wgpuAdapterGetInfo(adapter,&info);
 fprintf(stderr,"%s %.*s / %.*s / WebGPU ABI %08x\n",backendName,(int)info.device.length,info.device.data,(int)info.description.length,info.description.data,wgpuGetVersion());
 wgpuAdapterInfoFreeMembers(info);
 WGPUDeviceDescriptor d=WGPU_DEVICE_DESCRIPTOR_INIT;d.uncapturedErrorCallbackInfo.callback=error;
 WGPUFeatureName feature=WGPUFeatureName_TimestampQuery;
 if(getenv("BU_PROFILE")){
    fprintf(stderr,"timestamp stage=adapter feature=%u\n",wgpuAdapterHasFeature(adapter,feature));
    if(!wgpuAdapterHasFeature(adapter,feature)){fprintf(stderr,"TimestampQuery unavailable on this adapter\n");exit(3);}
    d.requiredFeatureCount=1;d.requiredFeatures=&feature;
 }
 WGPURequestDeviceCallbackInfo dc=WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
 dc.callback=gotDevice;dc.mode=WGPUCallbackMode_AllowSpontaneous;
 wgpuAdapterRequestDevice(adapter,&d,dc);assert(device);queue=wgpuDeviceGetQueue(device);
}
WGPUDevice demo_open(const char *code,size_t length,uint32_t w,uint32_t h,uint32_t x,uint32_t y){
 open_device();iw=w;ih=h;ow=x;oh=y;n=12ull*x*y;
 WGPUTextureFormat formats[]={WGPUTextureFormat_RGBA16Float,WGPUTextureFormat_R32Float,WGPUTextureFormat_RGBA16Float,WGPUTextureFormat_RGBA8Unorm};
 for(int i=0;i<4;i++){
    WGPUTextureDescriptor t=WGPU_TEXTURE_DESCRIPTOR_INIT;
    t.dimension=WGPUTextureDimension_2D;t.size=(WGPUExtent3D){w,h,1};t.format=formats[i];
    t.usage=WGPUTextureUsage_StorageBinding|WGPUTextureUsage_TextureBinding;
    inputs[i]=wgpuDeviceCreateTexture(device,&t);
 }
 params=buffer(48,WGPUBufferUsage_Uniform|WGPUBufferUsage_CopyDst);
 packed=buffer(n,WGPUBufferUsage_Storage|WGPUBufferUsage_CopySrc);
 readback=buffer(n,WGPUBufferUsage_MapRead|WGPUBufferUsage_CopyDst);
 WGPUShaderSourceWGSL src=WGPU_SHADER_SOURCE_WGSL_INIT;src.code=(WGPUStringView){code,length};
 WGPUShaderModuleDescriptor m=WGPU_SHADER_MODULE_DESCRIPTOR_INIT;m.nextInChain=&src.chain;
 WGPUShaderModule mod=wgpuDeviceCreateShaderModule(device,&m);
 for(int i=0;i<2;i++){
   WGPUComputePipelineDescriptor p=WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
   p.compute.module=mod;p.compute.entryPoint=i?(WGPUStringView){"compare",7}:(WGPUStringView){"render",6};
   pipes[i]=wgpuDeviceCreateComputePipeline(device,&p);
 }
 wgpuShaderModuleRelease(mod);return device;
}
uint64_t demo_bytes(void){
 uint64_t size=wgpuBufferGetSize(readback)+wgpuBufferGetSize(params)+wgpuBufferGetSize(packed);
 for(int i=0;i<4;i++)size+=(uint64_t)wgpuTextureGetWidth(inputs[i])*wgpuTextureGetHeight(inputs[i])*(i%2?4:8);
 return size;
}
WGPUTexture demo_input(uint32_t k){assert(k<4);return inputs[k];}
static void encode(WGPUTexture output){
 int i=output!=NULL;
 WGPUComputePipeline pipe=pipes[i];WGPUBindGroupLayout layout=wgpuComputePipelineGetBindGroupLayout(pipe,0);
 WGPUBindGroupEntry entries[5];int count=i?3:5;
 for(int j=0;j<count;j++){
   entries[j]=(WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT;
   entries[j].binding=j==0?0:i?j+3:j==4?6:j;
   if(j==0 || (i&&j==2)){entries[j].buffer=j?packed:params;entries[j].size=j?n:48;}
   else entries[j].textureView=wgpuTextureCreateView(i?output:inputs[j-1],NULL);
 }
 WGPUBindGroupDescriptor bd=WGPU_BIND_GROUP_DESCRIPTOR_INIT;bd.layout=layout;bd.entries=entries;bd.entryCount=count;
 WGPUBindGroup bg=wgpuDeviceCreateBindGroup(device,&bd);
 WGPUCommandEncoder enc=wgpuDeviceCreateCommandEncoder(device,NULL);
 WGPUComputePassEncoder p=wgpuCommandEncoderBeginComputePass(enc,NULL);
 wgpuComputePassEncoderSetPipeline(p,pipe);wgpuComputePassEncoderSetBindGroup(p,0,bg,0,NULL);
 wgpuComputePassEncoderDispatchWorkgroups(p,((i?ow:iw)+7)/8,((i?oh:ih)+7)/8,1);
 wgpuComputePassEncoderEnd(p);wgpuComputePassEncoderRelease(p);
 if(i)wgpuCommandEncoderCopyBufferToBuffer(enc,packed,0,readback,0,n);
 WGPUCommandBuffer cb=wgpuCommandEncoderFinish(enc,NULL);wgpuQueueSubmit(queue,1,&cb);
 wgpuCommandBufferRelease(cb);wgpuCommandEncoderRelease(enc);wgpuBindGroupRelease(bg);wgpuBindGroupLayoutRelease(layout);
 for(int j=1;j<count;j++)if(entries[j].textureView)wgpuTextureViewRelease(entries[j].textureView);
}
void demo_render(const float *v,size_t count){assert(count==12);wgpuQueueWriteBuffer(queue,params,0,v,48);encode(NULL);}
static void mapped(WGPUMapAsyncStatus s,WGPUStringView m,void*u,void*v){assert(s==WGPUMapAsyncStatus_Success);*(int*)u=1;}
void demo_read(WGPUTexture output,uint8_t *bytes,size_t size){
 assert(size==n && output);encode(output);
 WGPUBufferMapCallbackInfo cb=WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
 int ok=0;cb.userdata1=&ok;cb.callback=mapped;cb.mode=WGPUCallbackMode_AllowProcessEvents;
 wgpuBufferMapAsync(readback,WGPUMapMode_Read,0,size,cb);
 wgpuDevicePoll(device,true,NULL);assert(ok);
 memcpy(bytes,wgpuBufferGetConstMappedRange(readback,0,size),n);
 wgpuBufferUnmap(readback);
}
void demo_close(void){
 wgpuDevicePoll(device,true,NULL);
 for(int i=0;i<4;i++)wgpuTextureRelease(inputs[i]);
 for(int i=0;i<2;i++)wgpuComputePipelineRelease(pipes[i]);
 wgpuBufferRelease(readback);wgpuBufferRelease(packed);wgpuBufferRelease(params);
 wgpuQueueRelease(queue);wgpuDeviceRelease(device);wgpuAdapterRelease(adapter);wgpuInstanceRelease(instance);
}
bool demo_profile(void){return getenv("BU_PROFILE")!=NULL;}
