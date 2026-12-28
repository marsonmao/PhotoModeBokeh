#include "../src/PhotoBokeh.cpp"
#include "gpu.h"
struct Side
{
	std::string text;
	ID3D11ComputeShader *prep, *tile, *gather[2], *fill[2], *comp, *part[4];
	ID3D11UnorderedAccessView *past;
};
static void save(const char *name, const std::vector<uint16_t> &a, const std::vector<uint16_t> &b, int W, int H,
	const std::vector<float> &shown)
{
	const int w = W / 2, h = H / 2, row = (w * 3 * 3 + 3) & ~3;
	std::vector<uint8_t> o(54 + (size_t)row * h);
	uint8_t *p = o.data();
	p[0] = 'B';
	p[1] = 'M';
	const uint32_t head[] = { (uint32_t)o.size(), 0, 54, 40, (uint32_t)(w * 3), (uint32_t)h, 1 | 24 << 16 };
	memcpy(p + 2, head, sizeof head);
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
			for (int c = 0; c < 3; ++c)
			{
				float m[2] = {}, gap = 0;
				for (int v = 0; v < 2; ++v)
					for (int u = 0; u < 2; ++u)
					{
						const size_t q = ((size_t)(y * 2 + v) * W + x * 2 + u) * 4 + c;
						const float s = shown[a[q]], t = shown[b[q]];
						m[0] += s / 4;
						m[1] += t / 4;
						gap = fmaxf(gap, fabsf(s - t));
					}
				const float v[3] = { m[0], m[1], fminf(255, gap * 8) };
				for (int k = 0; k < 3; ++k) p[54 + (size_t)(h - 1 - y) * row + (k * w + x) * 3 + 2 - c] = (uint8_t)v[k];
			}
	if (FILE *f = fopen(name, "wb"))
	{
		fwrite(o.data(), 1, o.size(), f);
		fclose(f);
	}
}
int main(int argc, char **a)
{
	if (argc < 6)
	{
		puts(
			"scenes OLD_SHADER NEW_SHADER SCENE_FOLDER live|moving|photo OUT.bmp [@strength=] [@highlights=] [@focus=] [@move=] [@first=] [@frames=] [@software] [DEFINE=VALUE]");
		return 2;
	}
	const bool photo = !strcmp(a[4], "photo"), moving = !strcmp(a[4], "moving");
	float strength = 1.5f, highlights = 1, focus = 1, move = 1;
	int first = 0, frames = photo ? 3 : 12;
	bool software = false;
	Gpu::Defines extra;
	for (int i = 6; i < argc; ++i)
	{
		if (sscanf(a[i], "@strength=%f", &strength) + sscanf(a[i], "@highlights=%f", &highlights) +
				sscanf(a[i], "@focus=%f", &focus) + sscanf(a[i], "@move=%f", &move) +
				sscanf(a[i], "@first=%d", &first) + sscanf(a[i], "@frames=%d", &frames) >
			0)
			continue;
		if (!strcmp(a[i], "@software"))
			software = true;
		else if (const char *e = strchr(a[i], '='))
			extra.push_back({ std::string(a[i], e - a[i]), e + 1 });
	}
	Gpu g;
	if (!g.open(software)) return 2;
	Side side[2];
	for (int k = 0; k < 2; ++k)
		if ((side[k].text = Gpu::source(a[1 + k])).empty())
		{
			printf("no shader %s\n", a[1 + k]);
			return 2;
		}
	std::vector<std::thread> th;
	for (Side &s : side)
	{
		auto add = [&](ID3D11ComputeShader **to, const char *entry, int field, int part) {
			th.emplace_back([&g, &s, &extra, photo, to, entry, field, part] {
				Gpu::Defines v = { { "FIELD", field ? "1" : "0" }, { "SAMPLE_COUNT", "128" },
					{ "HISTORY", photo ? "0" : "1" }, { "LIGHT", photo ? "1" : "0" }, { "CELLS", photo ? "1" : "0" },
					{ "LENS_COC", photo ? "1" : "0" }, { "POINTS", photo ? "22" : "25" },
					{ "PART", std::to_string(part) } };
				for (auto &e : extra)
					for (auto &q : v)
						if (q.first == e.first) q.second = e.second;
				*to = g.shader(s.text, entry, v);
			});
		};
		add(&s.prep, "main_prep", 0, 0);
		add(&s.tile, "main_tile", 0, 0);
		for (int f = 0; f < 2; ++f) add(&s.gather[f], "main_gather", f, 0), add(&s.fill[f], "main_fill", f, 0);
		add(&s.comp, "main_comp", 0, 0);
		if (photo)
			for (int i = 0; i < 4; ++i) add(&s.part[i], "main_comp", 0, i + 1);
	}
	for (auto &t : th) t.join();
	std::vector<float> shown(65536);
	for (int i = 0; i < 65536; ++i)
	{
		const int e = i >> 10 & 31;
		const float v = i & 32768 ? 0
			: e == 31             ? 65504
			: e                   ? ldexpf(1 + (i & 1023) / 1024.f, e - 15)
								  : ldexpf((i & 1023) / 1024.f, -14);
		shown[i] = 255 * powf(v / (1 + v), 1 / 2.2f);
	}
	MvSettings m;
	m.hdr = true;
	m.move = move;
	m.gap = 1 - 0.5f * move;
	double worst = 0, total = 0, most = 0;
	size_t odd = 0;
	std::vector<uint8_t> b;
	int done = 0;
	bool lit = false;
	Gpu::Tex col, dep, pn, pf, pc, tc, g0, g1, fl, nl, out;
	int W = 0, H = 0, dw = 0, dh = 0, hw = 0, hh = 0;
	for (int i = 0; i < frames; ++i)
	{
		char n[400];
		sprintf(n, "%s/f%02d.bin", a[3], first + i);
		FILE *f = fopen(n, "rb");
		if (!f) break;
		fseek(f, 0, SEEK_END);
		b.resize(ftell(f));
		fseek(f, 0, SEEK_SET);
		if (fread(b.data(), 1, b.size(), f))
		{}
		fclose(f);
		const uint32_t *hd = (const uint32_t *)b.data();
		if (!W)
		{
			W = hd[0];
			H = hd[1];
			dw = hd[2];
			dh = hd[3];
			hw = W / 2;
			hh = H / 2;
			const DXGI_FORMAT F4 = DXGI_FORMAT_R16G16B16A16_FLOAT, F2 = DXGI_FORMAT_R16G16_FLOAT;
			col = g.tex(W, H, F4);
			dep = g.tex(dw, dh, DXGI_FORMAT_R32_FLOAT);
			for (Gpu::Tex *t : { &pn, &pf, &g0, &g1, &fl, &nl }) *t = g.tex(hw, hh, F4);
			pc = g.tex(hw, hh, F2);
			tc = g.tex(hw, hh, F2);
			out = g.tex(W, H, F4);
			for (Side &s : side)
			{
				g.history(W * H);
				s.past = g.past;
			}
		}
		float k[32];
		memcpy(k, b.data() + 16, 48);
		memcpy(k + 12, b.data() + 64, 16);
		k[5] *= focus;
		const LensPoint p = lens_point(m, i * 7 + 2);
		const float reach = 2 * k[6] * k[9] * strength;
		if (photo) k[4] = p.x * reach / W, k[7] = -p.y * reach / H, k[11] = -2.f - i;
		const float look[16] = { photo ? strength * m.gap : strength, photo && move < 1 ? 80 * m.gap : 80, 0,
			highlights, 0, 0, 0, 0, photo ? -1.f : 0, 0, 0, m.gap, 0,
			photo              ? 1 - move
				: moving || !i ? 0.f
							   : 1.f,
			photo ? 0 : (float)(W * H), 1 };
		memcpy(k + kLookAt, look, 64);
		if (first) memcpy(k, b.data() + 16, 128), memcpy(k + kLookAt + LOOK_FREE, look + LOOK_FREE, 8);
		g.constants(6, k, 128);
		g.constants(12, b.data() + 256, 157 * 16);
		g.x->UpdateSubresource(col.t, 0, nullptr, b.data() + 4096, W * 8, 0);
		g.x->UpdateSubresource(dep.t, 0, nullptr, b.data() + 4096 + (size_t)W * H * 8, dw * 4, 0);
		std::vector<uint16_t> pic[2][5];
		for (int z = 0; z < 2; ++z)
		{
			Side &s = side[z];
			g.past = s.past;
			g.pass(s.prep, { dep, col }, { pn, pf, pc }, hw, hh);
			g.pass(s.tile, { pc, pc }, { Gpu::Tex{}, Gpu::Tex{}, tc }, hw, hh);
			for (int q : { 1, 0 })
				g.pass(s.gather[q], { q ? pf : pn, tc }, { g0, g1 }, hw, hh),
					g.pass(s.fill[q], { g0, g1, tc }, { q ? fl : nl }, hw, hh);
			for (int j = 0; j < (photo ? 5 : 1); ++j)
				g.pass(j ? s.part[j - 1] : s.comp, { nl, fl, col, dep }, { out }, W, H), g.read(out, pic[z][j]);
		}
		++done;
		for (int j = 0; j < (photo ? 5 : 1); ++j)
		{
			const auto &u = pic[0][j], &v = pic[1][j];
			double sum = 0, top = 0;
			size_t seen = 0;
			for (size_t q = 0; q < u.size(); ++q)
			{
				if (u[q] && (u[q] & 32767) < 31744) lit = true;
				if (u[q] == v[q] || (j == 0 && q % 4 == 3)) continue;
				const double e = fabs(shown[u[q]] - shown[v[q]]);
				sum += e;
				top = fmax(top, e);
				seen += e > 2;
			}
			most = fmax(most, top);
			odd += seen;
			total += sum / u.size();
			if (sum > worst)
			{
				worst = sum;
				save(a[5], u, v, W, H, shown);
			}
		}
	}
	if (!done || !lit)
	{
		printf("FAIL  %s %s: %s\n", a[3], a[4], done ? "the picture is empty" : "no frames");
		return 1;
	}
	const double share = 100. * odd / (done * (double)W * H * 4 * (photo ? 5 : 1)),
				 mean = total / done / (photo ? 5 : 1);
	const bool ok = photo ? most == 0 : share < 0.001 && mean < 0.0005;
	const char *name = strrchr(a[3], '/');
	printf("%s  %-6s %-6s strength %g, highlights %g, focus x%g, %d frames: ", ok ? "ok  " : "FAIL",
		name ? name + 1 : a[3], a[4], strength, highlights, focus, done);
	if (most == 0)
		puts("the same picture");
	else
		printf("%s, most %.2f of 255, mean %.5f, off by more than 2: %.4f %%%s%s\n",
			ok ? "the same but for the noise of two runs" : "changed", most, mean, share,
			ok ? "" : ", see old | new | difference in ", ok ? "" : a[5]);
	return !ok;
}
