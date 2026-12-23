// Bakes every tileable texture of the game from code. No third-party images, only the C++ library and zlib.
//
//   clang++ -std=c++20 -O2 Tools/bake_textures.cpp -lz -o /tmp/bake && /tmp/bake Art/Textures [preview folder] [only this set]
//
// Everything is painted on a wrapping canvas at twice the final size and then averaged down, so edges are smooth.
// Per surface: T_X_A (albedo, sRGB), T_X_N (tangent normal, green points down the image = Unreal's convention),
// T_X_M (R ambient occlusion, G roughness, B height). averages.txt holds the mean of each, which the materials
// use to turn a tint into "the average colour of the surface".
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using std::clamp;
constexpr float Pi = 3.14159265f;

struct V3 { float x = 0, y = 0, z = 0; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float mix(float a, float b, float t) { return a + (b - a) * t; }
V3 mix(V3 a, V3 b, float t) { return a * (1 - t) + b * t; }
float sat(float x) { return clamp(x, 0.f, 1.f); }
float smooth(float a, float b, float x) { x = sat((x - a) / (b - a)); return x * x * (3 - 2 * x); }
V3 rgb(int r, int g, int b) { return {r / 255.f, g / 255.f, b / 255.f}; }
int wrap(int a, int n) { a %= n; return a < 0 ? a + n : a; }
float toLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

uint32_t hash(int x, int y, int s)
{
	uint32_t n = uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(s) * 83492791u;
	n = (n ^ (n >> 15)) * 2246822519u; n = (n ^ (n >> 13)) * 3266489917u;
	return n ^ (n >> 16);
}
float rnd(int x, int y, int s) { return (hash(x, y, s) & 0xffffff) / 16777215.f; }

struct Rng
{
	uint32_t s;
	float operator()() { s = s * 1664525u + 1013904223u; return ((s ^ (s >> 16)) & 0xffffff) / 16777215.f; }
	float in(float a, float b) { return a + (b - a) * (*this)(); }
};

// ---------------------------------------------------------------------------------- periodic noise, u and v in 0..1
float grad(float u, float v, int fx, int fy, int seed) // about -1..1
{
	const float x = u * fx, y = v * fy;
	const int ix = int(std::floor(x)), iy = int(std::floor(y));
	const float dx = x - ix, dy = y - iy;
	auto corner = [&](int cx, int cy)
	{
		const float a = rnd(wrap(ix + cx, fx), wrap(iy + cy, fy), seed) * 2 * Pi;
		return std::cos(a) * (dx - cx) + std::sin(a) * (dy - cy);
	};
	auto fade = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
	const float a = fade(dx), b = fade(dy);
	return 1.5f * mix(mix(corner(0, 0), corner(1, 0), a), mix(corner(0, 1), corner(1, 1), a), b);
}
float fbm(float u, float v, int fx, int fy, int oct, int seed, float gain = 0.5f)
{
	float sum = 0, amp = 1, tot = 0;
	for (int i = 0; i < oct; ++i, fx *= 2, fy *= 2, amp *= gain) { sum += amp * grad(u, v, fx, fy, seed + i * 17); tot += amp * amp; }
	return sum / std::sqrt(tot) * 0.8f;
}
float ridged(float u, float v, int fx, int fy, int oct, int seed)
{
	float sum = 0, amp = 0.5f;
	for (int i = 0; i < oct; ++i, fx *= 2, fy *= 2, amp *= 0.5f) { const float n = 1 - std::fabs(grad(u, v, fx, fy, seed + i * 17)); sum += amp * n * n; }
	return sum;
}
struct Cell { float f1, edge, dx, dy; int cx, cy; }; // distance to the point, distance to the border, offset, cell
Cell worley(float u, float v, int fx, int fy, int seed, float jitter = 0.9f)
{
	const float x = u * fx, y = v * fy;
	const int ix = int(std::floor(x)), iy = int(std::floor(y));
	Cell best{9, 9, 0, 0, 0, 0};
	float px[25], py[25];
	int n = 0;
	for (int j = -2; j <= 2; ++j)
		for (int i = -2; i <= 2; ++i, ++n)
		{
			const int cx = wrap(ix + i, fx), cy = wrap(iy + j, fy);
			px[n] = ix + i + 0.5f + (rnd(cx, cy, seed) - 0.5f) * jitter - x;
			py[n] = iy + j + 0.5f + (rnd(cx, cy, seed + 1) - 0.5f) * jitter - y;
			const float d = std::hypot(px[n], py[n]);
			if (d < best.f1) { best = {d, 9, px[n], py[n], cx, cy}; }
		}
	for (int i = 0; i < n; ++i)
	{
		const float ax = px[i] - best.dx, ay = py[i] - best.dy, l = std::hypot(ax, ay);
		if (l > 1e-4f) { best.edge = std::min(best.edge, ((px[i] + best.dx) * ax + (py[i] + best.dy) * ay) * 0.5f / l); }
	}
	return best;
}

// ---------------------------------------------------------------------------------- canvas
struct Px { V3 c; float h = 0, r = 0.8f, a = 1; };
struct Canvas
{
	int n;
	std::vector<Px> p;
	explicit Canvas(int size) : n(size), p(size_t(size) * size) {}
	Px& at(int x, int y) { return p[size_t(wrap(y, n)) * n + wrap(x, n)]; }
	void each(const std::function<void(float, float, Px&)>& f)
	{
		std::vector<std::thread> pool;
		const int count = std::max(2u, std::thread::hardware_concurrency());
		for (int t = 0; t < count; ++t)
			pool.emplace_back([&, t] { for (int y = t; y < n; y += count) for (int x = 0; x < n; ++x) f((x + 0.5f) / n, (y + 0.5f) / n, p[size_t(y) * n + x]); });
		for (std::thread& t : pool) { t.join(); }
	}
	// A tapered curved stroke. paint(t along 0..1, s across -1..1, pixel) decides what to write.
	void stroke(float x, float y, float angle, float len, float w0, float w1, float bend, const std::function<void(float, float, Px&)>& paint)
	{
		const int steps = std::max(2, int(len / 6));
		const float ds = len / steps;
		for (int i = 0; i < steps; ++i)
		{
			const float a = angle + bend * (float(i) / steps - 0.3f), ca = std::cos(a), sa = std::sin(a);
			const float w = std::max(w0, w1) + 1;
			const float ex = x + ca * ds, ey = y + sa * ds;
			for (int yy = int(std::floor(std::min(y, ey) - w)); yy <= int(std::max(y, ey) + w); ++yy)
				for (int xx = int(std::floor(std::min(x, ex) - w)); xx <= int(std::max(x, ex) + w); ++xx)
				{
					const float dx = xx + 0.5f - x, dy = yy + 0.5f - y;
					const float along = dx * ca + dy * sa, across = dy * ca - dx * sa;
					if (along < -0.8f || along > ds + 0.8f) { continue; }
					const float t = (i + along / ds) / steps, half = mix(w0, w1, sat(t));
					if (std::fabs(across) <= half) { paint(sat(t), across / half, at(xx, yy)); }
				}
			x = ex; y = ey;
		}
	}
	void blob(float x, float y, float rx, float ry, float angle, int seed, float rough, const std::function<void(float, float, float, Px&)>& paint)
	{
		const float R = std::max(rx, ry) * (1.3f + rough), ca = std::cos(angle), sa = std::sin(angle);
		for (int yy = int(y - R); yy <= int(y + R); ++yy)
			for (int xx = int(x - R); xx <= int(x + R); ++xx)
			{
				const float dx = xx + 0.5f - x, dy = yy + 0.5f - y;
				const float lx = (dx * ca + dy * sa) / rx, ly = (dy * ca - dx * sa) / ry;
				const float a = std::atan2(ly, lx);
				float edge = 1;
				for (int k = 2; k < 6; ++k) { edge += rough / k * std::sin(a * k + rnd(seed, k, 5) * 6.28f); }
				const float d = std::hypot(lx, ly) / edge;
				if (d < 1) { paint(d, lx, ly, at(xx, yy)); }
			}
	}
};

std::vector<float> blur(const std::vector<float>& in, int n, int r) // two box passes each way, wrapped
{
	std::vector<float> a = in, b(in.size());
	for (int pass = 0; pass < 4; ++pass)
	{
		const bool rows = pass & 1;
		for (int j = 0; j < n; ++j)
		{
			auto idx = [&](int i) { i = wrap(i, n); return rows ? size_t(j) * n + i : size_t(i) * n + j; };
			double s = 0;
			for (int i = -r; i <= r; ++i) { s += a[idx(i)]; }
			for (int i = 0; i < n; ++i) { b[idx(i)] = float(s / (2 * r + 1)); s += a[idx(i + r + 1)] - a[idx(i - r)]; }
		}
		std::swap(a, b);
	}
	return a;
}

// ---------------------------------------------------------------------------------- output
void writePng(const std::string& path, int w, int h, int ch, const std::vector<uint8_t>& data)
{
	std::vector<uint8_t> raw;
	raw.reserve(size_t(h) * (w * ch + 1));
	for (int y = 0; y < h; ++y)
	{
		raw.push_back(4); // Paeth
		for (int x = 0; x < w * ch; ++x)
		{
			const size_t i = size_t(y) * w * ch + x;
			const int a = x >= ch ? data[i - ch] : 0, b = y ? data[i - w * ch] : 0, c = x >= ch && y ? data[i - w * ch - ch] : 0;
			const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
			raw.push_back(uint8_t(data[i] - (pa <= pb && pa <= pc ? a : pb <= pc ? b : c)));
		}
	}
	uLongf size = compressBound(raw.size());
	std::vector<uint8_t> z(size);
	compress2(z.data(), &size, raw.data(), raw.size(), 9);
	FILE* f = std::fopen(path.c_str(), "wb");
	if (!f) { std::fprintf(stderr, "cannot write %s\n", path.c_str()); std::exit(1); }
	auto chunk = [&](const char* tag, const uint8_t* d, uint32_t len)
	{
		auto be = [&](uint32_t v) { const uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; std::fwrite(b, 1, 4, f); };
		be(len); std::fwrite(tag, 1, 4, f); if (len) { std::fwrite(d, 1, len, f); }
		uLong crc = crc32(0, reinterpret_cast<const Bytef*>(tag), 4);
		be(uint32_t(len ? crc32(crc, d, len) : crc));
	};
	std::fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	uint8_t head[13] = {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, uint8_t(ch == 4 ? 6 : 2), 0, 0, 0};
	chunk("IHDR", head, 13); chunk("IDAT", z.data(), uint32_t(size)); chunk("IEND", nullptr, 0);
	std::fclose(f);
}
uint8_t byte(float v) { return uint8_t(sat(v) * 255 + 0.5f); }

std::string Out, Preview, Only;
FILE* Averages = nullptr;

// depth: how deep the 0..1 height range is, as a share of the tile width. It sets the strength of the normals.
void finish(Canvas& c, const char* name, float depth, float aoStrength, bool alpha = false)
{
	const int n = c.n, m = n / 2;
	std::vector<float> h(c.p.size()), ao(c.p.size(), 1.f);
	float lo = 1e9f, hi = -1e9f;
	for (size_t i = 0; i < h.size(); ++i) { h[i] = c.p[i].h; lo = std::min(lo, h[i]); hi = std::max(hi, h[i]); }
	// Trim outliers so the stored height uses its whole range
	std::vector<float> sorted = h;
	std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 200, sorted.end()); lo = sorted[sorted.size() / 200];
	std::nth_element(sorted.begin(), sorted.end() - sorted.size() / 200, sorted.end()); hi = sorted[sorted.size() - sorted.size() / 200];
	for (float& v : h) { v = (v - lo) / std::max(1e-5f, hi - lo); }
	for (int r : {n / 340, n / 120, n / 40})
	{
		const std::vector<float> b = blur(h, n, r);
		for (size_t i = 0; i < h.size(); ++i) { ao[i] *= 1 - aoStrength * smooth(0.f, 0.42f, b[i] - h[i]) * 0.75f; }
	}
	std::vector<uint8_t> A(size_t(m) * m * (alpha ? 4 : 3)), N(size_t(m) * m * 3), M(size_t(m) * m * 3), L(size_t(m) * m * 3);
	double mean[5] = {}, weight = 0;
	for (int y = 0; y < m; ++y)
		for (int x = 0; x < m; ++x)
		{
			V3 col, nrm; float r = 0, a = 0, hh = 0, o = 0, wsum = 0;
			for (int k = 0; k < 4; ++k)
			{
				const int px = x * 2 + (k & 1), py = y * 2 + (k >> 1);
				auto H = [&](int i, int j) { return h[size_t(wrap(j, n)) * n + wrap(i, n)]; };
				const size_t i = size_t(py) * n + px;
				const float s = depth * n * 0.5f;
				const float gx = (H(px + 1, py) - H(px - 1, py)) * s, gy = (H(px, py + 1) - H(px, py - 1)) * s, l = 1 / std::sqrt(1 + gx * gx + gy * gy);
				nrm = nrm + V3{-gx * l, -gy * l, l};
				const float w = alpha ? c.p[i].a + 1e-4f : 1;
				col = col + c.p[i].c * w; wsum += w;
				r += c.p[i].r / 4; a += c.p[i].a / 4; hh += sat(h[i]) / 4; o += ao[i] / 4;
			}
			col = col * (1 / wsum);
			const float l = 1 / std::sqrt(nrm.x * nrm.x + nrm.y * nrm.y + nrm.z * nrm.z);
			nrm = nrm * l;
			const size_t i = size_t(y) * m + x;
			const int ch = alpha ? 4 : 3;
			A[i * ch] = byte(col.x); A[i * ch + 1] = byte(col.y); A[i * ch + 2] = byte(col.z);
			if (alpha) { A[i * 4 + 3] = byte(a); }
			N[i * 3] = byte(nrm.x * 0.5f + 0.5f); N[i * 3 + 1] = byte(nrm.y * 0.5f + 0.5f); N[i * 3 + 2] = byte(nrm.z * 0.5f + 0.5f);
			M[i * 3] = byte(o); M[i * 3 + 1] = byte(r); M[i * 3 + 2] = byte(hh);
			const float w = alpha ? a : 1;
			mean[0] += w * toLinear(sat(col.x)); mean[1] += w * toLinear(sat(col.y)); mean[2] += w * toLinear(sat(col.z)); mean[3] += w * r; mean[4] += w * hh; weight += w;
			// Preview: low sun from the upper left plus sky
			const float ndl = sat((-0.62f * nrm.x - 0.5f * nrm.y + 0.6f * nrm.z)), spec = std::pow(sat(-0.36f * nrm.x - 0.29f * nrm.y + 0.89f * nrm.z), 2 / (r * r * r * r + 0.002f)) * (1 - r) * 0.6f;
			auto lit = [&](float v, float warm) { return byte(std::pow(sat(toLinear(sat(v)) * (ndl * 1.9f * warm + 0.55f * o) + spec) * (alpha ? a : 1) + (alpha ? 0.25f * (1 - a) : 0), 1 / 2.2f)); };
			L[i * 3] = lit(col.x, 1.05f); L[i * 3 + 1] = lit(col.y, 1.f); L[i * 3 + 2] = lit(col.z, 0.9f);
		}
	const std::string base = Out + "/T_" + name;
	writePng(base + "_A.png", m, m, alpha ? 4 : 3, A);
	if (!alpha) { writePng(base + "_N.png", m, m, 3, N); writePng(base + "_M.png", m, m, 3, M); }
	if (Averages) { std::fprintf(Averages, "%s %.4f %.4f %.4f %.4f %.4f\n", name, mean[0] / weight, mean[1] / weight, mean[2] / weight, mean[3] / weight, mean[4] / weight); }
	std::printf("%s: mean %.3f %.3f %.3f rough %.2f height %.2f, cover %.2f\n", name, mean[0] / weight, mean[1] / weight, mean[2] / weight, mean[3] / weight, mean[4] / weight, weight / m / m);
	if (!Preview.empty())
	{
		std::vector<uint8_t> T(size_t(m) * m * 3); // 2x2 tiles at half size
		for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x) for (int k = 0; k < 3; ++k)
		{
			const int sx = (x * 2) % m, sy = (y * 2) % m;
			T[(size_t(y) * m + x) * 3 + k] = uint8_t((L[(size_t(sy) * m + sx) * 3 + k] + L[(size_t(sy) * m + sx + 1) * 3 + k] + L[(size_t(sy + 1) * m + sx) * 3 + k] + L[(size_t(sy + 1) * m + sx + 1) * 3 + k]) / 4);
		}
		writePng(Preview + "/" + name + "_lit.png", m, m, 3, L);
		writePng(Preview + "/" + name + "_2x2.png", m, m, 3, T);
	}
}

