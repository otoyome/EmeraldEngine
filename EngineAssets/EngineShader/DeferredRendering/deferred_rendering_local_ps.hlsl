#include "deferred_rendering.hlsli"

#include "toon_shadow_map.hlsli"

float4 main(VS_OUT pin) : SV_TARGET
{
    //  GBufferテクスチャから情報をデコードする
    GBufferData data = get_gbuffer_data(pin.texcoord);

    float3 total_diffuse = (float3) 0, total_specular = (float3) 0;
    if (data.shading_model != shading_model_unlit)
    {
        light_data local_light = deferred_light_data;
        float3 L = data.w_position.xyz - local_light.position.xyz;
        float len = length(L);
        if (len * local_light.inv_range < 1.0f)
        {
            L /= len;

            float shading_attenuation = calc_light_distance_attenuation(len, local_light.inv_range);
            //  スポットライトだけ角度減衰を掛ける
            if (get_light_type(local_light.attribute) == light_type_spot)
            {
                shading_attenuation *= calc_spot_cone_attenuation(local_light, L);
            }

            float3 shadowing_attenuation = 1;
            if (IsGBufferFlags(data, material_attribute_shadow_receiver) &&
                local_light.attribute & light_flag_use_shadow)
            {
                if (IsToonShadowPixel(data))
                    shadowing_attenuation = toon_shadowing_process_local(data.w_position, normalize(data.w_normal), local_light.position.xyz).rgb;
                else
                    shadowing_attenuation = shadowing_process_local(data.w_position, normalize(data.w_normal), local_light.position.xyz).rgb;
            }

            LightingData lighting_data;
            lighting_data.shading_attenuation = shading_attenuation;
            lighting_data.shadowing_attenuation = shadowing_attenuation;
            lighting_data.direction = L;
            lighting_data.color = local_light.color;
            lighting_data.camera_position = camera_position.xyz;
            lighting_data.local_light = true;
            DirectLighting result = integrate_bxdf(data, lighting_data);
            total_diffuse += result.diffuse;
            total_specular += result.specular;
        }
    }

    return float4(total_diffuse + total_specular, 1);
}
