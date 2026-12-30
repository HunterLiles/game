#version 330 core
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform float outlinePercent;
uniform float hitFlash;
out vec4 finalColor;

void main() {
  ivec2 size = textureSize(texture0, 0);
  ivec2 pixel = ivec2(fragTexCoord * size);
  vec4 scene = texelFetch(texture0, pixel, 0);
  vec2 edge = abs(2.0 * fragTexCoord - 1.0);
  float vignette = smoothstep(.66, 1.06, max(edge.x, edge.y) + .08 * min(edge.x, edge.y));
  finalColor = vec4(mix(scene.rgb, vec3(1.0, .18, .12), .24 * vignette * hitFlash * hitFlash), 1.0);
  // Visible characters and interactable objects have zero alpha.
  if (scene.a < 0.5 || outlinePercent <= 0.0)
    return;

  float radius = max(1.0, size.y * outlinePercent * 0.01);
  int limit = int(ceil(radius));
  float nearest = radius + 1.0;
  for (int y = -limit; y <= limit; ++y) {
    for (int x = -limit; x <= limit; ++x) {
      ivec2 offset = ivec2(x, y);
      ivec2 samplePixel = clamp(pixel + offset, ivec2(0), size - 1);
      if (texelFetch(texture0, samplePixel, 0).a < 0.5)
        nearest = min(nearest, length(vec2(offset)));
    }
  }
  // Shade partial coverage at the outer edge for an even weight on diagonals.
  finalColor.rgb *= clamp(nearest - radius, 0.0, 1.0);
}
