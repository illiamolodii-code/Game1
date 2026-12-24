// World layout and generation rules. Pure C++ on purpose: no Unreal types, so it can be unit-tested
// without the engine (see Tests/). Units here are METRES; the Unreal side converts to centimetres.
//
// What is AUTHORED (fixed, edit by hand): landmarks, peaks, roads, canyon, lake, bridge, citadel, arenas.
// What is PROCEDURAL (seeded): small terrain roughness, trees, rocks, grass, parkour in the ruin fields.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <vector>

namespace ash
{
struct V2 { float X = 0, Y = 0; };
struct V3 { float X = 0, Y = 0, Z = 0; };

enum class EMat : uint8_t { Stone, Dark, Count };

struct FBox3
{
	V3 C;            // centre
	V3 S;            // full size
	float Yaw = 0;   // degrees
	EMat Mat = EMat::Stone;
	float Top() const { return C.Z + S.Z * 0.5f; }
};

struct FProp // a tree or a boulder standing on the ground
{
	V3 P;            // foot
	float Size = 1;  // tree height or boulder width
	float Yaw = 0;   // degrees
	bool bTree = true;
};

// ---------------------------------------------------------------- movement budget
// Shared by the character and by the generator: ruins are only built from jumps the player can make.
namespace move
{
	constexpr float Gravity = 15.68f;
	constexpr float Sprint = 10.5f;
	constexpr float Jump = 6.4f;
	constexpr float AirJump = 5.6f;
	constexpr float Mantle = 2.0f;   // how far above the feet a ledge can be grabbed
}

// Longest horizontal gap (edge to edge) that sprint + jump + air jump + mantle covers for a height change.
inline float MaxGap(float Rise)
{
	const float Need = Rise - move::Mantle * 0.6f; // keep a margin on the mantle
	float Z = 0, V = move::Jump, X = 0, Best = 0;
	bool bAir = false;
	const float Dt = 1.f / 120.f;
	for (int I = 0; I < 600; ++I)
	{
		V -= move::Gravity * Dt;
		if (!bAir && V <= 0) { V = move::AirJump; bAir = true; }
		Z += V * Dt;
		X += move::Sprint * Dt;
		if (Z >= Need) { Best = X; }
		else if (bAir && V < 0) { break; }
	}
	return Best * 0.7f; // human error
}

// ---------------------------------------------------------------- noise
inline uint32_t Hash(int32_t X, int32_t Y, uint32_t Seed)
{
	uint32_t H = Seed * 0x9E3779B1u ^ static_cast<uint32_t>(X) * 0x85EBCA77u ^ static_cast<uint32_t>(Y) * 0xC2B2AE3Du;
	H ^= H >> 15; H *= 0x2C1B3C6Du; H ^= H >> 12; H *= 0x297A2D39u; H ^= H >> 15;
	return H;
}
inline float Hash01(int32_t X, int32_t Y, uint32_t Seed) { return static_cast<float>(Hash(X, Y, Seed) >> 8) / 16777216.f; }
inline float Clamp01(float T) { return std::min(1.f, std::max(0.f, T)); }
inline float Smooth(float T) { T = Clamp01(T); return T * T * (3.f - 2.f * T); }
inline float Mix(float A, float B, float T) { return A + (B - A) * T; }

inline float Noise(float X, float Y, uint32_t Seed) // -1..1
{
	const float FX = std::floor(X), FY = std::floor(Y);
	const int32_t IX = static_cast<int32_t>(FX), IY = static_cast<int32_t>(FY);
	const float TX = Smooth(X - FX), TY = Smooth(Y - FY);
	const float A = Mix(Hash01(IX, IY, Seed), Hash01(IX + 1, IY, Seed), TX);
	const float B = Mix(Hash01(IX, IY + 1, Seed), Hash01(IX + 1, IY + 1, Seed), TX);
	return Mix(A, B, TY) * 2.f - 1.f;
}
inline float Fbm(float X, float Y, uint32_t Seed, int Oct)
{
	float S = 0, A = 0.5f;
	for (int I = 0; I < Oct; ++I) { S += A * Noise(X, Y, Seed + I * 101u); X *= 2.03f; Y *= 2.03f; A *= 0.5f; }
	return S;
}
inline float Ridge(float X, float Y, uint32_t Seed, int Oct) // 0..1
{
	float S = 0, A = 0.5f;
	for (int I = 0; I < Oct; ++I) { S += A * (1.f - std::fabs(Noise(X, Y, Seed + I * 77u))); X *= 2.1f; Y *= 2.1f; A *= 0.5f; }
	return S;
}
inline float Dist(V2 A, V2 B) { return std::hypot(A.X - B.X, A.Y - B.Y); }
inline float SegDist(V2 P, V2 A, V2 B, float& T)
{
	const float DX = B.X - A.X, DY = B.Y - A.Y;
	T = Clamp01(((P.X - A.X) * DX + (P.Y - A.Y) * DY) / (DX * DX + DY * DY));
	return Dist(P, {A.X + DX * T, A.Y + DY * T});
}

struct FRand
{
	uint32_t S;
	explicit FRand(uint32_t Seed) : S(Seed * 2654435761u + 12345u) {}
	float Next() { S ^= S << 13; S ^= S >> 17; S ^= S << 5; if (!S) { S = 1; } return static_cast<float>(S >> 8) / 16777216.f; }
	float In(float A, float B) { return Mix(A, B, Next()); }
};

// ---------------------------------------------------------------- authored layout
struct FLandmark { V2 P; float R; float H; };
struct FPeak { V2 P; float R; float H; };

inline constexpr float HalfExtent = 1800.f;   // terrain
inline constexpr float PlayRadius = 1050.f;   // rim mountains start after this

inline constexpr FLandmark Sanctuary{{-620, -520}, 26, 24};
inline constexpr FLandmark Citadel{{0, 60}, 55, 30};
inline constexpr FLandmark Arenas[3] = {{{480, -120}, 90, 12}, {{-260, 620}, 95, 18}, {{620, 560}, 105, 40}};
inline constexpr FLandmark Ruins[3] = {{{-400, 20}, 42, 20}, {{230, 330}, 42, 26}, {{430, -400}, 42, 14}};
inline constexpr FLandmark Maw{{-555, -495}, 18, 25};           // the way down to hell, straight ahead of the start. See AshHellCore.h
// The largest heaps of the dead, vultures circle above them
inline constexpr V2 HeapsAt[] = {{-556, -556}, {-408, -262}, {-45, -470}, {62, -205}, {92, 62}, {-172, 392}, {-260, 600}, {500, -120}, {452, -330}, {262, 300}, {610, 580}, {-330, 60}};
inline constexpr FPeak Peaks[2] = {{{1330, 330}, 560, 620}, {{1210, 860}, 430, 450}};

inline constexpr V2 LakeP{230, -640};
inline constexpr float LakeR = 140.f, WaterZ = 6.f, WadeDepth = 0.9f;

// Canyon crossed by the broken bridge on the straight line Sanctuary -> Citadel.
inline constexpr V2 CanyonA{-488, -40}, CanyonB{-132, -420};
inline constexpr float CanyonHalf = 22.f, CanyonDepth = 34.f;
inline constexpr V2 BridgeA{-385, -300}, BridgeB{-235, -160};

struct FRoad { V2 A, B; };
inline constexpr FRoad Roads[] = {
	{{-620, -520}, {-385, -300}}, {{-235, -160}, {0, 60}},             // the short way: over the bridge
	{{-620, -520}, {-90, -520}}, {{-90, -520}, {20, -250}}, {{20, -250}, {0, 60}}, // the long way round
	{{0, 60}, {480, -120}}, {{0, 60}, {-150, 380}}, {{-150, 380}, {-260, 620}},
	{{0, 60}, {230, 330}}, {{230, 330}, {620, 560}}, {{480, -120}, {430, -400}}};

struct FLeap { float Gap; float Len; float Dz; };
// Broken bridge, piece by piece: gap before it, its length, height change. Edit freely; the test checks it.
inline constexpr FLeap Bridge[] = {{0, 26, 0}, {4, 12, 0}, {5.5f, 8, 0.6f}, {5, 9, -0.8f}, {6.5f, 6, 0.4f},
	{5, 7, 1.4f}, {7, 8, -0.6f}, {5, 12, -0.8f}, {6, 10, 0.5f}, {4.5f, 34, -0.7f}};

template <typename F> void ForLandmarks(F Fn)
{
	Fn(Sanctuary); Fn(Citadel); Fn(Maw);
	for (const FLandmark& L : Arenas) { Fn(L); }
	for (const FLandmark& L : Ruins) { Fn(L); }
}

struct FWorld
{
	uint32_t Seed;
	explicit FWorld(uint32_t InSeed = 1337) : Seed(InSeed) {}

