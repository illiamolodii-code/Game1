// The dead that cover the map, their heaps, and the vultures above them. Pure C++, metres.
// AUTHORED: poses (Poses) and the places of the heaps (HeapsAt, in AshWorldCore.h). PROCEDURAL: single bodies, FWorld::DeadIn.
#pragma once

#include "AshHellCore.h"

namespace ash
{
/** A mesh with a colour per vertex. */
struct FPaintMesh : FHellMesh { std::vector<V3> C; void Fill(V3 Color) { C.resize(P.size(), Color); } };

namespace dead
{
	constexpr int NumPoses = 8, Lying = 6, Stake = 6, Hang = 7;   // the first six lie on the ground
	enum EPart { Head = 1, ArmL = 2, ArmR = 4, LegL = 8, LegR = 16, Torn = 32 };
	struct FPose
	{
		V3 Pelvis, Chest, Skull, ElbowL, HandL, ElbowR, HandR, KneeL, FootL, KneeR, FootR;
		int Lost;      // EPart: what is missing; Torn = the chest is open
		V3 Cloth;
	};
	inline constexpr FPose Poses[NumPoses] = {
		// on the back, arms thrown wide, chest torn open
		{{0, 0, .13f}, {.42f, .03f, .15f}, {.74f, .10f, .12f}, {.52f, .46f, .07f}, {.72f, .66f, .06f}, {.36f, -.44f, .07f}, {.12f, -.62f, .06f}, {-.42f, .20f, .20f}, {-.82f, .16f, .07f}, {-.40f, -.24f, .10f}, {-.80f, -.38f, .07f}, Torn, {.075f, .055f, .045f}},
		// face down, one leg gone, crawling
		{{0, 0, .12f}, {.42f, -.04f, .14f}, {.73f, .02f, .11f}, {.70f, .26f, .08f}, {.98f, .22f, .05f}, {.34f, -.38f, .07f}, {.62f, -.52f, .05f}, {-.38f, .16f, .09f}, {-.80f, .22f, .07f}, {-.24f, -.15f, .09f}, {-.3f, -.16f, .08f}, LegR, {.13f, .028f, .024f}},
		// curled up on the side
		{{0, 0, .15f}, {.38f, .10f, .16f}, {.62f, .30f, .13f}, {.30f, .42f, .10f}, {.52f, .56f, .07f}, {.22f, .32f, .22f}, {.42f, .50f, .15f}, {.16f, .42f, .13f}, {-.22f, .58f, .07f}, {.05f, .40f, .24f}, {-.32f, .46f, .13f}, 0, {.055f, .065f, .080f}},
		// headless, on the back, one arm on the chest
		{{0, 0, .13f}, {.42f, -.02f, .15f}, {.6f, 0, .14f}, {.30f, .36f, .08f}, {.34f, .10f, .28f}, {.62f, -.38f, .07f}, {.90f, -.46f, .05f}, {-.42f, .12f, .09f}, {-.84f, .24f, .07f}, {-.36f, -.18f, .26f}, {-.62f, -.22f, .07f}, Head, {.15f, .11f, .055f}},
		// torn in half: only the upper body
		{{.10f, 0, .12f}, {.42f, 0, .15f}, {.74f, -.10f, .12f}, {.56f, .42f, .07f}, {.88f, .48f, .05f}, {.60f, -.40f, .07f}, {.94f, -.34f, .05f}, {0, 0, .1f}, {0, 0, .1f}, {0, 0, .1f}, {0, 0, .1f}, LegL | LegR | Torn, {.060f, .050f, .055f}},
		// broken over itself, an arm gone
		{{0, 0, .24f}, {.34f, .10f, .14f}, {.56f, -.12f, .10f}, {.50f, .44f, .06f}, {.40f, .74f, .05f}, {.3f, -.1f, .12f}, {.3f, -.1f, .12f}, {-.34f, .22f, .30f}, {-.44f, .30f, .06f}, {-.22f, -.40f, .10f}, {.12f, -.62f, .07f}, ArmR, {.11f, .10f, .085f}},
		// on the stake, limbs hanging
		{{0, 0, 2.05f}, {.10f, 0, 2.48f}, {.30f, .05f, 2.70f}, {.22f, .30f, 2.24f}, {.30f, .34f, 1.92f}, {.24f, -.28f, 2.22f}, {.26f, -.36f, 1.90f}, {.08f, .18f, 1.62f}, {-.05f, .20f, 1.20f}, {.14f, -.16f, 1.64f}, {.08f, -.18f, 1.22f}, Torn, {.085f, .060f, .040f}},
		// hanged by the neck: the origin is the noose, the head has fallen to the side
		{{.02f, 0, -.72f}, {.0f, 0, -.30f}, {.10f, .10f, .06f}, {.02f, .24f, -.52f}, {.06f, .22f, -.80f}, {.0f, -.24f, -.52f}, {.04f, -.23f, -.82f}, {.06f, .10f, -1.16f}, {-.02f, .09f, -1.58f}, {.05f, -.10f, -1.16f}, {-.06f, -.11f, -1.56f}, 0, {.10f, .075f, .06f}},
	};