// ---------------------------------------------------------------------------------- surfaces
V3 speckle(V3 c, float u, float v, int f, int seed, float k) { return c * (1 + k * grad(u, v, f, f, seed)); }

void soilBase(Canvas& c, int seed)
{
	c.each([=](float u, float v, Px& p)
	{
		const float wu = u + 0.018f * fbm(u, v, 6, 6, 4, seed), wv = v + 0.018f * fbm(u, v, 6, 6, 4, seed + 50);
		const float big = fbm(u, v, 3, 3, 8, seed + 1, 0.55f);
		const Cell a = worley(wu, wv, 22, 22, seed + 2), b = worley(wu, wv, 61, 61, seed + 3), d = worley(u, v, 150, 150, seed + 4);
		const float lumpy = smooth(-0.3f, 0.5f, fbm(u, v, 5, 5, 3, seed + 6));
		p.h = 0.30f + 0.13f * big + lumpy * (0.13f * smooth(0.75f, 0.1f, a.f1) * rnd(a.cx, a.cy, 3) + 0.09f * smooth(0.7f, 0.1f, b.f1) * std::pow(rnd(b.cx, b.cy, 4), 2.5f)) + 0.022f * smooth(0.6f, 0.f, d.f1) * std::pow(rnd(d.cx, d.cy, 5), 2.f) + 0.035f * fbm(u, v, 40, 40, 5, seed + 5, 0.65f);
		const float tone = sat(0.42f + 0.9f * (p.h - 0.38f) + 0.2f * fbm(u, v, 9, 9, 5, seed + 7) + 0.12f * (rnd(b.cx, b.cy, 9) - 0.5f));
		p.c = mix(mix(rgb(44, 35, 26), rgb(84, 68, 49), smooth(0, 0.5f, tone)), rgb(128, 107, 78), smooth(0.5f, 1.1f, tone));
		p.c = mix(p.c, rgb(92, 84, 70), 0.35f * smooth(0.f, 0.6f, fbm(u, v, 4, 4, 4, seed + 8)));
		p.c = speckle(p.c, u, v, 330, seed + 9, 0.16f);
		p.r = 0.93f - 0.12f * smooth(0.36f, 0.24f, p.h);
	});
}

