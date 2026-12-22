// Two-pass, depth-ordered forward reprojection for Shader Model 5.0.
//
// This is an independent implementation. It uses the general scatter/resolve idea
// documented by XPAR's FrameWarp architecture, but does not copy XPAR source code
// or call NVIDIA's proprietary Latewarp runtime.
//
// Matrices use DirectX row-vector convention (row-major storage):
//   sourceClip * SourceClipToTargetClip -> target camera clip space
//   targetClip * TargetClipToSourceClip -> source camera clip space

Texture2D<float4> SourceColor       : register(t0);
Texture2D<float>  SourceDepth       : register(t1);
Texture2D<uint>   TargetDepthRead   : register(t2);
RWTexture2D<uint> TargetDepthWrite  : register(u0);
RWTexture2D<float4> WarpedColor     : register(u1);

cbuffer WarpParameters : register(b0)
{
    row_major float4x4 SourceClipToTargetClip;
    row_major float4x4 TargetClipToSourceClip;
    uint ImageWidth;
    uint ImageHeight;
    uint DepthIsReversed;
    uint Padding;
};

static const uint kUncovered = 0xFFFFFFFFu;
// Largest exactly representable float below 2^32. Reserve 0xFFFFFFFF as the
// uncovered sentinel, including when the depth value lies on the far plane.
static const float kDepthKeyScale = 4294967040.0f;

float2 PixelToNdc(uint2 pixel)
{
    const float2 uv = (float2(pixel) + 0.5f) / float2(ImageWidth, ImageHeight);
    return float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
}

uint EncodeDepthKey(float depth)
{
    const uint quantized = (uint)(saturate(depth) * kDepthKeyScale);
    return DepthIsReversed != 0 ? (0xFFFFFF00u - quantized) : quantized;
}

float DecodeDepthKey(uint key)
{
    const uint quantized = DepthIsReversed != 0 ? (0xFFFFFF00u - key) : key;
    return (float)quantized / kDepthKeyScale;
}

[numthreads(8, 8, 1)]
void ScatterCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 sourcePixel = dispatchThreadId.xy;
    if (sourcePixel.x >= ImageWidth || sourcePixel.y >= ImageHeight)
        return;

    const float sourceDepth = SourceDepth.Load(int3(sourcePixel, 0));
    if (!isfinite(sourceDepth) || sourceDepth < 0.0f || sourceDepth > 1.0f)
        return;

    const float4 sourceClip = float4(PixelToNdc(sourcePixel), sourceDepth, 1.0f);
    const float4 targetClip = mul(sourceClip, SourceClipToTargetClip);
    if (!all(isfinite(targetClip)) || targetClip.w <= 1.0e-6f)
        return;

    const float3 targetNdc = targetClip.xyz / targetClip.w;
    if (any(targetNdc.xy < -1.0f) || any(targetNdc.xy >= 1.0f) ||
        targetNdc.z < 0.0f || targetNdc.z > 1.0f)
        return;

    const float2 targetUv = float2(targetNdc.x * 0.5f + 0.5f,
                                   0.5f - targetNdc.y * 0.5f);
    const uint2 targetPixel = min((uint2)(targetUv * float2(ImageWidth, ImageHeight)),
                                  uint2(ImageWidth - 1, ImageHeight - 1));

    // The smallest key wins. Standard-Z uses smaller=nearer; reversed-Z reverses
    // the key order so the nearer (larger device-depth) sample still wins.
    InterlockedMin(TargetDepthWrite[targetPixel], EncodeDepthKey(targetNdc.z));
}

[numthreads(8, 8, 1)]
void ResolveCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 targetPixel = dispatchThreadId.xy;
    if (targetPixel.x >= ImageWidth || targetPixel.y >= ImageHeight)
        return;

    const uint depthKey = TargetDepthRead.Load(int3(targetPixel, 0));
    if (depthKey == kUncovered)
    {
        // Alpha zero is an explicit hole marker; a later compositor may use the
        // unwarped game frame or a background-history fill behind this pixel.
        const float4 fallbackColor = SourceColor.Load(int3(targetPixel, 0));
        WarpedColor[targetPixel] = float4(fallbackColor.rgb, 0.0f);
        return;
    }

    const float targetDepth = DecodeDepthKey(depthKey);
    const float4 targetClip = float4(PixelToNdc(targetPixel), targetDepth, 1.0f);
    const float4 sourceClip = mul(targetClip, TargetClipToSourceClip);
    if (!all(isfinite(sourceClip)) || abs(sourceClip.w) <= 1.0e-6f)
    {
        WarpedColor[targetPixel] = float4(SourceColor.Load(int3(targetPixel, 0)).rgb, 0.0f);
        return;
    }

    const float2 sourceNdc = sourceClip.xy / sourceClip.w;
    const float2 sourceUv = float2(sourceNdc.x * 0.5f + 0.5f,
                                   0.5f - sourceNdc.y * 0.5f);
    if (any(sourceUv < 0.0f) || any(sourceUv >= 1.0f))
    {
        WarpedColor[targetPixel] = float4(SourceColor.Load(int3(targetPixel, 0)).rgb, 0.0f);
        return;
    }

    uint2 sourcePixel = (uint2)(sourceUv * float2(ImageWidth, ImageHeight));
    sourcePixel = min(sourcePixel, uint2(ImageWidth - 1, ImageHeight - 1));
    const float4 sourceColor = SourceColor.Load(int3(sourcePixel, 0));
    WarpedColor[targetPixel] = float4(sourceColor.rgb, 1.0f);
}
