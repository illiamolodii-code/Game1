// The hero's arms: black plate with pointed fingers, and the chain with its hook. Pure C++, centimetres, tested by Tests/.
// Right arm: wrist at the origin, fingers along +X, back of the hand up (+Z), thumb to the left (-Y). The left arm is its mirror.
#pragma once

#include "AshHellCore.h"

namespace ash::arms
{
enum EPaint { Plate, Edge, Hide, NumPaints }; // black steel, worn bright rims, leather below
inline constexpr int NumCurls = 6;            // hands are modelled open, half closed ... clenched, and shown one after another

struct FArm
{
	FHellMesh Mesh[NumPaints];

	/** Flat facet, turned away from a point inside. */
	void Facet(EPaint To, V3 A, V3 B, V3 C, V3 D, V3 In, float Ao = 1.f, float Tone = 0.5f)
	{
		V3 N = Cross(B - A, D - A) + Cross(D - C, B - C);
		if (Dot(N, N) < 1e-8f) { return; }
		N = Unit(N);
		if (Dot(N, (A + B + C + D) * 0.25f - In) < 0) { N = N * -1.f; }
		FHellMesh& M = Mesh[To];
		const int32_t I = M.Vert(A, N, Ao, Tone), J = M.Vert(B, N, Ao, Tone), K = M.Vert(C, N, Ao, Tone), L = M.Vert(D, N, Ao, Tone);
		M.Tri(I, J, K); M.Tri(I, K, L);
	}

	struct FRing { V3 C, U, V; float W, H; float Crest; }; // ellipse W along U, H along V; Crest lifts a ridge on the side of +V
	static V3 On(const FRing& R, int K, int Sides)
	{
		const float A = 6.2831853f * (K + 0.5f * (Sides % 2)) / Sides, C = std::cos(A), S = std::sin(A);
		return R.C + R.U * (R.W * C) + R.V * (R.H * S + R.Crest * std::pow(std::max(S, 0.f), 6.f));
	}
	void Loft(EPaint To, const std::vector<FRing>& R, int Sides, bool bCaps, float Tone, float Ao = 1.f)
	{
		for (size_t I = 0; I + 1 < R.size(); ++I)
		{
			const V3 In = (R[I].C + R[I + 1].C) * 0.5f;
			for (int K = 0; K < Sides; ++K) { Facet(To, On(R[I], K, Sides), On(R[I], K + 1, Sides), On(R[I + 1], K + 1, Sides), On(R[I + 1], K, Sides), In, Ao, Tone + 0.12f * (K % 3 - 1)); }
		}
		if (!bCaps) { return; }
		for (const size_t E : {size_t(0), R.size() - 1})
		{
			const V3 In = R[E ? E - 1 : 1].C;
			for (int K = 0; K < Sides; ++K) { Facet(To, R[E].C, On(R[E], K, Sides), On(R[E], K + 1, Sides), R[E].C, In, Ao, Tone); }
		}
	}
	/** One plate of overlapping armour: narrow end, wide end, a bright rim, dark inside. */
	void Lame(V3 A, V3 B, V3 U, V3 V, float W0, float H0, float W1, float H1, float Crest, int Sides, float Tone)
	{
		const V3 D = Unit(B - A);
		const FRing R0{A, U, V, W0, H0, Crest * 0.7f}, R1{A + (B - A) * 0.6f, U, V, Mix(W0, W1, 0.7f), Mix(H0, H1, 0.7f), Crest}, R2{B, U, V, W1, H1, Crest * 1.15f};
		Loft(Plate, {R0, R1, R2}, Sides, false, Tone);
		Loft(Edge, {R2, {B + D * 0.22f, U, V, W1 * 1.02f, H1 * 1.02f, Crest * 1.15f}, {B + D * 0.24f, U, V, W1 * 0.86f, H1 * 0.86f, Crest * 0.8f}}, Sides, false, 0.6f);
	}
	/** A blade standing on the armour. */
	void Spike(V3 Root, V3 Along, V3 Side, V3 Tip, float Long, float Thick)
	{
		const V3 F = Root + Along * (Long * 0.5f), B = Root - Along * (Long * 0.5f), L = Root + Side * Thick, R = Root - Side * Thick, In = Root - (Tip - Root) * 0.2f;
		for (const auto& Q : {std::array<V3, 2>{F, L}, std::array<V3, 2>{L, B}, std::array<V3, 2>{B, R}, std::array<V3, 2>{R, F}}) { Facet(Plate, Q[0], Q[1], Tip, Tip, In, 1.f, 0.65f); }
		const V3 Up = Unit(Tip - Root) * 0.12f; // the sharpened front edge catches the light
		Facet(Edge, F + Side * 0.12f + Up, F - Side * 0.12f + Up, Tip + Up, Tip + Up, In, 1.f, 0.8f);
	}

