// Stillwater • original layered landscape. Positions in 960x540 design units.
// A sideways dolly moves nearer surfaces faster. Positive Z = view distance.
struct Frame { size:vec2f, jitter:vec2f, camera:f32, previous:f32, inputSize:vec2f }
@group(0) @binding(0) var<uniform> u:Frame;
fn col(rgb:vec3f)->vec3f { return pow(rgb/255.,vec3f(2.2)); }
fn grove(p:vec2f)->bool {
  let d=floor(p.x/223.);
  let x=abs(p.x-223.*(d+0.5));
  let y=p.y-65.-44.*fract(d*0.73);
  let t=(y-25.)/63.;
  let width=12.+floor(t)*9.+fract(t)*30.;
  return (x<6. && y>200. && y<342.) || (y>0. && y<25. && x<y*0.5) ||
      (t>=0. && t<4. && x<width && x<y*.49);
}
fn scene(p:vec2f, camera:f32)->vec4f {
  let y=p.y;
  var x=p.x+camera;
  if grove(vec2f(x,y)) {
    let shade=fract((y+abs(fract(x/223.)-.5)*38.)/63.);
    let c=select(mix(vec3f(17,56,61),vec3f(47,114,92),shade),vec3f(92,55,40),
      y>340.+44.*fract(floor(x/223.)*.73));
    return vec4f(col(c),4.);
  }
  if y>349. {
    let z=520./(y-299.);
    x=(p.x-480.)*z+4.*camera;
    let board=vec2f(x/128.,z*3.5);
    let grid=abs(fract(board)-.5);
    var c=select(vec3f(90,105,122),vec3f(214,204,174),fract(dot(floor(board),vec2f(.5)))>.25);
    if max(grid.x,grid.y)>.488 { c=vec3f(37,49,63); }
    if abs(abs(x)-412.)<6. { c=vec3f(246,169,49); }
    return vec4f(col(c),z);
  }
  x=p.x+camera*.25;
  if y>323. && y<349. && (y<327. || fract(x/28.)<.11) {
    return vec4f(col(vec3f(37,53,68)),16.);
  }
  x=p.x+camera*.125;
  if y>260. {
    let r=sin(.108*x+sin(y*.66)*4.)+cos(y*1.8);
    let c=mix(vec3f(41,104,132),vec3f(119,192,189),.52+.2*r);
    return vec4f(col(select(c,vec3f(252,225,165),r>1.72)),32.);
  }
  let house=fract(x/92.);
  let roof=181.+abs(house-.5)*94.+12.*sin(floor(x/92.)*2.);
  if house>.06 && house<.94 && y>roof {
    var c=select(vec3f(227,134,87),vec3f(251,216,157),fract(x/184.)>.5);
    if y<roof+6. { c=vec3f(58,65,86); }
    else if y>223. && y<249. && abs(house-.5)<.34 && fract(house*5.)<.46 { c=vec3f(40,69,82); }
    return vec4f(col(c),32.);
  }
  x=p.x+camera*.05;
  if y>151.+39.*sin(.015*x)+16.*sin(.042*x) { return vec4f(col(vec3f(89,126,140)),80.); }
  let sky=mix(vec3f(68,144,190),vec3f(255,222,173),y/233.);
  return vec4f(col(select(sky,vec3f(255,246,196),distance(vec2f(x,y),vec2f(672,93))<43.)),80.);
}
const world=vec2f(960,540);
@group(0) @binding(1) var color:texture_storage_2d<rgba16float,write>;
@group(0) @binding(2) var depth:texture_storage_2d<r32float,write>;
@group(0) @binding(3) var velocity:texture_storage_2d<rgba16float,write>;
@compute @workgroup_size(8,8) fn render(@builtin(global_invocation_id) gid:vec3u) {
  let q=gid.xy;
  if any(q>=vec2u(u.inputSize)) {return;}
  let p=(vec2f(q)+.5+u.jitter)*world/u.inputSize;
  let s=scene(p,u.camera);
  let vx=(u.previous-u.camera)*4./s.w;
  textureStore(color,q,vec4f(s.rgb,1));
  textureStore(depth,q,vec4f(s.w));
  textureStore(velocity,q,vec4f(2.*vx/world.x,0,0,0));
}
// Matched unjittered low-res pixel centres, clamped bilinear in linear light.
fn low(q:vec2f)->vec3f {
  return scene((clamp(q,vec2f(0),u.inputSize-1.)+.5)*world/u.inputSize,u.camera).rgb;
}
fn pack(c:vec3f,a:f32)->u32 {
  return pack4x8unorm(vec4f(pow(clamp(c,vec3f(0),vec3f(1)),vec3f(1./2.2)),a));
}
@group(0) @binding(4) var up:texture_2d<f32>;
@group(0) @binding(5) var<storage,read_write> result:array<u32>;
@compute @workgroup_size(8,8) fn compare(@builtin(global_invocation_id) gid:vec3u) {
  let q=gid.xy;
  if any(q>=vec2u(u.size)) {return;}
  let k=q.y*u32(u.size.x)+q.x;
  let count=u32(u.size.x*u.size.y);
  let pix=vec2f(q)+.5;
  let p=pix*world/u.size;
  let d=.25*world/u.size;
  let reference=(scene(p-d,u.camera).rgb+scene(p+d,u.camera).rgb+
           scene(p+vec2f(d.x,-d.y),u.camera).rgb+scene(p+vec2f(-d.x,d.y),u.camera).rgb)*.25;
  let t=pix*u.inputSize/u.size-.5;
  let a=floor(t);
  let b=fract(t);
  let simple=mix(mix(low(a),low(a+vec2f(1,0)),b.x),mix(low(a+vec2f(0,1)),low(a+1.),b.x),b.y);
  let z=scene(p,u.camera).w;
  let prev=p+vec2f((u.camera-u.previous)*4./z,0);
  let revealed=prev.x>=0. && prev.x<world.x && scene(prev,u.previous).w<z-.1;
  result[k]=pack(reference,select(0.,1.,revealed));
  result[k+count]=pack(simple,1.);
  result[k+2*count]=pack(textureLoad(up,q,0).rgb,1.);
}