	float Rolling(float X, float Y) const
	{
		// Large shapes use a fixed seed: the map is the same map whatever the seed is.
		return 20.f + 34.f * Fbm(X / 330.f, Y / 330.f, 7, 3) + 1.6f * Fbm(X / 24.f, Y / 24.f, Seed, 2);
	}

	float Canyon(V2 P) const // 0..1 how deep inside the canyon
	{
		float T;
		const float D = SegDist(P, CanyonA, CanyonB, T);
		const float Ends = Smooth(std::min(T, 1.f - T) / 0.28f); // fades out, so there is always a way to walk out
		return Ends * (1.f - Smooth((D - CanyonHalf * 0.55f) / (CanyonHalf * 0.6f)));
	}

	float Height(float X, float Y) const
	{
		const V2 P{X, Y};
		float H = Rolling(X, Y);

		for (const FRoad& R : Roads) // smooth the way under the roads
		{
			float T;
			const float D = SegDist(P, R.A, R.B, T);
			if (D < 26.f)
			{
				const float Line = Mix(20.f + 34.f * Fbm(R.A.X / 330.f, R.A.Y / 330.f, 7, 3), 20.f + 34.f * Fbm(R.B.X / 330.f, R.B.Y / 330.f, 7, 3), T);
				H = Mix(H, Mix(H, Line, 0.35f), 1.f - Smooth((D - 4.f) / 22.f));
			}
		}
		ForLandmarks([&](const FLandmark& L)
		{
			const float D = Dist(P, L.P);
			if (D < L.R * 2.4f) { H = Mix(L.H + 0.35f * Fbm(X / 9.f, Y / 9.f, Seed + 5, 2), H, Smooth((D - L.R) / (L.R * 1.4f))); }
		});
		{
			const float D = Dist(P, LakeP);
			if (D < LakeR + 120.f)
			{
				const float Shore = Mix(WaterZ - WadeDepth, WaterZ + 1.5f, Smooth((D - LakeR + 12.f) / 24.f));
				H = Mix(Shore, std::max(H, WaterZ + 1.5f), Smooth((D - LakeR - 10.f) / 110.f));
			}
		}
		H -= CanyonDepth * Canyon(P);

		for (const FPeak& K : Peaks)
		{
			const float D = Dist(P, K.P);
			if (D < K.R)
			{
				const float T = 1.f - D / K.R;
				const float Crag = Ridge(X / 95.f, Y / 95.f, 31, 4);
				H += K.H * (0.35f * T * T + 0.65f * std::pow(T, 3.2f)) * Mix(1.f, 0.72f + 0.4f * Crag, Smooth((1.f - T) * 6.f));
			}
		}
		const float Rad = std::hypot(X, Y);
		if (Rad > PlayRadius)
		{
			const float T = Smooth((Rad - PlayRadius) / 420.f);
			H += T * (35.f + 190.f * std::pow(Ridge(X / 300.f, Y / 300.f, 91, 4), 2.f));
		}
		return H;
	}