	/** Distance to a body and what is there: 0 skin, 1 cloth, 2 blood, 3 wood. */
	inline float Body(const FPose& B, V3 P, float Fat, int& What)
	{
		float D = 1e9f, Nearest = 1e9f;
		const auto Rod = [&](V3 A, V3 C, float Ra, float Rb, float K, int Mat)
		{
			const V3 AC = C - A;
			const float T = Clamp01(Dot(P - A, AC) / std::max(Dot(AC, AC), 1e-6f)), E = Len(P - (A + AC * T)) - Mix(Ra, Rb, T) - Fat;
			if (E < Nearest) { Nearest = E; What = Mat; }
			D = SMin(D, E, K);
		};
		const V3 Up = Unit(B.Chest - B.Pelvis);
		V3 Side = Unit(Cross(Up, std::fabs(Up.Z) > .7f ? V3{1, 0, 0} : V3{0, 0, 1})) * -1.f; // towards the left arm
		if (Dot(Side, B.ElbowL - B.Chest) < 0) { Side = Side * -1.f; }
		const V3 ShL = B.Chest + Side * .17f + Up * .06f, ShR = B.Chest - Side * .17f + Up * .06f, HipL = B.Pelvis + Side * .09f, HipR = B.Pelvis - Side * .09f;
		Rod(B.Pelvis, B.Chest, .125f, .150f, .08f, 1);
		Rod(ShL, ShR, .085f, .085f, .08f, 1);
		const V3 Neck = B.Chest + Up * .16f;
		if (B.Lost & Head) { Rod(Neck, Neck + Up * .05f, .055f, .035f, .04f, 2); }
		else
		{
			Rod(Neck, B.Skull, .05f, .055f, .05f, 0);
			Rod(B.Skull, B.Skull + Unit(B.Skull - Neck) * .07f, .092f, .098f, .03f, 0);
		}
		const auto Limb = [&](V3 A, V3 Mid, V3 End, float R, bool bLost, bool bLeg)
		{
			if (bLost) { const V3 S = A + Unit(Mid - A) * (bLeg ? .16f : .09f); Rod(A, S, R * 1.3f, R * .9f, .04f, bLeg ? 1 : 0); Rod(S, S + Unit(Mid - A) * .07f, R * .8f, .018f, .02f, 2); return; }
			Rod(A, Mid, R * 1.35f, R, .04f, 1);
			Rod(Mid, End, R, R * .72f, .03f, 0);
			if (bLeg) { Rod(End, End + V3{Unit(End - Mid).X * .05f, 0, .09f}, .042f, .03f, .03f, 1); } // the foot
			else { Rod(End, End + Unit(End - Mid) * .11f, .036f, .016f, .02f, 0); }
		};
		Limb(ShL, B.ElbowL, B.HandL, .048f, (B.Lost & ArmL) != 0, false);
		Limb(ShR, B.ElbowR, B.HandR, .048f, (B.Lost & ArmR) != 0, false);
		Limb(HipL, B.KneeL, B.FootL, .066f, (B.Lost & LegL) != 0, true);
		Limb(HipR, B.KneeR, B.FootR, .066f, (B.Lost & LegR) != 0, true);
		if (B.Lost & Torn) // an open chest with the ribs standing in it
		{
			const V3 Mid = (B.Pelvis + B.Chest) * .5f + Up * .05f, Out = B.Pelvis.Z > 1.f ? V3{1, 0, 0} : V3{0, 0, 1};
			const V3 L = P - (Mid + Out * .15f);
			const float Along = Dot(L, Up), Cut = Len({Along * .62f, Dot(L, Side), Dot(L, Out)}) - .115f;
			const float Rib = .5f + .5f * std::sin(Along * 85.f);
			if (-Cut > D - .03f) { What = Rib > .62f ? 4 : 2; }
			D = SMax(D, -Cut - .035f * Rib, .02f);
		}
		if (B.Pelvis.Z > 1.f) { Rod({0, 0, -.6f}, {.12f, 0, 3.05f}, .062f, .012f, .015f, 3); } // the stake
		else if (B.Pelvis.Z > 0.f) { const V3 Q{(P.X - .1f) / .62f, (P.Y + .05f) / .46f, P.Z / .022f}; const float E = (Len(Q) - 1.f) * .022f; if (E < Nearest) { Nearest = E; What = 2; } D = std::min(D, E); } // blood on the ground
		return D + (What == 1 ? .010f * Noise3(P * 13.f, 3) : 0.f);
	}

