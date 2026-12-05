#include <metal_stdlib>

using namespace metal;

struct ItemIconVertex {
    packed_float3 position;
    packed_float3 normal;
    packed_float2 uv;
};

struct ItemIconUniforms {
    float4x4 transform;
    float4x4 normal;
    float4 light;
};

struct ItemIconOut {
    float4 position [[position]];
    float3 normal;
    float2 uv;
};

vertex ItemIconOut item_icon_vertex(uint id [[vertex_id]],
                                    const device ItemIconVertex* vertices [[buffer(0)]],
                                    constant ItemIconUniforms& uniforms [[buffer(1)]]) {
    ItemIconOut out;
    out.position = uniforms.transform * float4(float3(vertices[id].position), 1.0);
    out.normal = (uniforms.normal * float4(float3(vertices[id].normal), 0.0)).xyz;
    out.uv = float2(vertices[id].uv);
    return out;
}

fragment float4 item_icon_fragment(ItemIconOut in [[stage_in]],
                                   texture2d<float> albedo [[texture(0)]],
                                   constant ItemIconUniforms& uniforms [[buffer(1)]]) {
    constexpr sampler repeat_sampler(filter::linear, mip_filter::none, address::repeat);
    float4 color = albedo.sample(repeat_sampler, in.uv);
    if (color.a < 0.35) {
        discard_fragment();
    }
    float3 normal = normalize(in.normal);
    float lambert = abs(dot(normal, normalize(uniforms.light.xyz)));
    return float4(color.rgb * (0.38 + 0.62 * lambert), 1.0);
}
