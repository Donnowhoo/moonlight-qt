min16float4 main(ShaderInput input) : SV_TARGET
{
    min16float3 yuv = swizzle(videoTex.Sample(theSampler, input.tex));

    // Subtract the YUV offset for limited vs full range
    yuv -= offsets;

    // Multiply by the conversion matrix for this colorspace
    yuv = mul(yuv, cscMatrix);

    [branch] if (inverseGamma != 1.0)
        yuv = (min16float3)pow(saturate((float3)yuv), (float)inverseGamma);
    return min16float4(yuv, 1.0);
}
