// Optional visibility estimate, independent of the upstream modules.
// Only the constants prefix is used. Order follows the pinned WGSL ABI.
struct Frame {
    size:vec2f, display:vec2f, inv:vec2f, invDisplay:vec2f,
    jitter:vec2f, oldJitter:vec2f, motionScale:vec2f, planes:vec2f,
    tuning:vec4f, flags:u32,
}
@group(0) @binding(0) var<uniform> u:Frame;
@group(0) @binding(1) var color:texture_2d<f32>;
@group(0) @binding(2) var depth:texture_2d<f32>;
@group(0) @binding(3) var motion:texture_2d<f32>;
@group(0) @binding(4) var<storage,read> scatter:array<u32>;
@group(0) @binding(5) var history:texture_2d<f32>;
@group(0) @binding(6) var signal:texture_storage_2d<r32float,write>;

// A nearer surface currently moving away can cover this sample's previous
// position. Query with raw motion, avoiding the foreground dilation at an edge.
fn visibility(p:vec2i)->f32 {
    if (u.flags&1u)!=0u {return 0.;}
    let v=textureLoad(motion,p,0).xy*u.motionScale;
    let prev=vec2f(p)-v*u.size;
    let cell=vec2i(round(prev));
    if any(cell<vec2i(0)) || any(cell>=vec2i(u.size)) {return 0.;}
    let near=bitcast<f32>(scatter[u32(cell.y)*u32(u.size.x)+u32(cell.x)]);
    let z=textureLoad(depth,p,0).r;
    if !(near<z*.96) {return 0.;}
    // A stationary background can be uncovered by independent motion.
    // Dilation also scatters over stationary silhouettes, so require a
    // projected occluder absent from the entire current 3x3 footprint.
    if length(v*u.size)<0.05 {
        if (u.flags&0x40000000u)==0u {return 0.;}
        for(var y=-1;y<=1;y++){
            for(var x=-1;x<=1;x++){
                let r=clamp(p+vec2i(x,y),vec2i(0),vec2i(u.size)-1);
                if textureLoad(depth,r,0).r*.96<=near {return 0.;}
            }
        }
    }
    // History lives on the unjittered display grid, scatter on the input grid.
    let sampleUV=(prev+.5+u.jitter)*u.inv;
    let q=clamp(vec2i(sampleUV*u.display),vec2i(0),vec2i(u.display)-1);
    let old=textureLoad(history,q,0).rgb;
    let rgb=textureLoad(color,p,0).rgb;
    let now=rgb/(1.+max(0.,max(rgb.r,max(rgb.g,rgb.b))));
    let diff=abs(old-now);
    return smoothstep(.025,.10,max(diff.r,max(diff.g,diff.b)));
}
@compute @workgroup_size(8,8)
fn main(@builtin(global_invocation_id) id:vec3u){
    if any(id.xy>=vec2u(u.size)){return;}
    textureStore(signal,id.xy,vec4f(visibility(vec2i(id.xy))));
}
