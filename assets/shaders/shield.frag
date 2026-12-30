#version 330 core
in vec3 normal;
uniform vec3 forward;
uniform float shieldCutoff;
uniform float tick;
out vec4 finalColor;

void main() {
  vec3 n = normalize(normal);
  float pole = dot(n, forward);
  if (pole < shieldCutoff) discard;

  // Tangent coordinates stay aligned with the caster through turns.
  vec2 p = vec2(dot(n, vec3(-forward.z, 0, forward.x)), n.y);
  float r = length(p);
  float rim = smoothstep(.59, .68, r);
  float angle = tick * .8;
  vec2 axis = vec2(cos(angle), sin(angle));
  vec2 q = abs(vec2(dot(p, axis), dot(p, vec2(-axis.y, axis.x))));
  float spark = abs(max(q.x, q.y) - .5) + min(q.x, q.y);
  float glint = 1.0 - smoothstep(.045, .095, spark);
  float ring = 1.0 - smoothstep(.008, .033, abs(r - .5));
  float diamond = 1.0 - smoothstep(.015, .053, abs(abs(p.x) + .75 * abs(p.y) - .15));
  float light = max(max(rim, glint), max(.44 * ring, .75 * diamond));
  vec3 blue = mix(vec3(.03, .3, 1.0), vec3(.18, .81, 1.0), light);
  blue = mix(blue, vec3(.8, 1.0, 1.0), smoothstep(.78, 1.0, light));
  finalColor = vec4(blue, .27 + .7 * light);
}
