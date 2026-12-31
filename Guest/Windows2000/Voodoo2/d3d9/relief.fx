// Relief. MIT licence. The same pair of maps feeds all four techniques.
// UV increases downward. The top of the relief is 1 and its base is 0.
texture enamel, profile;
sampler2D ink = sampler_state {
    Texture = <enamel>;
    AddressU = CLAMP; AddressV = CLAMP;
    MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE;
};
sampler2D field = sampler_state {
    Texture = <profile>;
    AddressU = CLAMP; AddressV = CLAMP;
    MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE;
};
float4 eye, lamp;
static const float depth = 16.0 / 512;

struct Point {
    float4 position : POSITION;
    float2 uv : TEXCOORD0;
    float3 view : TEXCOORD1;
};

Point project(float2 p : POSITION) {
    Point q;
    q.position = float4(p + float2(-1.0 / 640, 1.0 / 480), 0.5, 1);
    q.uv = 0.5 + p * float2(0.5, -0.375);
    q.view = eye.xyz + (float3(0.5, 0.5, 0) - float3(q.uv, 0)) * 0.85;
    return q;
}

// The enamel carries a second material in its alpha channel. A warm
// key and cool fill pick out the outlines of the polished brass.
float4 illuminate(float2 uv, float3 view, float visibility) {
    float4 colour = tex2D(ink, uv);
    float3 n = normalize(2 * tex2D(field, uv).xyz - 1);
    float3 l = normalize(lamp.xyz);
    float3 h = normalize(normalize(view) + l);
    float lit = saturate(dot(n,l));
    float gloss = pow(saturate(dot(n,h)), 24);
    float rim = saturate(dot(n,float3(.75,.5,.42)));
    float3 ambient = float3(.36,.40,.49) + rim * float3(.14,.23,.36);
    float3 light = colour.rgb * lit * float3(1.32,1.23,1.07);
    light += gloss * colour.a * float3(1.28,1.19,1.05);
    return float4(colour.rgb * ambient + visibility * light, 1);
}

float4 normalMap(float2 uv : TEXCOORD0, float3 view : TEXCOORD1) : COLOR0 {
    return illuminate(uv,view,1);
}

float4 offsetMap(float2 uv : TEXCOORD0, float3 view : TEXCOORD1) : COLOR0 {
    float height = tex2D(field,uv).a;
    return illuminate(uv + (height - .4) * depth * view.xy / view.z, view, 1);
}

float4 reliefMap(float2 uv : TEXCOORD0, float3 view : TEXCOORD1,
                 uniform bool shadows) : COLOR0 {
    float2 dx = ddx(uv), dy = ddy(uv);
    float2 ray = depth * view.xy / view.z;
    float2 top = uv + .6 * ray;
    // Step down until the ray enters the surface. Interpolate across
    // the sign change to prevent visible layers on shallow ramps.
    float old = 1, hit = 1;
    [loop] for (int i = 0; i <= 24; ++i) {
        float t = i / 24.0;
        float gap = (1 - t) - tex2Dgrad(field, top - t * ray, dx, dy).a;
        if (gap <= 0) {
            hit = max(0, t + gap / (24 * (old - gap)));
            break;
        }
        old = gap;
    }
    float2 at = top - hit * ray;
    float visibility = 1;
    if (shadows) {
        // Follow the ray from the contact point back toward the light.
        float2 toward = depth * lamp.xy / lamp.z;
        [unroll] for (int j = 1; j <= 10; ++j) {
            float rise = j * .075;
            float block = tex2Dgrad(field, at + rise * toward, dx, dy).a;
            visibility = min(visibility, 1 - saturate((block - (1 - hit + rise) - .025) * 8));
        }
    }
    return illuminate(at,view,visibility);
}

technique Cast { pass draw {
    VertexShader = compile vs_3_0 project();
    PixelShader = compile ps_3_0 reliefMap(true);
} }
technique Relief { pass draw {
    VertexShader = compile vs_3_0 project();
    PixelShader = compile ps_3_0 reliefMap(false);
} }
technique Offset { pass draw {
    VertexShader = compile vs_2_0 project();
    PixelShader = compile ps_2_0 offsetMap();
} }
technique Normal { pass draw {
    VertexShader = compile vs_2_0 project();
    PixelShader = compile ps_2_0 normalMap();
} }