	V3 Normal(float X, float Y, float E = 1.f) const
	{
		const float DX = Height(X - E, Y) - Height(X + E, Y), DY = Height(X, Y - E) - Height(X, Y + E);
		const float L = std::sqrt(DX * DX + DY * DY + 4.f * E * E);
		return {DX / L, DY / L, 2.f * E / L};
	}

	float RoadDist(V2 P) const
	{
		float Best = 1e9f, T;
		for (const FRoad& R : Roads) { Best = std::min(Best, SegDist(P, R.A, R.B, T)); }
		return Best;
	}

	bool IsClear(V2 P, float Margin) const // free of authored places
	{
		bool bOk = RoadDist(P) > 3.f + Margin && Dist(P, LakeP) > LakeR + 6.f + Margin && Canyon(P) < 0.02f;
		ForLandmarks([&](const FLandmark& L) { bOk = bOk && Dist(P, L.P) > L.R + Margin; });
		return bOk;
	}

	// ---- the dead: at most one body per cell, the grass is trampled around it
	static constexpr float DeadCell = 10.f;
	bool DeadIn(int IX, int IY, V2& P, float& Roll) const // cheap: hashes only
	{
		if (Hash01(IX, IY, Seed + 60u) > 0.46f) { return false; }
		P = {(IX + 0.2f + 0.6f * Hash01(IX, IY, Seed + 61u)) * DeadCell, (IY + 0.2f + 0.6f * Hash01(IX, IY, Seed + 62u)) * DeadCell};
		Roll = Hash01(IX, IY, Seed + 63u);
		return true;
	}
	bool DeadFits(V2 P) const // not in the lake, on cliffs, at the start or in the maw
	{
		return Dist(P, LakeP) > LakeR + 4.f && Dist(P, Maw.P) > 17.f && Dist(P, Sanctuary.P) > 13.f && Dist(P, Citadel.P) > 11.f && std::hypot(P.X, P.Y) < 1250.f && Normal(P.X, P.Y).Z > 0.8f;
	}
	float Trampled(V2 P) const // 1 = nobody lies here
	{
		float K = 1.f;
		for (const V2& H : HeapsAt) { K = std::min(K, Smooth((Dist(P, H) - 7.f) / 4.f)); }
		const int CX = static_cast<int>(std::floor(P.X / DeadCell)), CY = static_cast<int>(std::floor(P.Y / DeadCell));
		V2 Q; float Roll;
		if (DeadIn(CX, CY, Q, Roll)) { K = std::min(K, Smooth((Dist(P, Q) - 1.5f) / 0.9f)); }
		return K;
	}

