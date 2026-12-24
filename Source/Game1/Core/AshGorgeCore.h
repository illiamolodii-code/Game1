// The gorge under the broken bridge: cliffs, the bones of something huge in a river of blood, cages, the hanged. Pure C++, metres.
// Its own frame: X along the gorge (0 = under the bridge), Y across it, along the bridge; Z is the height in the world.
#pragma once

#include "AshDeadCore.h"

namespace ash::gorge
{
inline constexpr float Long = 188.f;          // cliffs reach this far to both sides of the bridge
inline constexpr float DeckZ = 19.5f;          // about the height of the bridge
inline constexpr float CageUp = 8.5f;         // the cage the hook catches, above the bridge
inline constexpr V2 CageAt{0.f, -1.f};
inline constexpr float SkullX = -94.f, SkullSize = 1.9f;

inline V2 Along() { const float L = Dist(CanyonA, CanyonB); return {(CanyonB.X - CanyonA.X) / L, (CanyonB.Y - CanyonA.Y) / L}; }
inline V2 Middle() { return {(CanyonA.X + CanyonB.X) * 0.5f, (CanyonA.Y + CanyonB.Y) * 0.5f}; }
inline V3 Turn(V3 P) { const V2 D = Along(); return {D.X * P.X - D.Y * P.Y, D.Y * P.X + D.X * P.Y, P.Z}; }
inline V3 Out(V3 P) { const V2 O = Middle(); const V3 Q = Turn(P); return {Q.X + O.X, Q.Y + O.Y, Q.Z}; }
inline V3 In(V3 P) { const V2 O = Middle(), D = Along(); const float X = P.X - O.X, Y = P.Y - O.Y; return {X * D.X + Y * D.Y, -X * D.Y + Y * D.X, P.Z}; }
inline float Ground(const FWorld& W, float X, float Y) { const V3 P = Out({X, Y, 0}); return W.Height(P.X, P.Y); }

/** The whole mesh into the world. */
inline void Place(FHellMesh& M) { for (V3& P : M.P) { P = Out(P); } for (V3& N : M.N) { N = Turn(N); } }

inline void Facet(FHellMesh& M, V3 A, V3 B, V3 C, V3 D, V3 Towards, float Ao0, float Ao1, float Tone) // A B below, C D above
{
	V3 N = Cross(B - A, D - A) + Cross(D - C, B - C);
	if (Dot(N, N) < 1e-8f) { return; }
	N = Unit(N);
	if (Dot(N, Towards) < 0) { N = N * -1.f; }
	const int32_t I = M.Vert(A, N, Ao0, Tone), J = M.Vert(B, N, Ao0, Tone), K = M.Vert(C, N, Ao1, Tone), L = M.Vert(D, N, Ao1, Tone);
	M.Tri(I, J, K); M.Tri(I, K, L);
}

/** One side of the gorge, Side = -1 or 1, from X0 to X1. The rock always stands in front of the terrain behind it. */
inline FHellMesh Cliff(const FWorld& W, int Side, float X0, float X1)
{
	FHellMesh M;
	constexpr int Rows = 24;
	constexpr float Step = 1.9f;
	const int Cols = std::max(1, static_cast<int>(std::ceil((X1 - X0) / Step)));
	std::vector<V3> P(static_cast<size_t>(Cols + 1) * (Rows + 1));
	std::vector<float> Dark(P.size());
	const uint32_t S = Side > 0 ? 811u : 877u;
	for (int I = 0; I <= Cols; ++I)
	{
		const float X = Mix(X0, X1, I / float(Cols)), Far = Smooth((Long - std::fabs(X)) / 26.f);
		const float Foot = Ground(W, X, Side * 19.f) - 2.5f, Lip = Ground(W, X, Side * 34.f), Rise = std::max(Lip - Foot, 0.5f), Big = std::min(1.f, Rise / 28.f);
		const float Calm = Smooth((std::fabs(X) - 5.f) / 5.f); // nothing juts out where the bridge passes
		for (int R = 0; R <= Rows; ++R)
		{
			const float F = std::min(1.f, R / float(Rows - 2)), Z = Mix(Foot, Lip, F);
			const float Slope = 0.5f - std::sin(std::asin(1.f - 2.f * F) / 3.f); // where the terrain behind has this height
			const float Buttress = std::fabs(Noise3({X / 15.f, Side * 3.f, Z / 46.f}, S)), Crack = 1.f - std::fabs(Noise3({X / 5.2f, 0.f, Z / 60.f}, S + 3u));
			const float Bed = Z / 3.7f + 0.8f * Noise3({X / 30.f, 0, 0}, S + 5u), Ledge = Bed - std::floor(Bed);
			const float Jut = (0.5f + 6.5f * Buttress - 2.4f * Crack * Crack * Crack + 1.1f * Ledge + 0.8f * Noise3({X / 2.6f, 0, Z / 2.6f}, S + 7u)) * Big * (F > 0.6f ? Mix(Calm, 1.f, (1.f - F) * 2.5f) : 1.f);
			V3 Q{X, Side * (CanyonHalf - CanyonSlope + CanyonSlope * Slope - 3.2f - std::max(Jut, 0.f) + (1.f - Far) * 12.f), Z + (R == Rows - 2 ? 0.25f : 0.f)};
			if (R == Rows - 1) { Q.Y = Side * (CanyonHalf + 1.5f); Q.Z = Ground(W, X, Q.Y) + 0.25f; } // over the brink ...
			if (R == Rows) { Q.Y = Side * (CanyonHalf + 6.f); Q.Z = Ground(W, X, Q.Y) - 1.8f; }        // ... and under the grass
			const size_t K = static_cast<size_t>(I) * (Rows + 1) + R;
			P[K] = Q;
			Dark[K] = Mix(0.30f, 1.f, Smooth(F * 1.5f)) * (1.f - 0.55f * Crack * Crack * Crack * Crack);
		}
	}
	for (int I = 0; I < Cols; ++I)
	{
		for (int R = 0; R < Rows; ++R)
		{
			const size_t A = static_cast<size_t>(I) * (Rows + 1) + R, B = A + Rows + 1;
			Facet(M, P[A], P[B], P[B + 1], P[A + 1], {0, static_cast<float>(-Side), R >= Rows - 2 ? 3.f : 0.35f}, (Dark[A] + Dark[B]) * 0.5f, (Dark[A + 1] + Dark[B + 1]) * 0.5f, Hash01(I, R / 2, S));
		}
	}
	return M;
}

/** Splinters of rock that lean out of both walls. */
inline FHellMesh Splinters(const FWorld& W)
{
	FHellMesh M;
	FRand Rng(4711u);
	for (int I = 0; I < 58; ++I)
	{
		const float Side = I % 2 ? 1.f : -1.f, X = (I / 2 - 14.f) * 11.f + Rng.In(-4, 4), Tall = Rng.In(7, 21);
		if (std::fabs(X) < 13.f || std::fabs(X) > 150.f) { continue; }
		const float Y = Side * Rng.In(14.5f, 18.f), Z = Ground(W, X, Y) - 1.5f, Lean = -Side * Rng.In(0.05f, 0.42f), Skew = Rng.In(-0.25f, 0.25f), R = Rng.In(1.4f, 2.9f);
		std::vector<V3> Path; std::vector<float> Rad;
		for (int K = 0; K <= 5; ++K) { const float T = K / 5.f; Path.push_back({X + Skew * Tall * T, Y + Lean * Tall * T * T, Z + Tall * T}); Rad.push_back(K == 5 ? 0.05f : R * (1.f - 0.8f * T) * Rng.In(0.8f, 1.2f)); }
		M.Tube(Path, Rad, 5, Rng.Next());
	}
	return M;
}

// ---- the skeleton: it lies on its back, the ribs rise on both sides of the bridge and close above it
inline V3 RibAt(float X, float Side, float T, float K) // T 0..1 from the spine to the tip, K = size
{
	static constexpr V2 Line[] = {{1.5f, -1.f}, {10.f, 1.5f}, {16.f, 10.f}, {17.2f, 23.f}, {14.8f, 38.f}, {9.2f, 52.f}, {2.6f, 60.f}};
	constexpr int Num = static_cast<int>(std::size(Line));
	const float F = Clamp01(T) * (Num - 1);
	const int I = std::min(static_cast<int>(F), Num - 2);
	const auto At = [&](int J) { return Line[std::min(std::max(J, 0), Num - 1)]; };
	const auto Spline = [&](float A, float B, float C, float D) { const float U = F - I; return 0.5f * (2 * B + (C - A) * U + (2 * A - 5 * B + 4 * C - D) * U * U + (3 * B - A - 3 * C + D) * U * U * U); };
	const V2 A = At(I - 1), B = At(I), C = At(I + 1), D = At(I + 2);
	return {X + 5.f * T * T * (X < 0 ? -0.25f : 0.25f), Side * Spline(A.X, B.X, C.X, D.X) * Mix(1.f, K, 0.4f), CanyonFloor + 1.f + Spline(A.Y, B.Y, C.Y, D.Y) * K};
}
struct FRib { float X, Side, K, End; }; // End < 1: broken off
inline std::vector<FRib> Ribs()
{
	std::vector<FRib> R;
	for (int I = -7; I <= 7; ++I)
	{
		if (!I) { continue; }
		const float X = I * 9.f, K = 1.f - 0.42f * std::pow(std::fabs(X) / 63.f, 2.f);
		for (const float Side : {-1.f, 1.f})
		{
			const float H = Hash01(I, static_cast<int>(Side), 91u);
			const bool bWhole = std::abs(I) == 1; // these two carry the cage above the bridge
			R.push_back({X, Side, K * (bWhole ? 1.f : Mix(0.92f, 1.04f, Hash01(I, 5, 92u))), bWhole || H > 0.42f ? 1.f : Mix(0.42f, 0.8f, H / 0.42f)});
		}
	}
	return R;
}
inline FHellMesh Bones()
{
	FHellMesh M;
	for (const FRib& B : Ribs())
	{
		std::vector<V3> Path; std::vector<float> Rad;
		const int Num = 18;
		for (int K = 0; K <= Num; ++K)
		{
			const float T = B.End * K / Num;
			Path.push_back(RibAt(B.X, B.Side, T, B.K));
			Rad.push_back(B.K * Mix(2.1f, 0.55f, std::pow(T, 0.8f)) * (1.f + 0.10f * Noise3({T * 9.f, B.X, B.Side}, 17u)) * (B.End < 1.f && K == Num ? 0.35f : 1.f));
		}
		M.Tube(Path, Rad, 9, Hash01(static_cast<int>(B.X), static_cast<int>(B.Side), 5u));
	}
	// the breastbone above the bridge, broken off at both ends
	M.Tube({{-15.f, -1.2f, CanyonFloor + 59.f}, {-9.f, 0.4f, CanyonFloor + 61.f}, {0, 0.9f, CanyonFloor + 61.6f}, {9.f, 0.2f, CanyonFloor + 61.f}, {14.f, 1.4f, CanyonFloor + 59.6f}}, {0.4f, 1.25f, 1.5f, 1.3f, 0.35f}, 8, 0.6f);
	for (int I = -21; I <= 13; ++I) // the spine, half under the blood
	{
		const float X = I * 5.f, R = 2.3f - 0.012f * std::fabs(X), Y = 1.6f * std::sin(X / 19.f), Z = CanyonFloor + 0.2f;
		M.Tube({{X - 2.1f, Y, Z}, {X - 1.6f, Y, Z}, {X, Y, Z}, {X + 1.6f, Y, Z}, {X + 2.1f, Y, Z}}, {R * 0.5f, R * 1.1f, R * 0.8f, R * 1.1f, R * 0.5f}, 9, Hash01(I, 3, 6u));
		for (const float Side : {-1.f, 1.f}) { M.Tube({{X, Y + Side * R * 0.6f, Z + 0.4f}, {X - 0.8f, Y + Side * (R + 1.6f), Z + 1.5f}, {X - 1.8f, Y + Side * (R + 2.5f), Z + 2.3f}}, {0.8f, 0.55f, 0.1f}, 6, 0.4f); }
	}
	return M;
}
inline FHellMesh SkullMesh()
{
	FHellMesh M;
	Net(&FHell::Skull, V3{-11, -9, -1.5f}, 46, 40, 46, 0.45f, false, 3u, M, [](V3) { return true; });
	for (V3& P : M.P) { P = V3{P.X * SkullSize + SkullX, P.Y * SkullSize + 1.f, P.Z * SkullSize + CanyonFloor - 0.8f}; }
	return M;
}

// ---- iron and rope
struct FCage { V3 Hook, P; float R, H; }; // Hook: where the rope is tied, P: the middle of the floor
inline std::vector<FCage> Cages()
{
	std::vector<FCage> C;
	const float Z = DeckZ + CageUp;
	C.push_back({{CageAt.X, 0.9f, CanyonFloor + 61.f}, {CageAt.X, CageAt.Y, Z}, 1.25f, 2.7f}); // the one the hook catches
	for (const FRib& B : Ribs())
	{
		if (B.End < 1.f || std::fabs(B.X) < 10.f || Hash01(static_cast<int>(B.X), static_cast<int>(B.Side), 77u) > 0.42f) { continue; }
		const V3 H = RibAt(B.X, B.Side, 0.86f, B.K);
		C.push_back({H, {H.X, H.Y, H.Z - 9.f - 13.f * Hash01(static_cast<int>(B.X), static_cast<int>(B.Side), 78u)}, 1.05f, 2.5f});
	}
	return C;
}
inline FHellMesh Iron()
{
	FHellMesh M;
	for (const FCage& C : Cages())
	{
		for (int K = 0; K < 9; ++K) // bars, bent together at the top
		{
			const float A = K * 0.69813f, X = std::cos(A), Y = std::sin(A);
			M.Tube({C.P + V3{X * C.R * 0.9f, Y * C.R * 0.9f, 0}, C.P + V3{X * C.R, Y * C.R, C.H * 0.35f}, C.P + V3{X * C.R * 0.95f, Y * C.R * 0.95f, C.H * 0.75f}, C.P + V3{X * 0.1f, Y * 0.1f, C.H * 1.12f}}, {0.07f, 0.07f, 0.07f, 0.07f}, 4, 0.5f);
		}
		for (const float Z : {0.f, 0.36f, 0.72f})
		{
			std::vector<V3> Ring; std::vector<float> R;
			for (int K = 0; K <= 12; ++K) { const float A = K * 0.523599f; Ring.push_back(C.P + V3{std::cos(A) * C.R, std::sin(A) * C.R, Z * C.H}); R.push_back(0.09f); }
			M.Tube(Ring, R, 4, 0.4f);
		}
		M.Tube({C.P + V3{0, 0, -0.12f}, C.P + V3{0, 0, 0.05f}}, {C.R, C.R}, 9, 0.3f); // the floor
		const int Num = std::max(2, static_cast<int>((C.Hook.Z - C.P.Z - C.H) / 0.55f)); // a chain: thick and thin by turns
		std::vector<V3> Rope; std::vector<float> R;
		for (int K = 0; K <= Num; ++K) { const V3 T = C.P + V3{0, 0, C.H * 1.1f}; Rope.push_back(T + (C.Hook - T) * (K / float(Num))); R.push_back(K % 2 ? 0.13f : 0.06f); }
		M.Tube(Rope, R, 4, 0.6f);
	}
	return M;
}

/** Where people hang: the noose. The rope goes straight up to Top. */
struct FNoose { V3 P; float Top; float Yaw; };
inline std::vector<FNoose> Nooses(const FWorld& W)
{
	std::vector<FNoose> N;
	FRand Rng(909u);
	for (const FRib& B : Ribs()) // on the ribs
	{
		for (const float T : {0.62f, 0.74f})
		{
			if (T > B.End - 0.05f || Rng.Next() > 0.55f || std::fabs(B.X) < 10.f) { continue; }
			const V3 H = RibAt(B.X, B.Side, T, B.K);
			N.push_back({{H.X, H.Y, H.Z - Rng.In(3.f, 9.f)}, H.Z, Rng.In(0, 360)});
		}
	}
	for (const FBox3& D : W.BridgeDecks()) // and under the bridge
	{
		const V3 C = In({D.C.X, D.C.Y, D.C.Z});
		if (std::fabs(C.Y) > CanyonHalf - 6.f) { continue; }
		for (int K = 0; K < 3; ++K) { const V3 H{C.X + Rng.In(1.4f, 2.2f) * (K % 2 ? 1.f : -1.f), C.Y + (K - 1) * D.S.X * 0.36f, D.C.Z - 0.5f}; N.push_back({{H.X, H.Y, H.Z - Rng.In(2.f, 6.f)}, H.Z, Rng.In(0, 360)}); }
	}
	return N;
}

/** The dead of the gorge: drifting in the river, on stakes along the banks, in the cages. In world space. */
inline std::vector<FDead> Bodies(const FWorld& W)
{
	std::vector<FDead> B;
	FRand Rng(5150u);
	for (int I = 0; I < 110; ++I)
	{
		const float X = Rng.In(-104, 104), Off = Rng.In(-9.f, 9.f), Y = RiverBend(X) + Off;
		if (std::fabs(X - SkullX) < 22.f) { continue; }
		const float Z = std::max(Ground(W, X, Y), CanyonRiver - 0.16f);
		const V3 P = Out({X, Y, Z});
		B.push_back({P, Unit({Rng.In(-.12f, .12f), Rng.In(-.12f, .12f), 1}), Rng.In(0, 360), Rng.In(0.95f, 1.12f), I % dead::Lying});
	}
	for (int I = 0; I < 34; ++I)
	{
		const float Side = I % 2 ? 1.f : -1.f, X = (I - 17) * 6.1f + Rng.In(-2, 2), Y = RiverBend(X) + Side * Rng.In(10.f, 13.f);
		const V3 P = Out({X, Y, Ground(W, X, Y) - 0.1f});
		if (std::fabs(X - SkullX) > 18.f) { B.push_back({P, Unit({Rng.In(-.2f, .2f), Rng.In(-.2f, .2f), 1}), Rng.In(0, 360), Rng.In(1.1f, 1.7f), dead::Stake}); }
	}
	for (const FCage& C : Cages()) { B.push_back({Out(C.P + V3{0, 0, 0.12f}), {0, 0, 1}, Rng.In(0, 360), 0.95f, 2}); }
	return B;
}
} // namespace ash::gorge