	inline V3 Colour(const FPose& B, V3 P, uint32_t Seed)
	{
		int What = 0;
		Body(B, P, 0, What);
		const float Spot = Noise3(P * 6.f, Seed + 1), Fine = Noise3(P * 21.f, Seed + 2);
		const V3 Blood{.17f, .008f, .008f};
		V3 C = What == 0 ? V3{.40f, .36f, .29f} * (.8f + .2f * Fine) : What == 1 ? B.Cloth * (1.f + .35f * Fine) : What == 3 ? V3{.10f, .07f, .045f} : What == 4 ? V3{.55f, .47f, .34f} : Blood;
		if (What == 0) { C = C + (V3{.16f, .13f, .17f} - C) * Clamp01(Spot * 1.4f); } // bruised and rotten
		const float Gore = Clamp01((Spot + .4f * Fine - .16f) * 5.f) * (What < 2 ? .9f : 0.f);
		return C + (Blood - C) * Gore;
	}

	inline FPaintMesh Corpse(int Pose, float Cell)
	{
		const FPose& B = Poses[Pose];
		const bool bStake = B.Pelvis.Z > 1.f, bHang = B.Pelvis.Z < 0.f;
		const V3 Low = bHang ? V3{-.4f, -.55f, -1.8f} : bStake ? V3{-.35f, -.6f, -.3f} : V3{-1.f, -.85f, -.12f}, High = bHang ? V3{.45f, .55f, .4f} : bStake ? V3{.6f, .6f, 3.2f} : V3{1.2f, .9f, .55f};
		const float Fat = std::max(0.f, Cell - .05f) * .4f;
		FPaintMesh M;
		const auto Cells = [&](float A, float C) { return static_cast<int>(std::ceil((C - A) / Cell)); };
		Net([&](V3 P) { int W = 0; return Body(B, P, Fat, W); }, Low, Cells(Low.X, High.X), Cells(Low.Y, High.Y), Cells(Low.Z, High.Z), Cell, false, 9u, M, [](V3) { return true; });
		for (size_t K = 0; K < M.P.size(); ++K) { M.C.push_back(Colour(B, M.P[K], 40u + Pose) * M.Ao[K]); }
		return M;
	}

