// wgpu-native 29 bridge. No windows, device creation, scene rules or history policy.
// The calling thread owns the context and supplies valid same-device handles.
#include <webgpu/wgpu.h>
#include <stdint.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdatomic.h>
_Static_assert(sizeof(void*)==8,"64-bit ABI required");
#define N 32
typedef struct {
    WGPUDevice d;
    WGPUQueue q;
    WGPUBuffer buffers[N];
    WGPUTexture textures[N];
    WGPUTextureView views[N];
    WGPUSampler linear;
    WGPUComputePipeline pipelines[7];
    WGPUBindGroupLayout layouts[7];
    WGPUCommandEncoder encoder;
    WGPUQuerySet queries;
    uint32_t capacity,recorded;
    float period;
    uint64_t bytes, count;
} State;

// Logical resource payload owned by this library, independent of driver retirement.
static _Atomic uint64_t live, peak;
uint64_t bu_live(void){return atomic_load(&live);}
uint64_t bu_peak(void){return atomic_load(&peak);}
static void track(State *s,uint64_t bytes){
    s->bytes+=bytes;s->count++;
    uint64_t now=atomic_fetch_add(&live,bytes)+bytes, max=bu_peak();
    while(now>max && !atomic_compare_exchange_weak(&peak,&max,now)){}
}

static WGPUTextureFormat fmt(uint32_t code) {
    const WGPUTextureFormat types[]={WGPUTextureFormat_R8Unorm,WGPUTextureFormat_R32Float,
        WGPUTextureFormat_RGBA16Float,WGPUTextureFormat_RGBA8Unorm,WGPUTextureFormat_RGBA32Uint};
    return code<5 ? types[code] : WGPUTextureFormat_Undefined;
}
static void external_done(State *s) {
    for(int i=3;i<=6;i++) if(s->views[i]){
        wgpuTextureViewRelease(s->views[i]);s->views[i]=NULL;
    }
}
void bu_drop(State *s) {
    if(!s)return;
    if(s->encoder)wgpuCommandEncoderRelease(s->encoder);
    if(s->queries)wgpuQuerySetRelease(s->queries);
    for(int i=0;i<7;i++){
        if(s->layouts[i])wgpuBindGroupLayoutRelease(s->layouts[i]);
        if(s->pipelines[i])wgpuComputePipelineRelease(s->pipelines[i]);
    }
    for(int i=0;i<N;i++){
        if(s->views[i])wgpuTextureViewRelease(s->views[i]);
        if(s->textures[i])wgpuTextureRelease(s->textures[i]);
        if(s->buffers[i])wgpuBufferRelease(s->buffers[i]);
    }
    if(s->linear)wgpuSamplerRelease(s->linear);
    if(s->q)wgpuQueueRelease(s->q);
    atomic_fetch_sub(&live,s->bytes);
    wgpuDeviceRelease(s->d); free(s);
}
State *bu_new(WGPUDevice d){
    if(!d || wgpuGetVersion()!=0x1d000101)return NULL;
    State *s=calloc(1,sizeof *s); if(!s)return NULL;
    wgpuDeviceAddRef(d);s->d=d;s->q=wgpuDeviceGetQueue(d);
    WGPUSamplerDescriptor desc=WGPU_SAMPLER_DESCRIPTOR_INIT;
    desc.minFilter=desc.magFilter=WGPUFilterMode_Linear;
    s->linear=wgpuDeviceCreateSampler(d,&desc);
    if(!s->linear||!s->q){bu_drop(s);return NULL;}
    return s;
}
uint64_t bu_bytes(State*s){return s->bytes;}
uint64_t bu_count(State*s){return s->count;}
WGPUTexture bu_output(State*s){return s->textures[7];}

