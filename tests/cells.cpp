// Do the 25 photo frames add up to the disc of the live view? Real shader (gather + fill) on the CPU, one lamp; tests/cells.sh
#include "../src/PhotoBokeh.cpp"
#include <d3d11.h>
struct Case { const char *name; int field, blades; float cat, ana, edge, fringe, gain; };
int main(int argc, char **a)
{
	FILE *f = fopen(a[1], "rb"); std::string s; char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f);
	for (size_t p; (p = s.find(", space0")) != std::string::npos;) s.erase(p, 8);
	auto comp = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	auto mk = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryA("d3d11.dll"), "D3D11CreateDevice"); ID3D11Device *d = nullptr; ID3D11DeviceContext *x = nullptr;
	if (FAILED(mk(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &x))) return 2;
	const int W = 960, H = 540, LX = 760, LY = 130, B = 90; const float R = 36, gap = 0.5f;      // lamp in the upper right, disc radius 36
	D3D11_SAMPLER_DESC sd = {}; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = 99; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; ID3D11SamplerState *sm; d->CreateSamplerState(&sd, &sm); x->CSSetSamplers(11, 1, &sm);
	const float k[16] = { 1.f / W, 1.f / H }; D3D11_BUFFER_DESC bd = { 64, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER }; D3D11_SUBRESOURCE_DATA sr = { k, 0, 0 }; ID3D11Buffer *cb; d->CreateBuffer(&bd, &sr, &cb); x->CSSetConstantBuffers(6, 1, &cb);
	auto tex = [&](DXGI_FORMAT fm, const void *p, UINT pitch, UINT bind, bool rd) { D3D11_TEXTURE2D_DESC t = {}; t.Width = W; t.Height = H; t.MipLevels = t.ArraySize = 1; t.Format = fm; t.SampleDesc.Count = 1; t.Usage = rd ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT; t.BindFlags = rd ? 0 : bind; t.CPUAccessFlags = rd ? D3D11_CPU_ACCESS_READ : 0; D3D11_SUBRESOURCE_DATA q = { p, pitch, 0 }; ID3D11Texture2D *r = nullptr; d->CreateTexture2D(&t, p ? &q : nullptr, &r); return r; };
	auto srv = [&](ID3D11Resource *r) { ID3D11ShaderResourceView *v = nullptr; d->CreateShaderResourceView(r, nullptr, &v); return v; }; auto uav = [&](ID3D11Resource *r) { ID3D11UnorderedAccessView *v = nullptr; d->CreateUnorderedAccessView(r, nullptr, &v); return v; };
	const UINT RW = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS; const DXGI_FORMAT F4 = DXGI_FORMAT_R32G32B32A32_FLOAT;
	ID3D11Texture2D *g0 = tex(F4, nullptr, 0, RW, false), *g1 = tex(F4, nullptr, 0, RW, false), *o0 = tex(F4, nullptr, 0, RW, false), *rd = tex(F4, nullptr, 0, 0, true);
	ID3D11UnorderedAccessView *ug[2] = { uav(g0), uav(g1) }, *uo = uav(o0), *none[2] = {}; ID3D11ShaderResourceView *sg[2] = { srv(g0), srv(g1) }, *nos[3] = {};
	int bad = 0;
	for (const Case &c : { Case{ "round", 1, 0, 0, 0, 0, 0, 0 }, { "boost 8", 1, 0, 0, 0, 0, 0, 8 }, { "cat-eye 1", 1, 0, 1, 0, 0, 0, 0 }, { "6 blades", 1, 6, 0, 0, 0, 0, 0 }, { "anamorphic", 1, 0, 0, 1, 0, 0, 0 }, { "bright rim", 1, 0, 0, 0, 1, 0, 0 }, { "soft rim", 1, 0, 0, 0, -1, 0, 0 }, { "fringe", 1, 0, 0, 0, 0, 1, 0 }, { "near, cat-eye 1", 0, 0, 1, 0, 0, 0, 0 } })
	{
		MvSettings m; m.gap = gap; m.hdr = argc > 3; m.blades = c.blades; m.bladeRot = 10; m.catEye = c.cat; m.anamorphic = c.ana; m.discEdge = c.edge; m.fringe = c.fringe;
		auto shader = [&](bool photo, const char *entry) {
			char v[12][32]; const float vals[] = { photo ? R * gap : R, 96, c.gain, 0.2f, (float)c.blades, 10 * 3.14159265f / 180, c.cat, c.ana, photo ? -1.f : c.edge, c.fringe, gap, c.edge }; for (int i = 0; i < 12; ++i) snprintf(v[i], 32, i == 4 ? "%.0f" : "(%.5f)", vals[i]);
			const D3D_SHADER_MACRO mc[] = { { "FIELD", c.field ? "1" : "0" }, { "SAMPLE_COUNT", "128" }, { "POINTS", argc > 3 ? "22" : "25" }, { "RADIUS_SCALE", v[0] }, { "MAX_RADIUS", v[1] }, { "HL_GAIN", v[2] }, { "HL_THRESHOLD", v[3] }, { "BLADES", v[4] }, { "BLADE_ROT", v[5] }, { "CAT_EYE", v[6] }, { "ANAMORPHIC", v[7] }, { "DISC_EDGE", v[8] }, { "FRINGE", v[9] }, { "GAP", v[10] }, { "LOOK_EDGE", v[11] }, { "CELLS", photo ? "1" : "0" }, { "LENS_COC", photo ? "1" : "0" }, { nullptr, nullptr } };
			ID3DBlob *code = nullptr, *e = nullptr; ID3D11ComputeShader *r = nullptr; if (FAILED(comp(s.data(), s.size(), "t", mc, nullptr, entry, "cs_5_0", 1 << 15, 0, &code, &e))) { puts((char *)e->GetBufferPointer()); exit(1); }
			d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &r); code->Release(); return r; };
		auto run = [&](ID3D11ComputeShader *g, ID3D11ComputeShader *fl, float lx, float ly, int frame, std::vector<float> &out) {
			std::vector<float> col(W * H * 4), coc(W * H * 2);
			for (int y = 0; y < H; ++y) for (int xx = 0; xx < W; ++xx)
			{
				float *p = &col[(y * W + xx) * 4]; const bool in = abs(xx - LX) <= B && abs(y - LY) <= B; const float dx = xx - lx, dy = y - ly, L = in ? fmaxf(0, 1 - hypotf(dx, dy) / 2.5f) : 0;
				p[0] = p[1] = p[2] = 0.05f + L; p[3] = in ? 1.f : 0.f; if (in) coc[(y * W + xx) * 2 + (c.field ? 1 : 0)] = 1;
			}
			col[0] = (frame + 1) / 1024.f; col[1] = col[2] = col[3] = 0;
			ID3D11Texture2D *tc = tex(F4, col.data(), W * 16, D3D11_BIND_SHADER_RESOURCE, false), *tt = tex(DXGI_FORMAT_R32G32_FLOAT, coc.data(), W * 8, D3D11_BIND_SHADER_RESOURCE, false); ID3D11ShaderResourceView *v[2] = { srv(tc), srv(tt) };
			x->CSSetShader(g, nullptr, 0); x->CSSetShaderResources(0, 2, v); x->CSSetUnorderedAccessViews(0, 2, ug, nullptr); x->Dispatch((W + 15) / 16, (H + 15) / 16, 1); x->CSSetUnorderedAccessViews(0, 2, none, nullptr);
			ID3D11ShaderResourceView *w[3] = { sg[0], sg[1], v[1] }; x->CSSetShader(fl, nullptr, 0); x->CSSetShaderResources(0, 3, w); x->CSSetUnorderedAccessViews(0, 1, &uo, nullptr); x->Dispatch((W + 15) / 16, (H + 15) / 16, 1); x->CSSetUnorderedAccessViews(0, 2, none, nullptr); x->CSSetShaderResources(0, 3, nos);
			x->CopyResource(rd, o0); D3D11_MAPPED_SUBRESOURCE mp; x->Map(rd, 0, D3D11_MAP_READ, 0, &mp); out.resize(4 * 2 * B * 2 * B); for (int y = 0; y < 2 * B; ++y) memcpy(&out[y * 2 * B * 4], (char *)mp.pData + (LY - B + y) * mp.RowPitch + (LX - B) * 16, 2 * B * 16); x->Unmap(rd, 0);
			if (!c.field) for (size_t i = 0; i < out.size(); i += 4) for (int k = 0; k < 3; ++k) out[i + k] += (1 - out[i + 3]) * 0.05f;      // the composite adds what is behind the foreground layer
			for (int i = 0; i < 2; ++i) v[i]->Release(); tc->Release(); tt->Release(); };
		ID3D11ComputeShader *lg = shader(false, "main_gather"), *lf = shader(false, "main_fill"), *pg = shader(true, "main_gather"), *pf = shader(true, "main_fill");
		std::vector<float> live, one, sum(4 * 4 * B * B); run(lg, lf, LX, LY, -1, live);
		const int N = lens_points(m); static CatGrid cg; double ws = 0, wt[25];
		for (int i = 0; i < N; ++i) { float w[3]; lens_weights(m, i, w); if (c.cat > 0) { cat_grid(m, i, w, cg); cat_row(cg, W, H, LY, [&](int x0, int cnt, const float *a0, const float *kk) { if (LX >= x0 && LX < x0 + cnt) wt[i] = a0[0] + kk[0] * (LX - x0); }); } else wt[i] = w[0]; ws += wt[i]; }
		for (int i = 0; i < N; ++i)
		{
			const LensPoint p = lens_point(m, i); const float sg2 = c.field ? 1 : -1;
			run(pg, pf, LX + sg2 * p.x * R, LY - sg2 * p.y * R, i, one); for (size_t j = 0; j < sum.size(); ++j) sum[j] += (float)(one[j] * wt[i] / ws);
		}
		// compare: light above the even background, scaled to the same total
		double sl = 0, sp = 0, err = 0, nrm = 0; for (size_t j = 1; j < sum.size(); j += 4) { sl += live[j] - .05; sp += sum[j] - .05; }
		for (size_t j = 1; j < sum.size(); j += 4) { const double u = (live[j] - .05) / sl, v = (sum[j] - .05) / sp; err += (u - v) * (u - v); nrm += u * u; }
		double tint = 0; if (c.fringe > 0) { double dl = 0, dp = 0; for (size_t j = 0; j < sum.size(); j += 4) if (hypot((int)(j / 4 % (2 * B)) - B, (int)(j / 4 / (2 * B)) - B) < R * 0.9) { dl += fabs(live[j] - live[j + 2]); dp += fabs(sum[j] - sum[j + 2]); } tint = dp / dl; }
		const double e = sqrt(err / nrm); const bool ok = e < 0.2; bad += !ok; printf("%s  %-16s shape error %.1f %%, light %.2f of the live view", ok ? "ok  " : "FAIL", c.name, e * 100, sp / sl); if (tint > 0) printf(", tint %.2f", tint); puts(""); fflush(stdout);
		if (a[2]) { char q[300]; snprintf(q, sizeof q, "%s_%d_%d_%.0f_%.0f_%.0f_%.0f.f32", a[2], c.field, c.blades, c.cat, c.ana, c.edge, c.fringe + c.gain); f = fopen(q, "wb"); fwrite(live.data(), 4, live.size(), f); fwrite(sum.data(), 4, sum.size(), f); fclose(f); }
	}
	puts(bad ? "FAILED" : "ALL PASS"); return bad;
}
