#version 330

// =====================================================================================
//  pathTracer_sim.fs  --  eclairage de la scene (sol + lumieres) et du fluide
//
//  Ce shader dessine un quad plein ecran. Pour chaque pixel :
//    1. il lance un rayon camera dans la scene (sol, lumieres ponctuelles, ombres, rebonds diffus)
//    2. si le fluide est actif et plus proche que la scene, il eclaire le fluide avec les
//       memes lumieres et le compose par-dessus (sans refraction : le fond est vu en ligne droite)
//
//  Tout ce qui est "scene" vient maintenant d'uniforms : plus rien n'est ecrit en dur dans main().
//  Rendu hors ligne : remettre uSampleIndex a 0 au debut de chaque image de la video, puis
//  l'incrementer a chaque passe (ping-pong entre deux textures flottantes, ex. GL_RGBA16F).
// =====================================================================================

out vec4 FragColor;

uniform vec2 uResolution;

// Constantes
const float PI = 3.14159265359;

// --------------------------------------------------
// Uniforms : camera (meme base que flex.cpp : avant / droite / haut)
// --------------------------------------------------
uniform vec3 uCameraPosition;
uniform vec3 uCameraForward;     // unitaire
uniform vec3 uCameraRight;       // unitaire
uniform vec3 uCameraUp;          // unitaire
uniform float uFov;              // fov vertical, en degres

// Rendu progressif : index de l'echantillon actuel
uniform int uSampleIndex;
uniform sampler2D uPreviousFrame;

// --------------------------------------------------
// Uniforms : scene
// --------------------------------------------------

// Sol : plan horizontal (normale +y), support circulaire
uniform vec3  uFloorCenter;      // un point du plan (y = hauteur du sol)
uniform float uFloorRadius;
uniform vec3  uFloorAlbedo;
uniform float uFloorRoughness;

// Lumieres ponctuelles
#define MAX_LIGHTS 8
uniform int  uLightCount;
uniform vec3 uLightPosition[MAX_LIGHTS];
uniform vec3 uLightIntensity[MAX_LIGHTS];

// --------------------------------------------------
// Uniforms : fluide (textures produites par les passes profondeur / epaisseur / normales,
// meme resolution que uResolution)
// --------------------------------------------------
uniform bool      uFluidEnabled;     // false : le shader ne rend que la scene
uniform sampler2D uFluidDepth;       // R32F : profondeur lineaire normalisee [0,1] (near -> far)
uniform sampler2D uFluidThickness;   // R32F : epaisseur traversee, en unites monde ; 0 hors fluide
uniform sampler2D uFluidNormal;      // RGBA16F/32F : normale vue encodee dans [0,1], alpha=0 si invalide
uniform float uNear;                 // plan proche de la camera, en unites monde
uniform float uFar;                  // plan lointain de la camera, en unites monde
uniform vec3      uFluidAbsorption;  // absorption de Beer-Lambert par unite monde, par canal (0 = transparent)
uniform float     uFluidIor;         // indice de refraction (eau : 1.33), sert a Fresnel
uniform float     uFluidRoughness;   // rugosite de la surface (eau : 0.02 a 0.1)

// --------------------------------------------------
// Structures
// --------------------------------------------------

struct Ray {
    vec3 origin;
    vec3 direction;
};

struct Material {
    vec3 albedo;
    float roughness;
    float metallic;
    float ior;
};

struct Hit {
    float distance;
    vec3 position;
    vec3 normal;
    bool frontFace;
    Material material;
};

struct Plane {
    vec3 point;
    vec3 normal;
    float radius; // rayon du support circulaire
    Material material;
};

struct PointLight {
    vec3 position;
    vec3 intensity;
};

// --------------------------------------------------
// Construction des objets a partir des uniforms
// --------------------------------------------------

Plane makeFloor() {
    Plane plane;
    plane.point = uFloorCenter;
    plane.normal = vec3(0.0, 1.0, 0.0);
    plane.radius = uFloorRadius;

    plane.material.albedo = uFloorAlbedo;
    plane.material.roughness = uFloorRoughness;
    plane.material.metallic = 0.0;
    plane.material.ior = 1.5;

    return plane;
}

PointLight getLight(int i) {
    PointLight light;
    light.position = uLightPosition[i];
    light.intensity = uLightIntensity[i];
    return light;
}

// --------------------------------------------------
// Ray / Plane intersection
// --------------------------------------------------