	// 0..1. Tall meadow almost everywhere, worn away on roads, in arenas and on cliffs.
	float Grass(float X, float Y) const
	{
		const V2 P{X, Y};
		float G = Smooth((RoadDist(P) - 1.6f) / 3.f);
		ForLandmarks([&](const FLandmark& L) { G *= 0.4f + 0.6f * Smooth((Dist(P, L.P) - L.R * 0.75f) / (L.R * 0.5f)); });
		G *= Smooth((Dist(P, Maw.P) - 14.5f) / 3.f) * Trampled(P);
		G *= Smooth((Dist(P, LakeP) - LakeR + 2.f) / 8.f) * (1.f - Clamp01(Canyon(P) * 4.f));
		G *= Smooth((Normal(X, Y).Z - 0.74f) / 0.14f);
		return G * Smooth((Fbm(X / 55.f, Y / 55.f, Seed + 9, 2) + 0.75f) / 0.5f);
	}

	// ---- authored structures
	void AddColumn(std::vector<FBox3>& Out, V2 P, float Top, float W, float Yaw, EMat M) const
	{
		const float Base = Height(P.X, P.Y) - 3.f;
		if (Top - Base > 0.5f) { Out.push_back({{P.X, P.Y, (Top + Base) * 0.5f}, {W, W, Top - Base}, Yaw, M}); }
	}

	std::vector<FBox3> BridgeDecks() const
	{
		std::vector<FBox3> Out;
		const float L = Dist(BridgeA, BridgeB);
		const V2 D{(BridgeB.X - BridgeA.X) / L, (BridgeB.Y - BridgeA.Y) / L};
		const float Yaw = std::atan2(D.Y, D.X) * 57.29578f;
		float S = 0;
		float Top = Height(BridgeA.X, BridgeA.Y) + 0.4f;
		// The banks differ in height: spread the difference evenly so both ends always meet the ground.
		float Sum = 0;
		for (const FLeap& Q : Bridge) { Sum += Q.Dz; }
		const float Lift = (Height(BridgeB.X, BridgeB.Y) + 0.4f - Top - Sum) / static_cast<float>(std::size(Bridge) - 1);
		for (const FLeap& Q : Bridge)
		{
			S += Q.Gap;
			if (S > 0.f) { Top += Q.Dz + Lift; }
			const float M = S + Q.Len * 0.5f;
			Out.push_back({{BridgeA.X + D.X * M, BridgeA.Y + D.Y * M, Top - 0.6f}, {Q.Len, 5.f, 1.2f}, Yaw, EMat::Stone});
			S += Q.Len;
		}
		return Out;
	}

