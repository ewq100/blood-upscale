// One translation unit for a direct C-ABI probe. Only device setup, the shared
// timestamp bridge and a tiny storage-buffer compute pipeline run here.
#include "../sample/fixture.c"
#include "../upscale/bridge.c"

static bool validate_cases(void){
    struct Case {uint64_t a,b;double p;const char *reason;} cases[]={
        {0,0,1,"both-zero"},{0,4,1,"zero-start"},{4,0,1,"zero-end"},
        {3,3,1,"zero-duration"},{6,2,1,"reversed"},{1,UINT64_MAX,1,"sentinel"},
        {1,3,0,"invalid-period"},{1,3,-1,"invalid-period"},{1,3,NAN,"invalid-period"},
        {1,3,INFINITY,"invalid-period"},{1,2,.25,"duration-out-of-range"}
    };
    uint64_t ns=0;
    for(size_t i=0;i<sizeof cases/sizeof cases[0];i++){
        struct Case c=cases[i];
        const char *reason=interval(c.a,c.b,c.p,&ns);
        if(!reason||strcmp(reason,c.reason)||ns)return false;
    }
    return !interval(10,17,2.5,&ns)&&ns==18;
}

static const char work[]="@group(0) @binding(0) var<storage,read_write> values:array<u32>;"
    "@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) id:vec3u){"
    "var v=values[id.x]; for(var k=0u;k<32u;k++){v=v*1664525u+1013904223u;} values[id.x]=v;}";
static int trial(bool paired,unsigned count){
    State *s=bu_new(device);
    uint64_t ns[32]={0};
    uint32_t slot=12;
    int status=2;
    if(!s||!bu_buffer(s,slot,65536*4,true)||!bu_pipeline(s,0,work,sizeof work-1)||
       (!paired&&!bu_pipeline(s,5,work,sizeof work-1))){
        timing_failure("setup","pipeline-or-buffer");goto done;
    }
    status=3;
    if(!bu_profile(s,count))goto done;
    status=4;
    for(unsigned i=0;i<count;i++){
        s->encoder=wgpuDeviceCreateCommandEncoder(device,NULL);
        bool ok=s->encoder&&encode_compute(s,0,1024,1,&slot,1,paired);
        if(ok&&!paired)ok=bu_pass(s,5,1024,1,&slot,1);
        if(!s->encoder||!bu_submit(s,ok)){
            fprintf(stderr,"timestamp stage=dispatch status=failed sample=%u\n",i);goto done;
        }
    }
    fprintf(stderr,"timestamp stage=dispatch status=submitted count=%u\n",count);
    if(!bu_collect(s,ns,count)){status=5;goto done;}
    status=0;
done:
    bu_drop(s);
    return status;
}
int main(int argc,char **argv){
    if(!validate_cases()){fprintf(stderr,"validator self-test failed\n");return 1;}
    fprintf(stderr,"validator self-test passed\n");
    if(argc==2&&!strcmp(argv[1],"check"))return 0;
    open_device();
    int result=0;
    for(int i=0;i<4;i++){
        bool paired=i%2==0;
        unsigned count=i<2?1:32;
        fprintf(stderr,"probe pattern=%s submissions=%u\n",paired?"paired":"split",count);
        int status=trial(paired,count);
        fprintf(stderr,"probe status=%d\n",status);
        if(status&&!result)result=status;
    }
    wgpuDevicePoll(device,true,NULL);
    wgpuQueueRelease(queue);wgpuDeviceRelease(device);
    wgpuAdapterRelease(adapter);wgpuInstanceRelease(instance);
    return result;
}