bool intersectPlane(Ray ray, Plane plane, out Hit hit) {
    vec3 outwardNormal = normalize(plane.normal);

    float denominator = dot(ray.direction, outwardNormal);

    if (abs(denominator) < 0.000001) return false;

    float t = dot(plane.point - ray.origin, outwardNormal) / denominator;

    if (t <= 0.001) return false;

    // Support circulaire : on ignore les points hors du disque
    if (length(ray.origin + t * ray.direction - plane.point) > plane.radius) return false;

    hit.material = plane.material;

    hit.distance = t;
    hit.position = ray.origin + t * ray.direction;

    hit.frontFace = dot(ray.direction, outwardNormal) < 0.0;

    hit.normal = hit.frontFace
        ? outwardNormal
        : -outwardNormal;

    return true;
}

// --------------------------------------------------
// Scene intersection
// --------------------------------------------------

bool closestHit(Ray ray, Plane plane, out Hit closest) {
    closest.distance = 1e30;

    return intersectPlane(ray, plane, closest);
}

// --------------------------------------------------
// Camera ray generation
// --------------------------------------------------

Ray generateRay(vec2 uv) {
    float aspectRatio = uResolution.x / uResolution.y;

    float scale = tan(radians(uFov) * 0.5);

    vec2 screen = (uv * 2.0 - 1.0);

    screen.x *= aspectRatio;
    screen *= scale;

    Ray ray;

    ray.origin = uCameraPosition;

    ray.direction = normalize(uCameraForward + screen.x * uCameraRight + screen.y * uCameraUp);

    return ray;
}

// --------------------------------------------------
// Microfacet BRDF
// --------------------------------------------------

// Normal Distribution Function (GGX)
float distributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;

    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;

    float denominator = NdotH2 * (a2 - 1.0) + 1.0;

    return a2 / max(PI * denominator * denominator, 0.000001);
}

vec3 calculateF0(Material material) {
    float f0 = pow(
        (material.ior - 1.0) /
        (material.ior + 1.0),
        2.0
    );

    return mix(vec3(f0), material.albedo, material.metallic);
}


// Fresnel - Schlick approximation
vec3 fresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// Geometry - Schlick GGX
float geometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;

    return NdotV /
        (NdotV * (1.0 - k) + k);
}

// Geometry - Smith
float geometrySmith(
    vec3 N,
    vec3 V,
    vec3 L,
    float roughness
) {
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);

    float ggxV = geometrySchlickGGX(NdotV, roughness);
    float ggxL = geometrySchlickGGX(NdotL, roughness);

    return ggxV * ggxL;
}

// --------------------------------------------------
// Diffuse BRDF
// --------------------------------------------------

vec3 calculateDiffuse(Material material, vec3 F) {
    vec3 kd = (1.0 - F) * (1.0 - material.metallic);

    return kd * material.albedo / PI;
}

// --------------------------------------------------
// Specular BRDF - Cook Torrance
// --------------------------------------------------

vec3 calculateSpecular(
    Material material,
    vec3 N,
    vec3 V,
    vec3 L
) {
    vec3 H = normalize(V + L);

    float roughness = clamp(material.roughness, 0.045, 1.0);

    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    if (NdotV <= 0.0 || NdotL <= 0.0)
        return vec3(0.0);

    vec3 F0 = calculateF0(material);
    vec3 F = fresnelSchlick(VdotH, F0);

    float D = distributionGGX(N, H, roughness);
    float G = geometrySmith(N, V, L, roughness);

    return (D * G * F) /
        max(4.0 * NdotV * NdotL, 0.000001);
}

// --------------------------------------------------
// Shadow ray
// --------------------------------------------------

bool isOccluded(
    Ray ray,
    Plane plane,
    float maxDistance
) {
    Hit hit;

    if (intersectPlane(ray, plane, hit)) {
        if (hit.distance < maxDistance)
            return true;
    }

    return false;
}

// --------------------------------------------------
// Direct lighting
// --------------------------------------------------

// Contribution d'une seule lumiere ponctuelle
vec3 calculateDirectLighting(
    Hit hit,
    Ray cameraRay,
    PointLight light,
    Plane plane
) {
    vec3 N = hit.normal;
    vec3 V = normalize(cameraRay.origin - hit.position);

    vec3 toLight = light.position - hit.position;

    float distanceSquared = dot(toLight, toLight);
    float distanceToLight = sqrt(distanceSquared);

    vec3 L = toLight / distanceToLight;

    float NdotL = max(dot(N, L), 0.0);

    if (NdotL <= 0.0)
        return vec3(0.0);

    // Shadow ray
    Ray shadowRay;
    shadowRay.origin = hit.position + N * 0.001;
    shadowRay.direction = L;

    if (isOccluded(
        shadowRay,
        plane,
        distanceToLight - 0.002
    )) {
        return vec3(0.0);
    }

    // BRDF
    vec3 F0 = calculateF0(hit.material);
    vec3 H = normalize(V + L);

    vec3 F = fresnelSchlick(
        max(dot(V, H), 0.0),
        F0
    );

    vec3 diffuse = calculateDiffuse(hit.material, F);

    vec3 specular = calculateSpecular(
        hit.material,
        N,
        V,
        L
    );

    vec3 BRDF = diffuse + specular;

    // Inverse square law
    vec3 irradiance = light.intensity / distanceSquared;

    return BRDF * irradiance * NdotL;
}

