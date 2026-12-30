#version 330 core
in vec3 vertexPosition;
in vec2 vertexTexCoord;
out float floorY;
in vec3 vertexNormal;
in vec4 vertexColor;
in mat4 instanceTransform;
uniform bool instanced;
uniform mat4 mvp;
uniform mat4 matNormal;
uniform mat4 matModel;
uniform vec2 resolution;
uniform float snapPixels;
uniform float brimLift;
uniform int objectType;
uniform float dungeonTime;
out vec3 normal;
out vec3 world;
out vec4 color;

void main() {
  vec3 pos = vertexPosition;
  // Blender flips V on export. Interior meshes store the local grade there.
  floorY = objectType == 5 ? 1.0 - vertexTexCoord.y : 0.0;
  // Flex the brim from its inner seam, leaving the hat band and crown fixed.
  if (brimLift > 0.0 && pos.y < .30)
    pos.y += brimLift * smoothstep(.15, .35, length(pos.xz));
  // Only the hot, upper vertices of the torch move. Its bracket stays fixed.
  if (objectType == 5 && vertexColor.r > .98 && vertexColor.b < .4) {
    float h = max(0.0, pos.y - floorY - 1.43);
    float phase = dungeonTime * 9.0 + dot(matModel[3].xz, vec2(.91, .45));
    pos.x += h * (.23 * sin(phase - 4.0 * h) + .13 * cos(1.81 * phase));
    pos.z += h * .16 * sin(1.36 * phase + pos.x * 9.0);
    pos.y += h * .31 * sin(1.73 * phase + pos.z * 14.0);
  }
  if (objectType == 10)
    floorY = instanced ? instanceTransform[3].y : matModel[3].y;
  if (instanced) {
    world = (instanceTransform * vec4(pos,1)).xyz;
    normal = transpose(inverse(mat3(instanceTransform))) * vertexNormal;
    color = vertexColor * vec4(instanceTransform[0].w, instanceTransform[1].w, instanceTransform[2].w, 1);
    gl_Position = mvp * vec4(world,1);
  } else {
    world = (matModel * vec4(pos, 1)).xyz;
    normal = mat3(matNormal) * vertexNormal;
    color = vertexColor;
    gl_Position = mvp * vec4(pos, 1);
  }
  // Snapping the terrain and entrance separately shifts their interpolated
  // depths enough for dirt to break through the thin stone sill at low zoom.
  if (objectType == 2 && snapPixels > 0.0) {
    vec2 grid = resolution * .5 / snapPixels;
    gl_Position.xy = round(gl_Position.xy * grid) / grid;
  }
}