void ground()
{
	Canvas c(2048);
	soilBase(c, 100);
	Rng g{77};
	auto straw = [&](int count, float lmin, float lmax, float w, float lift)
	{
		for (int i = 0; i < count; ++i)
		{
			const float x = g.in(0, 2048), y = g.in(0, 2048), len = g.in(lmin, lmax), ang = g.in(0, 6.283f), bend = g.in(-0.9f, 0.9f), wide = w * g.in(0.6f, 1.3f), tone = g(), up = lift * g.in(0.3f, 1);
			const float foot = c.at(int(x), int(y)).h;
			const V3 col = mix(mix(rgb(86, 68, 42), rgb(158, 134, 86), tone), rgb(116, 112, 66), g() < 0.2f ? 0.7f : 0.f);
			c.stroke(x, y, ang, len, wide, wide * 0.45f, bend, [&](float t, float s, Px& p)
			{
				const float h = foot + up * (0.5f + 0.5f * std::sin(t * 3.1f)) + 0.03f * std::sqrt(1 - s * s);
				if (h > p.h) { p.h = h; p.c = col * (0.72f + 0.33f * (1 - s * s) - 0.12f * std::fabs(s - 0.2f)); p.r = 0.72f; }
			});
		}
	};
	straw(700, 40, 170, 3.2f, 0.05f);
	for (int i = 0; i < 900; ++i) // pebbles, many small and a few large
	{
		const float r = 5 + 44 * std::pow(g(), 5.f), x = g.in(0, 2048), y = g.in(0, 2048), rx = r * g.in(0.8f, 1.25f), ry = r * g.in(0.65f, 1.f), a = g.in(0, 6.28f), warm = g(), tone = g.in(0.6f, 1.15f);
		const float foot = c.at(int(x), int(y)).h - 0.02f, top = 0.05f + r * 0.0052f, tx = g.in(-0.4f, 0.4f), ty = g.in(-0.4f, 0.4f);
		const V3 col = mix(rgb(112, 107, 98), warm < 0.3f ? rgb(134, 106, 72) : rgb(92, 88, 84), g()) * tone;
		c.blob(x, y, rx, ry, a, i, 0.22f, [&](float d, float lx, float ly, Px& p)
		{
			const float h = foot + top * std::min(std::pow(1 - d * d, 0.42f), 0.86f + 0.2f * (lx * tx + ly * ty)); // worn flat top, slightly tilted
			if (h > p.h)
			{
				const float dirt = smooth(0.75f, 1.f, d) * 0.6f;
				const float n = (rnd(int(lx * rx / 2.2f), int(ly * ry / 2.2f), i) - 0.5f) * 0.12f + 0.1f * grad(lx * 0.11f + 0.5f, ly * 0.11f + 0.5f, 23, 23, i);
				p.h = h + n * 0.02f; p.c = mix(col * (1 + n), p.c, dirt); p.r = 0.68f + 0.2f * dirt;
			}
		});
	}
	straw(420, 60, 260, 3.4f, 0.12f);
	for (int i = 0; i < 26; ++i) // twigs
	{
		const float x = g.in(0, 2048), y = g.in(0, 2048), foot = c.at(int(x), int(y)).h, w = g.in(4, 8), tone = g.in(0.7f, 1.2f);
		c.stroke(x, y, g.in(0, 6.28f), g.in(120, 420), w, w * 0.4f, g.in(-0.7f, 0.7f), [&](float t, float s, Px& p)
		{
			const float h = foot + 0.05f + 0.13f * std::sqrt(1 - s * s);
			if (h > p.h) { p.h = h; p.c = rgb(78, 62, 48) * (tone * (0.8f + 0.25f * std::sin(t * 70) * std::fabs(s) + 0.2f * (1 - std::fabs(s)))); p.r = 0.8f; }
		});
	}
	finish(c, "Ground", 0.036f, 0.8f);
}

