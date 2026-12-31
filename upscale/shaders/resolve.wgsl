// Optional fixed-exposure output pass following pmndrs' MIT blit convention.
// Retain the reconstructed history. Only shape the displayed reveal footprint.
struct Frame {size:vec2f, display:vec2f, inv:vec2f, invDisplay:vec2f, jitter:vec2f}
@group(0) @binding(0) var<uniform> u:Frame;
@group(0) @binding(1) var history:texture_2d<f32>;
@group(0) @binding(2) var linear:sampler;
@group(0) @binding(3) var exposure:texture_2d<f32>;
@group(0) @binding(4) var output:texture_storage_2d<rgba16float,write>;
@group(0) @binding(5) var coverage:texture_2d<f32>;
@group(0) @binding(6) var scene:texture_2d<f32>;
@group(0) @binding(7) var hint:texture_2d<f32>;

@compute @workgroup_size(8,8)
fn main(@builtin(global_invocation_id) id:vec3u) {
    if any(id.xy>=vec2u(u.display)){return;}
    let uv=(vec2f(id.xy)+.5)*u.invDisplay;
    let col=textureSampleLevel(history,linear,uv,0.).rgb;
    let a=textureSampleLevel(coverage,linear,uv,0.).a;
    let value=max(textureLoad(exposure,vec2i(0),0).r,1.e-4);
    var result=col/(1.-min(max(max(col.r,col.g),max(col.b,0.)),.999))/value;
    let here=uv-u.jitter*u.inv;
    let cell=vec2i(floor(here*u.size-.5));
    var response=0.;
    for(var y=0;y<2;y++){
        for(var x=0;x<2;x++){
            let p=clamp(cell+vec2i(x,y),vec2i(0),vec2i(u.size)-1);
            response=max(response,textureLoad(hint,p,0).r);
        }
    }
    if response>0. {
        let f=fract(here*u.size-.5);
        let targetUV=here+(smoothstep(vec2f(0.),vec2f(1.),f)-f)*u.inv;
        let current=textureSampleLevel(scene,linear,targetUV,0.).rgb;
        result=mix(result,current,.8*response);
    }
    textureStore(output,id.xy,vec4f(result,a));
}
