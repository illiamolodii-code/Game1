// Ruined gothic churches: masonry, broken vaults, glass, pews, the dead inside. Pure C++, metres.
// AUTHORED: the plan of a church (namespace church) and where they stand (Churches, in AshWorldCore.h).
// PROCEDURAL (seeded): what has fallen down, rubble, bodies.
//
// Local frame: the door is at x = -18 and looks along -X, the altar is at +X, the nave runs along x, the ground is z = 0.
#pragma once

#include "AshDeadCore.h"

namespace ash
{
struct FChurch
{
	FHellMesh Stone, Floor, Wood, Iron, Glass;
	struct FSpot { V3 P; float Yaw; int Kind; };
	std::vector<FDead> Bodies;
	std::vector<FSpot> Bishops;
	std::vector<V3> Candles; // where a cluster of candles stands
	std::vector<V3> Perches; // vultures like high places
};

namespace church
{
	constexpr float X0 = -18.f, Bay = 5.5f, Nave = 5.f, Aisle = 9.5f, HighTop = 17.f, LowTop = 8.f, Spring = 11.f, FloorZ = 0.35f;

	struct FHole { float S, W, Lo, Up; bool bRound = false; }; // along the wall, half width, sill, springing (or centre) height
	inline float Pointed(float W, float U) { U = std::min(std::fabs(U), W); return std::sqrt(std::max(0.f, 4 * W * W - (W + U) * (W + U))); }
	inline float HoleLo(const FHole& H, float S) { const float U = S - H.S; return H.bRound ? H.Up - std::sqrt(std::max(0.f, H.W * H.W - U * U)) : H.Lo; }
	inline float HoleHi(const FHole& H, float S) { const float U = S - H.S; return H.bRound ? H.Up + std::sqrt(std::max(0.f, H.W * H.W - U * U)) : H.Up + Pointed(H.W, U); }

	struct FMason
	{
		FHellMesh& M;
		FRand Rng;
		float Dirt(V3 P) const { return 0.55f + 0.45f * Smooth(P.Z / 2.5f); }