	/** A black vulture with a bald neck, wings spread, looking along +X. Wing span 2.6. Perched: wings folded, sits on z = 0. */
	inline FPaintMesh Vulture(bool bPerched)
	{
		FPaintMesh M;
		const V3 Black{.020f, .017f, .020f}, Brown{.045f, .034f, .028f}, Bald{.33f, .12f, .10f}, Beak{.30f, .25f, .16f};
		if (bPerched)
		{
			M.Tube({{-.40f, 0, .06f}, {-.22f, 0, .22f}, {-.02f, 0, .42f}, {.10f, 0, .60f}, {.14f, 0, .70f}}, {.03f, .13f, .20f, .15f, .05f}, 9, 1); M.Fill(Black);
			for (float S : {-1.f, 1.f}) { M.Tube({{.12f, S * .14f, .62f}, {.0f, S * .22f, .46f}, {-.26f, S * .13f, .18f}, {-.52f, S * .05f, .02f}}, {.05f, .10f, .08f, .01f}, 6, 1); M.Tube({{.02f, S * .08f, .3f}, {.05f, S * .08f, -.03f}}, {.035f, .02f}, 5, 1); }
			M.Fill(Brown);
			M.Tube({{.10f, 0, .66f}, {.24f, 0, .72f}, {.33f, 0, .64f}, {.38f, 0, .60f}}, {.10f, .05f, .05f, .055f}, 7, 1); M.Fill(Bald);
			M.Tube({{.39f, 0, .61f}, {.47f, 0, .59f}, {.50f, 0, .53f}}, {.035f, .025f, .004f}, 5, 1); M.Fill(Beak);
			return M;
		}
		M.Tube({{-.42f, 0, .0f}, {-.22f, 0, .0f}, {.05f, 0, -.02f}, {.26f, 0, .0f}, {.36f, 0, .02f}}, {.03f, .11f, .14f, .09f, .05f}, 8, 1); M.Fill(Brown);
		M.Tube({{.34f, 0, .02f}, {.44f, 0, -.03f}, {.52f, 0, -.05f}}, {.045f, .04f, .045f}, 6, 1); M.Fill(Bald);
		M.Tube({{.54f, 0, -.05f}, {.61f, 0, -.07f}, {.63f, 0, -.11f}}, {.03f, .02f, .003f}, 5, 1); M.Fill(Beak);
		const auto Sheet = [&](const std::vector<V3>& A, const std::vector<V3>& B) // two edges, both faces
		{
			for (float S : {1.f, -1.f})
			{
				const int32_t Base = static_cast<int32_t>(M.P.size());
				for (size_t K = 0; K < A.size(); ++K) { M.Vert(A[K] + V3{0, 0, S * .012f}, {0, 0, S}, 1, 1); M.Vert(B[K], {0, 0, S}, 1, 1); }
				for (int32_t K = 0; K + 1 < static_cast<int32_t>(A.size()); ++K) { const int32_t Q = Base + K * 2; M.Tri(Q, Q + 1, Q + 2); M.Tri(Q + 1, Q + 3, Q + 2); }
			}
		};
		for (float S : {-1.f, 1.f})
		{
			std::vector<V3> Front, Rear;
			for (int K = 0; K <= 7; ++K)
			{
				const float T = K / 7.f, Y = S * (.08f + .92f * T), Z = .05f + .30f * T * T + .06f * T;
				Front.push_back({.22f + .10f * std::sin(T * 3.14f) - .06f * T, Y, Z});
				Rear.push_back({-.24f - .05f * (K & 1) + .10f * T, Y, Z - .02f});
			}
			Sheet(Front, Rear);
			for (int K = 0; K < 6; ++K) // spread feathers at the tip
			{
				const float A = Mix(.15f, -1.05f, K / 5.f);
				const V3 Root{.14f - .055f * K, S * .98f, .41f}, Tip = Root + V3{std::sin(A) * .36f, S * std::cos(A) * .36f, .10f};
				Sheet({Root + V3{.035f, 0, 0}, Tip + V3{.018f, 0, 0}}, {Root - V3{.035f, 0, 0}, Tip - V3{.018f, 0, 0}});
			}
		}
		Sheet({{-.34f, -.05f, 0}, {-.34f, .05f, 0}}, {{-.62f, -.17f, .01f}, {-.62f, .17f, .01f}});
		M.Fill(Black);
		return M;
	}

	/** The mass under a heap: clothes, limbs, blood. Radius 6.5, height about 2.4. */
	inline FHellMesh Mound(uint32_t Seed)
	{
		FHellMesh M;
		Net([Seed](V3 P) { return P.Z - 2.5f * (1.f - Smooth(std::hypot(P.X, P.Y) / 7.f)) + .55f + .5f * Noise3(P * .9f, Seed) + .22f * Noise3(P * 2.3f, Seed + 1); },
			{-7.5f, -7.5f, -1.2f}, 38, 38, 12, .4f, false, Seed, M, [](V3) { return true; });
		return M;
	}
	inline float MoundTop(float R) { return 2.5f * (1.f - Smooth(R / 7.f)) - .5f; }
}

/** Every body of one heap: P relative to the foot, Dir = up, Size, Turn = yaw in degrees; Kind = pose. */
struct FDead { V3 P; V3 Up; float Yaw = 0, Size = 1; int Kind = 0; };
inline std::vector<FDead> HeapBodies(int Index, uint32_t Seed)
{
	std::vector<FDead> Out;
	FRand Rng(Seed * 41u + Index * 131u);
	for (int I = 0; I < 135; ++I)
	{
		const float R = 7.2f * std::sqrt((I + .5f) / 135.f), A = I * 2.39996f + Rng.In(-.2f, .2f);
		const float Slope = (dead::MoundTop(R + .4f) - dead::MoundTop(std::max(0.f, R - .4f))) / .8f;
		Out.push_back({{R * std::cos(A), R * std::sin(A), std::max(dead::MoundTop(R), -.05f) + Rng.In(-.02f, .42f)}, Unit({-Slope * std::cos(A) + Rng.In(-.35f, .35f), -Slope * std::sin(A) + Rng.In(-.35f, .35f), 1}), Rng.In(0, 360), Rng.In(.92f, 1.1f), I % dead::Lying});
	}
	for (int I = 0; I < 5; ++I) // stakes around it
	{
		const float A = I * 1.2566f + Rng.In(-.4f, .4f), R = Rng.In(8.f, 11.f);
		Out.push_back({{R * std::cos(A), R * std::sin(A), 0}, Unit({Rng.In(-.15f, .15f), Rng.In(-.15f, .15f), 1}), Rng.In(0, 360), Rng.In(1.f, 1.35f), dead::Stake});
	}
	return Out;
}
} // namespace ash
