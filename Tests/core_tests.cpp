// g++ -std=c++20 -O2 Tests/core_tests.cpp -o /tmp/ash_tests && /tmp/ash_tests
#include "../Source/Game1/Core/AshChurchCore.h"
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
	{
		size_t Near = 0, Far = 0;
		for (int K = 0; K < dead::NumPoses; ++K) { const size_t A = dead::Corpse(K, .045f).I.size() / 3, B = dead::Corpse(K, .095f).I.size() / 3; CHECK(A > 800 && B > 150, "corpse %d is empty", K); Near += A; Far += B; }
		int Num = 0; V2 P; float Roll;
		for (int Y = -84; Y < 84; ++Y) { for (int X = -84; X < 84; ++X) { Num += W.DeadIn(X, Y, P, Roll) && W.DeadFits(P); } }
		for (const V2& H : HeapsAt) { float T; CHECK(Dist(H, LakeP) > LakeR + 10 && W.Normal(H.X, H.Y).Z > .85f && W.Canyon(H) < .05f, "heap at %.0f %.0f stands badly", H.X, H.Y); for (const FRoad& R : Roads) { CHECK(SegDist(H, R.A, R.B, T) > 7.f || Dist(H, Arenas[0].P) < 90 || Dist(H, Arenas[1].P) < 90 || Dist(H, Arenas[2].P) < 90, "heap at %.0f %.0f blocks a road", H.X, H.Y); } }
		std::printf("dead: %d single bodies, %zu heaps; %zu / %zu triangles per body, vulture %zu, mound %zu\n", Num, std::size(HeapsAt), Near / dead::NumPoses, Far / dead::NumPoses, dead::Vulture(false).I.size() / 3, dead::Mound(1).I.size() / 3);
	}
	for (size_t K = 0; K < std::size(Churches); ++K)
	{
		const FChurchSite& C = Churches[K];
		const float H = W.Height(C.P.X, C.P.Y);
		float Low = 0, High = 0, Road = 1e9f;
		for (int I = 0; I < 24; ++I) { const V2 P{C.P.X + 23 * std::cos(I * .2618f), C.P.Y + 23 * std::sin(I * .2618f)}; Low = std::min(Low, W.Height(P.X, P.Y) - H); High = std::max(High, W.Height(P.X, P.Y) - H); Road = std::min(Road, W.RoadDist(P)); CHECK(W.Canyon(P) < .01f && Dist(P, LakeP) > LakeR + 10, "church %zu in water or canyon", K); }
		CHECK(Low > -.9f && High < .9f && Road > 3.f, "church %zu: ground %.1f..%.1f, road %.0f m", K, Low, High, Road);
		ForLandmarks([&](const FLandmark& L) { CHECK(Dist(L.P, C.P) > L.R * .6f + 26.f, "church %zu stands in a landmark", K); });
		for (const V2& Q : HeapsAt) { CHECK(Dist(Q, C.P) > 34.f, "church %zu stands on a heap", K); }
		const FChurch B = church::Build(1337u, static_cast<int>(K));
		CHECK(B.Stone.I.size() / 3 > 8000 && !B.Glass.I.empty() && B.Bodies.size() > 35 && B.Bishops.size() == 3, "church %zu is empty", K);
		for (const FHellMesh* M : {&B.Stone, &B.Wood}) { for (const V3& P : M->P) { if (std::fabs(P.Y) < .75f && P.Z > .75f && P.Z < 2.3f && P.X > -22.f && P.X < 3.f) { CHECK(false, "church %zu: the middle is blocked at %.1f %.1f %.1f", K, P.X, P.Y, P.Z); break; } } }
		std::printf("church %zu: %zu stone triangles, %zu other, %zu bodies, road %.0f m\n", K, B.Stone.I.size() / 3, (B.Wood.I.size() + B.Iron.I.size() + B.Glass.I.size() + B.Floor.I.size()) / 3, B.Bodies.size(), Road);
	}
	// hell: a free, walkable way from the foot of the shaft to the exit, well below the terrain, for any seed
	for (uint32_t S : {1337u, 1u, 2u, 3u})
	{
		const FHell L(S);
		const FWorld Q(S);
		float Steepest = 0, Low = 1e9f, High = -1e9f, Head = 1e9f;
		V3 Prev{0, 0, 1e9f};
		for (size_t K = 0; K + 1 < std::size(hell::Way); ++K)
		{
			const V3 A = hell::Way[K], B = hell::Way[K + 1];
			const float D = Len(B - A);
			for (float T = 0; T <= D; T += 1.f)
			{
				const V3 P = A + (B - A) * (T / D);
				V3 F, C;
				CHECK(L.AirLocal(P + V3{0, 0, 2.f}) < 0, "seed %u: way blocked at %.0f %.0f", S, P.X, P.Y);
				if (!L.Hit(P + V3{0, 0, 2.f}, {0, 0, -1}, 8.f, F)) { CHECK(false, "seed %u: no floor at %.0f %.0f", S, P.X, P.Y); continue; }
				if (K > 0 && L.Hit(F + V3{0, 0, 1.f}, {0, 0, 1}, 80.f, C)) { Head = std::min(Head, C.Z - F.Z); }
				if (Prev.Z < 1e8f) { const float Run = std::hypot(F.X - Prev.X, F.Y - Prev.Y); if (Run > 0.5f && std::fabs(F.Z - Prev.Z) / Run > 0.8f) { std::printf("  steep at %.0f %.0f: %.1f to %.1f\n", F.X, F.Y, Prev.Z, F.Z); } if (Run > 0.5f) { Steepest = std::max(Steepest, std::fabs(F.Z - Prev.Z) / Run); } }
				Prev = F;
			}
		}
		CHECK(Steepest < 1.0f, "seed %u: way through hell too steep: %.2f", S, Steepest);
		CHECK(Head > 3.2f, "seed %u: way through hell only %.1f m high", S, Head);
		for (float Z = 10; Z < Maw.H - hell::Deep + 5; Z += 1.f) { CHECK(L.AirLocal({0, 0, Z}) < -2.f, "seed %u: shaft blocked at %.0f", S, Z); }
		for (float X = -40; X < 210; X += 3) { for (float Y = -140; Y < 70; Y += 3) { Low = std::min(Low, Q.Height(L.O.X + X, L.O.Y + Y)); } }
		if (S == 1337u)
		{
			size_t Tris = 0, Pieces = 0, Bone = 0;
			L.Walls([&](const FHellMesh& M) { Tris += M.I.size() / 3; ++Pieces; for (int32_t V : M.I) { const V3 P = M.P[V]; if (std::hypot(P.X - L.O.X, P.Y - L.O.Y) > 30) { High = std::max(High, P.Z); } } });
			for (const FHellMesh& M : L.Bones()) { Bone += M.I.size() / 3; }
			CHECK(Low - High > 8, "hell ceiling %.1f touches terrain %.1f", High, Low);
			size_t Growths = 0;
			for (int K = 0; K < 5; ++K) { const auto G = L.Grown(static_cast<FHell::EGrowth>(K)); CHECK(G.size() > 9, "growth %d: only %zu", K, G.size()); Growths += G.size(); }
			FHellMesh Gum, Teeth;
			L.Grins(Gum, Teeth);
			CHECK(Teeth.I.size() / 3 > 6000 && Gum.I.size() / 3 > 12000, "few grins and scars: %zu %zu", Teeth.I.size() / 3, Gum.I.size() / 3);
			for (const V3& P : Teeth.P) { const V3 Q = P - L.O; if (Q.Z < 1.8f + hell::Nave.C.Z && FHell::FromWay(Q) < 1.2f) { CHECK(false, "a tooth stands in the way at %.0f %.0f %.0f", Q.X, Q.Y, Q.Z); break; } }
			std::printf("hell: %zu gum and scar triangles, %zu teeth\n", Gum.I.size() / 3, Teeth.I.size() / 3);
			std::printf("hell: %zu wall triangles in %zu pieces, %zu of bone, %zu sinew, %zu growths, %zu skulls; roof %.0f under ground %.0f\n", Tris, Pieces, Bone, L.Sinews().I.size() / 3, Growths, L.Heaps().size(), High, Low);
		}
		std::printf("hell seed %u: steepest %.2f, lowest roof %.1f m\n", S, Steepest, Head);
	}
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
	// arenas flat enough for a boss
	for (const auto& L : Arenas) { for (int I = 0; I < 60; ++I) { CHECK(std::fabs(W.Height(L.P.X + L.R * 0.9f * std::cos(I * .1f), L.P.Y + L.R * 0.9f * std::sin(I * .1f)) - L.H) < 1, "arena not flat"); } }
	// peaks are the skyline from the spawn
	CHECK(W.Height(Peaks[0].P.X, Peaks[0].P.Y) > 500, "peak");
	float G = 0; int N = 0;
	for (float X = -900; X < 900; X += 25) { for (float Y = -900; Y < 900; Y += 25) { G += W.Grass(X, Y); ++N; } }
	const auto Nat = W.Nature();
	std::printf("grass cover %.0f%%, structures %zu boxes, nature %zu props\n", 100 * G / N, W.Structures().size(), Nat.size());
	CHECK(G / N > 0.4f, "too little grass");
	int Woods[NumWoods] = {}, Giants = 0;
	for (const FProp& P : Nat) { if (P.bTree) { ++Woods[P.Wood]; Giants += P.Size > 22.f; } }
	std::printf("trees: fir %d, pine %d, oak %d, dead %d, willow %d; %d giants\n", Woods[Fir], Woods[Pine], Woods[Oak], Woods[Dead], Woods[Willow], Giants);
	for (int K : Woods) { CHECK(K > 20, "a kind of tree is missing"); }
	CHECK(Dist(StartP, Maw.P) > 17.f && Dist(StartP, Maw.P) < 24.f && Dist(NobleP, StartP) < 9.f && Dist(NobleP, Maw.P) > 12.f, "start is not at the maw");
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
