// Tide: Shader Model 3.0 vertex displacement and per-pixel reflection.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

// The two shader stages use separate copies of the same periodic field.
// The vertex stage samples explicit LOD 0. World y is up, camera at (0,1,0).
sampler2D waves : register(s0);
sampler2D sky : register(s1);
float4 phase : register(c0);

float4 skyVS(float2 p : POSITION, out float2 uv : TEXCOORD0) : POSITION
{
    uv = p * float2(0.5, -0.5) + 0.5;
    uv.y /= 0.38;
    return float4(p.x - 1.0/640, p.y + 1.0/480, 1, 1);
}

float4 skyPS(float2 uv : TEXCOORD0) : COLOR
{
    return float4(tex2D(sky, uv).rgb, 1);
}

struct Surface {
    float4 clip : POSITION;
    float3 eye : TEXCOORD0;
    float4 uv : TEXCOORD1;
};

Surface seaVS(float2 xz : POSITION)
{
    Surface v;
    v.uv = xz.xyxy * float4(0.084, 0.12, -0.16, 0.22) + phase;
    float a = tex2Dlod(waves, float4(v.uv.xy, 0, 0)).r;
    float b = tex2Dlod(waves, float4(v.uv.zw, 0, 0)).r;
    float y = (a - 0.5) * 0.26 + (b - 0.5) * 0.09;
    v.eye = float3(xz.x, y - 1, xz.y);
    v.clip = float4(xz.x, 0.24 * xz.y + (4.0/3) * v.eye.y, xz.y - 0.8, xz.y);
    return v;
}

float3 normal(float4 uv, float z)
{
    float2 a = tex2D(waves, uv.xy).gb - 0.5;
    float2 b = tex2D(waves, uv.zw).gb - 0.5;
    float2 ripples = tex2D(waves, uv.xy * 4 + uv.zw).gb - 0.5;
    float2 slope = a * float2(0.35,0.5) + b * float2(-0.23,0.32);
    slope += ripples * (0.10 * saturate(1 - z * 0.13));
    slope *= saturate(1.25 - z * 0.035);
    return normalize(float3(-slope.x, 1, -slope.y));
}

float4 seaPS(float3 eye : TEXCOORD0, float4 uv : TEXCOORD1) : COLOR
{
    float3 n = normal(uv, eye.z);
    float3 view = normalize(eye);
    float3 ray = reflect(view, n);
    float2 tc = float2(0.5,1) + float2(0.5,-1.754386) * ray.xy / max(ray.z,0.1);
    float4 env = tex2Dlod(sky, float4(tc,0,0));
    float grazing = 1 - saturate(-dot(view,n));
    float fresnel = 0.22 + 0.78 * grazing * grazing * grazing;
    float3 deep = float3(0.008,0.092,0.14);
    float3 crest = float3(0.012,0.32,0.36);
    float3 sea = lerp(deep,crest,saturate(0.28 + (eye.y + 1) * 4 + 1.7*n.z));
    float3 glint = float3(1.2,0.78,0.32) * env.a;
    float3 haze = float3(0.48,0.38,0.49);
    return float4(lerp(lerp(sea,env.rgb,fresnel) + glint, haze, saturate(eye.z*0.018)),1);
}

// Diagnostic passes keep the same vertex shader and camera.
float4 heightPS(float3 eye : TEXCOORD0) : COLOR
{
    float k = saturate((eye.y + 1) * 4 + 0.5);
    return float4(k,k,k,1);
}

float4 normalPS(float3 eye : TEXCOORD0, float4 uv : TEXCOORD1) : COLOR
{
    float3 n = normal(uv, eye.z);
    return float4(0.5 + n.x * 2, 0.5 + n.z * 2, n.y, 1);
}

float4 meshPS() : COLOR
{
    return float4(0.15,0.9,0.87,1);
}
