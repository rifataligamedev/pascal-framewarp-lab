// Minimal depth-assisted gather reprojection for Shader Model 5.0.
//
// This is an independent implementation, not NVIDIA's proprietary Latewarp code.
// Matrix convention: row-major storage, row-vector multiplication (DirectXMath style).
// The matrix maps target-camera clip coordinates to the clip coordinates of the
// frame that was actually rendered: targetClip * TargetClipToRenderedClip.

Texture2D<float4> SourceColor : register(t0);
Texture2D<float>  SourceDepth : register(t1);
RWTexture2D<float4> WarpedColor : register(u0);

cbuffer WarpParameters : register(b0)
{
    row_major float4x4 TargetClipToRenderedClip;
    uint ImageWidth;
    uint ImageHeight;
    uint DepthIsReversed; // Reserved for the upcoming scatter/resolve depth-priority path.
    uint Padding;
};

[numthreads(8, 8, 1)]
void WarpCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= ImageWidth || pixel.y >= ImageHeight)
        return;

    const int2 pixelI = int2(pixel);
    const float4 original = SourceColor.Load(int3(pixelI, 0));
    const float depth = SourceDepth.Load(int3(pixelI, 0));

    // Pixel centre -> D3D clip space. D3D clip-space Y is positive upward.
    const float2 uv = (float2(pixel) + 0.5f) / float2(ImageWidth, ImageHeight);
    const float2 targetNdc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 targetClip = float4(targetNdc, depth, 1.0f);

    // Gather: for each pixel in the new view, find its source in the old frame.
    const float4 renderedClip = mul(targetClip, TargetClipToRenderedClip);
    if (abs(renderedClip.w) < 1.0e-6f)
    {
        WarpedColor[pixel] = original;
        return;
    }

    const float2 renderedNdc = renderedClip.xy / renderedClip.w;
    const float2 renderedUv = float2(renderedNdc.x * 0.5f + 0.5f,
                                     0.5f - renderedNdc.y * 0.5f);

    // Newly revealed areas cannot be reconstructed from a single old frame.
    // Preserve the original pixel there; a later stage can add edge masks,
    // background history and a more sophisticated resolve.
    if (any(renderedUv < 0.0f) || any(renderedUv >= 1.0f))
    {
        WarpedColor[pixel] = original;
        return;
    }

    uint2 sourcePixel = uint2(renderedUv * float2(ImageWidth, ImageHeight));
    sourcePixel = min(sourcePixel, uint2(ImageWidth - 1, ImageHeight - 1));
    WarpedColor[pixel] = SourceColor.Load(int3(sourcePixel, 0));
}