		void Quad(V3 A, V3 B, V3 C, V3 D, V3 N, float Tone)
		{
			const int32_t V = M.Vert(A, N, Dirt(A), Tone);
			M.Vert(B, N, Dirt(B), Tone); M.Vert(C, N, Dirt(C), Tone); M.Vert(D, N, Dirt(D), Tone);
			M.Tri(V, V + 1, V + 2); M.Tri(V, V + 2, V + 3);
		}
		/** A block with half sizes H, turned by yaw, then tilted. */
		void Block(V3 C, V3 H, float Yaw = 0, float Tilt = 0, float Roll = 0, float TopScale = 1.f)
		{
			const V3 X{std::cos(Yaw) * std::cos(Tilt), std::sin(Yaw) * std::cos(Tilt), std::sin(Tilt)};
			const V3 S = Unit(Cross({0, 0, 1}, X)), U = Cross(X, S);
			const V3 Y = S * std::cos(Roll) + U * std::sin(Roll), Z = Cross(X, Y);
			const float Tone = Rng.In(0.55f, 1.f);
			V3 P[8];
			for (int K = 0; K < 8; ++K)
			{
				const float T = K & 4 ? TopScale : 1.f;
				P[K] = C + X * ((K & 1 ? 1.f : -1.f) * H.X * T) + Y * ((K & 2 ? 1.f : -1.f) * H.Y * T) + Z * ((K & 4 ? 1.f : -1.f) * H.Z);
			}
			const auto Face = [&](int A, int B, int D, int E, V3 Out) { V3 N = Unit(Cross(P[B] - P[A], P[D] - P[A])); if (Dot(N, Out) < 0) { N = N * -1.f; } Quad(P[A], P[B], P[D], P[E], N, Tone); };
			Face(0, 2, 6, 4, X * -1.f); Face(1, 3, 7, 5, X); Face(0, 1, 5, 4, Y * -1.f); Face(2, 3, 7, 6, Y); Face(0, 1, 3, 2, Z * -1.f);
			if (TopScale > 0.02f) { Face(4, 5, 7, 6, Z); }
		}
		/** A wall from A to B with pointed holes; Top(s) is where it is broken off. */
		template <typename FTop> void Wall(V3 A, V3 B, float Thick, const FTop& Top, const std::vector<FHole>& Holes, float Base = -1.5f)
		{
			const float L = Len(B - A);
			const V3 D = (B - A) * (1.f / L), Side{-D.Y, D.X, 0};
			std::vector<float> S;
			for (float T = 0; T < L; T += 0.6f) { S.push_back(T); }
			S.push_back(L);
			for (const FHole& H : Holes) { for (int K = -6; K <= 6; ++K) { S.push_back(H.S + H.W * std::sin(K / 6.f * 1.5708f)); } }
			std::sort(S.begin(), S.end());
			S.erase(std::unique(S.begin(), S.end(), [](float P, float Q) { return Q - P < 0.004f; }), S.end());
			const auto At = [&](float T, float Z, float Out) { return A + D * T + Side * (Out * Thick * 0.5f) + V3{0, 0, Z}; };
			float Last = Base;
			for (size_t I = 0; I + 1 < S.size(); ++I)
			{
				const float P = S[I], Q = S[I + 1], Mid = (P + Q) * 0.5f, High = Top(Mid);
				if (P < -0.001f || Q > L + 0.001f) { continue; }
				const float Tone = 0.8f + 0.2f * Noise(Mid * 0.6f, A.X + A.Y, 77);
				if (std::fabs(High - Last) > 0.01f) { const float Lo = std::min(High, Last), Hi = std::max(High, Last); Quad(At(P, Lo, -1), At(P, Hi, -1), At(P, Hi, 1), At(P, Lo, 1), D * (High > Last ? -1.f : 1.f), Tone); }
				Last = High;
				std::vector<const FHole*> In;
				for (const FHole& H : Holes) { if (std::fabs(Mid - H.S) < H.W) { In.push_back(&H); } }
				std::sort(In.begin(), In.end(), [&](const FHole* E, const FHole* F) { return HoleLo(*E, Mid) < HoleLo(*F, Mid); });
				float L0 = Base, L1 = Base;
				for (size_t K = 0; K <= In.size(); ++K)
				{
					const bool bEnd = K == In.size();
					const float H0 = std::min(High, bEnd ? High : HoleLo(*In[K], P)), H1 = std::min(High, bEnd ? High : HoleLo(*In[K], Q));
					if (std::max(H0 - L0, H1 - L1) > 0.01f)
					{
						for (int F = -1; F <= 1; F += 2) { Quad(At(P, L0, F), At(Q, L1, F), At(Q, std::max(H1, L1), F), At(P, std::max(H0, L0), F), Side * static_cast<float>(F), Tone); }
						Quad(At(P, H0, -1), At(Q, H1, -1), At(Q, H1, 1), At(P, H0, 1), {0, 0, 1}, Tone);
						if (K > 0) { Quad(At(P, L0, -1), At(Q, L1, -1), At(Q, L1, 1), At(P, L0, 1), Unit(D * (Mid > In[K - 1]->S ? -.7f : .7f) + V3{0, 0, -1}), Tone * 0.8f); }
					}
					if (!bEnd) { L0 = std::min(High, HoleHi(*In[K], P)); L1 = std::min(High, HoleHi(*In[K], Q)); }
				}
			}
			Quad(At(L, Base, -1), At(L, Last, -1), At(L, Last, 1), At(L, Base, 1), D, 0.8f);
			for (const FHole& H : Holes) // the sides of the holes
			{
				if (H.bRound) { continue; }
				for (float K : {-1.f, 1.f}) { const float T = H.S + K * H.W, Hi = std::min(Top(T + K * 0.05f), H.Up); if (Hi > H.Lo) { Quad(At(T, H.Lo, -1), At(T, Hi, -1), At(T, Hi, 1), At(T, H.Lo, 1), D * -K, 0.8f); } }
			}
		}
		/** A moulding that follows a pointed arch from floor to floor. Ends early when broken. */
		void Arch(V3 C, V3 Along, float W, float From, float Up, float R, float Keep = 1.f, int Sides = 6)
		{
			std::vector<V3> P; std::vector<float> Rr;
			const auto Add = [&](float U, float Z) { P.push_back(C + Along * U + V3{0, 0, Z}); Rr.push_back(R); };
			if (From < Up - 0.05f) { Add(-W, From); }
			for (int K = 0; K <= 16; ++K) { const float U = -W * std::cos(K / 16.f * 3.14159f); Add(U, Up + Pointed(W, U)); }
			if (From < Up - 0.05f) { Add(W, From); }
			const size_t Num = std::max<size_t>(2, static_cast<size_t>(P.size() * Keep));
			P.resize(Num); Rr.resize(Num);
			M.Tube(P, Rr, Sides, 0.9f);
		}
		void Spike(V3 Foot, float R, float H) { Block(Foot + V3{0, 0, H * 0.5f}, {R, R, H * 0.5f}, 0, 0, 0, 0.f); }
	};

