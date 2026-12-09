#version 330 core

in vec3 FragPos;
in vec3 Normal;
in float Material;

out vec4 FragColor;

#define MAX_LIGHTS 12

uniform vec3      viewPos;
uniform int       uLightCount;
uniform vec3      uLightPos[MAX_LIGHTS];
uniform vec3      uLightColor[MAX_LIGHTS];
uniform float     uLightIntensity[MAX_LIGHTS];

uniform float     uTime;
uniform vec3      uAmbient;
uniform vec3      uFogColor;
uniform float     uFogDensity;
uniform vec2      uResolution;
uniform float     uHum;      // slow global brightness pulse (low-horror hum)
uniform float     uDim;      // rare gentle global dim

// ---- procedural noise helpers (no external textures) ----
float hash1(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash1(i);
    float b = hash1(i + vec2(1.0, 0.0));
    float c = hash1(i + vec2(0.0, 1.0));
    float d = hash1(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
float fbm(vec2 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; i++)
    {
        v += a * vnoise(p);
        p *= 2.0;
        a *= 0.5;
    }
    return v;
}

// ---- procedural materials ----
// 0 = wallpaper (walls), 1 = carpet (floor), 2 = ceiling tiles, 3 = fluorescent panel
void buildMaterial(out vec3 albedo, out vec3 emissive, out float rough)
{
    emissive = vec3(0.0);
    rough = 0.95;

    if (Material < 0.5)
    {
        // WALL: pick a 2D coord aligned to the wall plane
        vec2 wc = abs(Normal.x) > 0.5 ? vec2(FragPos.z, FragPos.y)
                                      : vec2(FragPos.x, FragPos.y);
        vec3 base = vec3(0.74, 0.69, 0.44);           // sickly backrooms yellow
        float stripes = 0.5 + 0.5 * sin(wc.x * 22.0);  // faint vertical wallpaper stripes
        base *= 0.90 + 0.10 * stripes;
        float mottle = fbm(wc * 1.7);                  // discoloured mottling
        base *= 0.82 + 0.28 * mottle;
        float stain = smoothstep(0.58, 0.92, fbm(wc * 0.45 + 7.3)); // damp stains
        base = mix(base, base * vec3(0.55, 0.52, 0.40), stain * 0.6);
        float seam = smoothstep(0.02, 0.0, abs(fract(wc.y / 2.4) - 0.5) - 0.48); // horizontal seams
        base *= 1.0 - 0.35 * seam;
        albedo = base;
    }
    else if (Material < 1.5)
    {
        // FLOOR: damp carpet
        vec2 fc = FragPos.xz;
        vec3 base = vec3(0.55, 0.52, 0.33);
        float fiber = vnoise(fc * 46.0);               // carpet fibres
        base *= 0.85 + 0.20 * fiber;
        float blot = fbm(fc * 0.9);                    // traffic / damp blotches
        base = mix(base, base * vec3(0.62, 0.60, 0.46), smoothstep(0.45, 0.85, blot));
        albedo = base;
        rough = 1.0;
    }
    else if (Material < 2.5)
    {
        // CEILING: drop-ceiling tiles with grid + speckle
        vec2 cc = FragPos.xz;
        vec3 base = vec3(0.80, 0.79, 0.72);
        float speck = vnoise(cc * 30.0);
        base *= 0.90 + 0.14 * speck;
        float lx = smoothstep(0.03, 0.0, abs(fract(cc.x / 1.2) - 0.5) - 0.47);
        float lz = smoothstep(0.03, 0.0, abs(fract(cc.y / 1.2) - 0.5) - 0.47);
        base *= 1.0 - 0.45 * max(lx, lz);
        float dirt = smoothstep(0.55, 0.95, fbm(cc * 0.6));
        base = mix(base, base * vec3(0.7, 0.68, 0.6), dirt * 0.5);
        albedo = base;
    }
    else
    {
        // FLUORESCENT PANEL: emissive, slightly cool, subtle flicker handled via intensity
        albedo = vec3(1.0);
        float edge = vnoise(FragPos.xz * 6.0);
        emissive = vec3(0.98, 0.97, 0.86) * (0.85 + 0.15 * edge);
        rough = 0.4;
    }
}

void main()
{
    vec3 albedo; vec3 emissive; float rough;
    buildMaterial(albedo, emissive, rough);

    vec3 N = normalize(Normal);

    // Emissive panels are self-lit and skip the expensive light loop
    if (Material > 2.5)
    {
        vec3 lit = emissive * uHum;
        float dist = length(viewPos - FragPos);
        float fogF = exp(-uFogDensity * uFogDensity * dist * dist);
        lit = mix(uFogColor, lit, fogF);
        FragColor = vec4(lit, 1.0);
        return;
    }

    vec3 ambient = uAmbient * albedo * uHum;

    vec3 lighting = vec3(0.0);
    for (int i = 0; i < uLightCount; i++)
    {
        vec3 L = uLightPos[i] - FragPos;
        float dist = length(L);
        vec3 Ld = L / dist;
        float ndotl = max(dot(N, Ld), 0.0);

        // inverse-quadratic-ish attenuation with a soft cutoff
        float atten = 1.0 / (1.0 + 0.06 * dist + 0.018 * dist * dist);
        atten *= (1.0 - smoothstep(8.0, 30.0, dist));

        vec3 radiance = uLightColor[i] * uLightIntensity[i];
        lighting += radiance * (ndotl * albedo) * atten;
    }

    vec3 result = (ambient + lighting) * uDim;

    // exponential-squared fog for depth + dread
    float viewDist = length(viewPos - FragPos);
    float fogF = exp(-uFogDensity * uFogDensity * viewDist * viewDist);
    result = mix(uFogColor * uHum, result, fogF);

    // subtle film grain + vignette (low-horror atmosphere, never a hard flash)
    vec2 sc = gl_FragCoord.xy / uResolution;
    float grain = hash1(sc * uResolution + uTime);
    result += (grain - 0.5) * 0.035;
    float vig = smoothstep(1.15, 0.35, length(sc - 0.5));
    result *= mix(0.72, 1.0, vig);

    FragColor = vec4(result, 1.0);
}

