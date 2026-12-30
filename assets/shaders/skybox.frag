#version 330 core

// Shared by the sky, terrain, grass and meshes. The surface programs append
// model.frag and define SURFACE when compiling this source.
uniform float dayPhase;
uniform float levels;
uniform vec3 forwardDir;
out vec4 finalColor;

vec3 sunDirection() {
  float angle = 6.2831853 * (dayPhase - 0.25);
  return normalize(vec3(cos(angle), sin(angle), -0.42));
}

float daylight(vec3 sun) { return smoothstep(-0.21, 0.24, sun.y); }

vec3 hazeColor(float day) {
  return mix(vec3(.017, .023, .041), vec3(.18, .215, .225), day);
}

#ifndef SURFACE
void main() {
  vec3 sky = hazeColor(daylight(sunDirection())) * .42;
  finalColor = vec4(floor(sky * levels + .5) / levels, 1);
}
#else
uniform sampler2D canopy;
uniform sampler2D wakeMap;
uniform float fieldWidth;
uniform sampler2D staticDepth;
uniform mat4 staticVP;
uniform vec3 player;
uniform vec4 fireLight;
uniform bool iceLight;
uniform bool highlighted;
uniform bool meshShadows;
uniform sampler2D exteriorDepth;
uniform sampler2D interiorDepth;
uniform mat4 exteriorVP;
uniform mat4 interiorVP;
uniform float dungeonTime;
uniform int torchCount;
uniform vec3 torches[12];
uniform float passage;
uniform float caveVisibility;
uniform float groundLevel;
in float floorY;

// Orthographic shadow maps use the same clip planes as the main camera.
float meshVisibility(sampler2D depths, mat4 vp, vec3 point) {
  vec3 uv = (vp * vec4(point, 1.0)).xyz * .5 + .5;
  if (any(lessThan(uv.xy, vec2(0))) || any(greaterThan(uv.xy, vec2(1))))
    return 1.0;
  vec2 texel = 1.0 / vec2(textureSize(depths, 0));
  // Convert a small world-space bias into the orthographic depth range.
  float bias = .018 * length(vec3(vp[0].z, vp[1].z, vp[2].z));
  float visible = 0.0;
  for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) {
      float z = textureLod(depths, uv.xy + vec2(x, y) * texel, 0.0).r;
      visible += step(uv.z - bias, z);
    }
  return visible / 9.0;
}

vec3 fireGlow(vec3 point) {
  vec3 delta = fireLight.xyz - point;
  float local = max(0.0, 1.0 - dot(delta, delta) * .25);
  vec3 tint = iceLight ? vec3(.08,.34,.72) : fireLight.w < 0.0 ? vec3(.055, .58, .52) : vec3(.56, .17, .025);
  return tint * abs(fireLight.w) * local * local;
}

float stoneHash(vec2 p) {
  vec3 q = fract(p.xyx * vec3(.1031, .1030, .0973));
  q += dot(q, q.yzx + 33.33);
  return fract((q.x + q.y) * q.z);
}

float weathering(vec2 p) {
  vec2 cell = floor(p);
  vec2 t = smoothstep(vec2(0), vec2(1), fract(p));
  return mix(mix(stoneHash(cell), stoneHash(cell + vec2(1, 0)), t.x),
             mix(stoneHash(cell + vec2(0, 1)), stoneHash(cell + 1.0), t.x), t.y);
}