	inline FChurch Build(uint32_t Seed, int Index)
	{
		FChurch Out;
		FRand Rng(Seed * 71u + Index * 977u + 13u);
		FMason S{Out.Stone, FRand(Seed + Index * 31u + 1u)}, F{Out.Floor, FRand(Seed + 2u)}, W{Out.Wood, FRand(Seed + Index + 3u)}, I{Out.Iron, FRand(Seed + 4u)}, G{Out.Glass, FRand(Seed + Index + 5u)};
		const int Bays = 5 + (Index + 1) % 2;
		const float X1 = X0 + Bays * Bay, Mirror = Index % 2 ? -1.f : 1.f, Decay = 0.42f + 0.16f * (Index % 3);
		// How high a wall still stands: whole stretches are gone, the edge is stepped like masonry
		const auto Broken = [&](float H, float Low, float Phase, float Amount)
		{
			return [=](float T)
			{
				const float Bite = Smooth((Noise(T * 0.13f + Phase, Index * 3.7f, Seed + 21u) + Amount * 1.5f - 0.55f) * 1.9f);
				const float Rough = Noise(T * 0.9f, Phase, Seed + 22u) * 0.9f * std::min(1.f, Bite * 3.f);
				return std::floor(Mix(H, Low, Bite) / 0.45f + Rough) * 0.45f;
			};
		};

		// ---- floor, steps, choir
		F.Block({(X0 + X1) * 0.5f + 1.5f, 0, FloorZ - 1.f}, {(X1 - X0) * 0.5f + 4.2f, Aisle + 0.3f, 1.f});
		F.Block({X0 - 1.6f, 0, 0.18f - 1.f}, {1.8f, 5.f, 1.f});
		F.Block({X1 - 2.f, 0, FloorZ + 0.02f}, {5.4f, Nave - 0.7f, 0.2f});

		// ---- arcade with the clerestory above it, aisle walls, buttresses
		for (float Y : {-1.f, 1.f})
		{
			std::vector<FHole> High, Low;
			for (int K = 0; K < Bays; ++K) { const float M = (K + 0.5f) * Bay; High.push_back({M, 2.05f, -2.f, 5.2f}); High.push_back({M, 1.05f, 10.4f, 13.1f}); Low.push_back({M, 0.95f, 2.3f, 4.7f}); }
			S.Wall({X0, Y * Nave, 0}, {X1, Y * Nave, 0}, 0.95f, Broken(HighTop, 9.3f, 3.f + Y, Decay * (Y == Mirror ? 0.6f : 1.15f)), High);
			S.Wall({X0, Y * Aisle, 0}, {X1, Y * Aisle, 0}, 0.9f, Broken(LowTop, 1.6f, 11.f + Y, Decay), Low);
			for (int K = 0; K < Bays; ++K)
			{
				const float X = X0 + (K + 0.5f) * Bay;
				for (float Z : {-0.42f, 0.42f}) { S.Arch({X, Y * Nave + Z * 1.2f, 0}, {1, 0, 0}, 2.15f, FloorZ, 5.2f, 0.13f); }
				if (Hash01(K, Y > 0, Seed + Index * 5u) < 0.6f) // tracery that is left in the windows
				{
					S.M.Tube({{X, Y * Nave, 10.3f}, {X, Y * Nave, 13.4f}}, {.09f, .09f}, 5, .9f);
					for (float D : {-.5f, .5f}) { S.Arch({X + D, Y * Nave, 0}, {1, 0, 0}, .5f, 12.6f, 12.7f, .07f, 1.f, 5); }
				}
				if (Hash01(K, Y > 0, Seed + Index * 5u + 1u) < 0.7f) { S.M.Tube({{X, Y * Aisle, 2.2f}, {X, Y * Aisle, 5.9f}}, {.08f, .08f}, 5, .9f); }
			}
			for (int K = 0; K <= Bays; ++K)
			{
				const float X = X0 + K * Bay;
				if (K > 0 && K < Bays) // clustered piers
				{
					const V3 P{X, Y * Nave, 0};
					S.Block(P + V3{0, 0, 0.55f}, {1.05f, 1.05f, 0.45f}, 0, 0, 0, 0.9f);
					S.M.Tube({P + V3{0, 0, .4f}, P + V3{0, 0, 5.1f}}, {.72f, .72f}, 12, .9f);
					for (int A = 0; A < 4; ++A) { const V3 D{std::cos(A * 1.5708f) * .74f, std::sin(A * 1.5708f) * .74f, 0}; S.M.Tube({P + D + V3{0, 0, .9f}, P + D + V3{0, 0, D.Y * Y < -.5f ? Spring : 5.f}}, {.2f, .2f}, 8, 1.f); }
					S.Block(P + V3{0, 0, 5.15f}, {.98f, .98f, .28f}, 0, 0, 0, 1.12f);
				}
				const float Tall = Hash01(K, Y > 0, Seed + Index * 5u + 2u);
				S.Block({X, Y * (Aisle + 1.3f), 2.f}, {.55f, 1.35f, 3.5f});
				if (Tall > 0.2f)
				{
					S.Block({X, Y * (Aisle + 0.95f), 7.f}, {.5f, .95f, 1.7f}); S.Block({X, Y * (Aisle + 1.f), 9.f}, {.42f, .42f, .6f});
					S.Spike({X, Y * (Aisle + 1.f), 9.6f}, .46f, 2.4f);
				}
				if (Tall > 0.45f && K > 0) // flying buttress, whole or snapped
				{
					std::vector<V3> P; std::vector<float> R;
					for (int N = 0; N <= 9; ++N) { const float T = N / 9.f; P.push_back({X, Y * Mix(Aisle + .7f, Nave + .3f, T), 8.2f + 4.9f * std::sin(T * 1.5708f)}); R.push_back(.36f); }
					if (Tall < 0.66f) { P.resize(5); R.resize(5); }
					S.M.Tube(P, R, 4, .85f);
				}
			}
			// eastern ends of the aisles
			S.Wall({X1, Y * Nave, 0}, {X1, Y * Aisle, 0}, 0.9f, Broken(LowTop, 3.f, 40.f + Y, Decay), {{2.25f, .7f, 2.6f, 4.6f}});
		}

		// ---- vault: ribs over every bay, webs only where the roof still holds, at the altar
		for (int K = 1; K <= Bays; ++K)
		{
			const float X = X0 + K * Bay, Luck = Hash01(K, 7, Seed + Index * 9u);
			const float Keep = K >= Bays - 1 ? 1.f : Luck < 0.3f ? 0.28f : Luck < 0.55f ? 0.62f : 1.f;
			S.Arch({X, 0, 0}, {0, Mirror, 0}, Nave - .35f, Spring - .1f, Spring, .3f, Keep, 6);
			if (K >= Bays - 1 || Luck > 0.7f) // crossing ribs
			{
				for (float Y : {-1.f, 1.f})
				{
					std::vector<V3> P; std::vector<float> R;
					for (int N = 0; N <= 14; ++N) { const float U = -1.f + N / 7.f; P.push_back({X - Bay * .5f + U * Bay * .5f, Y * U * (Nave - .35f), Spring + Pointed(Nave - .35f, U * (Nave - .35f))}); R.push_back(.2f); }
					S.M.Tube(P, R, 6, .9f);
				}
			}
		}
		for (int K = 0; K < 22; ++K) { for (int N = 0; N < 20; ++N)
		{
			const float X = X1 - 2 * Bay + K * Bay / 11.f, Y = -Nave + .4f + N * (2 * Nave - .8f) / 20.f, DX = Bay / 11.f, DY = (2 * Nave - .8f) / 20.f;
			if (Noise(X * .35f, Y * .35f, Seed + Index + 60u) + (X - X1 + 6.f) * .12f < -0.15f) { continue; } // sky through the holes
			const auto Z = [&](float V) { return Spring + .28f + Pointed(Nave - .2f, V); };
			const V3 A{X, Y, Z(Y)}, B{X + DX, Y, Z(Y)}, C{X + DX, Y + DY, Z(Y + DY)}, D{X, Y + DY, Z(Y + DY)};
			V3 Nn = Unit(Cross(B - A, D - A)); if (Nn.Z < 0) { Nn = Nn * -1.f; }
			const V3 Up = Nn * .3f;
			S.Quad(A, B, C, D, Nn * -1.f, .75f); S.Quad(A + Up, B + Up, C + Up, D + Up, Nn, .8f);
			S.Quad(A, B, B + Up, A + Up, {0, -1, 0}, .7f); S.Quad(D, C, C + Up, D + Up, {0, 1, 0}, .7f); S.Quad(A, D, D + Up, A + Up, {-1, 0, 0}, .7f); S.Quad(B, C, C + Up, B + Up, {1, 0, 0}, .7f);
		} }

		// ---- west front: portal with nested arches, rose window, gable
		{
			const auto Edge = Broken(0.f, -5.f, 90.f, Decay * 0.7f);
			const auto Front = [&](float T) { const float Y = std::fabs(T - Aisle), H = Y < Nave + .6f ? 24.5f - Y * 1.25f : LowTop + 1.5f; return std::max(2.f, std::floor((H + Edge(T)) / .45f) * .45f); };
			S.Wall({X0, -Aisle, 0}, {X0, Aisle, 0}, 1.3f, Front, {{Aisle, 1.7f, -2.f, 3.9f}, {Aisle, 2.9f, 0, 13.2f, true}, {Aisle - 7.2f, .7f, 2.4f, 4.8f}, {Aisle + 7.2f, .7f, 2.4f, 4.8f}});
			for (int K = 0; K < 5; ++K) { S.Arch({X0 - .55f - K * .28f, 0, 0}, {0, 1, 0}, 1.85f + K * .3f, 0.f, 3.9f, .17f); }
			S.Arch({X0 - 1.75f, 0, 0}, {0, 1, 0}, 3.4f, 0.f, 4.1f, .24f);
			for (float Y : {-1.f, 1.f}) { S.Block({X0 - 1.f, Y * 3.75f, 3.2f}, {.75f, .45f, 4.6f}); S.Spike({X0 - 1.f, Y * 3.75f, 7.8f}, .55f, 3.4f); S.Block({X0 - .6f, Y * (Nave + .9f), 7.f}, {.7f, .5f, 8.5f}); S.Spike({X0 - .6f, Y * (Nave + .9f), 15.5f}, .6f, 3.f); }
			// the rose: two rings and spokes, some gone
			for (float R : {2.85f, 1.05f}) { std::vector<V3> P; std::vector<float> Rr; for (int K = 0; K <= 24; ++K) { const float A = K * .261799f; P.push_back({X0, R * std::cos(A), 13.2f + R * std::sin(A)}); Rr.push_back(R > 2 ? .2f : .11f); } S.M.Tube(P, Rr, 6, .95f); }
			for (int K = 0; K < 12; ++K)
			{
				if (Hash01(K, 3, Seed + Index * 11u) < .22f) { continue; }
				const float A = K * .523599f;
				S.M.Tube({{X0, 1.05f * std::cos(A), 13.2f + 1.05f * std::sin(A)}, {X0, 2.8f * std::cos(A), 13.2f + 2.8f * std::sin(A)}}, {.075f, .095f}, 5, .95f);
				if (Hash01(K, 4, Seed + Index * 11u) < .55f) // a petal of red glass
				{
					const float B = A + .06f, C = A + .46f;
					const auto P = [&](float R, float T) { return V3{X0, R * std::cos(T), 13.2f + R * std::sin(T)}; };
					for (float D : {-1.f, 1.f}) { G.Quad(P(1.15f, B), P(2.65f, B), P(2.65f, C), P(1.15f, C), {D, 0, 0}, 1.f); }
				}
			}
			for (float Y : {-1.f, 1.f}) // the doors: one hangs, one has fallen
			{
				if (Y == Mirror) { W.Block({X0 + 1.f, Y * 1.75f, 2.2f}, {.9f, .08f, 2.f}, Y * .35f); }
				else { W.Block({X0 + 2.3f, Y * 1.1f, FloorZ + .12f}, {2.f, .85f, .08f}, .3f); }
			}
		}

		// ---- apse: five sides around the altar
		for (int K = 0; K < 5; ++K)
		{
			const float A0 = -1.5708f + K * .628319f, A1 = A0 + .628319f;
			const V3 A{X1 + Nave * std::cos(A0), Nave * std::sin(A0), 0}, B{X1 + Nave * std::cos(A1), Nave * std::sin(A1), 0};
			const float L = Len(B - A);
			S.Wall(A, B, .9f, Broken(HighTop - 1.f, 12.5f, 60.f + K * 3.1f, Decay * .7f), {{L * .5f, .82f, 3.f, 10.2f}});
			S.Block({X1 + (Nave + .9f) * std::cos(A0), (Nave + .9f) * std::sin(A0), 5.f}, {.8f, .42f, 6.5f}, A0);
			S.Spike({X1 + (Nave + .9f) * std::cos(A0), (Nave + .9f) * std::sin(A0), 11.5f}, .5f, 2.6f);
			const V3 Mid = (A + B) * .5f, D = Unit(B - A), Nn = Unit(V3{Mid.X - X1, Mid.Y, 0});
			S.M.Tube({Mid + V3{0, 0, 3.f}, Mid + V3{0, 0, 11.2f}}, {.08f, .08f}, 5, .9f);
			for (int Z = 0; Z < 9; ++Z) { for (float Sd : {-1.f, 1.f}) // old glass, panes missing
			{
				const float Z0 = 3.05f + Z * .82f;
				if (Hash01(Z + K * 20, Sd > 0, Seed + Index * 13u) < .30f + Decay * .3f) { continue; }
				const V3 P0 = Mid + D * (Sd * .1f), P1 = Mid + D * (Sd * .78f);
				const float Hue = Hash01(Z / 2 + K * 20, Sd > 0, Seed + Index * 13u + 1u);
				for (float N : {-1.f, 1.f}) { G.Quad(P0 + V3{0, 0, Z0}, P1 + V3{0, 0, Z0}, P1 + V3{0, 0, Z0 + .74f}, P0 + V3{0, 0, Z0 + .74f}, Nn * N, Hue < .62f ? 1.f : 0.f); }
			} }
		}

		// ---- towers beside the front: one with an openwork spire, the other a stump
		for (float Y : {-1.f, 1.f})
		{
			const bool bTall = Y == Mirror;
			const float H = bTall ? 27.f : 12.f + 5.f * Rng.Next(), R = 3.1f;
			const V3 C{X0 + 2.f, Y * (Aisle + R + .3f), 0};
			for (int K = 0; K < 4; ++K)
			{
				const float A = K * 1.5708f;
				const V3 Dn{std::cos(A), std::sin(A), 0}, Ds{-std::sin(A), std::cos(A), 0};
				S.Wall(C + Dn * R - Ds * (R + .45f), C + Dn * R + Ds * (R + .45f), .9f, Broken(H, bTall ? H - 4.f : 4.f, 120.f + K * 5.f + Y, bTall ? .25f : .8f),
					{{R + .45f - 1.1f, .6f, 17.f, 22.3f}, {R + .45f + 1.1f, .6f, 17.f, 22.3f}, {R + .45f, .5f, 8.f, 11.f}});
				const V3 Co = C + Dn * (R + .35f) + Ds * (R + .35f);
				S.Block(Co + V3{0, 0, H * .5f - 1.f}, {.6f, .6f, H * .5f + 1.f});
				if (bTall) { S.Spike(Co + V3{0, 0, H}, .65f, 4.6f); }
			}
			if (bTall)
			{
				S.Block(C + V3{0, 0, H - .9f}, {R, R, .3f});
				const float Sh = 17.f, Snap = Mix(.55f, .95f, Hash01(Index, 9, Seed)); // the tip is gone
				const V3 Lean{.5f, Y * .7f, 0};
				const auto At = [&](int K, float T) { const float A = K * .785398f + .3927f; return C + V3{std::cos(A), std::sin(A), 0} * (R * 1.02f * (1.f - T)) + Lean * (T * T) + V3{0, 0, H - .6f + Sh * T}; };
				for (int K = 0; K < 8; ++K)
				{
					const float End = Snap * (K % 3 == 1 ? .72f : 1.f);
					std::vector<V3> P; std::vector<float> Rr;
					for (int N = 0; N <= 9; ++N) { P.push_back(At(K, End * N / 9.f)); Rr.push_back(.24f - .12f * N / 9.f); }
					S.M.Tube(P, Rr, 5, .9f);
					for (int N = 1; N < 9; ++N) { const V3 Q = At(K, End * N / 9.f), O = Unit(V3{Q.X - C.X, Q.Y - C.Y, 0}); S.M.Tube({Q, Q + O * .35f + V3{0, 0, .12f}, Q + O * .42f + V3{0, 0, .42f}}, {.11f, .1f, .02f}, 5, 1.f); }
				}
				for (float T : {.0f, .18f, .36f, .54f}) { if (T > Snap - .05f) { continue; } for (int K = 0; K < 8; ++K) { S.M.Tube({At(K, T), At(K + 1, T)}, {.13f, .13f}, 5, .9f); } }
				Out.Perches.push_back(C + V3{R + .35f, R + .35f, H + 4.3f}); Out.Perches.push_back(C + V3{-R - .35f, R + .35f, H + 4.3f});
			}
		}
		Out.Perches.push_back({X0 - 1.f, 3.75f, 11.f});

		// ---- altar, pews, chains
		const V3 Al{X1 - .4f, 0, FloorZ + .22f};
		S.Block(Al + V3{0, 0, .5f}, {.65f, 1.7f, .5f}); S.Block(Al + V3{0, 0, 1.08f}, {.8f, 1.9f, .09f});
		for (float Y : {-1.f, 1.f}) { I.Block(Al + V3{.2f, Y * 2.75f, 1.7f}, {.07f, .07f, 1.7f}, 0, .06f * Y); I.Block(Al + V3{.2f, Y * 2.75f, 1.05f}, {.06f, .6f, .07f}, 0, 0, .1f); }
		S.Block({X1 + 2.5f, 0, .55f}, {1.75f, 1.9f, .4f}); S.Block({X1 + 2.75f, 0, 1.15f}, {1.45f, 1.5f, .3f}); // steps under the throne
		 // the cross stands upside down
		for (int K = 0; K < 8; ++K)
		{
			for (float Y : {-1.f, 1.f})
			{
				const float X = X0 + 5.f + K * 2.1f, Luck = Rng.Next();
				if (X > X1 - 8.5f || Luck < .15f) { continue; }
				const float Yaw = Luck < .45f ? Rng.In(-.6f, .6f) : Rng.In(-.04f, .04f), Roll = Luck < .3f ? 1.35f : 0.f;
				const V3 P{X, Y * 2.75f, FloorZ + (Roll > 0 ? .5f : .45f)}, Ax{std::cos(Yaw), std::sin(Yaw), 0};
				W.Block(P, {.22f, 1.35f, .04f}, Yaw, Roll);
				W.Block(P + (Roll > 0 ? V3{0, 0, .35f} : Ax * -.25f + V3{0, 0, .35f}), {.035f, 1.35f, .36f}, Yaw, Roll);
				for (float E : {-1.25f, 1.25f}) { W.Block(P + V3{-Ax.Y, Ax.X, 0} * E + V3{0, 0, -.12f}, {.27f, .05f, .32f}, Yaw, Roll); }
			}
		}
		for (int K = 0; K < 5; ++K) { W.Block({Rng.In(X0 + 5, X1 - 9), (K % 2 ? 1.f : -1.f) * Rng.In(3.f, 7.f), Rng.In(1.f, 1.7f)}, {Rng.In(1.8f, 3.4f), .15f, .17f}, Rng.In(-.5f, .5f), Rng.In(.2f, .5f)); } // roof beams

		// ---- rubble, inside along the walls and outside; the middle aisle stays free
		for (int K = 0; K < 210; ++K)
		{
			const bool bIn = K % 3 != 0;
			const float X = Rng.In(X0 - 3.f, X1 + 5.f), Y = (Rng.Next() < .5f ? -1.f : 1.f) * (bIn ? Mix(3.6f, 9.f, Rng.Next()) : Rng.In(10.f, 15.f)), R = .12f + .5f * std::pow(Rng.Next(), 2.4f);
			if (bIn && (X < X0 + 1 || X > X1 - 1)) { continue; }
			S.Block({X, Y, (bIn ? FloorZ : 0.f) + R * .5f}, {R * Rng.In(.8f, 1.6f), R, R * Rng.In(.5f, .9f)}, Rng.In(0, 6.28f), Rng.In(-.4f, .4f), Rng.In(-.4f, .4f), Rng.In(.75f, 1.f));
		}

		// ---- the dead: in the pews, before the altar in a pile, hanged under the ribs
		const auto Lay = [&](float X, float Y, float Z, int Pose) { Out.Bodies.push_back({{X, Y, Z}, Unit({Rng.In(-.12f, .12f), Rng.In(-.12f, .12f), 1}), Rng.In(0, 360), Rng.In(.95f, 1.08f), Pose < 0 ? static_cast<int>(Rng.Next() * dead::Lying) % dead::Lying : Pose}); };
		for (int K = 0; K < 26; ++K) { const float Y = Rng.In(-8.4f, 8.4f); if (std::fabs(Y) > 1.3f && std::fabs(std::fabs(Y) - Nave) > .9f) { Lay(Rng.In(X0 + 2.f, X1 - 6.f), Y, FloorZ, -1); } }
		for (int K = 0; K < 20; ++K) { const float A = K * 2.4f, R = .42f * std::sqrt(static_cast<float>(K)); Lay(Al.X - 2.8f + R * std::cos(A) * .7f, (K % 2 ? 1.f : -1.f) * 2.7f + R * std::sin(A) * .7f, FloorZ + .22f + std::max(0.f, .75f - .38f * R), -1); }
		for (int K = 0; K < 6; ++K) { for (float Y : {-1.f, 1.f}) { if (Rng.Next() < .82f) { Out.Bodies.push_back({{X0 - 6.5f - K * 4.2f, Y * Rng.In(3.6f, 4.8f), 0}, Unit({Rng.In(-.1f, .1f), Rng.In(-.1f, .1f), 1}), Rng.In(0, 360), Rng.In(1.f, 1.35f), dead::Stake}); } } } // an alley of stakes leads to the door
		Lay(Al.X, 0.2f, Al.Z + 1.17f, 0); // one on the altar
		for (int K = 1; K <= Bays; ++K)
		{
			for (float Y : {-1.f, 1.f})
			{
				if (Hash01(K, 30 + (Y > 0), Seed + Index * 17u) < .3f) { continue; }
				const float Yy = Y * Rng.In(1.9f, 3.6f), Long = Rng.In(4.5f, 9.f), X = X0 + K * Bay, Top = Spring + Pointed(Nave - .35f, Yy) - .2f, Z = std::max(FloorZ + 2.9f, Top - Long);
				const float Luck = Hash01(K, 7, Seed + Index * 9u); // the rib must still be there to carry a rope
				if (K < Bays - 1 && (Luck < .3f || (Luck < .55f && Y * Mirror > 0))) { continue; }
				I.M.Tube({{X, Yy, Top + .3f}, {X, Yy, Z + .05f}}, {.028f, .028f}, 4, .8f);
				Out.Bodies.push_back({{X, Yy, Z}, {0, 0, 1}, Rng.In(0, 360), 1.f, dead::Hang});
			}
		}

		// ---- light and its keepers
		for (float Y : {-1.f, 1.f}) { Out.Candles.push_back(Al + V3{-1.6f, Y * 2.1f, 0}); Out.Candles.push_back({X0 + Bay * 2.f, Y * 3.7f, FloorZ}); }
		for (float Y : {-1.f, 1.f}) { Out.Candles.push_back({X1 + 1.5f, Y * 1.7f, FloorZ}); }                      // at the throne
		Out.Candles.push_back({X1 - 9.4f, Mirror * 3.4f, FloorZ}); Out.Candles.push_back({X0 + Bay * 2.5f - 1.5f, -Mirror * 8.3f, FloorZ}); // before the other two
		Out.Candles.push_back(Al + V3{0, 1.45f, 1.17f}); Out.Candles.push_back(Al + V3{0, -1.45f, 1.17f});
		for (float Y : {-1.f, 1.f}) { Out.Candles.push_back({X0 - 2.7f, Y * 2.9f, 0.18f}); } // by the door, the last two
		Out.Bishops.push_back({{X1 + 3.0f, 0, 1.45f}, 180.f, 1});                                              // on the throne behind the altar
		Out.Bishops.push_back({{X1 - 7.6f, Mirror * 3.0f, FloorZ}, 180.f + Mirror * 22.f, 0});                  // at the choir steps
		Out.Bishops.push_back({{X0 + Bay * 2.5f, -Mirror * 7.2f, FloorZ + .1f}, 180.f + Mirror * 12.f, 2});             // waits in the aisle by the door
		return Out;
	}
}
} // namespace ash
