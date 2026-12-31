// Stillwater • original layered landscape. Positions in 960x540 design units.
// A sideways dolly moves nearer surfaces faster. Positive Z = view distance.
struct Frame { size:vec2f, jitter:vec2f, camera:f32, previous:f32, inputSize:vec2f, boat:f32, oldBoat:f32, strength:f32, pad:f32 }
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
fn landscape(p:vec2f, camera:f32,boat:f32, trees:bool)->vec4f {
  let y=p.y;
  var x=p.x+camera;
  if trees && grove(vec2f(x,y)) {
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
  let ax=abs(p.x+camera*.2-boat);
  if y>=300. && y<316. && ax<57.-(y-300.)*.66 {return vec4f(col(vec3f(176,60,47)),20.);}
  if y>=219. && y<300. && ax<2. {return vec4f(col(vec3f(63,54,39)),20.);}
  if y>=226. && y<296. && ax>4. && ax<(y-222.)*.59 {return vec4f(col(vec3f(255,242,189)),20.);}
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
// Low-res host visibility hint. Uses geometry only, never high-resolution samples.
@group(0) @binding(6) var trust:texture_storage_2d<rgba8unorm,write>;
fn flow(z:f32)->f32 {return (u.previous-u.camera)*4./z+select(0.,u.boat-u.oldBoat,z==20.);}
// Additional neutral probes. Vertical is an image-plane camera translation.
// The moving pane approximates one translucent layer using front-surface motion.
fn scene(p:vec2f,camera:f32,boat:f32)->vec4f {
  let vertical=u.pad==1.;
  let pane=u.pad==3.;
  let front=vertical && grove(p+vec2f(0,camera));
  let coord=select(p,p+vec2f(0,select(camera*.25,camera,front)),vertical);
  let background=landscape(coord,select(camera,0.,vertical),select(boat,-200.,vertical || pane),!vertical || front);
  if front {return vec4f(background.rgb,1.9);}
  if pane && abs(p.x-boat)<85. && p.y>145. && p.y<348. {
    let tint=select(vec3f(.055,.42,.64),vec3f(.78,.91,.95),fract((p.x-boat+p.y)*.047)<.12);
    return vec4f(mix(background.rgb,tint,.38),2.);
  }
  return background;
}
fn shift(z:f32)->vec2f {
  if u.pad==1. {return vec2f(0,(u.previous-u.camera)*select(.25,1.,z<2.));}
  if u.pad==3. {return vec2f(select(0.,u.boat-u.oldBoat,z==2.),0);}
  return vec2f(flow(z),0);
}
const world=vec2f(960,540);
@group(0) @binding(1) var color:texture_storage_2d<rgba16float,write>;
@group(0) @binding(2) var depth:texture_storage_2d<r32float,write>;
@group(0) @binding(3) var velocity:texture_storage_2d<rgba16float,write>;
@compute @workgroup_size(8,8) fn render(@builtin(global_invocation_id) gid:vec3u) {
  let q=gid.xy;
  if any(q>=vec2u(u.inputSize)) {return;}
  let p=(vec2f(q)+.5+u.jitter)*world/u.inputSize;
  let s=scene(p,u.camera,u.boat);
  let v=shift(s.w);
  let previous=p-v;
  let reject=scene(previous,u.previous,u.oldBoat).w<s.w-.1;
  textureStore(trust,q,vec4f(select(0.,u.strength,reject)));
  textureStore(color,q,vec4f(s.rgb,1));
  textureStore(depth,q,vec4f(s.w));
  textureStore(velocity,q,vec4f(2.*v.x/world.x,-2.*v.y/world.y,0,0));
}
// Matched unjittered low-res pixel centres, clamped bilinear in linear light.
fn low(q:vec2f)->vec3f {
  return scene((clamp(q,vec2f(0),u.inputSize-1.)+.5)*world/u.inputSize,u.camera,u.boat).rgb;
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
  let reference=(scene(p-d,u.camera,u.boat).rgb+scene(p+d,u.camera,u.boat).rgb+
           scene(p+vec2f(d.x,-d.y),u.camera,u.boat).rgb+scene(p+vec2f(-d.x,d.y),u.camera,u.boat).rgb)*.25;
  let t=pix*u.inputSize/u.size-.5;
  let a=floor(t);
  let b=fract(t);
  let simple=mix(mix(low(a),low(a+vec2f(1,0)),b.x),mix(low(a+vec2f(0,1)),low(a+1.),b.x),b.y);
  let z=scene(p,u.camera,u.boat).w;
  let prev=p-shift(z);
  let revealed=prev.x>=0. && prev.x<world.x && prev.y>=0. && prev.y<world.y && scene(prev,u.previous,u.oldBoat).w<z-.1;
  result[k]=pack(reference,select(0.,1.,revealed));
  result[k+count]=pack(simple,1.);
  result[k+2*count]=pack(textureLoad(up,q,0).rgb,1.);
}