// Integrate the view ray through a low, moving layer of fog. The wake
// texture stores displaced density in world space, independent of the camera.
float groundMist(vec3 point) {
  if (point.y >= .85) return 0.0;
  float stepLength = (.85 - point.y) / max(.22, -forwardDir.y) / 7.0;
  vec2 flow = dungeonTime * vec2(.085, -.037);
  float opticalDepth = 0.0;
  for (int i = 0; i < 7; ++i) {
    vec3 p = point - forwardDir * ((float(i) + .5) * stepLength);
    vec2 q = p.xz + vec2(.28, -.33) * p.y;
    float bank = weathering(q * vec2(.57, .83) + flow);
    float curls = weathering(q * vec2(1.75, 2.45) - flow.yx + bank);
    float height = .31 + .54 * bank;
    float density = (.24 + .96 * curls) * (1.0 - smoothstep(.04, height, p.y));
    float wake = textureLod(wakeMap, p.xz / 64.0, 0.0).r;
    opticalDepth += density * (1.0 - smoothstep(.0, .8, wake));
  }
  return 1.0 - exp(-1.18 * stepLength * opticalDepth);
}

vec3 underground(vec3 base, vec3 point, vec3 n, float grade) {
  // Cold, uneven skylight through cracks in the cavern roof.
  float shade = min(meshVisibility(interiorDepth, interiorVP, point + n * .025),
                    meshVisibility(staticDepth, staticVP, point + n * .025));
  float diffuse = max(0.0, dot(n, normalize(vec3(-.35, 1, .18))));
  vec2 roof = point.xz + vec2(.35, -.18) * point.y;
  float gap = smoothstep(.26, .84, weathering(roof * vec2(.38, .19)));
  vec3 light = vec3(.155, .20, .23) + vec3(.40, .58, .66) *
               (.18 + .82 * gap) * diffuse * shade;
  vec3 glow = vec3(0);
  for (int i = 0; i < torchCount; ++i) {
    vec3 delta = torches[i] - point;
    float r2 = dot(delta, delta);
    if (r2 > 25.0)
      continue;
    float phase = dot(torches[i].xz, vec2(7.3, 3.6));
    float flame = .96 + .062 * sin(dungeonTime * 6.8 + phase)
                      + .038 * sin(dungeonTime * 13.7 - phase);
    float facing = max(0.0, dot(n, delta) * inversesqrt(.01 + r2));
    vec3 amber = vec3(1, .46, .13) * flame;
    light += amber * (.24 + .76 * facing) * 3.7 *
             (1.0 - smoothstep(6.0, 25.0, r2)) / (.9 + r2);
    glow += amber * (.24 / (1.0 + 5.0 * r2));
    if (!highlighted && r2 < .24 && base.r > .94)
      glow += base * flame;
  }

  if (highlighted) {
    light += vec3(.51, .46, .38);
  } else {
    // Pick up damp, upward-facing edges on the old masonry.
    light += vec3(.12, .17, .19) * smoothstep(.3, 2.5, point.y - grade) * (.35 + .65 * max(n.y, 0.0));
    vec2 rock = point.xz + point.y * vec2(.43, .76);
    float damp = weathering(rock * 1.65);
    base *= .76 + .29 * damp + .14 * weathering(rock * 10.0);
  }
  vec3 local = vec3(point.x, point.y - grade, point.z);
  vec3 lit = mix(base * light + glow + fireGlow(point),
                 vec3(.36,.415,.408) + glow * .5, groundMist(local) * smoothstep(-.04, .0, local.y + .01) * smoothstep(-.35, .25, n.y));
  return mix(vec3(6, 7, 12) / 255.0, lit, smoothstep(-.32, 0.0, local.y));
}

// Red stores solid height, green stores crown height, blue stores local AO.
vec3 field(vec2 point) {
  return textureLod(canopy, point / fieldWidth + .5, 0.0).rgb;
}

float transmittance(vec3 point, float penumbra) {
  vec2 heights = field(point.xz).rg * 16.0;
  float wall = smoothstep(-penumbra, penumbra, heights.r - point.y);
  float leaves = smoothstep(1.4, 2.5, point.y) *
                 smoothstep(-penumbra, penumbra, heights.g - point.y);
  float thickness = length(point.xz - player.xz);
  float actor = (1.0 - smoothstep(.14, .34 + penumbra, thickness)) *
                (1.0 - smoothstep(1.22, 1.74, point.y - player.y));
  return 1.0 - max(max(wall, meshShadows ? 0.0 : actor) * .85, leaves * .48);
}

