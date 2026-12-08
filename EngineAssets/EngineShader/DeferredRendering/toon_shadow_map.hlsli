#ifndef __TOON_SHADOW_MAP_HLSLI__
#define __TOON_SHADOW_MAP_HLSLI__

#include "shadow_map.hlsli"

//	シャドウサンプル関数
float3 toon_shadowmap_fetch(int index, float3 texcoord)
{
    float3 texcoordUVW = float3(texcoord.xy, index + shadow_slice_offset);
    float depth = shadow_maps.SampleLevel(shadow_maps_sampler_state, texcoordUVW, 0).r;
    float factor = step(depth - shadow_map_constant_bias, texcoord.z);
    return lerp(shadow_attenuation, float3(1.0f, 1.0f, 1.0f), factor);
}

//	カスケード1枚分のシャドウサンプル
bool toon_shadowmap_sample_cascade(uint index, float3 world_position, float2x2 rot, out float3 light_attenuation)
{
    light_attenuation = float3(1.0f, 1.0f, 1.0f);

    //	シャドウ座標
    float4 shadow_position = mul(float4(world_position, 1.0f), light_view_projection_transform[index]);
    shadow_position /= shadow_position.w;

    //	境界クリップ
    float3 texcoord = float3(shadow_position.xy * float2(0.5f, -0.5f) + (float2)0.5f, shadow_position.z);
    if (!(all(texcoord >= (float3)0.0f) * all(texcoord <= (float3)1.0f)))
        return false;

    light_attenuation = toon_shadowmap_fetch(index, texcoord);
    return true;
}

//	シャドウサンプル
float4 toon_shadowing_process(float3 world_position, float4x4 view_matrix)
{
    float4 view_position = mul(float4(world_position, 1.0f), view_matrix);
    float view_depth = view_position.z / view_position.w;

    float angle = frac(sin(dot(world_position.xy, float2(12.9898f, 78.233f))) * 43758.5453f) * 3.14159265f * 2;
    float2x2 rot = { cos(angle), -sin(angle), sin(angle), cos(angle) };

    float3 light_attenuation = float3(1.0f, 1.0f, 1.0f);
    uint sm_index = shadow_map_max;
    for (uint index = 0; index < shadow_map_max; ++index)
    {
        if (index >= shadow_map_count)
            break;

        //	深度クリップ
        if (!(shadow_split_distance[index].x <= view_depth && view_depth <= shadow_split_distance[index].w))
            continue;

        if (!toon_shadowmap_sample_cascade(index, world_position, rot, light_attenuation))
            continue;
        sm_index = index;

        //	次のカスケードと重なる区間ではブレンド
        uint next_index = index + 1;
        if (next_index < shadow_map_count && shadow_split_distance[index].z < view_depth)
        {
            float3 next_attenuation;
            if (toon_shadowmap_sample_cascade(next_index, world_position, rot, next_attenuation))
            {
                float blend_length = max(shadow_split_distance[index].w - shadow_split_distance[index].z, 1e-5f);
                float blend = saturate((view_depth - shadow_split_distance[index].z) / blend_length);
                light_attenuation = lerp(light_attenuation, next_attenuation, blend);
            }
        }
        break;
    }

    return float4(light_attenuation, sm_index);
}

//	点光源/スポットライト用シャドウサンプル
float4 toon_shadowing_process_local(float3 world_position, float3 world_normal, float3 light_position)
{
    //	PCFで周囲のテクセルを参照しても自己遮蔽しないよう、法線方向へずらす
    {
        uint face = select_local_shadow_face(world_position - light_position);
        float4x4 transform = light_view_projection_transform[face];
        float face_depth = mul(float4(world_position, 1.0f), transform).w;  //  ビュー空間深度取得
        float projection_scale = length(float3(transform._11, transform._21, transform._31));

        float3 tex_size;
        shadow_maps.GetDimensions(tex_size.x, tex_size.y, tex_size.z);

        //	depthでの視錐台の幅は 2 x depth / 拡大率。それを解像度で割ると1テクセルの幅
        float texel_world_size = 2.0f * face_depth / (projection_scale * tex_size.x);

        //	テクセル数 + (PCFの半径 + 1)分、法線方向へずらす
        world_position += world_normal * texel_world_size * (shadow_bias[face].w + 1.0f);
    }

    //	ずらした位置で面を選び直す(面の境目で範囲外にならないように)
    uint index = select_local_shadow_face(world_position - light_position);

    float angle = frac(sin(dot(world_position.xy, float2(12.9898f, 78.233f))) * 43758.5453f) * 3.14159265f * 2;
    float2x2 rot = { cos(angle), -sin(angle), sin(angle), cos(angle) };

    //	シャドウ座標
    float4 shadow_position = mul(float4(world_position, 1.0f), light_view_projection_transform[index]);
    shadow_position /= shadow_position.w;

    //	範囲クリップ
    float3 texcoord = float3(shadow_position.xy * float2(0.5f, -0.5f) + (float2)0.5f, shadow_position.z);
    if (!(all(texcoord >= (float3)0.0f) * all(texcoord <= (float3)1.0f)))
        return float4(1.0f, 1.0f, 1.0f, shadow_map_max);

    float3 light_attenuation = toon_shadowmap_fetch(index, texcoord);
    return float4(light_attenuation, index);
}


#endif  //  __TOON_SHADOW_MAP_HLSLI__
