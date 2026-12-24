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
	int Wood = 0;    // EWood
};
enum EWood { Fir, Pine, Oak, Dead, Willow, NumWoods };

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
inline constexpr float WallHalf = 1776.f;     // the brick wall around the world: its middle line
inline constexpr float WallThick = 4.f, WallLift = 26.f, WallStep = 24.f; // height above the highest ground beside it
inline constexpr float PlayRadius = 1050.f;   // rim mountains start after this

inline constexpr FLandmark Sanctuary{{-620, -520}, 26, 24};
inline constexpr FLandmark Citadel{{0, 60}, 55, 30};
inline constexpr FLandmark Arenas[3] = {{{480, -120}, 90, 12}, {{-260, 620}, 95, 18}, {{620, 560}, 105, 40}};
inline constexpr FLandmark Ruins[3] = {{{-400, 20}, 42, 20}, {{230, 330}, 42, 26}, {{430, -400}, 42, 14}};
inline constexpr FLandmark Maw{{-555, -495}, 18, 25};           // the way down to hell, straight ahead of the start. See AshHellCore.h
// The largest heaps of the dead, vultures circle above them
inline constexpr V2 HeapsAt[] = {{-556, -556}, {-408, -262}, {-45, -470}, {62, -205}, {92, 62}, {-172, 392}, {-260, 600}, {500, -120}, {452, -330}, {262, 300}, {610, 580}, {-330, 60}};
// Ruined gothic churches: middle of the building, direction from the door to the altar (degrees). Shape: AshChurchCore.h
struct FChurchSite { V2 P; float Yaw; };
inline constexpr FChurchSite Churches[] = {{{-528, -598}, -28}, {{98, -42}, 12}, {{-290, -590}, 75}, {{-330, 190}, 140}, {{330, 130}, 60}};
inline constexpr float ChurchR = 25.f;
// Where the game starts and where R leads: before the maw of hell, the old nobleman waits beside it
inline constexpr V2 StartP{-573.7f, -502.2f}, NobleP{-568.8f, -496.8f};
inline constexpr float StartYaw = 21.f, NobleYaw = -132.f;
inline constexpr FPeak Peaks[2] = {{{1330, 330}, 560, 620}, {{1210, 860}, 430, 450}};

inline constexpr V2 LakeP{230, -640};
inline constexpr float LakeR = 140.f, WaterZ = 6.f, WadeDepth = 0.9f;

// Canyon crossed by the broken bridge on the straight line Sanctuary -> Citadel.
inline constexpr V2 CanyonA{-488, -40}, CanyonB{-132, -420};
inline constexpr float CanyonHalf = 32.f, CanyonSlope = 10.f;     // half width at the top; the walls take up this much of it
inline constexpr float CanyonFloor = -28.f, CanyonRiver = -26.9f; // the river bed and the blood in it
inline float RiverBend(float X) { return 4.f * std::sin(X / 21.f); } // X: metres along the canyon from its middle
inline constexpr V2 BridgeA{-343.6f, -261.4f}, BridgeB{-276.4f, -198.6f};

struct FRoad { V2 A, B; };
inline constexpr FRoad Roads[] = {
	{{-620, -520}, {-385, -300}}, {{-235, -160}, {0, 60}},             // the short way: over the bridge
	{{-620, -520}, {-90, -520}}, {{-90, -520}, {20, -250}}, {{20, -250}, {0, 60}}, // the long way round
	{{0, 60}, {480, -120}}, {{0, 60}, {-150, 380}}, {{-150, 380}, {-260, 620}},
	{{0, 60}, {230, 330}}, {{230, 330}, {620, 560}}, {{480, -120}, {430, -400}}};