// Somme sur toutes les lumieres actives
vec3 calculateAllLights(
    Hit hit,
    Ray cameraRay,
    Plane plane
) {
    vec3 total = vec3(0.0);
    int count = min(uLightCount, MAX_LIGHTS);

    for (int i = 0; i < count; i++) {
        total += calculateDirectLighting(hit, cameraRay, getLight(i), plane);
    }

    return total;
}

// --------------------------------------------------
// fonctions du path tracer
// --------------------------------------------------

// Generateur de nombres aleatoires

uint randomState;

uint pcgHash(inout uint state)
{
    state = state * 747796405u + 2891336453u;

    uint word = ((state >> ((state >> 28u) + 4u)) ^ state)
                * 277803737u;

    return (word >> 22u) ^ word;
}

float randomFloat()
{
    return float(pcgHash(randomState) >> 8u)
           * (1.0 / 16777216.0);
}

vec3 randomVec3() {
    return vec3(
        randomFloat(),
        randomFloat(),
        randomFloat()
    );
}


// echantillonnage d'une direction aleatoire dans l'hemisphere autour de la normale
vec3 randomCosineDirection() {
    float r1 = randomFloat();
    float r2 = randomFloat();

    float phi = 2.0 * PI * r1;

    float x = cos(phi) * sqrt(r2);
    float y = sin(phi) * sqrt(r2);
    float z = sqrt(1.0 - r2);

    return vec3(x, y, z);
}

vec3 localToWorld(vec3 direction, vec3 normal) {
    vec3 helper =
        abs(normal.x) > 0.9
        ? vec3(0.0, 1.0, 0.0)
        : vec3(1.0, 0.0, 0.0);

    vec3 tangent = normalize(cross(helper, normal));
    vec3 bitangent = cross(normal, tangent);

    return normalize(
        direction.x * tangent +
        direction.y * bitangent +
        direction.z * normal
    );
}

vec3 sampleDiffuseDirection(vec3 normal) {
    return localToWorld(
        randomCosineDirection(),
        normal
    );
}

// path tracer avec un nombre maximum de rebonds de 5

#define MAX_BOUNCES 5

vec3 tracePath(
    Ray ray,
    Plane plane
) {
    vec3 radiance = vec3(0.0);
    vec3 throughput = vec3(1.0);

    for (int bounce = 0; bounce < MAX_BOUNCES; bounce++) {

        Hit hit;

        // Find closest intersection
        if (!closestHit(ray, plane, hit)) {
            break;
        }

        // Direct lighting at current intersection
        radiance += throughput * calculateAllLights(hit, ray, plane);

        // Diffuse path sampling
        vec3 V = normalize(-ray.direction);
        vec3 nextDirection = sampleDiffuseDirection(hit.normal);

        // Keep the path throughput consistent with calculateDiffuse().
        vec3 H = normalize(V + nextDirection);
        vec3 F0 = calculateF0(hit.material);
        vec3 F = fresnelSchlick(
            max(dot(V, H), 0.0),
            F0
        );

        vec3 diffuseAlbedo =
            hit.material.albedo *
            (1.0 - hit.material.metallic) *
            (1.0 - F);

        if (max(
            diffuseAlbedo.r,
            max(diffuseAlbedo.g, diffuseAlbedo.b)
        ) < 0.0001) {
            break;
        }

        // Cosine-weighted sampling cancels the Lambertian BRDF / PDF.
        throughput *= diffuseAlbedo;

        // Generate next ray
        ray.origin = hit.position + hit.normal * 0.001;
        ray.direction = nextDirection;

        // Russian roulette
        if (bounce >= 2) {
            float survivalProbability = clamp(
                max(throughput.r, max(throughput.g, throughput.b)),
                0.05,
                0.95
            );

            if (randomFloat() > survivalProbability)
                break;

            throughput /= survivalProbability;
        }
    }

    return radiance;
}

// --------------------------------------------------
// Fluide : eclairage de la surface + composition avec le fond
// --------------------------------------------------