float shadow(vec3 point, vec3 light) {
  float visibility = 1.0;
  for (int i = 0; i < 10; ++i) {
    float t = .13 + float(i) * (.19 + .065 * float(i));
    vec3 samplePoint = point + light * t;
    visibility *= transmittance(samplePoint, .08 + .075 * t);
  }
  return .14 + .86 * visibility;
}

// Integrate illuminated gaps between the eye and the visible surface.
float shafts(vec3 point, vec3 eye, vec3 light) {
  float amount = 0.0;
  for (int i = 0; i < 6; ++i) {
    vec3 p = point + eye * (float(i) + .5);
    vec3 projected = p + light * max(0.0, 3.9 - p.y) / max(.28, light.y);
    float gap = 1.0 - smoothstep(1.5, 4.7, field(projected.xz).g * 16.0);
    amount += gap * transmittance(p + light * .9, .24);
  }
  return amount / 8.0;
}

vec3 illuminate(vec3 base, vec3 point, vec3 normal) {
  vec3 sun = sunDirection();
  float day = daylight(sun);
  vec3 light = sun.y >= 0.0 ? sun : -sun;
  vec3 eye = -forwardDir;
  float warm = 1.0 - smoothstep(0.0, .68, abs(sun.y));
  vec3 direct = mix(vec3(.052, .068, .092),
                    mix(vec3(.98, .89, .69), vec3(1.42, .79, .34), warm), day);
  direct *= smoothstep(0.0, .16, light.y);
  vec3 ambient = mix(vec3(.145, .164, .19), vec3(.34, .37, .46), day);
  ambient += warm * vec3(.18, .075, .055);
  // Skylight keeps upward-facing surfaces legible as the sun sets.
  ambient += warm * max(normal.y, 0.0) * vec3(.10, .10, .13);
  float occlusion = field(point.xz).b;
  float contact = 1.0 - smoothstep(.05, .54, length(point.xz - player.xz));
  float ao = 1.0 - max(occlusion * .67, contact * .72) *
                       (1.0 - smoothstep(.03, .62, point.y));
  float visibility = shadow(point + normal * .09, light);
  if (meshShadows)
    visibility *= meshVisibility(exteriorDepth, exteriorVP, point + normal * .035);
  float diffuse = floor(5.0 * max(0.0, dot(normal, light)) + .5) / 5.0;
  // Keep cool shade in the canopy and reserve warm color for lit facets.
  float exposed = diffuse * visibility;
  vec3 rgb = base * (ambient * ao + direct * exposed);
  float luma = dot(rgb, vec3(.21, .72, .07));
  rgb = mix(rgb, vec3(luma), .29 - .18 * exposed);
  rgb *= mix(vec3(.78, .78, .88), vec3(1.06), smoothstep(0.0, .35, luma));
  if (highlighted)
    rgb += base * vec3(.36, .32, .24);
  // Pick out silhouettes at night without washing the ground in blue.
  float rim = pow(1.0 - max(0.0, dot(normal, eye)), 3.0);
  rgb += (1.0 - day) * vec3(.036,.046,.056) * rim * smoothstep(.1,1.5,point.y);
  rgb += fireGlow(point);
  float depth = dot(point - vec3(player.x, 0, player.z), forwardDir);
  vec3 haze = hazeColor(day);
  float fog =
      smoothstep(3.5, 19.0, max(depth, length(point.xz - player.xz) * .56));
  rgb += direct * shafts(point, eye, light) *
         (.045 + .09 * max(0.0, dot(-eye, light)));
  rgb = mix(rgb, haze, fog);
  vec3 edge = haze * .42;
  return mix(rgb, edge,
             smoothstep(fieldWidth*.5-4.0, fieldWidth*.5, max(abs(point.x),abs(point.z))));
}
#endif
