#ifndef __PACK_FUNCTIONS_HLSLI__
#define __PACK_FUNCTIONS_HLSLI__

//  float2 <> uint
uint PackFloat2ToUInt(float2 value)
{
    uint a16 = f32tof16(value.x);
    uint b16 = f32tof16(value.y);
    uint abPacked = (a16 << 16) | b16;
    return abPacked;
}
float2 UnpackUIntToFloat2(uint packedValue)
{
    float2 result;
    result.x = f16tof32(packedValue >> 16);
    result.y = f16tof32(packedValue);
    return result;
}

//	float2 <> float
float PackFloat2ToFloat(float2 value)
{
    return asfloat(PackFloat2ToUInt(value));
}

float2 UnpackFloatToFloat2(float packedValue)
{
    return UnpackUIntToFloat2(asuint(packedValue));
}

//  16bit UNORM <> float
float EncodeUIntToUNorm16(uint value)
{
    return (float) (value & 0xFFFFu) / 65535.0f;
}

uint DecodeUNorm16ToUInt(float value)
{
    return (uint) (saturate(value) * 65535.0f + 0.5f);
}

//  8bit UNORM <> float
float EncodeUIntToUNorm8(uint value)
{
    return (float) (value & 0xFFu) / 255.0f;
}

uint DecodeUNorm8ToUInt(float value)
{
    return (uint) (saturate(value) * 255.0f + 0.5f);
}

// float と bool <> 32bit float
float PackFloatAndBoolToFloat(float value, bool flag)
{
    return asfloat((asuint(value) & ~1u) | (flag ? 1u : 0u));
}

float UnpackFloatToFloatAndBool(float packed, out bool flag)
{
    uint bits = asuint(packed);
    flag = (bits & 1u) != 0;
    return asfloat(bits & ~1u);
}

// float と bool <> 8bit UNORM
float PackFloatAndBoolToUnorm8(float value, bool flag)
{
    uint v = (uint)(saturate(value) * 127.0f + 0.5f);
    return EncodeUIntToUNorm8((v << 1) | (flag ? 1u : 0u));
}

float UnpackUnorm8ToFloatAndBool(float packed, out bool flag)
{
    uint bits = DecodeUNorm8ToUInt(packed);
    flag = (bits & 1u) != 0;
    return (float)(bits >> 1) / 127.0f;
}

//  Octahedral 法線エンコード
//  https://liamtyler.github.io/posts/octahedral_analysis/
uint PackNormal(float3 n)
{
    n /= (abs(n.x) + abs(n.y) + abs(n.z));
    float2 p = (n.z >= 0.0) ? n.xy : (1.0 - abs(n.yx)) * sign(n.xy);
    uint x = (uint)((p.x * 0.5 + 0.5) * 65535.0);
    uint y = (uint)((p.y * 0.5 + 0.5) * 65535.0);
    return (x << 16) | y;
}

//  Octahedral 法線デコード
float3 UnpackNormal(uint p)
{
    float2 f;
    f.x = ((p >> 16) & 0xFFFF) / 65535.0 * 2.0 - 1.0;
    f.y = ( p        & 0xFFFF) / 65535.0 * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.xy += (n.xy >= 0.0 ? -t : t);
    return normalize(n);
}

//  Signed Octahedron 法線エンコード
float3 EncodeSignedOctahedronNormal(float3 n)
{
    n /= (abs(n.x) + abs(n.y) + abs(n.z));
    float3 encoded;
    encoded.x = ( n.x + n.y) * 0.5f + 0.5f;
    encoded.y = (-n.x + n.y) * 0.5f + 0.5f;
    encoded.z = (n.z >= 0.0f) ? 1.0f : 0.0f;
    return encoded;
}

//  Signed Octahedron 法線デコード
float3 DecodeSignedOctahedronNormal(float3 encoded)
{
    float3 n;
    n.x = encoded.x - encoded.y;
    n.y = encoded.x + encoded.y - 1.0f;

    //  量子化で符号が 0/1 からずれても判定できるよう 0.5 で切り分ける
    float z_sign = (encoded.z >= 0.5f) ? 1.0f : -1.0f;
    n.z = z_sign * (1.0f - abs(n.x) - abs(n.y));
    return normalize(n);
}

//  八面体法線エンコード
float2 EncodeOctahedronNormal(float3 n)
{
    n /= max(abs(n.x) + abs(n.y) + abs(n.z), 1.0e-20f);
    float2 p = n.xy;
    if (n.z < 0.0f)
    {
        p = (1.0f - abs(n.yx)) * float2(n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f);
    }
    return saturate(p * 0.5f + 0.5f);
}

//  八面体法線デコード
float3 DecodeOctahedronNormal(float2 encoded)
{
    float2 f = encoded * 2.0f - 1.0f;
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += (n.x >= 0.0f) ? -t : t;
    n.y += (n.y >= 0.0f) ? -t : t;
    return normalize(n);
}

//  法線から一意に決まる正規直交基底を作る
void BuildOrthonormalBasis(float3 n, out float3 b1, out float3 b2)
{
    float s = (n.z >= 0.0f) ? 1.0f : -1.0f;
    float a = -1.0f / (s + n.z);
    float b = n.x * n.y * a;
    b1 = float3(1.0f + s * n.x * n.x * a, s * b, -s * n.x);
    b2 = float3(b, s + n.y * n.y * a, -n.y);
}

//  ダイヤモンドエンコード
float EncodeDiamond(float2 p)
{
    float x = p.x / max(abs(p.x) + abs(p.y), 1.0e-20f);
    float y_sign = (p.y >= 0.0f) ? 1.0f : -1.0f;
    return -y_sign * 0.25f * x + 0.5f + y_sign * 0.25f;
}

//  ダイヤモンドデコード
float2 DecodeDiamond(float p)
{
    float p_sign = (p >= 0.5f) ? 1.0f : -1.0f;
    float2 v;
    v.x = -p_sign * 4.0f * p + 1.0f + p_sign * 2.0f;
    v.y = p_sign * (1.0f - abs(v.x));
    return normalize(v);
}

#endif  //  __PACK_FUNCTIONS_HLSLI__
