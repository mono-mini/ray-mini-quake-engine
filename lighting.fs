#version 430

in vec3 fragPosition;
in vec2 fragTexCoord;
in vec3 fragNormal;
in vec4 fragColor;

uniform sampler2D texture0;
uniform vec4 colDiffuse;

struct GpuLight {
    vec4 posRadius;   // xyz = position, w = radius
    vec4 colorPower;  // rgb = color, a = intensity
};

layout(std430, binding = 0) readonly buffer LightBuffer {
    uint lightCount;
    uint _pad0;
    uint _pad1;
    uint _pad2;
    GpuLight lights[];
};

uniform vec3 viewPos;
uniform vec4 ambientColor;

out vec4 finalColor;

void main() {
    vec4 texelColor = texture(texture0, fragTexCoord) * colDiffuse * fragColor;
    vec3 N = normalize(fragNormal);
    vec3 V = normalize(viewPos - fragPosition);

    vec3 lighting = ambientColor.rgb * texelColor.rgb;

    for (uint i = 0u; i < lightCount; ++i) {
        vec3 lp = lights[i].posRadius.xyz;
        float r = max(lights[i].posRadius.w, 0.001);
        vec3 col = lights[i].colorPower.rgb * lights[i].colorPower.a;

        vec3 toLight = lp - fragPosition;
        float dist = length(toLight);
        if (dist > r * 3.0) continue; // быстрое отсечение далёких ламп

        vec3 L = (dist > 0.0001) ? (toLight / dist) : vec3(0.0, 1.0, 0.0);
        float atten = 1.0 / (1.0 + (dist * dist) / (r * r));

        float diff = max(dot(N, L), 0.0);
        vec3 H = normalize(L + V);
        float spec = (diff > 0.0) ? pow(max(dot(N, H), 0.0), 32.0) : 0.0;

        lighting += col * atten * (diff * texelColor.rgb + vec3(spec * 0.35));
    }

    finalColor = vec4(lighting, texelColor.a);
}