void moss()
{
	Canvas c(2048);
	soilBase(c, 300);
	c.each([](float u, float v, Px& p) // low moss cushions between the blades
	{
		const Cell a = worley(u, v, 90, 90, 41), b = worley(u, v, 26, 26, 42);
		const float m = smooth(-0.25f, 0.3f, fbm(u, v, 4, 4, 5, 43));
		p.h = p.h * 0.5f + m * (0.12f * smooth(0.8f, 0.f, b.f1) + 0.06f * smooth(0.6f, 0.f, a.f1));
		p.c = mix(p.c * 0.7f, mix(rgb(44, 48, 22), rgb(92, 92, 42), smooth(0.7f, 0.f, a.f1) * (0.6f + 0.4f * rnd(a.cx, a.cy, 1))), m * 0.85f);
	});
	Rng g{991};
	constexpr int Layers = 6;
	for (int layer = 0; layer < Layers; ++layer)
	{
		const float k = layer / float(Layers - 1);
		for (int i = 0; i < 5200; ++i)
		{
			const float x = g.in(0, 2048), y = g.in(0, 2048), u = x / 2048, v = y / 2048;
			if (fbm(u, v, 5, 5, 3, 57) < -1.0f + 0.5f * k) { continue; } // thin patches show the ground
			const float flow = 6.283f * (0.5f + 0.8f * fbm(u, v, 3, 3, 2, 51)); // tufts lie the same way
			const float ang = flow + g.in(-1.f, 1.f) * (g() < 0.25f ? 3.1f : 0.8f), len = g.in(60, 210), w = g.in(2.6f, 5.6f), tone = g();
			const float dry = sat(0.5f + 0.34f * fbm(u, v, 4, 4, 3, 53) + g.in(-0.35f, 0.35f));
			V3 col = mix(mix(rgb(62, 70, 30), rgb(108, 106, 46), tone), mix(rgb(134, 110, 56), rgb(182, 156, 98), tone), dry);
			if (g() < 0.06f) { col = rgb(92, 66, 40); }
			col = col * mix(0.5f, 1.04f, k);
			c.stroke(x, y, ang, len, w, 0.8f, g.in(-1.1f, 1.1f), [&](float t, float s, Px& p)
			{
				const float h = 0.22f + 0.62f * k + 0.22f * std::sin(std::min(1.f, t * 1.15f) * 2.6f) * (0.6f + 0.4f * tone) + 0.05f * (1 - std::fabs(s));
				if (h > p.h)
				{
					p.h = h;
					p.c = col * ((0.62f + 0.42f * t) * (1.05f - 0.25f * s * s - (std::fabs(s) < 0.22f ? 0.13f : 0.f)));
					p.r = 0.66f + 0.14f * tone;
				}
			});
		}
	}
	finish(c, "Moss", 0.03f, 0.75f);
}