	std::vector<FBox3> TowerLedges() const // spiral up the citadel tower
	{
		std::vector<FBox3> Out;
		const float R = 9.6f;
		float Z = Citadel.H + 1.4f, A = 0.f;
		while (Z < Citadel.H + 56.f)
		{
			Out.push_back({{Citadel.P.X + R * std::cos(A), Citadel.P.Y + R * std::sin(A), Z - 0.35f}, {3.4f, 2.8f, 0.7f}, A * 57.29578f + 90.f, EMat::Stone});
			A += 0.62f; Z += 1.45f;
		}
		return Out;
	}
	static float TowerTop() { return Citadel.H + 56.f; }

	// ---- procedural: a chain of platforms, every jump checked against the movement budget
	std::vector<FBox3> RuinPath(int Index) const
	{
		std::vector<FBox3> Out;
		const FLandmark& L = Ruins[Index];
		FRand Rng(Seed * 31u + Index * 977u + 3u);
		float A = Rng.In(0.f, 6.28f), Rad = L.R * 0.8f, Top = L.H + 1.2f;
		for (int I = 0; I < 16; ++I)
		{
			const V2 P{L.P.X + Rad * std::cos(A), L.P.Y + Rad * std::sin(A)};
			const float W = I == 15 ? 7.f : Rng.In(2.6f, 4.6f);
			Out.push_back({{P.X, P.Y, Top - 0.5f}, {W, W, 1.f}, A * 57.29578f, EMat::Stone});
			const float Rise = Rng.In(0.5f, 1.9f);
			const float Gap = Rng.In(0.45f, 0.95f) * std::min(7.f, MaxGap(Rise));
			// W/2 per side is the closest edge of a yawed square; the next half width is at most 3.5
			A += (W * 0.5f + Gap + 1.3f) / Rad;
			Rad = std::max(12.f, Rad - Rng.In(0.6f, 2.0f));
			Top += Rise;
		}
		return Out;
	}

