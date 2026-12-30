#version 330 core

layout(location=0) in vec2 cellPosition;
uniform int density;
uniform mat4 mvp;
uniform vec3 player;
uniform vec3 forwardDir;
uniform vec2 trail;
uniform float time;
uniform float bladeHeight;
uniform float pixelsPerUnit;
uniform ivec4 grassGrid; // World cell origin, width and depth.
uniform vec2 groundHalfSize;
uniform float grassMargin;
uniform float fieldWidth;
uniform sampler2D canopy;
uniform float windStrength;
uniform int objectType;
uniform mat4 caveSpace;
uniform sampler2D grassMask;
uniform sampler2D gusts;
uniform sampler2D ripples;

out vec3 normal;
out float floorY;
out vec3 world;
out vec4 color;

// Two edges at the root and middle, then a single tip.
const vec2 shape[5] = vec2[5](vec2(-1, 0), vec2(1, 0), vec2(-0.64, 0.55),
                              vec2(0.64, 0.55), vec2(0, 1));

vec4 variation(uint id) {
  uvec4 bits = id * 747796405u + uvec4(173u, 617u, 1153u, 2377u);
  bits = (bits ^ (bits >> 16u)) * 2246822519u;
  bits = (bits ^ (bits >> 13u)) * 3266489917u;
  return vec4(bits ^ (bits >> 16u)) / 4294967296.0;
}

void main() {
  // Move the draw window by whole cells. Each blade keeps its world seed.
  int index = gl_InstanceID / density;
  ivec2 cell = objectType == 7
      ? grassGrid.xy + ivec2(index % grassGrid.z, index / grassGrid.z)
      : ivec2(cellPosition);
  uint layer = uint(gl_InstanceID % density);
  // Three blades share a fixed tuft center and wind sample. Keep individual
  // roots for path edges, cave floor masking and contact with the player.
  uint key = uint(cell.x) * 73856093u ^ uint(cell.y) * 19349663u;
  vec4 tuft = variation(key ^ (layer / 3u) * 83492791u);
  vec4 seed = variation(key ^ layer * 83492791u ^ 0xb5297a4du);
  vec2 center = vec2(cell) + tuft.xy;
  vec2 spread = seed.xy - .5;
  vec2 root = center + spread * .16;
  bool cave = objectType == 7;
  float fade;
  float ground = 0.0;
  if (cave) {
    fade = 1.0 - smoothstep(8.0, 10.0, length(root - player.xz));
  } else {
    // Convert the root's distance from each screen edge to ground units.
    vec2 screen = (mvp * vec4(root.x, 0.0, root.y, 1.0)).xy;
    vec2 inset = (1.0 - abs(screen)) * groundHalfSize;
    fade = smoothstep(0.0, 3.0, min(inset.x, inset.y) + grassMargin);

  }
  if (fade <= 0.0) {
    gl_Position = vec4(2, 2, 2, 1);
    return;
  }
  vec2 groundUV = root * vec2(1,-1) / fieldWidth + .5;
  float edge = step(.9,textureLod(grassMask,groundUV,0.0).a) *
               smoothstep(2.2,3.25,4.0 * (1.0 - textureLod(canopy, root / fieldWidth + .5, 0.0).a));
  if (cave) {
    vec2 local = (caveSpace * vec4(root.x, 0, root.y, 1)).xz;
    vec2 size = vec2(textureSize(grassMask, 0)) * .5;
    vec2 uv = vec2(.5 + local.x / size.x, (.5 - local.y) / size.y);
    bool onGrid = all(greaterThanEqual(uv, vec2(0))) && all(lessThan(uv, vec2(1)));
    vec2 sampleRG = onGrid ? textureLod(grassMask, uv, 0.0).rg : vec2(0);
    edge = sampleRG.r;
    ground = (sampleRG.g*255.0 - 128.0)/32.0;
  }
  float patch = textureLod(gusts, center * 0.12 + 0.5, 0.0).r;
  float clump = smoothstep(0.26, 0.73, patch);
  if (cave) edge *= smoothstep(.39, .63, patch);
  if (seed.w > edge * (0.48 + 0.52 * clump)) {
    gl_Position = vec4(2, 2, 2, 1);
    return;
  }

  // Blend toward simpler silhouettes as the ground covers fewer pixels.
  float detail = smoothstep(16.0, 40.0, pixelsPerUnit);
  vec2 flow = vec2(0.91, 0.41);
  float gust = textureLod(gusts, center * 0.055 - flow * time * 0.105, 0.0).r;
  float ripple =
      textureLod(ripples, center * .06 - vec2(.065, .012) * time, 0.0).r;
  vec2 wind =
      flow * (gust * 2.6 - 0.95) +
      vec2(-flow.y, flow.x) * (ripple - 0.5) * mix(.15, .45, detail);

  // Bend away from the character and along the short wake behind it.
  vec2 offset = root - player.xz;
  float behind =
      clamp(-dot(offset, trail) / max(dot(trail, trail), 0.001), 0.0, 1.0);
  vec2 away = offset + trail * behind;
  float contact =
      (1.0 - smoothstep(0.12, 0.66, length(away))) * (1.0 - behind * 0.58);
  contact *= 1.0 - smoothstep(0.0, 0.4, player.y-ground);
  vec2 push = (away / max(length(away), 0.1) + trail * 0.8) * contact;

  vec2 vertex = shape[gl_VertexID];
  float t = vertex.y;
  float size = mix(tuft.z, seed.z, mix(.45, 1.0, detail));
  float height = bladeHeight * (0.48 + 0.60 * size) * (0.62 + 0.58 * clump) *
                 (0.5 + 0.5 * edge);
  height *= fade;
  vec2 bend = spread * mix(.34, .68, detail) + windStrength * wind + push;
  vec2 right = normalize(vec2(-forwardDir.z, forwardDir.x));
  float halfWidth = (.022 + tuft.w * .023) * mix(1.5, 1.35, detail);
  // Target a 1.6-pixel base without oversized blades in tiny windows.
  halfWidth = max(halfWidth, min(.075, .8 / pixelsPerUnit));
  vec2 point = root + right * vertex.x * halfWidth +
               bend * height * t * t;
  floorY = ground;
  world = vec3(point.x, ground + height * t * (1.0 - 0.66 * contact), point.y);
  normal = normalize(vec3(bend.x, 1.0, bend.y));
  vec3 tip = mix(vec3(.27, .55, .35), vec3(.64, .72, .30),
                 clump * .6 + size * .4);
  color = vec4(mix(vec3(.09, .22, .16), tip, t), 1.0);
  gl_Position = mvp * vec4(world, 1.0);
}