bool bu_texture(State*s,uint32_t slot,uint32_t w,uint32_t h,uint32_t format){
    if(slot>=N||s->textures[slot]||format>4)return false;
    WGPUTextureDescriptor desc=WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.dimension=WGPUTextureDimension_2D;desc.size=(WGPUExtent3D){w,h,1};desc.format=fmt(format);
    desc.usage=WGPUTextureUsage_TextureBinding;
    if(format)desc.usage|=WGPUTextureUsage_StorageBinding;
    if(slot==7)desc.usage|=WGPUTextureUsage_CopySrc;
    WGPUTexture t=s->textures[slot]=wgpuDeviceCreateTexture(s->d,&desc);
    if(!t)return false;
    s->views[slot]=wgpuTextureCreateView(t,NULL);
    uint32_t stride[]={1,4,8,4,16};
    track(s,(uint64_t)wgpuTextureGetWidth(t)*wgpuTextureGetHeight(t)*stride[format]);
    return s->views[slot]!=NULL;
}
bool bu_buffer(State*s,uint32_t slot,uint64_t size,bool scatter){
    if(slot>=N||s->buffers[slot])return false;
    WGPUBufferDescriptor desc=WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.size=size;desc.mappedAtCreation=scatter;
    desc.usage=scatter?WGPUBufferUsage_Storage:WGPUBufferUsage_Uniform|WGPUBufferUsage_CopyDst;
    WGPUBuffer b=s->buffers[slot]=wgpuDeviceCreateBuffer(s->d,&desc);
    if(!b)return false;
    track(s,wgpuBufferGetSize(b));
    if(scatter){
        uint32_t *p=wgpuBufferGetMappedRange(b,0,size);
        if(!p)return false;
        for(size_t j=0;j<size/4;j++)p[j]=0x7f800000;
        wgpuBufferUnmap(b);
    }
    return true;
}
static void checked(WGPUPopErrorScopeStatus status,WGPUErrorType t,WGPUStringView m,void *u,void *unused){
    *(int*)u=(status==WGPUPopErrorScopeStatus_Success&&t==WGPUErrorType_NoError)?1:-1;
    if(*(int*)u<0)fprintf(stderr,"WebGPU setup: %.*s\n",(int)m.length,m.data?m.data:"");
}
void bu_scope(State*s){wgpuDevicePushErrorScope(s->d,WGPUErrorFilter_Validation);}
bool bu_finish_scope(State*s){
    int status=0;WGPUPopErrorScopeCallbackInfo cb=WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    cb.mode=WGPUCallbackMode_AllowProcessEvents;cb.callback=checked;cb.userdata1=&status;
    wgpuDevicePopErrorScope(s->d,cb);
    while(!status)wgpuDevicePoll(s->d,0,NULL);
    return status==1;
}
bool bu_pipeline(State*s,uint32_t i,const char*code,size_t len){
    if(i>=7||s->pipelines[i])return false;
    WGPUShaderSourceWGSL src=WGPU_SHADER_SOURCE_WGSL_INIT;
    src.code=(WGPUStringView){code,len};
    WGPUShaderModuleDescriptor md=WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    md.nextInChain=&src.chain;
    bu_scope(s);
    WGPUShaderModule mod=wgpuDeviceCreateShaderModule(s->d,&md);
    bool ok=bu_finish_scope(s);
    if(!mod||!ok){if(mod)wgpuShaderModuleRelease(mod);return false;}
    WGPUComputePipelineDescriptor pd=WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
    pd.compute.module=mod;pd.compute.entryPoint=(WGPUStringView){"main",4};
    bu_scope(s);
    s->pipelines[i]=wgpuDeviceCreateComputePipeline(s->d,&pd);
    wgpuShaderModuleRelease(mod);
    if(!bu_finish_scope(s)||!s->pipelines[i])return false;
    s->layouts[i]=wgpuComputePipelineGetBindGroupLayout(s->pipelines[i],0);
    return s->layouts[i]!=NULL;
}
bool bu_accept(State*s,WGPUTexture t,uint32_t w,uint32_t h,uint32_t f){
    return t && t!=s->textures[7] && wgpuTextureGetWidth(t)==w && wgpuTextureGetHeight(t)==h
        && wgpuTextureGetDimension(t)==WGPUTextureDimension_2D && wgpuTextureGetDepthOrArrayLayers(t)==1
        && wgpuTextureGetSampleCount(t)==1 && wgpuTextureGetMipLevelCount(t)==1
        && wgpuTextureGetFormat(t)==fmt(f) && (wgpuTextureGetUsage(t)&WGPUTextureUsage_TextureBinding);
}
bool bu_begin(State*s,WGPUTexture color,WGPUTexture depth,WGPUTexture motion,WGPUTexture reactive,
              const float *values,size_t n,const uint32_t *flags,size_t nf){
    if(n!=20||nf!=4||s->encoder)return false;
    WGPUTexture inputs[]={color,depth,motion,reactive};
    for(int i=0;i<(reactive?4:3);i++){
        s->views[3+i]=wgpuTextureCreateView(inputs[i],NULL);
        if(!s->views[3+i]){ external_done(s); return false; }
    }
    uint32_t uniform[24];memcpy(uniform,values,80);memcpy(uniform+20,flags,16);
    wgpuQueueWriteBuffer(s->q,s->buffers[0],0,uniform,sizeof uniform);
    s->encoder=wgpuDeviceCreateCommandEncoder(s->d,NULL);
    if(!s->encoder)external_done(s);
    return s->encoder!=NULL;
}
static bool encode_compute(State*s,uint32_t i,uint32_t x,uint32_t y,const uint32_t *ids,size_t n,bool paired){
    if(!s->encoder||i>=7||n>16)return false;
    WGPUBindGroupEntry items[16];
    for(size_t k=0;k<n;k++){
        uint32_t v=ids[k]; if(v>=N)return false;
        items[k]=(WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT;
        items[k].binding=k;
        if(v==1)items[k].sampler=s->linear;
        else if(s->buffers[v]){items[k].buffer=s->buffers[v];items[k].size=wgpuBufferGetSize(s->buffers[v]);}
        else if(s->views[v])items[k].textureView=s->views[v];
        else return false;
    }
    WGPUBindGroupDescriptor bd=WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bd.entries=items;bd.entryCount=n;bd.layout=s->layouts[i];
    WGPUBindGroup g=wgpuDeviceCreateBindGroup(s->d,&bd); if(!g)return false;
    WGPUComputePassDescriptor pd=WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
    WGPUPassTimestampWrites tw=WGPU_PASS_TIMESTAMP_WRITES_INIT;
    if(s->queries && s->recorded<s->capacity && (i==0 || i==5)){
        tw.querySet=s->queries;
        if(i==0)tw.beginningOfPassWriteIndex=s->recorded*2;
        if(i==5||paired)tw.endOfPassWriteIndex=s->recorded*2+1;
        pd.timestampWrites=&tw;
    }
    WGPUComputePassEncoder p=wgpuCommandEncoderBeginComputePass(s->encoder,&pd);
    if(!p){wgpuBindGroupRelease(g);return false;}
    wgpuComputePassEncoderSetPipeline(p,s->pipelines[i]);
    wgpuComputePassEncoderSetBindGroup(p,0,g,0,NULL);
    wgpuComputePassEncoderDispatchWorkgroups(p,x,y,1);
    wgpuComputePassEncoderEnd(p);wgpuComputePassEncoderRelease(p);wgpuBindGroupRelease(g);
    return true;
}
bool bu_pass(State*s,uint32_t i,uint32_t x,uint32_t y,const uint32_t *ids,size_t n){
    return encode_compute(s,i,x,y,ids,n,false);
}
bool bu_submit(State*s,bool commit){
    WGPUCommandBuffer b=commit?wgpuCommandEncoderFinish(s->encoder,NULL):NULL;
    if(b){wgpuQueueSubmit(s->q,1,&b);wgpuCommandBufferRelease(b);}
    if(b && s->queries && s->recorded<s->capacity)s->recorded++;
    wgpuCommandEncoderRelease(s->encoder);s->encoder=NULL;external_done(s);
    return b!=NULL;
}

// Keep failures visible. Timestamps are opaque ticks until the queue period
// has been validated. Never subtract an unordered pair or accept a partial run.
static bool period_ok(double p){return isfinite(p)&&p>0&&p<=1e6;}
static const char *interval(uint64_t a,uint64_t b,double p,uint64_t *ns){
    if(!period_ok(p))return "invalid-period";
    if(!a&&!b)return "both-zero";
    if(!a)return "zero-start";
    if(!b)return "zero-end";
    if(a==UINT64_MAX||b==UINT64_MAX)return "sentinel";
    if(a==b)return "zero-duration";
    if(a>b)return "reversed";
    double elapsed=(double)(b-a)*p;
    if(!(elapsed>=1 && elapsed<1e15))return "duration-out-of-range";
    *ns=(uint64_t)(elapsed+0.5);
    return NULL;
}
static bool timing_failure(const char *stage,const char *reason){
    fprintf(stderr,"timestamp stage=%s status=failed reason=%s\n",stage,reason);
    return false;
}
bool bu_profile(State*s,uint32_t n){
    if(n<1||n>512)return timing_failure("begin","invalid-count");
    if(s->queries)return timing_failure("begin","already-active");
    if(!wgpuDeviceHasFeature(s->d,WGPUFeatureName_TimestampQuery))
        return timing_failure("begin","device-feature-disabled");
    s->period=wgpuQueueGetTimestampPeriod(s->q);
    fprintf(stderr,"timestamp stage=begin device_feature=1 samples=%u period_ns=%.9g\n",n,s->period);
    if(!period_ok(s->period))return timing_failure("begin","invalid-period");
    WGPUQuerySetDescriptor q=WGPU_QUERY_SET_DESCRIPTOR_INIT;
    q.type=WGPUQueryType_Timestamp;q.count=n*2;
    s->queries=wgpuDeviceCreateQuerySet(s->d,&q);
    if(!s->queries)return timing_failure("begin","query-set");
    s->capacity=n;s->recorded=0;
    return true;
}
static void ready(WGPUMapAsyncStatus status,WGPUStringView msg,void*u,void*unused){
    if(status!=WGPUMapAsyncStatus_Success)
        fprintf(stderr,"timestamp stage=collect map_status=%u %.*s\n",status,(int)msg.length,msg.data?msg.data:"");
    *(int*)u=status==WGPUMapAsyncStatus_Success?1:-1;
}
bool bu_collect(State*s,uint64_t *times,size_t n){
    fprintf(stderr,"timestamp stage=collect requested=%zu capacity=%u recorded=%u\n",n,s->capacity,s->recorded);
    if(!s->queries)return timing_failure("collect","not-active");
    if(n!=s->capacity||n!=s->recorded)return timing_failure("collect","count-mismatch");
    // Finish the profiled batch before resolving its final timestamp pair.
    // Metal compatibility wait outside all intervals, never in dispatch.
    wgpuDevicePoll(s->d,true,NULL);
    size_t bytes=16*n;
    WGPUBufferDescriptor b=WGPU_BUFFER_DESCRIPTOR_INIT;
    b.size=bytes;b.usage=WGPUBufferUsage_QueryResolve|WGPUBufferUsage_CopySrc;
    WGPUBuffer resolve=wgpuDeviceCreateBuffer(s->d,&b);
    b.usage=WGPUBufferUsage_CopyDst|WGPUBufferUsage_MapRead;
    WGPUBuffer read=wgpuDeviceCreateBuffer(s->d,&b);
    unsigned released=(resolve!=NULL)+(read!=NULL);
    const char *failure="readback-allocation";
    if(resolve)track(s,bytes);
    if(read)track(s,bytes);
    if(!resolve||!read)goto done;
    failure="resolve-encoder";
    WGPUCommandEncoder e=wgpuDeviceCreateCommandEncoder(s->d,NULL);
    if(!e)goto done;
    wgpuCommandEncoderResolveQuerySet(e,s->queries,0,n*2,resolve,0);
    wgpuCommandEncoderCopyBufferToBuffer(e,resolve,0,read,0,bytes);
    WGPUCommandBuffer cb=wgpuCommandEncoderFinish(e,NULL);
    wgpuCommandEncoderRelease(e);
    failure="resolve-finish";
    if(!cb)goto done;
    wgpuQueueSubmit(s->q,1,&cb);wgpuCommandBufferRelease(cb);
    int mapped=0;
    WGPUBufferMapCallbackInfo info=WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    info.callback=ready;info.userdata1=&mapped;info.mode=WGPUCallbackMode_AllowProcessEvents;
    wgpuBufferMapAsync(read,WGPUMapMode_Read,0,bytes,info);
    while(!mapped)wgpuDevicePoll(s->d,true,NULL);
    failure="map";
    if(mapped>0){
        const uint64_t *t=wgpuBufferGetConstMappedRange(read,0,bytes);
        failure="mapped-range";
        if(t){
            uint64_t checked_ns[512];
            unsigned invalid=0;
            bool trace=getenv("BU_TRACE_TIMESTAMPS")!=NULL;
            for(size_t i=0;i<n;i++){
                uint64_t a=t[i*2],z=t[i*2+1];
                const char *reason=interval(a,z,s->period,&checked_ns[i]);
                if(reason)invalid++;
                if(reason||trace)fprintf(stderr,"timestamp stage=interval sample=%zu start=%" PRIu64
                    " end=%" PRIu64 " period_ns=%.9g result=%s\n",i,a,z,s->period,reason?reason:"ok");
            }
            fprintf(stderr,"timestamp stage=interval invalid=%u total=%zu\n",invalid,n);
            failure=invalid?"invalid-intervals":NULL;
            if(!invalid)memcpy(times,checked_ns,n*sizeof(*times));
        }
        wgpuBufferUnmap(read);
    }
done:
    if(resolve)wgpuBufferRelease(resolve);
    if(read)wgpuBufferRelease(read);
    s->bytes-=released*bytes;s->count-=released;
    atomic_fetch_sub(&live,released*bytes);
    wgpuQuerySetRelease(s->queries);s->queries=NULL;
    return failure?timing_failure("collect",failure):true;
}