	void Finger(V3 Root, V3 Dir, V3 Up, const float (&Long)[3], float Thick, const float (&Bend)[3], int Joints)
	{
		V3 P = Root, D = Dir, N = Up;
		const V3 Side = Unit(Cross(N, D));
		for (int J = 0; J < Joints; ++J)
		{
			const float C = std::cos(Bend[J]), S = std::sin(Bend[J]);
			const V3 D2 = D * C - N * S, N2 = N * C + D * S;
			D = D2; N = N2;
			const bool bTip = J == Joints - 1;
			const float W = Thick * (1.f - 0.10f * J);
			const V3 E = P + D * Long[J];
			Loft(Hide, {{P - D * 0.3f, Side, N, W * 0.78f, W * 0.72f, 0}, {E, Side, N, W * 0.7f, W * 0.66f, 0}}, 6, true, 0.4f, 0.6f);
			if (!bTip) { Lame(E - D * 0.25f, P - D * 0.35f, Side, N, W * 0.88f, W * 0.86f, W * 1.10f, W * 1.06f, W * 0.30f, 7, 0.5f); }
			else // the last plate runs out into a claw
			{
				const V3 T = E + D * 1.7f - N * 0.55f;
				Loft(Plate, {{P - D * 0.3f, Side, N, W * 1.08f, W * 1.02f, W * 0.25f}, {P + D * (Long[J] * 0.6f), Side, N, W * 0.90f, W * 0.84f, W * 0.2f}, {T, Side, N, 0.06f, 0.06f, 0}}, 7, false, 0.55f);
				Facet(Edge, P + D * (Long[J] * 0.6f) + N * (W * 1.10f) + Side * 0.10f, P + D * (Long[J] * 0.6f) + N * (W * 1.10f) - Side * 0.10f, T + N * 0.08f, T + N * 0.08f, P, 1.f, 0.8f);
			}
			P = E;
		}
	}
};

/** Curl 0 = open hand with spread fingers, 1 = fist. */
inline FArm Arm(float Curl, bool bLeft)
{
	FArm A;
	const V3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
	// forearm: a leather sleeve under four plates that overlap towards the elbow
	A.Loft(Hide, {{{-44, 0, 0}, Y, Z, 5.4f, 5.4f, 0}, {{-20, 0, 0}, Y, Z, 4.6f, 4.4f, 0}, {{1.5f, 0, 0}, Y, Z, 3.0f, 2.3f, 0}}, 9, true, 0.35f, 0.55f);
	const float At[5] = {-5.5f, -13.f, -21.f, -29.5f, -39.f}, Wide[5] = {3.6f, 4.3f, 5.0f, 5.6f, 6.0f};
	for (int K = 0; K < 4; ++K) { A.Lame({At[K], 0, 0}, {At[K + 1] - 1.1f, 0, 0}, Y, Z, Wide[K], Wide[K] * 0.95f, Wide[K + 1] * 1.06f, Wide[K + 1] * 1.02f, 1.5f, 11, 0.45f + 0.08f * (K % 2)); }
	for (int K = 0; K < 4; ++K) // a comb of blades along the outer side, raked back
	{
		const float W = Mix(Wide[K], Wide[K + 1], 0.6f), Xs = At[K] - 4.5f, L = 3.6f + 1.5f * K;
		const V3 O = Unit(Y * 0.62f + Z * 0.78f);
		A.Spike(V3{Xs, 0, 0} + O * (W * 0.98f), X, Unit(Cross(X, O)), V3{Xs - L * 1.05f, 0, 0} + O * (W + L), 5.2f, 0.75f);
	}
	// the cuff: flares over the wrist and ends in a point on the back of the arm
	A.Lame({-1.2f, 0, 0.1f}, {-9.6f, 0, 0.5f}, Y, Z, 3.7f, 2.9f, 5.3f, 5.1f, 1.9f, 11, 0.6f);
	A.Spike({-6.f, 0, 5.8f}, X, Y, {-13.5f, 0, 8.8f}, 6.f, 1.1f);
	// back of the hand: three plates, then the knuckles
	A.Loft(Hide, {{{0, 0, 0}, Y, Z, 3.4f, 1.7f, 0}, {{5, 0, 0.1f}, Y, Z, 4.4f, 1.7f, 0}, {{9.4f, 0, 0.1f}, Y, Z, 4.3f, 1.35f, 0}}, 10, true, 0.4f, 0.6f);
	for (int K = 0; K < 3; ++K) { A.Lame({9.6f - 3.f * K, 0, 0.35f}, {6.1f - 3.1f * K, 0, 0.45f}, Y, Z, 4.45f - 0.22f * K, 1.65f + 0.12f * K, 4.75f - 0.25f * K, 2.0f + 0.14f * K, 0.55f, 11, 0.42f + 0.1f * K); }

	const float Spread = 0.13f * (1.f - Curl);
	const float Lengths[4][3] = {{4.3f, 2.9f, 2.4f}, {4.8f, 3.2f, 2.5f}, {4.4f, 3.0f, 2.4f}, {3.5f, 2.3f, 2.1f}};
	for (int F = 0; F < 4; ++F) // index, middle, ring, little
	{
		const float Ys = -3.25f + 2.15f * F, Turn = (F - 1.3f) * Spread;
		const V3 Dir{std::cos(Turn), std::sin(Turn), 0}, Root{9.3f - (F == 3 ? 0.9f : F == 0 ? 0.3f : 0.f), Ys, 0.15f};
		const float Bend[3] = {0.10f + 1.28f * Curl + 0.05f * F * (1.f - Curl), 0.20f + 1.42f * Curl, 0.14f + 0.90f * Curl};
		A.Finger(Root, Dir, Z, Lengths[F], F == 3 ? 0.92f : 1.06f, Bend, 3);
		A.Spike(Root + V3{-0.3f, 0, 1.55f}, X, Y, Root + V3{-0.9f, 0, 3.3f}, 2.0f, 0.6f);
	}
	{
		const V3 Dir = Unit(V3{Mix(0.66f, 0.86f, Curl), Mix(-0.72f, -0.22f, Curl), Mix(-0.20f, -0.52f, Curl)});
		const V3 Up = Unit(Cross(Dir, Unit(V3{0.1f, Mix(0.35f, 0.9f, Curl), Mix(-0.95f, -0.3f, Curl)})) * -1.f);
		const float Long[3] = {3.9f, 3.1f, 0}, Bend[3] = {0.1f + 0.35f * Curl, 0.15f + 0.8f * Curl, 0};
		A.Finger({3.1f, -3.3f, -0.5f}, Dir, Dot(Up, V3{0, -1, 0.4f}) > 0 ? Up : Up * -1.f, Long, 1.2f, Bend, 2);
	}
	if (bLeft) // facets carry their own normals, whoever draws them turns the triangles to the normals
	{
		for (FHellMesh& M : A.Mesh) { for (V3& P : M.P) { P.Y = -P.Y; } for (V3& N : M.N) { N.Y = -N.Y; } }
	}
	return A;
}

/** One link of the chain, 100 units long along X, and the hook that flies ahead, pointing along +X. */
inline FHellMesh Link()
{
	FHellMesh M;
	std::vector<V3> P; std::vector<float> R;
	for (int K = 0; K <= 12; ++K) { const float A = 6.2831853f * K / 12; P.push_back({58.f * std::cos(A), 27.f * std::sin(A), 0}); R.push_back(10.f); }
	M.Tube(P, R, 5, 0.5f);
	return M;
}
inline FHellMesh Hook()
{
	FHellMesh M;
	M.Tube({{-14, 0, 0}, {-4, 0, 0}, {2, 0, 0}}, {1.2f, 2.4f, 1.6f}, 7, 0.5f);
	for (int K = 0; K < 4; ++K)
	{
		const float A = K * 1.5707963f;
		const V3 O{0, std::cos(A), std::sin(A)}, X{1, 0, 0};
		M.Tube({X * -2.f, X * 5.f + O * 5.5f, X * 1.f + O * 10.f, X * -6.f + O * 11.f, X * -11.f + O * 8.5f}, {1.5f, 1.5f, 1.2f, 0.8f, 0.08f}, 6, 0.6f);
	}
	return M;
}
} // namespace ash::arms