float lichen(float u, float v, int seed, float cover)
{
	const float patch = fbm(u + 0.01f * fbm(u, v, 20, 20, 3, seed + 3), v, 5, 5, 6, seed, 0.62f) + 0.25f * fbm(u, v, 48, 48, 3, seed + 1);
	return smooth(cover, cover + 0.16f, patch);
}

void rock()
{
	Canvas c(2048);
	c.each([](float u, float v, Px& p)
	{
		const float wx = 0.035f * fbm(u, v, 4, 4, 5, 1), wy = 0.035f * fbm(u, v, 4, 4, 5, 2);
		const float fu = u + 0.007f * fbm(u, v, 24, 24, 3, 3), fv = v + 0.007f * fbm(u, v, 24, 24, 3, 4);
		// Broken planes: every cell is a slightly tilted facet, on two scales
		auto facets = [](Cell a, int s) { return (a.dx * (rnd(a.cx, a.cy, s) - 0.5f) + a.dy * (rnd(a.cx, a.cy, s + 1) - 0.5f)) * 1.3f + (rnd(a.cx, a.cy, s + 2) - 0.5f) * 0.55f; };
		const Cell A = worley(fu + wx, fv + wy, 4, 6, 10), B = worley(fu + wx * 0.6f, fv + wy * 0.6f, 11, 17, 20), C = worley(fu, fv, 37, 52, 30);
		// Bedding: uneven layers that step back
		const float s = v * 11 + 26 * wy + 0.35f * grad(u, v, 7, 7, 40);
		const int layer = wrap(int(std::floor(s)), 11);
		const float f = s - std::floor(s), ledge = mix(rnd(layer, 0, 41), rnd((layer + 1) % 11, 0, 41), smooth(0.8f, 1.f, f));
		const float grain = fbm(u, v, 40, 40, 6, 50, 0.62f), low = fbm(u, v, 2, 3, 4, 51);
		p.h = 0.5f + 0.22f * facets(A, 11) + 0.17f * facets(B, 21) + 0.055f * facets(C, 31) + 0.2f * (ledge - 0.5f) + 0.030f * grain + 0.1f * low;
		// Cracks: only along some borders, thin and of uneven width
		auto crack = [&](const Cell& a, float width, int seed) { return smooth(width * (0.6f + 0.6f * sat(0.5f + grain)), 0, a.edge) * smooth(-0.05f, 0.3f, fbm(u, v, 5, 5, 3, seed)); };
		const float k = std::max(0.9f * crack(A, 0.02f, 60), 0.5f * crack(B, 0.03f, 61) * smooth(0.1f, 0.5f, fbm(u, v, 3, 3, 3, 62)));
		p.h -= 0.13f * k;
		const float tone = sat(0.5f + 0.28f * grain + 0.4f * (rnd(B.cx, B.cy, 70) - 0.5f) + 0.25f * (rnd(layer, 1, 42) - 0.5f) + 0.25f * low);
		p.c = mix(rgb(78, 75, 70), rgb(142, 136, 122), tone);
		p.c = mix(p.c, rgb(134, 108, 72), 0.42f * smooth(0.0f, 0.9f, fbm(u, v, 4, 9, 6, 71, 0.6f)));   // iron stain along the beds
		p.c = mix(p.c, rgb(52, 50, 48), 0.5f * smooth(0.15f, 0.7f, fbm(u, v, 9, 3, 6, 72, 0.6f)));     // black water marks
		p.c = mix(p.c, rgb(40, 37, 33), 0.75f * k);
		p.r = 0.8f - 0.1f * tone + 0.06f * grain;
		const float pale = lichen(u, v, 80, 0.52f), gold = lichen(u, v, 90, 0.82f);
		p.c = mix(p.c, speckle(rgb(158, 160, 134), u, v, 160, 81, 0.35f), 0.75f * pale * (1 - k));
		p.c = mix(p.c, speckle(rgb(160, 132, 58), u, v, 140, 91, 0.4f), 0.8f * gold * (1 - k));
		p.h += 0.012f * (pale + gold) * (1 + 0.6f * grad(u, v, 150, 150, 82));
		p.r = mix(p.r, 0.92f, std::max(pale, gold));
		p.c = speckle(p.c, u, v, 420, 95, 0.12f);
	});
	finish(c, "Rock", 0.075f, 0.8f);
}

void stone()
{
	Canvas c(2048);
	c.each([](float u, float v, Px& p)
	{
		const float grain = fbm(u, v, 32, 32, 7, 150, 0.66f), low = fbm(u, v, 3, 3, 5, 151);
		p.h = 0.6f + 0.10f * low + 0.05f * grain;
	});
	Rng g{5};
	for (int i = 0; i < 2600; ++i) // mason's chisel: short shallow grooves, roughly parallel, mostly worn away
	{
		const float x = g.in(0, 2048), y = g.in(0, 2048), keep = smooth(-0.1f, 0.5f, fbm(x / 2048, y / 2048, 4, 4, 3, 160));
		if (keep < 0.05f) { continue; }
		const float ang = 0.95f + 0.5f * fbm(x / 2048, y / 2048, 3, 3, 1, 161) + g.in(-0.12f, 0.12f), deep = keep * g.in(0.012f, 0.04f), w = g.in(7, 14);
		c.stroke(x, y, ang, g.in(50, 150), w, w * 0.6f, g.in(-0.12f, 0.12f), [&](float t, float s, Px& p) { p.h -= deep * (1 - s * s) * std::sin(t * 3.14f); });
	}
	for (int i = 0; i < 2600; ++i) // pits and small chips
	{
		const float r = 2.5f + 26 * std::pow(g(), 7.f), deep = 0.03f + 0.0036f * r;
		const float x = g.in(0, 2048), y = g.in(0, 2048);
		if (fbm(x / 2048, y / 2048, 6, 6, 3, 170) < g.in(-0.8f, 0.5f)) { continue; }
		c.blob(x, y, r * g.in(0.7f, 1.4f), r * g.in(0.6f, 1.f), g.in(0, 6.28f), i, 0.45f, [&](float d, float, float, Px& p) { p.h -= deep * std::sqrt(1 - d); });
	}
	c.each([](float u, float v, Px& p)
	{
		const float grain = fbm(u, v, 32, 32, 7, 150, 0.66f), blot = fbm(u, v, 4, 4, 6, 180, 0.58f), streak = fbm(u + 0.012f * grad(u, v, 9, 5, 181), v, 14, 2, 5, 182, 0.6f);
		const Cell hair = worley(u + 0.03f * fbm(u, v, 5, 5, 5, 183), v + 0.03f * fbm(u, v, 5, 5, 5, 184), 3, 3, 185);
		const float k = 0.45f * smooth(0.006f, 0, hair.edge) * smooth(0.1f, 0.5f, fbm(u, v, 4, 4, 3, 186));
		p.h -= 0.16f * k;
		p.c = mix(rgb(112, 105, 92), rgb(160, 151, 133), sat(0.5f + 0.3f * grain + 0.35f * blot));
		p.c = mix(p.c, rgb(140, 116, 80), 0.4f * smooth(0.05f, 0.7f, fbm(u, v, 5, 5, 5, 187)));
		p.c = mix(p.c, rgb(62, 60, 54), 0.55f * smooth(0.1f, 0.8f, streak));          // rain streaks
		p.c = mix(p.c, rgb(84, 75, 61), 0.65f * smooth(0.56f, 0.36f, p.h));            // dirt in the hollows
		p.c = mix(p.c, rgb(40, 36, 31), 0.8f * k);
		p.r = 0.78f + 0.08f * grain - 0.08f * smooth(0.55f, 0.75f, p.h);
		const float pale = lichen(u, v, 190, 0.66f), green = lichen(u, v, 195, 0.72f);
		p.c = mix(p.c, speckle(rgb(172, 170, 146), u, v, 170, 191, 0.3f), 0.7f * pale);
		p.c = mix(p.c, speckle(rgb(84, 88, 46), u, v, 150, 196, 0.45f), 0.75f * green);
		p.h += 0.012f * pale + 0.03f * green * (0.7f + 0.5f * grad(u, v, 120, 120, 197));
		p.r = mix(p.r, 0.93f, std::max(pale, green));
		p.c = speckle(p.c, u, v, 400, 198, 0.13f);
	});
	finish(c, "Stone", 0.032f, 0.75f);
}

