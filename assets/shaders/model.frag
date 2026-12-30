// Surface entry point compiled with skybox.frag.
in vec3 normal;
in vec3 world;
in vec4 color;
uniform vec4 colDiffuse;
uniform int objectType;
uniform float hitFlash;
uniform bool chilled;
uniform sampler2D terrain;
uniform vec2 resolution;
uniform float treeFadeRadius;
const float bayer[16] =
    float[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
// Advance from the top of the framebuffer. Both scenes sample the same
// stationary grain, so retracing a step restores exactly the same edge.
bool insideWave() {
  vec2 uv = gl_FragCoord.xy / resolution;
  float crest = .055 * cos(6.2831853 * (uv.x - .5)) +
                .018 * sin(15.0 * uv.x + 4.0 * passage);
  const float halfWidth = .15;
  float front = mix(-.23, 1.23, passage) + crest;
  float wave = smoothstep(-halfWidth, halfWidth, front - (1.0 - uv.y));
  vec3 hash = fract(floor(gl_FragCoord.xyx) * vec3(.1031, .1030, .0973));
  hash += dot(hash, hash.yzx + 33.33);
  float grain = fract((hash.x + hash.y) * hash.z);
  // A light full-screen dissolve leaves both endpoints completely clean.
  float coverage = mix(wave, passage, .08);
  return grain >= 1.0 - coverage;
}

void main() {
  ivec2 p = ivec2(gl_FragCoord.xy) % 4;
  float threshold = (bayer[p.x + p.y * 4] + 0.5) / 16.0;
  bool interior = objectType == 10 || objectType == 5 || objectType == 6 || objectType == 7;
  if (passage > 0.0 && passage < 1.0 && (!highlighted || objectType == 6)) {
    if (interior != insideWave())
      discard;
  }
  vec3 delta = world - player;
  // Fully obscured sections must match the clear color, including their alpha.
  const vec3 dark = vec3(6, 7, 12) / 255.0;
  float fog = interior ? smoothstep(3.5, caveVisibility, length(delta)) : 0.0;
  if (fog >= 1.0) {
    finalColor = vec4(dark, 1.0);
    return;
  }
  bool entrance = objectType == 8 && passage == 0.0;
  if (objectType == 1 || ((objectType == 5 && world.y - floorY > .25) || (entrance && world.y > .25))) {
    vec3 offset = delta - vec3(0.0, 0.95, 0.0);
    float along = dot(offset, forwardDir);
    float radius = length(offset - along * forwardDir);
    float fade = objectType == 1 ? treeFadeRadius : 1.35;
    float coverage = smoothstep(.36 * fade, fade, radius);
    coverage = mix(coverage, 1.0, smoothstep(-0.55, 0.0, along));
    // Only cut away rock between the camera and the character. Avoid
    // switching the entire arch to a transparent canopy as they walk past.
    if (entrance)
      coverage = mix(coverage, 1.0, smoothstep(-.65, 0.0, dot(delta.xz, forwardDir.xz)));
    if (coverage < threshold)
      discard;
  }
  vec3 base = (objectType == 3 || objectType == 7) ? color.rgb : color.rgb * colDiffuse.rgb;
  float grade = (objectType == 5 || objectType == 7 || objectType == 10) ? floorY : groundLevel;
  vec3 rgb;
  bool gray = false;
  if (objectType == 0) {
    vec4 tile = texture(terrain, world.xz * vec2(1,-1)/fieldWidth+.5);
    if (tile.a == 0.0) discard;
    base = tile.rgb;
    gray = tile.a < .4;
  }
  if (gray) {
    float shade = meshVisibility(exteriorDepth, exteriorVP, world);
    rgb = round(base * levels) / levels * (.61 + .39 * shade) * mix(.19, 1.0, daylight(sunDirection())) + fireGlow(world);
  } else if (interior || (highlighted && passage >= 1.0)) {
    rgb = underground(base, world, normalize(normal), grade);
  } else {
    rgb = illuminate(base, world, normalize(normal));
    if (highlighted && objectType != 6 && passage > 0.0)
      rgb = mix(rgb, underground(base, world, normalize(normal), grade), passage);
  }
  if (meshShadows && !interior && passage < 1.0) {
    float mouth = 1.0 - smoothstep(.65, 3.3, 4.0 * (1.0 - textureLod(canopy, world.xz / fieldWidth + .5, 0.0).a));
    if (mouth > 0.0)
      rgb = mix(rgb, vec3(.42,.49,.49), groundMist(world) * mouth * .8 * (1.0 - passage));
  }
  if (highlighted && chilled)
    rgb = mix(rgb, vec3(.17,.67,1.0), .45);
  if (highlighted && hitFlash > 0.0)
    rgb = mix(rgb, vec3(1.0, .18, .12), (objectType == 2 ? .68 : .98) * smoothstep(0.0, 1.0, hitFlash));
  // Fade the dither pattern too, so moving the camera cannot expose tile edges.
  rgb = floor(clamp(rgb, 0.0, 1.0) * levels + threshold) / levels;
  finalColor = vec4(mix(rgb, dark, fog), highlighted ? 0.0 : 1.0);
}
