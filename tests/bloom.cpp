#include "../src/PhotoBokeh.cpp"
static int fails = 0;
static void check(bool ok, const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	printf(ok ? "ok    " : "FAIL  ");
	vprintf(fmt, a);
	puts("");
	va_end(a);
	fails += !ok;
}
static std::vector<uint8_t> container(const std::vector<Binding> &b, uint32_t each = 24)
{
	std::vector<uint8_t> v;
	auto put = [&](uint32_t x) { v.insert(v.end(), (uint8_t *)&x, (uint8_t *)&x + 4); };
	auto text = [&](const char *t) { v.insert(v.end(), t, t + 4); };
	text("DXBC");
	for (int i = 0; i < 4; ++i) put(0);
	put(1);
	put(0);
	put(2);
	put(40);
	put(52);
	text("ISG1");
	put(4);
	put(0);
	text("PSV0");
	put(0);
	put(16);
	for (int i = 0; i < 4; ++i) put(0);
	put((uint32_t)b.size());
	put(each);
	for (const Binding &x : b)
	{
		put(x.type);
		put(x.space);
		put(x.low);
		put(x.high);
		for (uint32_t i = 16; i < each; i += 4) put(0);
	}
	const uint32_t size = (uint32_t)v.size();
	memcpy(&v[24], &size, 4);
	return v;
}
static bool known(const std::vector<uint8_t> &v, size_t n)
{
	const std::vector<uint8_t> copy(v.begin(), v.begin() + n);
	return is_tone_map({ copy.data(), n });
}
static void recognise()
{
	const std::vector<Binding> all(std::begin(kToneMap), std::end(kToneMap));
	std::vector<Binding> more = all;
	more.push_back({ 1, 0, 11, 11 });
	more.push_back({ 3, 0, 67, 67 });
	auto v = container(all);
	check(known(v, v.size()), "a shader with the inputs of the tone mapping");
	v = container(more, 32);
	check(known(v, v.size()), "the same with a sampler and film grain, longer entries");
	bool none = true;
	for (size_t i = 0; i < all.size(); ++i)
	{
		auto less = more;
		less.erase(less.begin() + i);
		v = container(less);
		none &= !known(v, v.size());
		auto other = more;
		++other[i].high;
		v = container(other);
		none &= !known(v, v.size());
	}
	check(none, "one input missing or different: not that shader");
	v = container(all);
	int cut = 0;
	for (size_t n = 0; n < v.size() - 8; ++n) cut += known(v, n);
	check(!cut, "cut off anywhere: not that shader, no crash");
	srand(1);
	for (int i = 0; i < 200000; ++i)
	{
		auto x = container(more);
		for (int k = 0; k < 4; ++k) x[4 + rand() % (x.size() - 4)] = (uint8_t)rand();
		known(x, x.size());
	}
	check(true, "200000 damaged shaders: no crash");
	check(!is_tone_map({ nullptr, 0 }), "no pixel shader");
}
static void caches(int n, char **a)
{
	for (int i = 1; i < n; ++i)
	{
		FILE *f = fopen(a[i], "rb");
		if (!f)
		{
			check(false, "%s not readable", a[i]);
			continue;
		}
		fseek(f, 0, SEEK_END);
		std::vector<uint8_t> b((size_t)ftell(f));
		rewind(f);
		b.resize(fread(b.data(), 1, b.size(), f));
		fclose(f);
		std::map<std::string, bool> seen;
		for (size_t o = 0; o + 32 < b.size(); ++o)
			if (!memcmp(&b[o], "DXBC", 4))
			{
				uint32_t s;
				memcpy(&s, &b[o + 24], 4);
				if (s > 32 && s <= b.size() - o) seen[std::string((char *)&b[o + 4], 16)] = is_tone_map({ &b[o], s });
			}
		int hit = 0;
		for (auto &x : seen) hit += x.second;
		check(hit == 12, "%s: %d of %zu shaders are tone mapping (12 expected)", a[i], hit, seen.size());
	}
}
struct Buffer
{
	std::vector<float> data = std::vector<float>(1024);
	RangeTag tag;
	Buffer() { g_uploads[0x10000] = { 0x10000, 4096, (const uint8_t *)data.data(), &tag, nullptr }; }
	void newest(D3D12_GPU_VIRTUAL_ADDRESS va) { tl_cbv[tl_cbvNum++ % kRing] = va; }
	void game(const float (&v)[6])
	{
		std::fill(data.begin(), data.end(), 0.f);
		memcpy(&data[128], v, sizeof v);
		newest(0x10200);
	}
	bool is(const float (&v)[6]) const
	{
		for (int i = 0; i < 6; ++i)
			if (fabsf(data[128 + i] - v[i]) > 1e-6f) return false;
		for (int i = 134; i < 192; ++i)
			if (data[i]) return false;
		return true;
	}
};
static void draw()
{
	Buffer b;
	const float game[6] = { 0.025f, 0.02f, 0.015f, 0.8f, -0.65f, 0.63728f };
	g_mvReady = g_enabled = g_gate = g_complete = true;
	for (float s : { 0.f, 0.5f, 1.f, 2.5f, 8.f })
	{
		g_mv.bloom = s;
		b.game(game);
		bloom_draw();
		const float want[6] = { game[0] * s, game[1] * s, game[2] * s, game[3], game[4], game[5] };
		check(b.is(want), "strength %g: glow x%g, picture unchanged", s, s);
	}
	g_mv.bloom = 2;
	g_gate = false;
	b.game(game);
	bloom_draw();
	check(b.is(game), "outside Photo Mode nothing changes");
	g_gate = true;
	g_enabled = false;
	b.game(game);
	bloom_draw();
	check(b.is(game), "mod off: nothing changes");
	g_enabled = true;
	const float step[6] = { 0.0014f, 0.00196f, 0.00104f, 0.00174f, 1, 1 };
	b.game(step);
	bloom_draw();
	check(b.is(step), "values of another pass stay as they are");
	b.game(game);
	b.newest(0x90000);
	bloom_draw();
	check(b.is(game), "values in unknown memory: nothing changes");
	b.game(game);
	b.newest(0x10f80);
	bloom_draw();
	check(b.is(game), "values at the end of a buffer: nothing read or written past it");
}
int main(int n, char **a)
{
	g_log = stdout;
	recognise();
	caches(n, a);
	draw();
	fflush(stdout);
	TerminateProcess(GetCurrentProcess(), fails != 0);
}