struct FLeap { float Gap; float Len; float Dz; };
// Broken bridge, piece by piece: gap before it, its length, height change. Edit freely; the test checks it.
// Two gaps are wider than an ordinary jump: along the first a wall still stands (run on it), above the second hangs a cage for the hook.
inline constexpr FLeap Bridge[] = {{0, 14, 0}, {12, 9, 0.4f}, {20, 10, -0.6f}, {5, 22, 0.3f}};
inline constexpr int WallGap = 1, HookGap = 2; // the pieces after those gaps
inline constexpr float BridgeWallX = -3.9f;     // the wall stands this far to the side of the middle line, 1.6 thick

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
		return Ends * (1.f - Smooth((D - CanyonHalf + CanyonSlope) / CanyonSlope));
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
		for (const FChurchSite& C : Churches) // level ground under a church
		{
			const float D = Dist(P, C.P);
			if (D < ChurchR * 2.4f) { H = Mix(Rolling(C.P.X, C.P.Y), H, Smooth((D - ChurchR) / (ChurchR * 1.4f))); }
		}
		{
			const float D = Dist(P, LakeP);
			if (D < LakeR + 120.f)
			{
				const float Shore = Mix(WaterZ - WadeDepth, WaterZ + 1.5f, Smooth((D - LakeR + 12.f) / 24.f));
				H = Mix(Shore, std::max(H, WaterZ + 1.5f), Smooth((D - LakeR - 10.f) / 110.f));
			}
		}
		if (const float In = Canyon(P); In > 0.f)
		{
			const float L = Dist(CanyonA, CanyonB), DX = (CanyonB.X - CanyonA.X) / L, DY = (CanyonB.Y - CanyonA.Y) / L;
			const float U = (X - CanyonA.X) * DX + (Y - CanyonA.Y) * DY - L * 0.5f, V = -(X - CanyonA.X) * DY + (Y - CanyonA.Y) * DX;
			H = Mix(H, CanyonFloor + 2.6f * Smooth((std::fabs(V - RiverBend(U)) - 7.f) / 7.f) + 0.5f * Fbm(X / 7.f, Y / 7.f, Seed + 21, 2), In);
		}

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
		for (const FChurchSite& C : Churches) { bOk = bOk && Dist(P, C.P) > ChurchR + Margin * 0.5f; }
		return bOk;
	}

	/** 0 inside the walls of a church, 1 well outside. */
	static float OutOfChurch(V2 P)
	{
		float K = 1.f;
		for (const FChurchSite& C : Churches)
		{
			if (Dist(P, C.P) > 40.f) { continue; }
			const float A = C.Yaw / 57.29578f, DX = P.X - C.P.X, DY = P.Y - C.P.Y, X = DX * std::cos(A) + DY * std::sin(A), Y = -DX * std::sin(A) + DY * std::cos(A);
			K = std::min(K, Smooth((std::max(std::fabs(X - 1.f) - 20.f, std::fabs(Y) - 11.2f) + 1.f) / 2.5f));
		}
		return K;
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
		return Dist(P, LakeP) > LakeR + 4.f && Dist(P, Maw.P) > 17.f && Dist(P, Sanctuary.P) > 13.f && Dist(P, StartP) > 9.f && Dist(P, Citadel.P) > 11.f && OutOfChurch(P) > 0.9f && std::hypot(P.X, P.Y) < 1250.f && Normal(P.X, P.Y).Z > 0.8f;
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
		G *= Smooth((Dist(P, Maw.P) - 14.5f) / 3.f) * Trampled(P) * OutOfChurch(P) * Smooth((Dist(P, NobleP) - 1.f) / 1.6f) * (0.25f + 0.75f * Smooth((Dist(P, StartP) - 3.f) / 5.f));
		G *= Smooth((Dist(P, LakeP) - LakeR + 2.f) / 8.f) * (1.f - Clamp01(Canyon(P) * 4.f));
		G *= Smooth((Normal(X, Y).Z - 0.74f) / 0.14f);
		return G * Smooth((Fbm(X / 55.f, Y / 55.f, Seed + 9, 2) + 0.75f) / 0.5f);
	}

	// ---- the edge of the world: a brick wall with towers that follows the mountains. Solid pieces, then battlements (only to look at)
	void Border(std::vector<FBox3>& Solid, std::vector<FBox3>& Teeth) const
	{
		const int Num = static_cast<int>(WallHalf * 2.f / WallStep + 0.5f);
		for (int Side = 0; Side < 4; ++Side)
		{
			const auto At = [&](float Along, float Out) // Out: towards the void
			{
				const float D = WallHalf + Out;
				return Side == 0 ? V2{D, Along} : Side == 1 ? V2{-D, Along} : Side == 2 ? V2{Along, D} : V2{Along, -D};
			};
			const auto Box = [&](std::vector<FBox3>& To, float Along, float Out, float Long, float Deep, float Z0, float Z1)
			{
				const V2 P = At(Along, Out);
				To.push_back({{P.X, P.Y, (Z0 + Z1) * 0.5f}, {Side < 2 ? Deep : Long, Side < 2 ? Long : Deep, Z1 - Z0}, 0, EMat::Stone});
			};
			for (int I = 0; I < Num; ++I)
			{
				const float Mid = -WallHalf + (I + 0.5f) * WallStep;
				float Low = 1e9f, High = -1e9f;
				for (float A = -WallStep; A <= WallStep; A += 4.f)
				{
					for (float O = -12.f; O <= 12.f; O += 6.f) { const V2 P = At(Mid + A, O); const float H = Height(P.X, P.Y); Low = std::min(Low, H); High = std::max(High, H); }
				}
				const float Top = std::ceil((High + WallLift) / 2.f) * 2.f, Foot = Low - 12.f;
				Box(Solid, Mid, 0, WallStep, WallThick, Foot, Top);
				for (int K = 0; K < 5; ++K) { Box(Teeth, Mid + (K - 2) * 4.8f, -WallThick * 0.5f + 0.5f, 2.6f, 1.f, Top, Top + 2.2f); }
				if (I % 4) { Box(Solid, Mid - WallStep * 0.5f, 0, 3.f, WallThick + 2.4f, Foot, Top - 5.f); } // a buttress
				Box(Teeth, Mid, 0, WallStep, WallThick + 0.7f, Top - 3.2f, Top - 2.2f); // a ledge under the battlements
				if (I % 4 == 0) // a tower at every fourth joint; the first one stands on the corner
				{
					Box(Solid, Mid - WallStep * 0.5f, 0, 9.f, 9.f, Foot, Top + 9.f);
					for (int K = 0; K < 9; ++K) { if (K != 4) { Box(Teeth, Mid - WallStep * 0.5f + (K % 3 - 1) * 3.6f, (K / 3 - 1) * 3.6f, 1.8f, 1.8f, Top + 9.f, Top + 11.f); } }
				}
			}
		}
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

	/** What is left of the walls on the bridge: the long piece that leads over the wide gap comes first, then low parapets. */
	std::vector<FBox3> BridgeWalls() const
	{
		std::vector<FBox3> Out;
		const std::vector<FBox3> Decks = BridgeDecks();
		const float A = Decks[0].Yaw / 57.29578f;
		const V2 D{std::cos(A), std::sin(A)}, N{D.Y, -D.X}; // N points along the canyon
		const auto Box = [&](const FBox3& From, float S, float Side, float Len, float Thick, float Z0, float Z1, EMat Mat)
		{
			Out.push_back({{From.C.X + D.X * S + N.X * Side, From.C.Y + D.Y * S + N.Y * Side, (Z0 + Z1) * 0.5f}, {Len, Thick, Z1 - Z0}, From.Yaw, Mat});
		};
		const FBox3 &Before = Decks[WallGap - 1], &After = Decks[WallGap];
		const float Gap = Dist({Before.C.X, Before.C.Y}, {After.C.X, After.C.Y}) - (Before.S.X + After.S.X) * 0.5f, Mid = (Before.S.X + Gap) * 0.5f, Top = std::max(Before.Top(), After.Top());
		Box(Before, Mid, BridgeWallX, Gap + 9.f, 1.6f, Top - 3.f, Top + 7.f, EMat::Stone);
		Box(Before, Mid - 7.f, BridgeWallX, 6.f, 1.4f, Top + 7.f, Top + 9.4f, EMat::Stone); // its broken top
		Box(Before, Mid + 3.f, BridgeWallX, 3.f, 1.5f, Top + 7.f, Top + 8.3f, EMat::Stone);
		for (const float S : {Mid - 9.f, Mid + 9.f}) // the piers it stands on
		{
			const V2 P{Before.C.X + D.X * S + N.X * (BridgeWallX - 0.6f), Before.C.Y + D.Y * S + N.Y * (BridgeWallX - 0.6f)};
			AddColumn(Out, P, Top - 2.f, 3.2f, Before.Yaw, EMat::Dark);
		}
		for (size_t I = 0; I < Decks.size(); ++I)
		{
			const FBox3& Q = Decks[I];
			for (const float Side : {-1.f, 1.f})
			{
				if (Side < 0 && (I + 1 == WallGap || I == WallGap)) { continue; } // the great wall is here
				for (float S = -Q.S.X * 0.5f + 1.2f; S < Q.S.X * 0.5f - 1.2f; S += 2.6f)
				{
					const float H = Hash01(static_cast<int>(I * 100 + (S + 50.f) * 2.f), static_cast<int>(Side), Seed + 33u);
					if (H > 0.45f) { Box(Q, S, Side * 2.2f, 2.5f, 0.55f, Q.Top(), Q.Top() + 0.35f + 1.1f * (H - 0.45f) / 0.55f, EMat::Stone); }
				}
			}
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
		Append(BridgeWalls());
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
	/** The land is divided into squares of 140 m, each has its own idea: a grove of one kind of tree, a lone giant, or open meadow. */
	struct FGrove { V2 P; float R = 0, Tall = 0; int Wood = Fir; }; // R = 0: a single giant
	static constexpr float GroveCell = 140.f;
	bool GroveIn(int IX, int IY, FGrove& G) const
	{
		const float Roll = Hash01(IX, IY, Seed + 70u), Kind = Hash01(IX, IY, Seed + 71u);
		G.P = {(IX + 0.25f + 0.5f * Hash01(IX, IY, Seed + 72u)) * GroveCell, (IY + 0.25f + 0.5f * Hash01(IX, IY, Seed + 73u)) * GroveCell};
		if (Roll < 0.42f) // a small wood
		{
			G.R = Mix(17.f, 52.f, std::pow(Hash01(IX, IY, Seed + 74u), 1.4f));
			G.Wood = Kind < 0.38f ? Fir : Kind < 0.62f ? Pine : Kind < 0.82f ? Oak : Dead;
			G.Tall = (G.Wood == Fir ? 15.f : G.Wood == Pine ? 19.f : G.Wood == Oak ? 12.f : 9.f) * Mix(0.8f, 1.25f, Hash01(IX, IY, Seed + 75u));
			return true;
		}
		if (Roll < 0.60f) // one very high old tree, alone
		{
			G.R = 0;
			G.Wood = Kind < 0.4f ? Oak : Kind < 0.75f ? Pine : Kind < 0.9f ? Dead : Fir;
			G.Tall = (G.Wood == Oak || G.Wood == Dead ? 23.f : 34.f) * Mix(0.85f, 1.25f, Hash01(IX, IY, Seed + 75u));
			return true;
		}
		return false; // nothing but grass
	}

	std::vector<FProp> Nature() const
	{
		std::vector<FProp> Out;
		const auto Plant = [&](V2 P, float Size, int Wood, float Turn) { Out.push_back({{P.X, P.Y, Height(P.X, P.Y)}, Size, 360.f * Turn, true, Wood}); };
		const auto Free = [&](V2 P, float Margin)
		{
			if (!IsClear(P, Margin) || Dist(P, StartP) < 14.f || Normal(P.X, P.Y).Z < 0.8f) { return false; }
			for (const V2& H : HeapsAt) { if (Dist(P, H) < 11.f) { return false; } }
			return true;
		};
		const int NG = static_cast<int>(1350.f / GroveCell) + 1;
		std::vector<FGrove> Woods;
		for (int IY = -NG; IY <= NG; ++IY)
		{
			for (int IX = -NG; IX <= NG; ++IX)
			{
				FGrove G;
				if (!GroveIn(IX, IY, G)) { continue; }
				if (G.R > 0) { Woods.push_back(G); }
				else if (Free(G.P, 9.f)) { Plant(G.P, G.Tall, G.Wood, Hash01(IX, IY, Seed + 76u)); }
			}
		}
		const float Cell = 6.5f;
		const int N = static_cast<int>(1350.f / Cell);
		for (int IY = -N; IY <= N; ++IY)
		{
			for (int IX = -N; IX <= N; ++IX)
			{
				const V2 P{(IX + Hash01(IX, IY, Seed + 1)) * Cell, (IY + Hash01(IX, IY, Seed + 2)) * Cell};
				const float Roll = Hash01(IX, IY, Seed + 3), K = Hash01(IX, IY, Seed + 6), Turn = Hash01(IX, IY, Seed + 7), Odd = Hash01(IX, IY, Seed + 8);
				if (Roll > 0.9935f) { if (Free(P, 7.f)) { Out.push_back({{P.X, P.Y, Height(P.X, P.Y)}, 1.2f + 4.f * K * K, 360.f * Turn, false}); } continue; }

				float Deep = -1.f; // how far inside a wood, 0 at its edge
				const FGrove* In = nullptr;
				for (const FGrove& G : Woods)
				{
					const float D = Dist(P, G.P);
					if (D > G.R * 1.5f) { continue; }
					const float E = 1.f - D / (G.R * (1.f + 0.38f * Noise(P.X / 21.f, P.Y / 21.f, Seed + 77u)));
					if (E > Deep) { Deep = E; In = &G; }
				}
				float Chance = 0.0022f, Size = 5.f + 8.f * K; // now and then a tree on its own
				int Wood = Odd < 0.4f ? Dead : Odd < 0.7f ? Oak : Fir;
				if (In && Deep > 0.f) // old trees in the middle, young ones at the edge
				{
					Chance = In->Wood == Oak ? 0.34f : In->Wood == Dead ? 0.30f : 0.52f;
					Size = In->Tall * Mix(0.38f, 1.f, Smooth(Deep * 2.6f)) * Mix(0.78f, 1.2f, K);
					Wood = Odd < 0.88f ? In->Wood : Odd < 0.95f ? Dead : Fir;
				}
				else if (In && Deep > -0.35f) { Chance = 0.05f; Size = In->Tall * Mix(0.15f, 0.4f, K); Wood = In->Wood; } // seedlings around it
				const float Shore = Dist(P, LakeP) - LakeR, Rad = std::hypot(P.X, P.Y);
				if (Shore > 10.f && Shore < 26.f) { Chance = Noise(P.X / 38.f, P.Y / 38.f, Seed + 78u) > 0.05f ? 0.22f : 0.f; Wood = Willow; Size = 7.f + 5.f * K; }
				if (Rad > 930.f && Fbm(P.X / 170.f, P.Y / 170.f, Seed + 4, 3) > -0.02f) { Chance = 0.17f; Wood = Odd < 0.7f ? Fir : Pine; Size = 11.f + 9.f * K; } // the great forest at the foot of the mountains
				float Doom = Dist(P, Maw.P) - 6.f; // nothing green grows near hell, churches and heaps
				for (const FChurchSite& C : Churches) { Doom = std::min(Doom, Dist(P, C.P) - 14.f); }
				for (const V2& H : HeapsAt) { Doom = std::min(Doom, Dist(P, H)); }
				if (Doom < 32.f) { Chance = 0.035f; Wood = Dead; Size = 5.f + 8.f * K; }
				if (Roll < Chance && Free(P, 5.f)) { Plant(P, Size, Wood, Turn); }
			}
		}
		return Out;
	}
};
} // namespace ash
