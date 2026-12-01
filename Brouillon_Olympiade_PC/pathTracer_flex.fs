#version 330 core

uniform vec2  uResolution;
uniform vec3  uCameraPosition;
uniform vec3  uCameraForward;
uniform vec3  uCameraRight;
uniform vec3  uCameraUp;
uniform float uFov;
uniform float uNear;
uniform float uFar;
uniform int   uLightCount;
uniform int   uFluidEnabled;
uniform vec3  uFluidAbsorption;
uniform float uFluidIor;
uniform float uFluidRoughness;
uniform float uRefractionMultiplier;
uniform int   uEnvironmentEnabled;
uniform float uEnvironmentIntensity;
uniform float uEnvironmentRotation;
uniform float uEnvironmentMaxLod;
uniform sampler2D uFluidDepth;
uniform sampler2D uFluidThickness;
uniform sampler2D uFluidNormal;
uniform sampler2D uPreviousFrame;
uniform int uSampleIndex;
uniform sampler2D uEnvironment;
uniform sampler2D uFoamBuffer;

out vec4 FragColor;
const float EMPTY_DEPTH = 10000000.0;
const float INVALID_DEPTH_LIMIT = 1000.0;
const float PI = 3.14159265358979323846;

uint hash32(uint x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15;
    x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float random01(inout uint state) {
    state = hash32(state + 0x9e3779b9u);
    return float(state) * (1.0 / 4294967296.0);
}

vec2 directionToEquirect(vec3 d) {
    float u = atan(d.z, d.x) / (2.0 * PI) + 0.5 + uEnvironmentRotation / (2.0 * PI);
    float v = asin(clamp(d.y, -1.0, 1.0)) / PI + 0.5;
    return vec2(fract(u), clamp(v, 0.001, 0.999));
}
vec3 proceduralSky(vec3 d) {
    const vec3 ground = vec3(0.35, 0.30, 0.35) * 0.53;
    const vec3 horizon = vec3(1.0);
    const vec3 zenith = vec3(0.08, 0.37, 0.73);
    float skyT = pow(smoothstep(0.0, 0.4, d.y), 0.35);
    float aboveHorizon = smoothstep(-0.01, 0.0, d.y);
    float sun = pow(max(dot(d, normalize(vec3(0.3, 0.82, 0.45))), 0.0), 1500.0) * 16.0;
    return mix(ground, mix(horizon, zenith, skyT), aboveHorizon) + vec3(sun);
}

vec3 sampleEnvironment(vec3 pos, vec3 dir) {
    dir = normalize(dir);
    // Aucun plan ou support n'est ajoute sous le bac : les rayons de
    // reflection/refraction voient uniquement la skybox ou le ciel procedural.
    if (uEnvironmentEnabled != 0) {
        vec3 hdrRadiance = textureLod(uEnvironment, directionToEquirect(dir), 0.0).rgb;

        // Direction vers le soleil extraite de la rotation de la Directional Light
        // de Fluid ScreenSpace 1.unity (direction vers la lumiere, pas celle des rayons).
        // Le scene asset utilise sunIntensity=16 et sunInvSize=1500.
        const vec3 sunDirection = normalize(vec3(0.45677314, 0.39045627, -0.79931361));
        const vec3 sunColour = vec3(0.9231027, 0.9245283, 0.8416696);
        float sunLobe = pow(max(dot(dir, sunDirection), 0.0), 1500.0) * 16.0;

        return hdrRadiance * uEnvironmentIntensity + sunColour * sunLobe;
    }
    return proceduralSky(dir) * max(uEnvironmentIntensity, 1.0);
}

vec3 worldViewDir(vec2 uv) {
    float tanHalf = tan(radians(uFov) * 0.5);
    float aspect = uResolution.x / max(uResolution.y, 1.0);
    vec2 ndc = uv * 2.0 - 1.0;
    return normalize(uCameraForward + uCameraRight * (ndc.x * aspect * tanHalf)
                                   + uCameraUp * (ndc.y * tanHalf));
}

vec3 closestFaceNormal(vec3 p) {
    vec3 o = vec3(3.0, 1.8, 1.1) - abs(p);
    if (o.x < o.y && o.x < o.z) return vec3(sign(p.x), 0.0, 0.0);
    if (o.y < o.z) return vec3(0.0, sign(p.y), 0.0);
    return vec3(0.0, 0.0, sign(p.z));
}
vec3 smoothEdgeNormals(vec3 normal, vec3 worldPos) {
    vec3 localPos = worldPos - vec3(3.0, 1.8, 1.1);
    vec3 o = vec3(3.0, 1.8, 1.1) - abs(localPos);
    float faceWeight = max(0.0, min(o.x, o.z));
    vec3 faceNormal = closestFaceNormal(localPos);
    float cornerWeight = 1.0 - clamp(abs(o.x - o.z) * 6.0, 0.0, 1.0);
    faceWeight = 1.0 - smoothstep(0.0, 0.01, faceWeight);
    faceWeight *= 1.0 - cornerWeight;
    return normalize(mix(normal, faceNormal, clamp(faceWeight, 0.0, 1.0)));
}

float calculateReflectance(vec3 inDir, vec3 normal, float iorA, float iorB) {
    float ratio = iorA / iorB;
    float cosIn = clamp(-dot(inDir, normal), 0.0, 1.0);
    float sinSqOut = ratio * ratio * (1.0 - cosIn * cosIn);
    if (sinSqOut >= 1.0) return 1.0;
    float cosOut = sqrt(max(0.0, 1.0 - sinSqOut));
    float rPerp = (iorA * cosIn - iorB * cosOut) / (iorA * cosIn + iorB * cosOut);
    float rPara = (iorB * cosIn - iorA * cosOut) / (iorB * cosIn + iorA * cosOut);
    return 0.5 * (rPerp * rPerp + rPara * rPara);
}
vec3 calculateRefraction(vec3 inDir, vec3 normal, float iorA, float iorB) {
    float ratio = iorA / iorB;
    float cosIn = clamp(-dot(inDir, normal), 0.0, 1.0);
    float sinSqOut = ratio * ratio * (1.0 - cosIn * cosIn);
    if (sinSqOut > 1.0) return vec3(0.0);
    return ratio * inDir + (ratio * cosIn - sqrt(max(0.0, 1.0 - sinSqOut))) * normal;
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec2 pixelUV = gl_FragCoord.xy / uResolution;
    uint rng = hash32(uint(pixel.x) * 1973u + uint(pixel.y) * 9277u + uint(uSampleIndex) * 26699u + 0x68bc21ebu);
    vec2 jitter = vec2(random01(rng), random01(rng)) - 0.5;
    vec2 uv = clamp(pixelUV + jitter / uResolution, vec2(0.0), vec2(1.0));

    float depth = texture(uFluidDepth, uv).r;
    vec4 foamData = texture(uFoamBuffer, uv);
    float foam = clamp(foamData.r, 0.0, 1.0);
    float foamDepth = foamData.b;
    vec3 viewDir = worldViewDir(uv);
    vec3 colour;

    // Le shader source traite tout depth > 1000 comme du fond : cela evite que
    // l'interpolation bilineaire du sentinel 10 000 000 cree un faux bord de fluide.
    if (uFluidEnabled == 0 || depth > INVALID_DEPTH_LIMIT) {
        vec3 background = sampleEnvironment(uCameraPosition, viewDir);
        colour = mix(background, vec3(1.0), foam);
    } else {
        float thickness = max(texture(uFluidThickness, uv).r, 0.0);
        vec3 normal = texture(uFluidNormal, uv).xyz;
        if (dot(normal, normal) < 1e-8) normal = -viewDir;
        else normal = normalize(normal);
        if (dot(normal, viewDir) > 0.0) normal = -normal;

        vec3 hitPoint = uCameraPosition + viewDir * depth;
        vec3 smoothNormal = smoothEdgeNormals(normal, hitPoint);
        normal = normalize(normal + smoothNormal * 6.0 * max(0.0, dot(normal, smoothNormal)));
        if (dot(normal, viewDir) > 0.0) normal = -normal;

        float ior = max(uFluidIor, 1.0001);
        float reflectWeight = calculateReflectance(viewDir, normal, 1.0, ior);
        vec3 refractDir = calculateRefraction(viewDir, normal, 1.0, ior);
        vec3 reflectDir = normalize(viewDir - 2.0 * dot(viewDir, normal) * normal);

        if (dot(refractDir, refractDir) < 1e-8) {
            reflectWeight = 1.0;
            colour = sampleEnvironment(hitPoint, reflectDir);
        } else {
            vec3 exitPoint = hitPoint + refractDir * thickness * max(uRefractionMultiplier, 0.0);
            vec3 transmission = exp(-thickness * max(uFluidAbsorption, vec3(0.0)));
            vec3 reflectColour = sampleEnvironment(hitPoint, reflectDir);
            // Meme composition que FluidRender.shader : la foam eclaircit la
            // refraction ; la reflection n'est recouverte que si la foam est devant l'eau.
            vec3 refractColour = mix(sampleEnvironment(exitPoint, viewDir), vec3(1.0), foam) * transmission;
            if (foam > 0.0 && foamDepth < depth)
                reflectColour = mix(reflectColour, vec3(1.0), foam);
            colour = mix(refractColour, reflectColour, clamp(reflectWeight, 0.0, 1.0));
        }
    }

    // Accumulation progressive : un nouvel echantillon par appel, pixel par pixel.
    if (uSampleIndex > 0) {
        vec3 previous = texelFetch(uPreviousFrame, pixel, 0).rgb;
        float n = float(uSampleIndex + 1);
        colour = previous + (colour - previous) / n;
    }
    FragColor = vec4(max(colour, vec3(0.0)), 1.0);
}
