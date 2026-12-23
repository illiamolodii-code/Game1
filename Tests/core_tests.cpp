// g++ -std=c++20 -O2 Tests/core_tests.cpp -o /tmp/ash_tests && /tmp/ash_tests
#include "../Source/Game1/Core/AshSynthCore.h"
#include "../Source/Game1/Core/AshWorldCore.h"
#include <cstdio>
#include <memory>
#include <vector>

static int Fails = 0;
#define CHECK(C, ...) do { if (!(C)) { ++Fails; std::printf("FAIL %s:%d ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
using namespace ash;

// Largest possible edge-to-edge distance: measured between boxes in the direction from one to the other.
static float HalfAlong(const FBox3& B, float DX, float DY)
{
	const float A = B.Yaw / 57.29578f, U = std::fabs(DX * std::cos(A) + DY * std::sin(A)), V = std::fabs(-DX * std::sin(A) + DY * std::cos(A));
	return std::min(U > 1e-4f ? B.S.X * 0.5f / U : 1e9f, V > 1e-4f ? B.S.Y * 0.5f / V : 1e9f);
}
static void Chain(const char* Name, const std::vector<FBox3>& C)
{
	float Worst = 0;
	for (size_t I = 1; I < C.size(); ++I)
	{
		const float DX = C[I].C.X - C[I - 1].C.X, DY = C[I].C.Y - C[I - 1].C.Y, D = std::hypot(DX, DY);
		const float Gap = D - HalfAlong(C[I - 1], DX / D, DY / D) - HalfAlong(C[I], DX / D, DY / D), Rise = C[I].Top() - C[I - 1].Top();
		CHECK(Gap <= MaxGap(Rise), "%s step %zu gap %.2f rise %.2f max %.2f", Name, I, Gap, Rise, MaxGap(Rise));
		Worst = std::max(Worst, Gap / MaxGap(Rise));
	}
	std::printf("%-10s %zu platforms, hardest jump %.0f%% of budget\n", Name, C.size(), Worst * 100);
}

int main()
{
	std::printf("max gap: flat %.1f m, +1.5 m %.1f m\n", MaxGap(0), MaxGap(1.5f));
	const FWorld W(1337);
	Chain("bridge", W.BridgeDecks());
	Chain("tower", W.TowerLedges());
	CHECK(FWorld::TowerTop() - W.TowerLedges().back().Top() < 2.f, "tower top out of reach");
	for (uint32_t S = 1; S <= 300; ++S)
	{
		const FWorld Q(S);
		for (int K = 0; K < 3; ++K)
		{
			const auto P = Q.RuinPath(K);
			for (size_t I = 1; I < P.size(); ++I)
			{
				const float DX = P[I].C.X - P[I - 1].C.X, DY = P[I].C.Y - P[I - 1].C.Y, D = std::hypot(DX, DY);
				const float Gap = D - HalfAlong(P[I - 1], DX / D, DY / D) - HalfAlong(P[I], DX / D, DY / D), Rise = P[I].Top() - P[I - 1].Top();
				CHECK(Gap <= MaxGap(Rise), "seed %u ruin %d step %zu gap %.2f rise %.2f", S, K, I, Gap, Rise);
			}
			CHECK(P[0].Top() - Q.Height(P[0].C.X, P[0].C.Y) < 2.f, "ruin start too high, seed %u", S);
		}
	}
	// bridge ends must sit on the banks; its middle must hang over the canyon
	const auto B = W.BridgeDecks();
	const float A0 = B.front().Top() - W.Height(BridgeA.X, BridgeA.Y), A1 = B.back().Top() - W.Height(BridgeB.X, BridgeB.Y);
	CHECK(A0 > 0 && A0 < 1.5f, "bridge start %.2f", A0);
	CHECK(A1 > -1.f && A1 < 1.8f, "bridge end %.2f", A1);
	float Deep = 0;
	for (const auto& D : B) { Deep = std::max(Deep, D.Top() - W.Height(D.C.X, D.C.Y)); }
	CHECK(Deep > 20, "canyon under bridge only %.1f", Deep);
	std::printf("bridge ends %.2f / %.2f m above ground, %.0f m drop\n", A0, A1, Deep);
	// roads walkable (character walks up to 50 deg), canyon has a walkable way out
	for (const FRoad& R : Roads)
	{
		float Steep = 1, L = Dist(R.A, R.B);
		for (float T = 0; T <= 1; T += 1.f / L)
		{
			const V2 P{Mix(R.A.X, R.B.X, T), Mix(R.A.Y, R.B.Y, T)};
			Steep = std::min(Steep, W.Normal(P.X, P.Y).Z);
		}
		CHECK(Steep > 0.72f, "road (%.0f,%.0f)-(%.0f,%.0f) steep %.2f", R.A.X, R.A.Y, R.B.X, R.B.Y, Steep);
	}
	float Steep = 1;
	for (float T = 0.5f; T <= 1; T += 0.002f) { Steep = std::min(Steep, W.Normal(Mix(CanyonA.X, CanyonB.X, T), Mix(CanyonA.Y, CanyonB.Y, T)).Z); }
	CHECK(Steep > 0.72f, "canyon exit steep %.2f", Steep);
	// arenas flat enough for a colossus
	for (const auto& L : Arenas) { for (int I = 0; I < 60; ++I) { CHECK(std::fabs(W.Height(L.P.X + L.R * 0.9f * std::cos(I * .1f), L.P.Y + L.R * 0.9f * std::sin(I * .1f)) - L.H) < 1, "arena not flat"); } }
	// peaks are the skyline from the spawn
	CHECK(W.Height(Peaks[0].P.X, Peaks[0].P.Y) > 500, "peak");
	float G = 0; int N = 0;
	for (float X = -900; X < 900; X += 25) { for (float Y = -900; Y < 900; Y += 25) { G += W.Grass(X, Y); ++N; } }
	const auto Nat = W.Nature();
	std::printf("grass cover %.0f%%, structures %zu boxes, nature %zu props\n", 100 * G / N, W.Structures().size(), Nat.size());
	CHECK(G / N > 0.4f, "too little grass");
	CHECK(FWorld(1337).Nature().size() == Nat.size(), "not deterministic");

	// soundtrack: finite, audible, not clipped, louder in a fight
	auto S = std::make_unique<FSynth>();
	S->Init(48000);
	double Rms[2] = {};
	std::FILE* F = std::fopen("ash_music.raw", "wb");
	for (int P = 0; P < 2; ++P)
	{
		S->Intensity = static_cast<float>(P);
		std::vector<float> Buf(48000 * 2 * 18);
		for (int I = 0; I < 18 * 100; ++I) { if (I % 300 == 0) { S->Trigger(static_cast<ESfx>(I / 300 + P * 4)); } S->Render(&Buf[I * 960], 480); }
		for (float V : Buf) { CHECK(std::isfinite(V) && std::fabs(V) <= 1.f, "bad sample"); Rms[P] += V * V / Buf.size(); }
		std::fwrite(Buf.data(), 4, Buf.size(), F);
	}
	std::fclose(F);
	std::printf("music rms: calm %.3f, fight %.3f\n", std::sqrt(Rms[0]), std::sqrt(Rms[1]));
	CHECK(Rms[0] > 0.0004 && Rms[1] > Rms[0], "music levels");
	std::printf(Fails ? "%d FAILED\n" : "ALL PASSED\n", Fails);
	return Fails != 0;
}