void bark()
{
	Canvas c(2048);
	c.each([](float u, float v, Px& p)
	{
		const float wu = u + 0.035f * fbm(u, v, 5, 3, 4, 200) + 0.007f * fbm(u, v, 40, 16, 4, 201, 0.6f), wv = v + 0.05f * fbm(u, v, 9, 5, 4, 202);
		const Cell A = worley(wu, wv, 15, 3, 210, 1.f), B = worley(wu, wv, 26, 15, 220, 1.f);
		const float fibre = fbm(wu, v, 90, 9, 5, 230, 0.62f), grain = fbm(u, v, 60, 44, 5, 231, 0.66f), net = ridged(wu, wv, 13, 3, 4, 232);
		const float plate = smooth(-0.03f, 0.3f, A.edge + 0.06f * fibre + 0.05f * grain), scale = smooth(0.f, 0.2f, B.edge + 0.05f * grain);
		p.h = 0.62f * plate * (0.65f + 0.35f * rnd(A.cx, A.cy, 5)) - 0.25f * smooth(0.55f, 0.85f, net) + plate * (0.10f * scale + 0.22f * rnd(B.cx, B.cy, 6)) + 0.07f * fibre + 0.06f * grain;
		const float tone = sat(0.42f + 0.28f * (rnd(B.cx, B.cy, 7) - 0.3f) + 0.26f * fibre + 0.24f * grain);
		p.c = mix(rgb(66, 56, 47), rgb(122, 110, 95), tone);
		p.c = mix(p.c, rgb(108, 80, 60), 0.45f * smooth(0.f, 0.7f, fbm(u, v, 14, 6, 5, 240)));       // fresher reddish flakes
		p.c = mix(rgb(38, 31, 25), p.c, smooth(-0.1f, 0.5f, p.h));
		const float moss = smooth(0.2f, 0.9f, fbm(u, v, 4, 3, 6, 250, 0.66f) + 0.35f * grain), pale = lichen(u, v, 255, 0.7f) * smooth(0.35f, 0.7f, p.h);
		p.c = mix(p.c, speckle(rgb(76, 78, 44), u, v, 130, 251, 0.45f), 0.5f * moss);
		p.c = mix(p.c, speckle(rgb(142, 146, 128), u, v, 150, 256, 0.35f), 0.6f * pale);
		p.h += 0.03f * moss * (1 + 0.5f * grad(u, v, 110, 110, 252));
		p.r = 0.9f - 0.1f * smooth(0.6f, 1.f, p.h);
		p.c = speckle(p.c, u, v, 380, 257, 0.14f);
	});
	finish(c, "Bark", 0.06f, 0.7f);
}

void metal()
{
	Canvas c(2048);
	c.each([](float u, float v, Px& p)
	{
		const float dent = fbm(u, v, 5, 5, 3, 300), brush = fbm(u + 0.01f * fbm(u, v, 5, 5, 2, 305), v + 0.02f * fbm(u, v, 3, 2, 2, 306), 9, 170, 3, 301, 0.8f), grime = fbm(u, v, 5, 5, 7, 302, 0.62f), fine = fbm(u, v, 90, 90, 4, 303);
		const Cell pit = worley(u, v, 70, 70, 304);
		const float hole = smooth(0.24f, 0.05f, pit.f1) * std::pow(rnd(pit.cx, pit.cy, 2), 6.f) * smooth(-0.2f, 0.6f, grime);
		p.h = 0.6f + 0.12f * dent + 0.006f * brush + 0.010f * fine - 0.09f * hole;
		p.c = rgb(158, 158, 160) * (1 + 0.035f * brush + 0.03f * fine);
		p.r = 0.34f + 0.035f * brush + 0.03f * fine;
		const float dirt = smooth(0.1f, 0.75f, grime);
		p.c = mix(p.c, rgb(112, 107, 101), 0.6f * dirt); p.r += 0.22f * dirt;
		const float rust = smooth(0.72f, 1.05f, grime + 0.2f * fine) * 0.8f;
		p.c = mix(p.c, rgb(106, 70, 46), std::max(rust, hole * 0.7f)); p.r = mix(p.r, 0.82f, std::max(rust, hole));
	});
	Rng g{31};
	for (int i = 0; i < 1500; ++i) // scratches: thin, mostly along the blade
	{
		const float deep = 0.055f * std::pow(g(), 4.f) + 0.005f, w = g.in(1.f, 2.2f), ang = g() < 0.6f ? g.in(-0.35f, 0.35f) : g.in(0, 6.28f), shine = g.in(0.5f, 1);
		c.stroke(g.in(0, 2048), g.in(0, 2048), ang, 30 + 420 * std::pow(g(), 2.5f), w, w * 0.5f, g.in(-0.12f, 0.12f), [&](float, float s, Px& p)
		{
			const float k = (1 - s * s) * shine;
			p.h -= deep * k; p.c = mix(p.c, rgb(190, 190, 190), 0.4f * k); p.r = mix(p.r, 0.26f, 0.5f * k);
		});
	}
	finish(c, "Metal", 0.008f, 0.3f);
}