	std::vector<FBox3> Structures() const
	{
		std::vector<FBox3> Out;
		auto Append = [&Out](const std::vector<FBox3>& V) { Out.insert(Out.end(), V.begin(), V.end()); };

		// Sanctuary: broken circle of arches, open towards the peaks
		for (int I = 0; I < 9; ++I)
		{
			const float A = 1.1f + I * 0.56f;
			const V2 P{Sanctuary.P.X + 16.f * std::cos(A), Sanctuary.P.Y + 16.f * std::sin(A)};
			const float H = 5.f + 4.f * Hash01(I, 1, 5);
			AddColumn(Out, P, Sanctuary.H + H, 1.8f, A * 57.29578f, EMat::Stone);
			if (I % 3 != 2)
			{
				const float B = A + 0.28f;
				Out.push_back({{Sanctuary.P.X + 15.5f * std::cos(B), Sanctuary.P.Y + 15.5f * std::sin(B), Sanctuary.H + 5.2f}, {1.6f, 9.4f, 1.2f}, B * 57.29578f, EMat::Dark});
			}
		}
		// Bridge and its piers
		const std::vector<FBox3> Decks = BridgeDecks();
		Append(Decks);
		for (const FBox3& D : Decks) { AddColumn(Out, {D.C.X, D.C.Y}, D.C.Z - 0.6f, 3.6f, D.Yaw, EMat::Dark); }

		// Citadel: tower, ledges, crown, broken curtain wall
		const float TT = TowerTop();
		AddColumn(Out, Citadel.P, TT, 14.f, 0.f, EMat::Dark);
		AddColumn(Out, Citadel.P, TT - 20.f, 15.2f, 45.f, EMat::Stone);
		Append(TowerLedges());
		for (int I = 0; I < 4; ++I)
		{
			const float SX = I & 1 ? 6.f : -6.f, SY = I & 2 ? 6.f : -6.f;
			Out.push_back({{Citadel.P.X + SX, Citadel.P.Y + SY, TT + 3.f}, {1.6f, 1.6f, 6.f + 2.f * I}, 0.f, EMat::Stone});
		}
		for (int I = 0; I < 26; ++I)
		{
			if (I % 7 == 3) { continue; }
			const float A = I * 0.24166f;
			const V2 P{Citadel.P.X + 44.f * std::cos(A), Citadel.P.Y + 44.f * std::sin(A)};
			const float H = 4.f + 9.f * Hash01(I, 2, 11), Base = Height(P.X, P.Y) - 2.f;
			Out.push_back({{P.X, P.Y, Base + (H + 2.f) * 0.5f}, {2.4f, 10.6f, H + 2.f}, A * 57.29578f, EMat::Stone});
		}
		// Arenas: standing stones, the only cover in a boss fight
		for (int K = 0; K < 3; ++K)
		{
			const int N = 10 + K * 2;
			for (int I = 0; I < N; ++I)
			{
				const float A = I * 6.28319f / N + K;
				const V2 P{Arenas[K].P.X + Arenas[K].R * 0.9f * std::cos(A), Arenas[K].P.Y + Arenas[K].R * 0.9f * std::sin(A)};
				AddColumn(Out, P, Height(P.X, P.Y) + 8.f + 9.f * Hash01(I, K, 21), 4.2f, A * 57.29578f + 12.f, EMat::Dark);
			}
		}
		// Ruin fields: checked parkour chain plus loose rubble
		for (int K = 0; K < 3; ++K)
		{
			const std::vector<FBox3> Path = RuinPath(K);
			Append(Path);
			for (const FBox3& B : Path) { AddColumn(Out, {B.C.X, B.C.Y}, B.C.Z - 0.5f, B.S.X * 0.62f, B.Yaw, EMat::Dark); }
			FRand Rng(Seed + 500u + K);
			for (int I = 0; I < 14; ++I)
			{
				const float A = Rng.In(0, 6.28f), R = Ruins[K].R * Rng.In(1.02f, 1.25f), H = Rng.In(1.f, 5.5f);
				const V2 P{Ruins[K].P.X + R * std::cos(A), Ruins[K].P.Y + R * std::sin(A)};
				if (RoadDist(P) > 5.f) { AddColumn(Out, P, Height(P.X, P.Y) + H, Rng.In(1.f, 3.f), Rng.In(0, 90), EMat::Stone); }
			}
		}
		return Out;
	}

	// ---- procedural scatter
	std::vector<FProp> Nature() const
	{
		std::vector<FProp> Out;
		const float Cell = 13.f;
		const int N = static_cast<int>(1350.f / Cell);
		for (int IY = -N; IY <= N; ++IY)
		{
			for (int IX = -N; IX <= N; ++IX)
			{
				const V2 P{(IX + Hash01(IX, IY, Seed + 1)) * Cell, (IY + Hash01(IX, IY, Seed + 2)) * Cell};
				const float Roll = Hash01(IX, IY, Seed + 3);
				const float Wood = Fbm(P.X / 170.f, P.Y / 170.f, Seed + 4, 3);
				const bool bTree = Roll < (Wood > 0.12f ? 0.62f : 0.022f);
				const bool bRock = !bTree && Roll > 0.975f;
				if ((!bTree && !bRock) || !IsClear(P, 7.f)) { continue; }
				if (Normal(P.X, P.Y).Z < 0.8f) { continue; }
				const float K = Hash01(IX, IY, Seed + 6);
				Out.push_back({{P.X, P.Y, Height(P.X, P.Y)}, bTree ? 6.f + 9.f * K : 1.2f + 4.f * K * K, 360.f * Hash01(IX, IY, Seed + 7), bTree});
			}
		}
		return Out;
	}
};
} // namespace ash