// Pas de refraction : le fond (background) est vu en ligne droite a travers le fluide,
// attenue par la loi de Beer-Lambert selon l'epaisseur traversee.
// Les lumieres ne donnent que des reflets speculaires sur la surface (le fluide n'a pas d'albedo).
// Le fluide ne projette pas d'ombre et ne recoit pas d'ombre (limite connue).
vec3 shadeFluid(
    Ray ray,
    float fluidDistance,
    vec3 normal,
    float thickness,
    vec3 background
) {
    Material water;
    water.albedo = vec3(0.0);
    water.roughness = uFluidRoughness;
    water.metallic = 0.0;
    water.ior = uFluidIor;

    vec3 position = ray.origin + ray.direction * fluidDistance;
    vec3 V = -ray.direction;

    // La normale reconstruite peut regarder dans le mauvais sens sur les bords
    vec3 N = normalize(normal);
    if (dot(N, V) < 0.0)
        N = -N;

    // Part de lumiere reflechie (Fresnel) et part transmise vers le fond
    vec3 F = fresnelSchlick(max(dot(N, V), 0.0), calculateF0(water));
    vec3 transmittance = exp(-uFluidAbsorption * thickness);

    vec3 color = (1.0 - F) * background * transmittance;

    // Reflets des lumieres sur la surface
    int count = min(uLightCount, MAX_LIGHTS);

    for (int i = 0; i < count; i++) {
        PointLight light = getLight(i);

        vec3 toLight = light.position - position;
        float distanceSquared = dot(toLight, toLight);
        vec3 L = toLight * inversesqrt(distanceSquared);

        float NdotL = max(dot(N, L), 0.0);

        if (NdotL <= 0.0)
            continue;

        color += calculateSpecular(water, N, V, L)
               * (light.intensity / distanceSquared)
               * NdotL;
    }

    return color;
}

// --------------------------------------------------
// Conversion de la normale Phase 3 vers l'espace monde
// La Phase 3 encode N_vue dans [0,1] : RGB = N_vue * 0.5 + 0.5.
// En espace vue OpenGL, +Z pointe vers la camera ; uCameraForward pointe
// depuis la camera vers la scene, d'ou le signe moins sur la composante Z.
// --------------------------------------------------
vec3 fluidNormalViewToWorld(vec3 encodedNormal) {
    vec3 Nview = normalize(encodedNormal * 2.0 - 1.0);
    return normalize(
        uCameraRight   * Nview.x +
        uCameraUp      * Nview.y -
        uCameraForward * Nview.z
    );
}

// --------------------------------------------------
// Main
// --------------------------------------------------

void main() {

    randomState = uint(gl_FragCoord.x) * 1973u + uint(gl_FragCoord.y) * 9277u + uint(uSampleIndex) * 26699u + 1u;

    // Pixel jitter
    vec2 jitter = vec2(
        randomFloat(),
        randomFloat()
    );

    vec2 uv = (gl_FragCoord.xy + jitter) / uResolution;

    Ray ray = generateRay(uv);

    Plane plane = makeFloor();

    // Path tracing de la scene (sol + lumieres)
    vec3 color = tracePath(ray, plane);

    // Fluide : lu au centre du pixel (pas de jitter), donc ses bords ne sont pas anti-crenelees.
    // Pour les adoucir : rendre les textures du fluide a une resolution plus grande et les reduire.
    if (uFluidEnabled) {
        ivec2 pixel = ivec2(gl_FragCoord.xy);

        // La profondeur Phase 2 est normalisee lineairement entre near et far.
        float depth01 = texelFetch(uFluidDepth, pixel, 0).r;
        float thickness = texelFetch(uFluidThickness, pixel, 0).r;
        vec4 encodedNormal = texelFetch(uFluidNormal, pixel, 0);

        // La couche d'epaisseur vaut 0 hors fluide ; alpha=0 signale une
        // normale invalide a la sortie de la Phase 3.
        bool hasFluid = (thickness > 0.00001) && (encodedNormal.a > 0.5);

        if (hasFluid) {
            float viewDepth = mix(uNear, uFar, clamp(depth01, 0.0, 1.0));

            // Profondeur sur l'axe camera -> distance parcourue sur le rayon.
            float rayForwardCos = dot(ray.direction, normalize(uCameraForward));
            if (rayForwardCos > 0.0001) {
                float fluidDistance = viewDepth / rayForwardCos;

                // Le fluide est-il devant la scene ?
                Hit sceneHit;
                float sceneDistance = closestHit(ray, plane, sceneHit) ? sceneHit.distance : 1e30;

                if (fluidDistance < sceneDistance) {
                    vec3 normalWorld = fluidNormalViewToWorld(encodedNormal.xyz);
                    color = shadeFluid(ray, fluidDistance, normalWorld, thickness, color);
                }
            }
        }
    }

    // Progressive accumulation
    if (uSampleIndex > 0) {
        vec3 previousColor = texture(
            uPreviousFrame,
            gl_FragCoord.xy / uResolution
        ).rgb;

        color = (
            previousColor * float(uSampleIndex) + color
        ) / float(uSampleIndex + 1);
    }

    // Keep the accumulated result linear.
    // The accumulation target must be a floating-point texture (e.g. GL_RGBA16F).
    FragColor = vec4(color, 1.0);
}