void leather()
{
	Canvas c(1024);
	c.each([](float u, float v, Px& p)
	{
		const float wu = u + 0.012f * fbm(u, v, 9, 9, 3, 400), wv = v + 0.012f * fbm(u, v, 9, 9, 3, 401);
		const Cell a = worley(wu, wv, 46, 40, 402), b = worley(wu, wv, 17, 13, 403);
		const float crease = smooth(0.09f, 0.f, b.edge) * smooth(-0.1f, 0.4f, fbm(u, v, 4, 4, 3, 404)), wear = fbm(u, v, 4, 4, 6, 405, 0.6f), fine = grad(u, v, 170, 170, 406);
		p.h = 0.5f + 0.2f * smooth(0.f, 0.3f, a.edge) + 0.14f * fbm(u, v, 5, 5, 4, 407) - 0.22f * crease + 0.02f * fine;
		p.c = mix(rgb(74, 52, 36), rgb(116, 84, 58), sat(0.4f + 0.45f * wear + 0.25f * (rnd(a.cx, a.cy, 1) - 0.5f)));
		p.c = mix(p.c, rgb(40, 28, 20), sat(0.6f * smooth(0.12f, 0.f, a.edge) + 0.5f * crease));
		p.c = speckle(p.c, u, v, 200, 408, 0.1f);
		p.r = 0.62f - 0.16f * smooth(0.f, 0.6f, wear) + 0.14f * smooth(0.15f, 0.f, a.edge);
	});
	finish(c, "Leather", 0.02f, 0.6f);
}

void wood()
{
	Canvas c(1024);
	c.each([](float u, float v, Px& p) // the grain runs along V
	{
		const float wu = u + 0.05f * fbm(u, v, 3, 2, 3, 500) + 0.004f * fbm(u, v, 24, 6, 3, 501);
		float ring = 0.5f + 0.5f * std::sin(6.283f * (wu * 17 + 0.6f * fbm(wu, v, 6, 1, 2, 502)));
		ring = ring * ring;
		const float fibre = fbm(wu, v, 90, 4, 4, 503, 0.65f), split = smooth(0.8f, 0.97f, ridged(wu, v, 9, 1, 3, 504) * 1.12f) * smooth(-0.1f, 0.4f, fbm(u, v, 6, 3, 2, 505));
		p.h = 0.6f + 0.14f * ring + 0.09f * fibre - 0.45f * split;
		p.c = mix(rgb(86, 66, 48), rgb(142, 116, 88), sat(0.35f + 0.4f * ring + 0.3f * fibre));
		p.c = mix(p.c, rgb(116, 110, 100), 0.45f * smooth(-0.1f, 0.6f, fbm(u, v, 5, 3, 5, 506)));   // weathered grey
		p.c = mix(p.c, rgb(30, 23, 17), 0.85f * split);
		p.c = speckle(p.c, u, v, 200, 507, 0.1f);
		p.r = 0.74f + 0.08f * fibre;
	});
	finish(c, "Wood", 0.022f, 0.7f);
}

// One conifer branch. The root is at the bottom edge (V = 1), centred; the tip is at the top (V = 0).
void needles()
{
	Canvas c(2048);
	for (Px& p : c.p) { p.c = rgb(58, 66, 34); p.a = 0; p.h = 0; }
	Rng g{8};
	auto twig = [&](float x, float y, float ang, float len, float bend, float z, float scale)
	{
		c.stroke(x, y, ang, len, 7 * scale, 2.2f, bend, [&](float t, float s, Px& p) { if (z + 0.02f > p.h) { p.h = z + 0.02f; p.a = 1; p.c = mix(rgb(82, 64, 46), rgb(108, 92, 58), t) * (1.05f - 0.4f * s * s); } });
		const int count = int(len / 3.6f);
		float cx = x, cy = y;
		for (int i = 0; i < count; ++i)
		{
			const float t = float(i) / count, a = ang + bend * (t - 0.3f);
			cx += std::cos(a) * len / count; cy += std::sin(a) * len / count;
			for (int side = -1; side <= 1; side += 2)
			{
				const float spread = g.in(0.4f, 1.3f) * (1 - 0.35f * t), nl = g.in(36, 74) * scale * (t > 0.9f ? 0.8f : 1.f), tone = g(), nz = z + g.in(-0.05f, 0.05f);
				const V3 col = mix(mix(rgb(38, 48, 25), rgb(86, 98, 48), tone), rgb(134, 132, 66), 0.55f * smooth(0.55f, 1.f, t) * g()) * (0.62f + 0.55f * z);
				c.stroke(cx, cy, a + side * spread, nl, 3.2f, 1.3f, -side * g.in(0.1f, 0.5f), [&](float nt, float s, Px& p)
				{
					if (nz + 0.03f * nt > p.h) { p.h = nz + 0.03f * nt; p.a = 1; p.c = col * (0.7f + 0.45f * nt - 0.22f * s * s); }
				});
			}
		}
	};
	const float cx = 1024, root = 2040, length = 1890;
	for (int layer = 0; layer < 2; ++layer) // a darker layer behind, a lighter one in front
		for (int i = 0; i < 15; ++i)
		{
			const float t = (i + 0.35f + layer * 0.5f + g.in(-0.2f, 0.2f)) / 15.4f;
			if (t > 0.97f) { continue; }
			for (int side = -1; side <= 1; side += 2)
			{
				const float len = 1260 * std::pow(1 - t, 0.72f) * (0.7f + 0.3f * smooth(-0.05f, 0.2f, t)) * g.in(0.74f, 1.f) + 60, ang = -Pi / 2 + side * mix(1.15f, 0.6f, t) + g.in(-0.13f, 0.13f);
				const float x = cx + 26 * std::sin(t * 3), y = root - t * length, z = 0.25f + 0.4f * layer + g.in(-0.08f, 0.08f);
				const float usable = std::min(len, 0.93f * (side > 0 ? 2048 - x : x) / std::max(0.2f, std::fabs(std::cos(ang))));
				twig(x, y, ang, usable, -side * g.in(-0.1f, 0.5f), z, 0.9f);
				for (int k = 1; k < 5; ++k) // shoots off the twig
				{
					const float s = k / 5.f + g.in(-0.06f, 0.06f), l = usable * (1 - s) * g.in(0.45f, 0.75f);
					if (l > 70) { twig(x + std::cos(ang) * usable * s, y + std::sin(ang) * usable * s, ang + ((k & 1) ? 0.7f : -0.7f), l, 0, z - 0.03f, 0.85f); }
				}
			}
		}
	twig(cx, root, -Pi / 2, length, 0.05f, 0.8f, 1.f);
	// Strokes wrap around the canvas; a clean border keeps the card's edges transparent
	for (int y = 0; y < 2048; ++y) for (int x = 0; x < 2048; ++x) { if (x < 10 || x > 2037 || y < 10 || (y > 2044 && std::abs(x - 1024) > 30)) { c.at(x, y).a = 0; } }
	// Bleed the needle colour into the empty space, so small mips have no dark or bright fringe
	std::vector<float> w(c.p.size()), ch[3];
	for (size_t i = 0; i < w.size(); ++i) { w[i] = c.p[i].a; }
	for (int k = 0; k < 3; ++k) { ch[k].resize(w.size()); for (size_t i = 0; i < w.size(); ++i) { ch[k][i] = w[i] * (&c.p[i].c.x)[k]; } }
	const std::vector<float> bw = blur(w, 2048, 40);
	for (std::vector<float>& q : ch) { q = blur(q, 2048, 40); }
	for (size_t i = 0; i < w.size(); ++i) { if (w[i] == 0 && bw[i] > 0.002f) { c.p[i].c = {ch[0][i] / bw[i], ch[1][i] / bw[i], ch[2][i] / bw[i]}; } }
	finish(c, "Needles", 0.01f, 0.f, true);
}

