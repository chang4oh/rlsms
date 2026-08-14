#version 100

precision highp float;

varying vec3 fragPosition;

uniform float time;

float hash13(vec3 p3) {
    p3 = fract(p3 * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec3 hash33(vec3 p3) {
    p3 = fract(p3 * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return fract((p3.xxy + p3.yxx) * p3.zyx);
}

float starLayer(vec3 dir, float cellSize, float sparsity, float twinkleSpeed) {
    vec3 cellCoord = dir * cellSize;
    vec3 cellId = floor(cellCoord);
    vec3 localPos = fract(cellCoord) - 0.5;

    float rnd = hash13(cellId);

    if (rnd > sparsity) return 0.0;

    vec3 offset = hash33(cellId) - 0.5;
    float dist = length(localPos - offset * 0.6);

    float starSize = mix(0.02, 0.06, hash13(cellId + 7.0));
    float core = smoothstep(starSize, 0.0, dist);

    float phase = hash13(cellId + 91.0) * 6.2831;
    float freq = mix(1.0, 3.0, hash13(cellId + 13.0));
    float twinkle = 0.6 + 0.4 * sin(time * twinkleSpeed * freq + phase);

    return core * twinkle;
}

void main() {
    vec3 dir = normalize(fragPosition);

    float horizonFactor = clamp(1.0 - abs(dir.y), 0.0, 1.0);
    vec3 skyTop = vec3(0.01, 0.01, 0.04);
    vec3 skyHorizon = vec3(0.03, 0.03, 0.09);
    vec3 skyColor = mix(skyTop, skyHorizon, horizonFactor * 0.5);

    float stars = 0.0;
    stars += starLayer(dir, 40.0,  0.06, 1.2) * 1.0;
    stars += starLayer(dir, 90.0,  0.05, 2.0) * 0.7;
    stars += starLayer(dir, 180.0, 0.04, 3.0) * 0.5;

    vec3 starColor = vec3(1.0, 0.98, 0.9);
    vec3 color = skyColor + starColor * stars;

    gl_FragColor = vec4(color, 1.0);
}