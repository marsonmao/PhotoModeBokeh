#pragma once

#include "../base/Log.h"
#include "../game/Commands.h"
#include "Buffers.h"
#include "RenderTargets.h"
#include "RootArgs.h"
#include "Shaders.h"

struct Picture
{
	ID3D12Resource *texture = nullptr;
	DXGI_FORMAT format;
	UINT width = 0, height = 0, pitch = 0;

	UINT64 bytes() const { return (UINT64)pitch * height; }
};
static const char *find_picture(ID3D12GraphicsCommandList *cl, DXGI_FORMAT format, Picture &to)
{
	if (!tl_rt.list.holds(cl) || !tl_rt.rtv) return "no render target seen";
	if (tl_rt.pass) return "inside a render pass";
	ID3D12Resource *texture = target_now().res;
	if (!texture) return "render target unknown";
	const bool wide = format == DXGI_FORMAT_R16G16B16A16_FLOAT;
	if (!wide && format != DXGI_FORMAT_R11G11B10_FLOAT) return "other colour format";
	const D3D12_RESOURCE_DESC d = texture->GetDesc();
	if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.SampleDesc.Count != 1 || d.MipLevels != 1 ||
		d.DepthOrArraySize != 1)
		return "unexpected render target";
	to = { texture, format, (UINT)d.Width, d.Height, ((UINT)d.Width * (wide ? 8 : 4) + 255) & ~255u };
	return nullptr;
}
static const char *check_args(const RootArgs *args)
{
	if (!args || !args->fresh) return "command list older than the photo";
	for (auto &a : args->a)
		if (a.kind == 9) return "too many root constants";
	return nullptr;
}
static void give_back(ID3D12GraphicsCommandList *cl, const RootArgs &args, ID3D12PipelineState *pso)
{
	o_SetPSO(cl, pso);
	if (!args.rs) return;
	o_RootSig(cl, args.rs);
	put_args(cl, args);
}

constexpr auto TARGET = D3D12_RESOURCE_STATE_RENDER_TARGET, COPY_FROM = D3D12_RESOURCE_STATE_COPY_SOURCE,
			   COPY_TO = D3D12_RESOURCE_STATE_COPY_DEST, ACCESS = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			   COMMON = D3D12_RESOURCE_STATE_COMMON;
struct Change
{
	ID3D12Resource *what;
	D3D12_RESOURCE_STATES from, to;
};
static void change_states(ID3D12GraphicsCommandList *cl, std::initializer_list<Change> changes)
{
	D3D12_RESOURCE_BARRIER b[5] = {};
	UINT n = 0;
	for (const Change &c : changes)
	{
		if (c.from != c.to)
			b[n].Transition = { c.what, 0, c.from, c.to };
		else
		{
			b[n].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
			b[n].UAV.pResource = c.what;
		}
		++n;
	}
	cl->ResourceBarrier(n, b);
}
static void copy_picture(ID3D12GraphicsCommandList *cl, const Picture &picture, ID3D12Resource *buffer, bool back)
{
	D3D12_TEXTURE_COPY_LOCATION t = {}, b = {};
	t.pResource = picture.texture;
	t.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	b.pResource = buffer;
	b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	b.PlacedFootprint.Footprint = { picture.format, picture.width, picture.height, 1, picture.pitch };
	cl->CopyTextureRegion(back ? &t : &b, 0, 0, 0, back ? &b : &t, nullptr);
}

struct PictureShader
{
	std::atomic<ID3D12PipelineState *> cs{ nullptr };
	ID3D12RootSignature *rs = nullptr;
};
struct PictureRecipe
{
	const char *name, *code, *inputs;
	UINT constants;
	std::initializer_list<D3D12_ROOT_PARAMETER> buffers;
};
static D3D12_ROOT_PARAMETER root_buffer(D3D12_ROOT_PARAMETER_TYPE type, UINT shaderRegister)
{
	D3D12_ROOT_PARAMETER p = {};
	p.ParameterType = type;
	p.Descriptor.ShaderRegister = shaderRegister;
	return p;
}
static bool build_picture_shader(ID3D12Device *dev, PFN_Compile compile, const PictureRecipe &recipe, PictureShader &to)
{
	if (to.cs.load()) return true;
	ID3DBlob *code = nullptr, *err = nullptr, *sig = nullptr;
	ID3D12PipelineState *cs = nullptr;
	const D3D_SHADER_MACRO macros[] = { { "INPUTS", recipe.inputs }, { nullptr, nullptr } };
	HRESULT hr = compile(recipe.code, strlen(recipe.code), recipe.name, macros, nullptr, "main", "cs_5_0",
		D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
	if (FAILED(hr))
	{
		logf("%s: shader failed: %s", recipe.name, err ? (const char *)err->GetBufferPointer() : "?");
		return false;
	}
	std::vector<D3D12_ROOT_PARAMETER> p(1);
	p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	p[0].Constants.Num32BitValues = recipe.constants;
	p.insert(p.end(), recipe.buffers);
	D3D12_ROOT_SIGNATURE_DESC rd = { (UINT)p.size(), p.data(), 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	auto ser = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(
		GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
	hr = ser ? ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr) : E_FAIL;
	if (SUCCEEDED(hr))
		hr = dev->CreateRootSignature(
			0, sig->GetBufferPointer(), sig->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&to.rs);
	if (SUCCEEDED(hr))
	{
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {};
		d.pRootSignature = to.rs;
		d.CS = { code->GetBufferPointer(), code->GetBufferSize() };
		hr = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&cs);
	}
	if (sig) sig->Release();
	if (code) code->Release();
	if (FAILED(hr))
	{
		logf("%s: setup failed: %08lx", recipe.name, (unsigned long)hr);
		return false;
	}
	to.cs = cs;
	return true;
}
