[[vk::binding(0, 0)]] RWTexture2D<uint> values : register(u0, space0);

[shader("compute")]
[numthreads(64, 1, 1)]
void csMain(uint3 id : SV_DispatchThreadID) {
    values[id.xy] = values[id.xy] * 3u + 1u;
}
