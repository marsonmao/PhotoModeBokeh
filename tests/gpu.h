#pragma once
#include "card.h"
#include <d3d11.h>
struct Gpu
{
	using Defines = std::vector<std::pair<std::string, std::string>>;
	struct Tex
	{
		ID3D11Texture2D *t;
		ID3D11ShaderResourceView *s;
		ID3D11UnorderedAccessView *u;
	};
	ID3D11Device *d = nullptr;
	ID3D11DeviceContext *x = nullptr;
	PFN_Compile comp = nullptr;
	ID3D11UnorderedAccessView *past = nullptr;
	ID3D11Texture2D *back = nullptr;
	bool open(bool software)
	{
		if (!software) need_free_card();
		comp = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
		auto mk = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryA("d3d11.dll"), "D3D11CreateDevice");
		if (FAILED(mk(nullptr, software ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
				D3D11_SDK_VERSION, &d, nullptr, &x)))
			return false;
		D3D11_SAMPLER_DESC sd = {};
		sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		sd.MaxLOD = 99;
		ID3D11SamplerState *pt, *li;
		sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
		d->CreateSamplerState(&sd, &pt);
		sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		d->CreateSamplerState(&sd, &li);
		x->CSSetSamplers(0, 1, &pt);
		x->CSSetSamplers(1, 1, &li);
		x->CSSetSamplers(11, 1, &li);
		return true;
	}
	static std::string source(const char *path)
	{
		std::string s;
		FILE *f = fopen(path, "rb");
		if (!f) return s;
		char b[8192];
		size_t n;
		while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
		fclose(f);
		for (const char *q : { ", space0", ", space77" })
			for (size_t p; (p = s.find(q)) != std::string::npos;) s.erase(p, strlen(q));
		for (const char *q : { "p_pt, uv)", "p_lin, uv * g_c3.xy)", "p_lin, uv * USED_PART)" })
			for (size_t p; (p = s.find(std::string(".Sample(") + q)) != std::string::npos;)
				s.replace(p, 8 + strlen(q), ".SampleLevel(" + std::string(q, strlen(q) - 1) + ", 0)");
		return "#ifndef TILE\n#define TILE 1\n#endif\n#line 1\n" + s +
			"\n[numthreads(16,16,1)] void main_comp(uint3 t : SV_DispatchThreadID) { CompVSOut i = (CompVSOut)0; float2 sz; c_scene.GetDimensions(sz.x, sz.y); if (any(t.xy >= uint2(sz))) return; i.pos = float4(float2(t.xy) + 0.5, 0, 1); i.uv = i.pos.xy / sz; p_near[t.xy] = main_composite(i); }\n"
			"[numthreads(16,16,1)] void main_tile(uint3 t : SV_DispatchThreadID) { float2 m = 0; for (int y = -TILE; y < 2 * TILE; ++y) for (int x = -TILE; x < 2 * TILE; ++x) m = max(m, g_tileCoc.Load(int3(max(int2(t.xy) * TILE + int2(x, y), 0), 0))); p_coc[t.xy] = m; }\n";
	}
	ID3D11ComputeShader *shader(const std::string &s, const char *entry, const Defines &v)
	{
		std::vector<D3D_SHADER_MACRO> mc;
		for (auto &p : v) mc.push_back({ p.first.c_str(), p.second.c_str() });
		mc.push_back({ nullptr, nullptr });
		ID3DBlob *code = nullptr, *e = nullptr;
		if (FAILED(comp(s.data(), s.size(), "t", mc.data(), nullptr, entry, "cs_5_0", 1 << 15, 0, &code, &e)))
		{
			puts((char *)e->GetBufferPointer());
			exit(1);
		}
		ID3D11ComputeShader *r = nullptr;
		d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &r);
		code->Release();
		return r;
	}
	void constants(UINT slot, const void *p, UINT size)
	{
		D3D11_BUFFER_DESC bd = { size, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
		D3D11_SUBRESOURCE_DATA sr = { p, 0, 0 };
		ID3D11Buffer *q;
		d->CreateBuffer(&bd, &sr, &q);
		x->CSSetConstantBuffers(slot, 1, &q);
		q->Release();
	}
	Tex tex(int w, int h, DXGI_FORMAT fm)
	{
		D3D11_TEXTURE2D_DESC t = {};
		t.Width = w;
		t.Height = h;
		t.MipLevels = t.ArraySize = 1;
		t.Format = fm;
		t.SampleDesc.Count = 1;
		t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
		Tex r;
		d->CreateTexture2D(&t, nullptr, &r.t);
		d->CreateShaderResourceView(r.t, nullptr, &r.s);
		d->CreateUnorderedAccessView(r.t, nullptr, &r.u);
		return r;
	}
	void history(int pixels)
	{
		ID3D11Buffer *b;
		D3D11_BUFFER_DESC bd = { (UINT)(pixels * 4 + 16), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
			D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
		d->CreateBuffer(&bd, nullptr, &b);
		D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {};
		ud.Format = DXGI_FORMAT_R32_TYPELESS;
		ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
		ud.Buffer.NumElements = pixels + 4;
		ud.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
		d->CreateUnorderedAccessView(b, &ud, &past);
	}
	void pass(ID3D11ComputeShader *c, std::vector<Tex> in, std::vector<Tex> out, int w, int h)
	{
		ID3D11ShaderResourceView *sv[8] = {}, *ns[8] = {};
		ID3D11UnorderedAccessView *uv[6] = {}, *nu[6] = {};
		for (size_t i = 0; i < in.size(); ++i) sv[i] = in[i].s;
		for (size_t i = 0; i < out.size(); ++i) uv[i] = out[i].u;
		uv[5] = past;
		x->CSSetShader(c, nullptr, 0);
		x->CSSetUnorderedAccessViews(0, 6, uv, nullptr);
		x->CSSetShaderResources(0, 8, sv);
		x->Dispatch((w + 15) / 16, (h + 15) / 16, 1);
		x->CSSetUnorderedAccessViews(0, 6, nu, nullptr);
		x->CSSetShaderResources(0, 8, ns);
	}
	template <class V> void read(const Tex &t, std::vector<V> &to)
	{
		D3D11_TEXTURE2D_DESC td;
		t.t->GetDesc(&td);
		if (!back)
		{
			D3D11_TEXTURE2D_DESC b = td;
			b.BindFlags = 0;
			b.Usage = D3D11_USAGE_STAGING;
			b.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			d->CreateTexture2D(&b, nullptr, &back);
		}
		to.resize((size_t)td.Width * td.Height * 4);
		x->CopyResource(back, t.t);
		D3D11_MAPPED_SUBRESOURCE mp;
		x->Map(back, 0, D3D11_MAP_READ, 0, &mp);
		for (UINT y = 0; y < td.Height; ++y)
			memcpy(&to[(size_t)y * td.Width * 4], (char *)mp.pData + (size_t)y * mp.RowPitch, td.Width * 4 * sizeof(V));
		x->Unmap(back, 0);
	}
};
