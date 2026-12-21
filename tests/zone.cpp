// Runs the shader's own ZoneUv + SampleCrisp on the CPU (WARP, D3D11): zone.exe shader.hlsl in.bin out.bin
// in.bin: int W, H, N; float focus, zone; N x { float shiftX, shiftY (uv); W*H depth (1 / metres); W*H*4 colour }
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <string>
#include <vector>
int main(int, char **a)
{
	FILE *f = fopen(a[1], "rb"); std::string s; char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f);
	for (size_t p; (p = s.find(", space0")) != std::string::npos;) s.erase(p, 8);
	auto comp = (HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **))GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	const D3D_SHADER_MACRO m[] = { { "ZONE_TEST", "1" }, { "ZONE_RIM", "1" }, { "LENS_COC", "1" }, { nullptr, nullptr } }; ID3DBlob *c = nullptr, *e = nullptr;
	comp(s.data(), s.size(), "t", m, nullptr, "main_zone", "cs_5_0", 1 << 15, 0, &c, &e); if (e) puts((char *)e->GetBufferPointer()); if (!c) return 1;
	auto mk = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryA("d3d11.dll"), "D3D11CreateDevice"); ID3D11Device *d = nullptr; ID3D11DeviceContext *x = nullptr;
	if (FAILED(mk(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &x))) return 2;
	ID3D11ComputeShader *cs = nullptr; d->CreateComputeShader(c->GetBufferPointer(), c->GetBufferSize(), nullptr, &cs); x->CSSetShader(cs, nullptr, 0);
	D3D11_SAMPLER_DESC sd = {}; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = 99; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; ID3D11SamplerState *sm[2]; d->CreateSamplerState(&sd, &sm[0]); sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; d->CreateSamplerState(&sd, &sm[1]); x->CSSetSamplers(0, 2, sm);
	f = fopen(a[2], "rb"); FILE *o = fopen(a[3], "wb"); int h[3]; float fz[2]; fread(h, 4, 3, f); fread(fz, 4, 2, f); const int W = h[0], H = h[1];
	std::vector<float> z(W * H), col(W * H * 4); D3D11_BUFFER_DESC bd = {}; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	auto cb = [&](UINT slot, const void *p, UINT size) { bd.ByteWidth = size; D3D11_SUBRESOURCE_DATA sr = { p, 0, 0 }; ID3D11Buffer *q; d->CreateBuffer(&bd, &sr, &q); x->CSSetConstantBuffers(slot, 1, &q); q->Release(); };
	std::vector<float> g(157 * 4); g[100] = 1; g[104] = 1; cb(12, g.data(), 157 * 16);
	auto tex = [&](DXGI_FORMAT fm, UINT bind, const void *p, UINT pitch, D3D11_USAGE u, UINT cpu) { D3D11_TEXTURE2D_DESC t = {}; t.Width = W; t.Height = H; t.MipLevels = t.ArraySize = 1; t.Format = fm; t.SampleDesc.Count = 1; t.Usage = u; t.BindFlags = bind; t.CPUAccessFlags = cpu; D3D11_SUBRESOURCE_DATA sr = { p, pitch, 0 }; ID3D11Texture2D *q = nullptr; d->CreateTexture2D(&t, p ? &sr : nullptr, &q); return q; };
	ID3D11Texture2D *out = tex(DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS, nullptr, 0, D3D11_USAGE_DEFAULT, 0), *rd = tex(DXGI_FORMAT_R32G32B32A32_FLOAT, 0, nullptr, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ); ID3D11UnorderedAccessView *uav; d->CreateUnorderedAccessView(out, nullptr, &uav); x->CSSetUnorderedAccessViews(1, 1, &uav, nullptr);
	for (int i = 0; i < h[2]; ++i)
	{
		float sh[2]; fread(sh, 4, 2, f); fread(z.data(), 4, z.size(), f); fread(col.data(), 4, col.size(), f);
		const float k[16] = { 0, 0, 0, 0, sh[0], fz[0], 1, sh[1], 1, 1, fz[1], -1, 1, 1, 1, 1 }; cb(6, k, 64);
		ID3D11Texture2D *t[2] = { tex(DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, z.data(), W * 4, D3D11_USAGE_DEFAULT, 0), tex(DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, col.data(), W * 16, D3D11_USAGE_DEFAULT, 0) }; ID3D11ShaderResourceView *v[2]; for (int j = 0; j < 2; ++j) d->CreateShaderResourceView(t[j], nullptr, &v[j]);
		x->CSSetShaderResources(0, 2, v); x->Dispatch((W + 7) / 8, (H + 7) / 8, 1); x->CopyResource(rd, out); D3D11_MAPPED_SUBRESOURCE mp; x->Map(rd, 0, D3D11_MAP_READ, 0, &mp); for (int y = 0; y < H; ++y) fwrite((char *)mp.pData + y * mp.RowPitch, 16, W, o); x->Unmap(rd, 0);
		for (int j = 0; j < 2; ++j) v[j]->Release(), t[j]->Release();
	}
	fclose(o); puts("ran");
}