// R: soft cloud fbm, G: billowy cloud (rounded puffs), B: finer fbm for breaking up tiling
void noise()
{
	const int n = 1024;
	Canvas c(n);
	c.each([](float u, float v, Px& p)
	{
		const float w = 0.03f * fbm(u, v, 4, 4, 3, 600);
		p.c.x = fbm(u + w, v - w, 3, 3, 7, 601, 0.52f);
		float puff = 0, amp = 0.55f;
		for (int i = 0, f = 5; i < 5; ++i, f *= 2, amp *= 0.5f) { puff += amp * (1 - std::min(1.f, worley(u + w, v + w, f, f, 610 + i * 3).f1)); }
		p.c.y = puff + 0.25f * p.c.x;
		p.c.z = fbm(u, v, 14, 14, 5, 620, 0.6f);
	});
	for (int k = 0; k < 3; ++k) // stretch every channel to the full range, mean near the middle
	{
		std::vector<float> s;
		for (const Px& p : c.p) { s.push_back((&p.c.x)[k]); }
		std::sort(s.begin(), s.end());
		const float lo = s[s.size() / 500], hi = s[s.size() - 1 - s.size() / 500];
		for (Px& p : c.p) { float& v = (&p.c.x)[k]; v = (v - lo) / (hi - lo); }
	}
	std::vector<uint8_t> o(size_t(n) * n * 3);
	for (size_t i = 0; i < c.p.size(); ++i) { o[i * 3] = byte(c.p[i].c.x); o[i * 3 + 1] = byte(c.p[i].c.y); o[i * 3 + 2] = byte(c.p[i].c.z); }
	writePng(Out + "/T_Noise.png", n, n, 3, o);
	if (!Preview.empty()) { writePng(Preview + "/Noise.png", n, n, 3, o); }
}

// Wind ripples: a sum of waves that fit the tile a whole number of times
void water()
{
	const int n = 512;
	Rng g{12};
	struct Wave { int kx, ky; float a, ph; };
	std::vector<Wave> waves;
	while (waves.size() < 90)
	{
		const int kx = int(g.in(-34, 35)), ky = int(g.in(-34, 35));
		const float k = std::hypot(float(kx), float(ky));
		if (k < 3 || k > 34) { continue; }
		const float along = (kx * 0.86f + ky * 0.5f) / k; // the wind of M_PixelGrass
		if (along < g.in(-0.3f, 0.8f)) { continue; }
		waves.push_back({kx, ky, std::pow(k, -1.55f), g.in(0, 6.28f)});
	}
	std::vector<uint8_t> o(size_t(n) * n * 3), L(size_t(n) * n * 3);
	for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
	{
		const float u = (x + 0.5f) / n, v = (y + 0.5f) / n;
		float gx = 0, gy = 0;
		for (const Wave& w : waves)
		{
			const float s = std::sin(2 * Pi * (w.kx * u + w.ky * v) + w.ph), d = w.a * std::cos(2 * Pi * (w.kx * u + w.ky * v) + w.ph) * (0.75f + 0.5f * (0.5f + 0.5f * s)); // sharper crests
			gx += d * w.kx; gy += d * w.ky;
		}
		gx *= 0.16f; gy *= 0.16f;
		const float l = 1 / std::sqrt(1 + gx * gx + gy * gy);
		const size_t i = (size_t(y) * n + x) * 3;
		o[i] = byte(0.5f - 0.5f * gx * l); o[i + 1] = byte(0.5f - 0.5f * gy * l); o[i + 2] = byte(0.5f + 0.5f * l);
		L[i] = L[i + 1] = L[i + 2] = byte(0.5f - 0.35f * gx - 0.3f * gy);
	}
	writePng(Out + "/T_Water_N.png", n, n, 3, o);
	if (!Preview.empty()) { writePng(Preview + "/Water.png", n, n, 3, L); }
}

int main(int argc, char** argv)
{
	if (argc < 2) { std::printf("usage: bake <output folder> [preview folder] [set]\n"); return 1; }
	Out = argv[1];
	if (argc > 2) { Preview = argv[2]; }
	if (argc > 3) { Only = argv[3]; }
	if (Only.empty()) { Averages = std::fopen((Out + "/averages.txt").c_str(), "w"); }
	const std::pair<const char*, void (*)()> Sets[] = {{"Ground", ground}, {"Moss", moss}, {"Rock", rock}, {"Stone", stone}, {"Bark", bark}, {"Metal", metal},
		{"Leather", leather}, {"Wood", wood}, {"Needles", needles}, {"Noise", noise}, {"Water", water}};
	for (const auto& [name, make] : Sets) { if (Only.empty() || Only == name) { make(); } }
	if (Averages) { std::fclose(Averages); }
}
