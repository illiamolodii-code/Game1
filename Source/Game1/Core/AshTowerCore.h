// The dark tower on the horizon: its shape and the paths of the lightning around it. Pure C++, metres, tested by Tests/.
// It stands 15 km away, beyond the wall and beyond the fog, so nobody can ever come near.
#pragma once

#include "AshHellCore.h"

namespace ash::tower
{
inline constexpr V2 P{14390, -1548};        // from the start it rises to the left of the moon
inline constexpr float Scale = 1.55f;       // everything below is multiplied by it
inline constexpr float Foot = -1600.f;      // rooted far below the horizon
inline constexpr float High = 6300.f;       // the tip of the highest horn
inline constexpr float Crown = 4700.f;      // the gallery under the horns
inline constexpr float EyeZ = 4180.f, EyeR = 190.f; // the round window

inline float Ring(float Z, float At, float Half) { return Smooth(1.f - std::fabs(Z - At) / Half); }

/** Distance of the wall from the axis at a height and an angle. */
inline float Radius(float Z, float A)
{
	const float T = Clamp01(Z / Crown);
	float R = Mix(880.f, 400.f, std::pow(T, 0.75f));
	R += 1500.f * std::pow(Clamp01(1.f - (Z - Foot) / 2100.f), 2.f);              // the rock it grows from
	const float Turn = A + Z * 0.00042f;                                          // the whole tower is slightly wrung
	R *= 1.f + 0.13f * std::pow(std::fabs(std::cos(Turn * 4.f)), 6.f) * (1.f - 0.5f * T); // eight buttresses
	R -= 26.f * std::pow(0.5f + 0.5f * std::sin(A * 1.f - Z * 0.0062f), 10.f);    // a stair winds around it
	for (const float Zb : {900.f, 1750.f, 2500.f, 3150.f, 3700.f}) { R += 62.f * Ring(Z, Zb, 46.f); } // balconies
	R += 250.f * Smooth((Z - 4330.f) / 260.f);                                    // the gallery leans out
	R += 40.f * Ring(Z, 4640.f, 50.f);
	return R;
}

inline FHellMesh Body()
{
	FHellMesh Out;
	constexpr int Sides = 72, Rows = 230;
	const auto At = [](float Z, float A) { const float R = Radius(Z, A); return V3{R * std::cos(A), R * std::sin(A), Z}; };
	for (int Y = 0; Y <= Rows; ++Y)
	{
		const float Z = Mix(Foot, Crown, static_cast<float>(Y) / Rows);
		for (int X = 0; X < Sides; ++X)
		{
			const float A = 6.2831853f * X / Sides;
			const V3 N = Unit(Cross(At(Z, A + 0.02f) - At(Z, A - 0.02f), At(Z + 12.f, A) - At(Z - 12.f, A)));
			const float Fold = Clamp01((Radius(Z, A) - 0.5f * (Radius(Z, A + 0.12f) + Radius(Z, A - 0.12f))) / 40.f + 0.6f);
			Out.Vert(At(Z, A), N, Fold, 0.5f + 0.5f * Noise(A * 6.f, Z / 160.f, 77));
		}
	}
	for (int Y = 0; Y < Rows; ++Y)
	{
		for (int X = 0; X < Sides; ++X)
		{
			const int32_t A = Y * Sides + X, B = Y * Sides + (X + 1) % Sides;
			Out.Tri(A, B, A + Sides); Out.Tri(B, B + Sides, A + Sides);
		}
	}
	const int32_t Mid = Out.Vert({0, 0, Crown}, {0, 0, 1}, 0.4f, 0.5f), Rim = Rows * Sides;
	for (int X = 0; X < Sides; ++X) { Out.Tri(Mid, Rim + X, Rim + (X + 1) % Sides); }

	const auto Horn = [&Out](V3 Root, V3 Dir, V3 Bend, float L, float R)
	{
		std::vector<V3> Path; std::vector<float> W;
		for (int K = 0; K <= 12; ++K)
		{
			const float T = K / 12.f;
			Path.push_back(Root + Dir * (L * T) + Bend * (L * T * T));
			W.push_back(std::max(5.f, R * std::pow(1.f - T, 0.8f) * (K % 3 == 1 ? 1.12f : 1.f)));
		}
		Out.Tube(Path, W, 9, 0.5f);
	};
	Horn({0, 0, Crown - 100.f}, {0, 0, 1}, {0, 0, 0}, High - Crown + 100.f, 230.f); // the middle spire
	for (int K = 0; K < 8; ++K) // a crown of claws: they lean out, then close over the spire
	{
		const float A = 0.39f + K * 0.7853982f, L = K % 2 ? 1150.f : 820.f;
		const V3 O{std::cos(A), std::sin(A), 0};
		Horn(O * 560.f + V3{0, 0, Crown - 130.f}, Unit(O * 0.38f + V3{0, 0, 1}), O * -0.52f, L, K % 2 ? 125.f : 90.f);
	}
	for (int B = 0; B < 5; ++B) // spikes on the balconies
	{
		const float Z[5] = {900.f, 1750.f, 2500.f, 3150.f, 3700.f};
		for (int K = 0; K < 8; ++K)
		{
			const float A = K * 0.7853982f - Z[B] * 0.00042f, R = Radius(Z[B], A) - 20.f;
			const V3 O{std::cos(A), std::sin(A), 0};
			Horn(O * R + V3{0, 0, Z[B] - 30.f}, Unit(O * 0.55f + V3{0, 0, 1}), O * -0.15f, 330.f - 35.f * B, 48.f - 4.f * B);
		}
	}
	return Out;
}

/** Lit windows: place on the wall, the side they look to, half size. The first one is the great round window that watches the map. */
struct FPane { V3 P; float A; float R; };
inline std::vector<FPane> Panes()
{
	const float Home = std::atan2(StartP.Y - P.Y, StartP.X - P.X);
	const auto On = [](float Z, float A, float R) { const float D = Radius(Z, A) + 12.f; return FPane{{D * std::cos(A), D * std::sin(A), Z}, A, R}; };
	std::vector<FPane> Out{On(EyeZ, Home, EyeR)};
	for (int K = 0; K < 46; ++K) // up along the stair
	{
		const float Z = 260.f + K * 82.f;
		if (Hash01(K, 3, 5) < 0.3f) { continue; }
		Out.push_back(On(Z, Z * 0.0062f + 1.2f, Mix(20.f, 34.f, Hash01(K, 4, 5))));
	}
	return Out;
}

/** One bolt that never stops running around the tower. */
struct FRunner { float A, Speed, R, Z, Rise, Long; int Hue; };
inline constexpr int Hues = 8, Runners = 12, Links = 26;
inline FRunner Runner(int K)
{
	const auto H = [K](int N) { return Hash01(K, N, 911); };
	return {6.2831853f * K / Runners + H(1), (K % 3 == 2 ? -1.f : 1.f) * Mix(0.55f, 1.35f, H(2)), Mix(1050.f, 2000.f, H(3)), Mix(700.f, 5400.f, (K + 0.5f * H(4)) / Runners), Mix(150.f, 520.f, H(5)), Mix(1.5f, 3.2f, H(6)), K % Hues};
}
/** Point of a bolt, U = 0 head .. 1 tail. Step changes a dozen times a second and throws every joint to a new place. */
inline V3 OnRunner(const FRunner& B, int K, float U, float Time, int Step)
{
	const float A = B.A + B.Speed * Time - (B.Speed > 0 ? 1.f : -1.f) * U * B.Long;
	const int J = static_cast<int>(U * Links + 0.5f);
	const auto H = [&](int N) { return Hash01(J * 7 + N, K * 131 + Step, 4711) * 2.f - 1.f; };
	const float R = B.R * (1.f + 0.16f * std::sin(A * 2.f + K)) + 95.f * H(1);
	return {R * std::cos(A), R * std::sin(A), B.Z + B.Rise * std::sin(A * 1.5f + K * 1.7f + Time * 0.31f) + 120.f * H(2)};
}
} // namespace ash::tower
