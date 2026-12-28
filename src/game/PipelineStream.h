#pragma once

#include "../base/Log.h"

static void default_graphics_desc(D3D12_GRAPHICS_PIPELINE_STATE_DESC &g)
{
	g = {};
	g.SampleMask = UINT_MAX;
	g.SampleDesc = { 1, 0 };
	g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	g.RasterizerState = { D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_BACK, FALSE, D3D12_DEFAULT_DEPTH_BIAS,
		D3D12_DEFAULT_DEPTH_BIAS_CLAMP, D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS, TRUE, FALSE, FALSE, 0,
		D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF };
	for (auto &rt : g.BlendState.RenderTarget)
		rt = { FALSE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_ZERO,
			D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL };
	const D3D12_DEPTH_STENCILOP_DESC op = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
		D3D12_COMPARISON_FUNC_ALWAYS };
	g.DepthStencilState = { TRUE, D3D12_DEPTH_WRITE_MASK_ALL, D3D12_COMPARISON_FUNC_LESS, FALSE,
		D3D12_DEFAULT_STENCIL_READ_MASK, D3D12_DEFAULT_STENCIL_WRITE_MASK, op, op };
}

static bool parse_stream(const D3D12_PIPELINE_STATE_STREAM_DESC *d, ID3D12RootSignature **rs, D3D12_SHADER_BYTECODE *cs,
	UINT *nodeMask, D3D12_GRAPHICS_PIPELINE_STATE_DESC *g = nullptr)
{
	if (g) default_graphics_desc(*g);
	struct SA
	{
		size_t size, align;
	};
#define PB_SA(T)                                                                                                       \
	SA { sizeof(T), alignof(T) }
	auto payload = [](D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t) -> SA {
		switch (t)
		{
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE:
			return PB_SA(ID3D12RootSignature *);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS:
			return PB_SA(D3D12_SHADER_BYTECODE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT:
			return PB_SA(D3D12_STREAM_OUTPUT_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND:
			return PB_SA(D3D12_BLEND_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK:
			return PB_SA(UINT);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER:
			return PB_SA(D3D12_RASTERIZER_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL:
			return PB_SA(D3D12_DEPTH_STENCIL_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT:
			return PB_SA(D3D12_INPUT_LAYOUT_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE:
			return PB_SA(D3D12_INDEX_BUFFER_STRIP_CUT_VALUE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY:
			return PB_SA(D3D12_PRIMITIVE_TOPOLOGY_TYPE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS:
			return PB_SA(D3D12_RT_FORMAT_ARRAY);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT:
			return PB_SA(DXGI_FORMAT);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC:
			return PB_SA(DXGI_SAMPLE_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK:
			return PB_SA(UINT);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO:
			return PB_SA(D3D12_CACHED_PIPELINE_STATE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS:
			return PB_SA(D3D12_PIPELINE_STATE_FLAGS);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1:
			return PB_SA(D3D12_DEPTH_STENCIL_DESC1);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING:
			return PB_SA(D3D12_VIEW_INSTANCING_DESC);
		default:
			return SA{ 0, 0 };
		}
	};
#undef PB_SA
	const uint8_t *p = static_cast<const uint8_t *>(d->pPipelineStateSubobjectStream), *end = p + d->SizeInBytes;
	while (p < end)
	{
		const auto type = *reinterpret_cast<const D3D12_PIPELINE_STATE_SUBOBJECT_TYPE *>(p);
		const SA sa = payload(type);
		if (!sa.size)
		{
			static bool once = false;
			if (!once)
			{
				once = true;
				logf("pipeline stream: unknown subobject type %d (skipped)", (int)type);
			}
			return false;
		}
		size_t off = sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE);
		off = (off + sa.align - 1) & ~(sa.align - 1);
		const uint8_t *data = p + off;
		if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE)
			*rs = *reinterpret_cast<ID3D12RootSignature *const *>(data);
		else if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS)
			*cs = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data);
		else if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK)
			*nodeMask = *reinterpret_cast<const UINT *>(data);
		if (g)
		{
			switch (type)
			{
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE:
				g->pRootSignature = *reinterpret_cast<ID3D12RootSignature *const *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS:
				g->VS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS:
				g->PS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS:
				g->DS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
				g->HS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS:
				g->GS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT:
				g->StreamOutput = *reinterpret_cast<const D3D12_STREAM_OUTPUT_DESC *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND:
				g->BlendState = *reinterpret_cast<const D3D12_BLEND_DESC *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK:
				g->SampleMask = *reinterpret_cast<const UINT *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER:
				g->RasterizerState = *reinterpret_cast<const D3D12_RASTERIZER_DESC *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL:
				g->DepthStencilState = *reinterpret_cast<const D3D12_DEPTH_STENCIL_DESC *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1:
			{
				const auto &d1 = *reinterpret_cast<const D3D12_DEPTH_STENCIL_DESC1 *>(data);
				g->DepthStencilState = { d1.DepthEnable, d1.DepthWriteMask, d1.DepthFunc, d1.StencilEnable,
					d1.StencilReadMask, d1.StencilWriteMask, d1.FrontFace, d1.BackFace };
				break;
			}
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT:
				g->InputLayout = *reinterpret_cast<const D3D12_INPUT_LAYOUT_DESC *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE:
				g->IBStripCutValue = *reinterpret_cast<const D3D12_INDEX_BUFFER_STRIP_CUT_VALUE *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY:
				g->PrimitiveTopologyType = *reinterpret_cast<const D3D12_PRIMITIVE_TOPOLOGY_TYPE *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS:
			{
				const auto &f = *reinterpret_cast<const D3D12_RT_FORMAT_ARRAY *>(data);
				g->NumRenderTargets = f.NumRenderTargets;
				for (int i = 0; i < 8; ++i) g->RTVFormats[i] = f.RTFormats[i];
				break;
			}
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT:
				g->DSVFormat = *reinterpret_cast<const DXGI_FORMAT *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC:
				g->SampleDesc = *reinterpret_cast<const DXGI_SAMPLE_DESC *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK:
				g->NodeMask = *reinterpret_cast<const UINT *>(data);
				break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS:
				g->Flags = *reinterpret_cast<const D3D12_PIPELINE_STATE_FLAGS *>(data);
				break;
			default:
				break;
			}
		}
		size_t total = off + sa.size;
		total = (total + sizeof(void *) - 1) & ~(sizeof(void *) - 1);
		p += total;
	}
	return true;
}
