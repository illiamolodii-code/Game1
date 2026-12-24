// The dead bishops of the ruined churches, as triangles. Pure C++, centimetres; they look along +X, +Y is their right, the floor is z = 0.
// Made with the tools of the nobleman (AshNobleCore.h). Kind 0 leans on a crozier, 1 sits on a gothic throne, 2 hangs in the air and blesses.
// Every kind has its own face: sewn shut, eyeless with a fallen jaw, and no face at all but a hollow with teeth.
#pragma once

#include "AshNobleCore.h"

namespace ash::bishop
{
using namespace ash::noble;
using ash::noble::EMat, ash::noble::SMax, ash::noble::SMin, ash::noble::Unit; // the world and hell have tools of the same names

constexpr int Kinds = 3;
/** The surfaces of the nobleman under other names; colours are chosen by kind in AshBishop.cpp. */
constexpr EMat Robe = EMat::Coat, Linen = EMat::Zhupan, Band = EMat::Crimson, Throne = EMat::Boot, Thread = EMat::Hair, Grime = EMat::Fur;

/** Rot climbs from the hem. V: 1 at the hem. */
inline bool Soiled(float U, float V, int Seed) { return Noise({U * 21.f, V * 7.f, Seed * 5.f}) * 0.8f + Noise({U * 60.f, V * 16.f, Seed * 3.f}) * 0.35f + 1.5f * V > 1.52f; }

enum class EPiece : uint8_t { Body, Head, Still, Num }; // Still: throne or crozier, it never moves
enum class EHand : uint8_t { Grip, Claw, Bless, Num };  // right hands, shared by the kinds; a left one is mirrored

constexpr float Aloft = 30.f; // the hanging one: the ends of his rags above the floor, about

struct FHold { EHand Hand; FFrame At; }; // At: from the space of the hand to the bishop

/** Fingers and Back are directions. Side: 1 right, -1 left. */
inline FFrame HandFrame(P3 O, P3 Along, P3 Back, float Side, float Size = 1.14f)
{
	FFrame F;
	F.X = Unit(Along); F.Z = Unit(Back - F.X * Dot(Back, F.X)); F.Y = Cross(F.Z, F.X) * Side; F.O = O;
	F.X = F.X * Size; F.Y = F.Y * Size; F.Z = F.Z * Size;
	return F;
}
inline FHold Hold(int Kind, float Side)
{
	if (Kind == 0)
	{
		if (Side > 0) { return {EHand::Grip, HandFrame({31, 47, 146}, {0.86f, 0.05f, 0.22f}, {0.f, 1.f, 0.05f}, 1.f)}; }
		return {EHand::Claw, HandFrame({37, -27, 153}, {0.28f, 0.93f, -0.12f}, {1.f, -0.25f, 0.25f}, -1.f)};
	}
	if (Kind == 1) { return {EHand::Claw, HandFrame({31, 50 * Side, 115}, {1.f, -0.05f * Side, -0.10f}, {0.1f, 0, 1.f}, Side)}; }
	return {EHand::Bless, HandFrame({24, 101 * Side, 214 + Aloft}, {0.18f, 0.35f * Side, 1.f}, {-1.f, 0.2f * Side, 0.2f}, Side)};
}
inline P3 Neck(int Kind) { return Kind == 0 ? P3{15, 0, 200} : Kind == 1 ? P3{10, 0, 172} : P3{9, 0, 216 + Aloft}; }

inline FMesh BuildHandOf(EHand Hand)
{
	static constexpr FGrip Grips[3] = {
		{{{52, 62, 44}, {56, 64, 46}, {60, 66, 48}, {64, 68, 50}}, {5, 2, -2, -6}, 42},
		{{{22, 30, 24}, {26, 34, 26}, {30, 36, 28}, {36, 38, 30}}, {11, 3, -5, -14}, 34},
		{{{4, 8, 6}, {3, 8, 8}, {52, 66, 40}, {58, 70, 44}}, {9, 1, -3, -7}, 48}};
	FMesh M;
	BuildHand(M, Grips[static_cast<int>(Hand)], FFrame{}, Hand != EHand::Grip);
	M.Finish();
	return M;
}

// ---------------------------------------------------------------- heads: origin in the skull, looking along +X
constexpr float JawDrop[3] = {5.5f, 11.f, 9.f};

inline float FaceField(P3 P, int Kind)
{
	const P3 Q{P.X, std::fabs(P.Y), P.Z};
	const float J = JawDrop[Kind], Far = Ball(Q, {0, 0, -5}, {17, 13, 28});
	if (Far > 8.f) { return Far - 2.f; }
	float D = Ball(Q, {-2.5f, 0, 5.f}, {12.6f, 9.7f, 11.f});
	D = SMin(D, Ball(Q, {4.f, 0, -3.5f}, {7.8f, 6.5f, 8.5f}), 4.f);
	D = SMin(D, Rod(Q, {10.2f, 1.f, 3.4f}, {7.2f, 7.4f, 3.4f}, 1.6f, 1.4f), 1.6f);     // brows
	D = SMin(D, Rod(Q, {9.4f, 4.4f, -3.8f}, {2.4f, 8.4f, -2.4f}, 1.5f, 1.4f), 1.8f);   // cheekbones
	D = SMax(D, -Ball(Q, {4.5f, 11.2f, 5.f}, {5.f, 2.6f, 4.5f}), 2.6f);
	// The jaw hangs by dried skin, far below its place
	D = SMin(D, Rod(Q, {-1.f, 7.2f, -5.f}, {0.6f, 6.1f, -11.f - J * 0.8f}, 1.4f, 1.3f), 2.2f);
	D = SMin(D, Rod(Q, {0.6f, 6.1f, -11.f - J * 0.8f}, {8.6f - J * 0.25f, 1.6f, -17.f - J}, 1.3f, 1.5f), 2.2f);
	D = SMin(D, Ball(Q, {9.2f - J * 0.25f, 0.8f, -17.6f - J}, {1.9f, 1.4f, 2.1f}), 1.2f);
	D = SMax(D, -Ball(Q, {5.6f, 9.0f, -9.f - J * 0.4f}, {4.4f, 3.0f, 3.6f + J * 0.3f}), 2.2f);
	// Neck: cords and a windpipe
	D = SMin(D, Rod(P, {-3.5f, 0, -8.f}, {-9.5f, 0, -30.f}, 4.4f, 4.8f), 3.f);
	D = SMin(D, Rod(Q, {-3.f, 6.8f, -6.f}, {-5.f, 2.4f, -30.f}, 1.3f, 1.2f), 0.8f);
	D = SMin(D, Rod(P, {1.f, 0, -15.f}, {-4.f, 0, -30.f}, 1.6f, 1.6f), 1.6f);
	if (Kind == 2)
	{
		// No face: one long hollow from the brow to the chin
		const float Edge = 0.7f * Noise(P * 0.45f) + 0.35f * Noise(P * 1.1f);
		D = SMax(D, -(Ball(P, {11.f, 0, -8.f}, {9.5f, 4.9f, 13.6f}) + Edge * 0.6f), 0.9f);
	}
	else
	{
		D = SMin(D, Rod(P, {10.4f, 0, 2.f}, {13.6f, 0, -2.2f}, 1.05f, 1.1f), 1.3f);   // the bridge of the nose
		if (Kind == 0) // a dry beak, eyes sewn shut
		{
			D = SMin(D, Rod(P, {13.6f, 0, -2.2f}, {14.2f, 0, -7.2f}, 1.1f, 0.75f), 0.9f);
			D = SMin(D, Ball(Q, {11.6f, 0.8f, -5.6f}, {2.8f, 1.35f, 2.4f}), 1.0f);
			D = SMax(D, -Ball(Q, {11.8f, 4.1f, -0.4f}, {3.2f, 3.1f, 2.7f}), 1.2f);
			D = SMin(D, Ball(Q, {7.4f, 4.1f, -0.6f}, {1.9f, 2.4f, 1.7f}), 0.8f);
			D = SMax(D, -Rod(Q, {9.6f, 1.9f, -0.9f}, {8.2f, 6.4f, -1.5f}, 0.42f, 0.42f), 0.4f);
		}
		else // the nose has fallen off, the sockets run down over the cheeks
		{
			D = SMax(D, -Ball(Q, {12.6f, 0.75f, -4.6f}, {3.2f, 0.85f, 2.3f}), 0.4f);
			D = SMax(D, -Ball(Q, {11.4f, 4.1f, -0.4f}, {5.2f, 3.1f, 2.9f}), 0.8f);
			D = SMax(D, -Ball(Q, {10.4f, 4.7f, -3.4f}, {3.2f, 1.7f, 3.4f}), 0.8f);
		}
		D = SMax(D, -Ball(P, {11.f - J * 0.15f, 0, -11.6f - J * 0.5f}, {8.f, 3.5f + 0.4f * Noise(P * 0.5f), 1.8f + J * 0.52f}), 0.6f);
	}
	if (std::fabs(D) < 1.5f)
	{
		// Skin like old parchment: folds that run down the cheeks
		D += 0.17f * Noise(P * 0.5f) + 0.14f * std::fabs(Noise(P)) + 0.22f * Ease(2, 5, Q.Y) * std::max(0.f, std::sin((Q.Y - P.X * 0.5f + 0.9f * Noise(P * 0.25f)) * 2.6f));
	}
	return D;
}

inline EMat FacePaint(P3 P, int Kind)
{
	const P3 Q{P.X, std::fabs(P.Y), P.Z};
	const float J = JawDrop[Kind], Stain = 0.55f * Noise(P * 0.33f + P3{Kind * 9.f, 0, 0}) + 0.45f * Noise(P * 0.9f);
	const float Mouth = Kind == 2 ? Ball(P, {9.f, 0, -8.f}, {9.f, 4.9f, 13.6f}) : Ball(P, {9.f - J * 0.15f, 0, -11.6f - J * 0.5f}, {8.f, 3.6f, 1.9f + J * 0.52f});
	if (Mouth < (Kind == 2 ? -0.7f : -0.35f)) { return EMat::Dark; }
	if (Mouth < 0.8f + Stain) { return EMat::Rot; }
	if (Kind == 0)
	{
		if (Rod(Q, {9.6f, 1.9f, -0.9f}, {8.2f, 6.4f, -1.5f}, 0, 0) < 0.6f) { return EMat::Dark; }
		if (Ball(Q, {9.f, 4.2f, -0.6f}, {3.5f, 3.4f, 2.6f}) < 0.2f + Stain) { return EMat::Rot; }
	}
	if (Kind == 1)
	{
		const float Eye = std::min(Ball(Q, {9.6f, 4.2f, -0.5f}, {5.f, 3.1f, 2.9f}), Ball(Q, {9.4f, 4.7f, -3.4f}, {3.f, 1.7f, 3.4f}));
		if (Eye < -0.2f || Ball(Q, {12.f, 0.75f, -4.6f}, {3.f, 1.f, 2.4f}) < 0.f) { return EMat::Dark; }
		if (Eye < 0.8f + Stain * 1.2f) { return EMat::Rot; }
	}
	return Stain > 0.40f || (P.Z < -14.f && P.X < 5.f) ? EMat::Rot : EMat::Skin;
}

/** Two tall horns with a gap between them; the front one is embroidered. High in cm above the brow. */
inline void Mitre(FMesh& M, float High, int Seed)
{
	for (const float S : {1.f, -1.f}) // front, back
	{
		const float Own = High * (S > 0 ? 1.f : Seed == 1 ? 0.72f : 0.96f);
		const auto At = [&](float U, float V, float In)
		{
			const float A = (U * 2 - 1) * Pi * 0.5f, Y = std::sin(A), Side = std::fabs(Y);
			// a gothic arch: straight at the sides, then two curves that meet in a point
			float Top = Own * (0.30f + 0.70f * std::pow(1.f - Side, 0.62f));
			Top -= Own * 0.10f * Sat(Noise({Y * 5.f, Seed * 3.f + S, 2.f}) * 2.2f - 0.4f); // bitten by time
			const float Z = V < 0.25f ? 32.8f * V : Lerp(8.2f, Top, (V - 0.25f) / 0.75f), K = Z / High; // the band has straight rows
			const float Rx = 13.4f * std::cos(A) * (1.f - 0.72f * K * K), Bulge = 1.f + 0.16f * std::sin(Sat(K * 1.5f) * Pi);
			const float Dent = 0.7f * Noise({Y * 2.5f, K * 5.f, Seed * 5.f + S});
			return FMesh::FSpot{{-2.2f + S * (Rx + 5.5f * K + Dent - In), (11.2f - In) * Y * Bulge, 6.5f + Z}, In > 0 ? 0.5f - 0.3f * (1.f - V) : 0.75f + 0.25f * Dent, 0.5f + 0.4f * Dent};
		};
		M.Sheet(28, 16, false, S < 0, [&](float U, float V) { return At(U, V, 0.f); }, [&](float U, float V)
		{
			const P3 P = At(U, V, 0.f).P;
			const float A = std::fabs(P.Y);
			if (V < 0.0625f || (V > 0.1875f && V < 0.25f) || V > 0.94f) { return EMat::Gold; }
			if (V < 0.25f) { return static_cast<int>(std::floor(P.Y / 3.2f + 50.f)) % 3 == 0 ? EMat::Gold : Band; }
			if (A < 1.5f) { return EMat::Gold; }
			if (A < 3.0f) { return Band; }
			return Linen;
		});
		std::vector<P3> Bar; // the arms of the cross lie on the cloth
		for (int K = 0; K <= 6; ++K)
		{
			const float U = 0.5f + (K - 3) * 0.075f, Want = 6.5f + High * 0.44f;
			float Low = 0.25f, Up = 1.f;
			for (int I = 0; I < 9; ++I) { const float V = (Low + Up) * 0.5f; (At(U, V, 0.f).P.Z < Want ? Low : Up) = V; }
			Bar.push_back(At(U, Low, 0.f).P + P3{0.25f * S, 0, 0});
		}
		M.Tube(Bar, std::vector<float>(7, 1.35f), 4, EMat::Gold, 0.6f);
		M.Sheet(28, 5, false, S > 0, [&](float U, float V) { return At(U, V, 0.9f); }, [](float, float) { return Band; });
	}
	M.Sheet(20, 2, true, false, [&](float U, float V) { const float A = U * 2 * Pi, R = 1.f - V; return FMesh::FSpot{{-2.2f + 12.4f * R * std::cos(A), 10.4f * R * std::sin(A), 13.f}, 0.1f, 0.f}; }, [](float, float) { return EMat::Dark; });
	// Two ribbons fall down the back
	for (const float S : {-1.f, 1.f})
	{
		const auto Strip = [&](float U, float V, float In)
		{
			const float W = Lerp(2.0f, 3.2f, V), F = std::sin(V * 7.f + S);
			return FMesh::FSpot{{-15.0f - 5.f * std::sin(V * 1.8f) - 0.8f * F + In, S * (5.f + 2.f * V) + (U * 2 - 1) * W, 8.f - 44.f * V}, 0.8f, 0.5f + 0.4f * F};
		};
		const auto Paint = [](float, float V) { return V > 0.86f ? EMat::Gold : Linen; };
		M.Sheet(3, 9, false, false, [&](float U, float V) { return Strip(U, V, 0.f); }, Paint);
		M.Sheet(3, 9, false, true, [&](float U, float V) { return Strip(U, V, 0.5f); }, Paint);
	}
}

inline void BuildFace(FMesh& M, int Kind)
{
	const float J = JawDrop[Kind];
	Net([Kind](P3 P) { return FaceField(P, Kind); }, {-16.f, -11.5f, -31.f}, {17.f, 11.5f, 12.f}, 0.86f, 0.92f, M, [Kind](P3 P) { return FacePaint(P, Kind); });
	Mitre(M, Kind == 0 ? 50.f : Kind == 1 ? 44.f : 54.f, Kind);
	const auto Tooth = [&](P3 Root, P3 Dir, float L, int K) { M.Tube({Root, Root + Dir * (L * 0.5f), Root + Dir * L}, {0.55f, 0.5f, 0.12f}, 4, EMat::Bone, Rand(K, 6, Kind), 0.6f, 1.f); };
	if (Kind == 2) // teeth all around the hollow, pointing inwards
	{
		for (int K = 0; K < 26; ++K)
		{
			const float A = 2 * Pi * (K + 0.4f * Rand(K, 1, 1)) / 26, Y = std::cos(A), Z = std::sin(A);
			const float X = 8.6f - 2.6f * Y * Y - (Z < 0 ? 2.8f : -0.6f) * Z * Z;
			Tooth({X, 4.6f * Y, -8.f + 12.6f * Z}, Unit({0.25f, -Y, -Z}), 1.7f + 1.5f * Rand(K, 1, 2), K);
		}
		return;
	}
	for (int K = 0; K < 9; ++K)
	{
		const float A = (K - 4) * 0.27f, X = 5.2f + 5.0f * std::cos(A), Y = 3.6f * std::sin(A);
		if (K != 2 + Kind * 3) { Tooth({X, Y, -10.2f}, {0.05f, 0, -1.f}, 1.9f + 1.0f * Rand(K, 3, Kind), K); }
		if (K != 6 - Kind * 3) { Tooth({X - 0.4f - J * 0.24f, Y * 0.85f, -14.4f - J}, {0, 0, 1.f}, 1.6f + 0.8f * Rand(K, 4, Kind), K + 20); }
	}
	if (Kind == 0) // black thread through the eyelids and the lips
	{
		for (const float S : {-1.f, 1.f}) { for (int K = 0; K < 5; ++K)
		{
			const float T = (K + 0.5f) / 5.f, H = 1.3f + 0.4f * Rand(K, S > 0, 7), Tilt = 0.6f * (Rand(K, S > 0, 8) - 0.5f);
			const P3 C = Lerp(P3{9.9f, 1.9f, -0.9f}, P3{8.4f, 6.4f, -1.5f}, T);
			M.Tube({{C.X - 0.3f, (C.Y + Tilt) * S, C.Z + H}, {C.X + 0.45f, C.Y * S, C.Z}, {C.X - 0.3f, (C.Y - Tilt) * S, C.Z - H}}, {0.25f, 0.25f, 0.25f}, 3, Thread, 0.f);
		} }
		for (int K = 0; K < 7; ++K)
		{
			const float Y = (K - 3) * 1.05f, X = 11.0f - Y * Y * 0.16f, L = 0.7f * (Rand(K, 5, 5) - 0.5f);
			M.Tube({{X + 0.5f, Y, -8.4f}, {X + 0.6f, Y + L * 0.5f, -11.5f}, {X - 0.6f, Y * 0.85f + L, -15.6f - J}}, {0.24f, 0.2f, 0.24f}, 3, Thread, 0.f);
		}
	}
	if (Kind == 1) // last strings of skin between the cheekbone and the jaw
	{
		for (const float S : {-1.f, 1.f}) { M.Tube({{7.6f, 4.9f * S, -7.f}, {6.4f, 4.6f * S, -13.f}, {5.4f, 4.2f * S, -22.f}}, {0.6f, 0.3f, 0.6f}, 4, EMat::Rot, 0.3f); }
	}
}

// ---------------------------------------------------------------- vestments
/** A wide sleeve that hangs open at the wrist. Droop: how far its mouth sags. */
inline void BellSleeve(FMesh& M, P3 Shoulder, P3 Elbow, P3 Wrist, float R0, float R1, float Droop, float Seed, EMat Cloth)
{
	const std::vector<P3> Way{Shoulder, Lerp(Shoulder, Elbow, 0.5f), Elbow, Lerp(Elbow, Wrist, 0.5f), Wrist};
	constexpr int NV = 14;
	const P3 Aim = Unit(Wrist - Shoulder);
	const P3 Side0 = Unit(Cross(Aim, std::fabs(Aim.Z) < 0.9f ? P3{0, 0, 1} : P3{1, 0, 0}));
	const auto Skin = [&](float U, float V, float In)
	{
		const float T = V * 4.f, A = U * 2 * Pi;
		const P3 D = Unit(Curve(Way, std::min(T + 0.1f, 4.f)) - Curve(Way, std::max(T - 0.1f, 0.f)));
		const P3 X = Unit(Side0 - D * Dot(Side0, D)), Y = Cross(D, X);
		const float Fold = std::sin(A * 4.f + 2.5f * Noise({V * 3.f, Seed, 1.f})) * 0.6f + 0.6f * Noise({std::cos(A) * 1.6f, std::sin(A) * 1.6f + Seed, V * 6.f});
		const float R = Lerp(R0, R1, V * V) * (1.f + 0.13f * Fold) - In;
		P3 Q = Curve(Way, T) + X * (std::cos(A) * R) + Y * (std::sin(A) * R);
		const float Low = Sat(-Unit(X * std::cos(A) + Y * std::sin(A)).Z);
		Q.Z -= Low * Droop * V * V;
		if (V > 0.99f) { Q = Q - D * (5.f * std::fabs(Noise({A * 2.2f, Seed, 4.f}))); }
		return FMesh::FSpot{Q, (0.65f + 0.4f * Fold) * (In > 0 ? 0.35f : 1.f), 0.5f + 0.4f * Fold};
	};
	M.Sheet(20, NV, true, false, [&](float U, float V) { return Skin(U, V, 0.f); }, [&](float, float V) { return V > 0.79f && V < 0.93f ? EMat::Gold : Cloth; });
	M.Sheet(20, 4, true, true, [&](float U, float V) { return Skin(U, 0.36f + 0.64f * V, 0.8f); }, [](float, float V) { return V < 0.3f ? EMat::Dark : Band; });
}

/** Two strips of a stole or one of a pallium that hang before the body. X(y, z) is the front of the clothes. */
template <typename FFront>
void Strip(FMesh& M, float Y0, float Y1, float Z0, float Z1, float Half, const FFront& X, EMat Cloth, int Rows)
{
	const auto At = [&](float U, float V, float In)
	{
		const float S = U * 2 - 1, W = Half * Lerp(0.8f, 1.25f, V), Y = Lerp(Y0, Y1, V) + S * W, Z = Lerp(Z0, Z1, V);
		return FMesh::FSpot{{X(Y, Z) + 1.3f + 0.5f * std::sin(V * 9.f + S) - In * (1.f - S * S), Y, Z}, In > 0 ? 0.3f : 0.95f, 0.5f + 0.4f * std::sin(V * 9.f + S)};
	};
	const auto Paint = [&](float U, float V)
	{
		const float S = std::fabs(U * 2 - 1);
		if (S > 0.72f || V > 0.95f) { return EMat::Gold; }
		const float D = std::fabs(std::fmod(V * Rows / 7.f, 1.f) - 0.5f); // little crosses
		return (S < 0.2f && D < 0.24f) || D < 0.075f ? EMat::Gold : Cloth;
	};
	M.Sheet(8, Rows, false, true, [&](float U, float V) { return At(U, V, 0.f); }, Paint);
	M.Sheet(4, Rows / 2, false, false, [&](float U, float V) { return At(U, V, 0.6f); }, [](float, float) { return Band; });
	for (int K = 0; K < 5; ++K) { const P3 A = At((K + 0.5f) / 5, 1.f, 0.3f).P; M.Tube({A + P3{0, 0, 1}, A - P3{0, 0, 4}, A - P3{-0.5f, 0, 7.f + 3.f * Rand(K, 2, 2)}}, {0.6f, 0.6f, 0.2f}, 3, EMat::Gold); }
}

/** A bar with square corners between two points; Wide along Side. */
inline void Beam(FMesh& M, P3 A, P3 B, P3 Side, float Wide, float Deep, EMat Mat, float Tone = 0.5f, float Taper = 1.f)
{
	const P3 D = Unit(B - A), X = Unit(Side - D * Dot(Side, D)), Y = Cross(D, X);
	P3 C[8];
	for (int K = 0; K < 8; ++K) { const float T = K < 4 ? 1.f : Taper, Sx = K % 4 == 0 || K % 4 == 3 ? 1.f : -1.f, Sy = K % 4 < 2 ? 1.f : -1.f; C[K] = (K < 4 ? A : B) + X * (Sx * Wide * T) + Y * (Sy * Deep * T); }
	static constexpr int Faces[6][4] = {{0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}, {3, 2, 1, 0}, {4, 5, 6, 7}};
	for (const auto& F : Faces) { int V[4]; for (int K = 0; K < 4; ++K) { V[K] = M.Vert(C[F[K]], 0.9f, Tone); } M.Quad(V[0], V[1], V[2], V[3], Mat); }
}

inline void PectoralCross(FMesh& M, P3 C, float Size, P3 Left, P3 Right)
{
	Beam(M, C + P3{0, 0, 0.42f * Size}, C - P3{0, 0, 0.75f * Size}, {0, 1, 0}, 0.13f * Size, 0.09f * Size, EMat::Gold, 0.9f);
	Beam(M, C + P3{0, 0.45f * Size, 0}, C - P3{0, 0.45f * Size, 0}, {0, 0, 1}, 0.13f * Size, 0.08f * Size, EMat::Gold, 0.9f);
	M.Tube({C + P3{0.05f * Size, 0, 0}, C + P3{0.2f * Size, 0, 0}}, {0.16f * Size, 0.07f * Size}, 6, Band, 1.f);
	for (const P3& Up : {Left, Right}) { const P3 Low = C + P3{0, 0, 0.42f * Size}; M.Tube({Low, Lerp(Low, Up, 0.5f) + P3{1.f, 0, -2.f}, Up}, {0.6f, 0.55f, 0.55f}, 4, EMat::Gold, 0.6f); }
}

/** A roll of linen around the neck. */
inline void Amice(FMesh& M, P3 C, float Rx, float Ry, float Fat, int Seed)
{
	M.Sheet(26, 9, true, false, [&](float U, float V)
	{
		const float A = U * 2 * Pi, B = V * 2 * Pi, L = 0.5f * Noise({std::cos(A) * 2.5f, std::sin(A) * 2.5f, V * 3.f + Seed}) + 0.35f * std::sin(A * 9.f + B * 2.f), R = Fat * (1.f + 0.35f * L);
		return FMesh::FSpot{C + P3{std::cos(A) * (Rx + std::cos(B) * R), std::sin(A) * (Ry + std::cos(B) * R), std::sin(B) * R * 0.85f - 2.5f * std::cos(A)}, 0.7f + 0.5f * L, 0.5f + L * 0.5f};
	}, [](float, float V) { return V > 0.86f || V < 0.12f ? EMat::Gold : Linen; });
}

inline void Shoe(FMesh& M, P3 O, float Out)
{
	const P3 D{std::cos(Out), std::sin(Out), 0};
	M.Tube({O - D * 6.f + P3{0, 0, 7}, O + P3{0, 0, 7}, O + D * 10.f + P3{0, 0, 5}, O + D * 20.f + P3{0, 0, 3.6f}, O + D * 28.f + P3{0, 0, 3.f}}, {5.f, 6.f, 5.4f, 4.2f, 1.f}, 8, Band, 0.4f);
}

// ---------------------------------------------------------------- 0: the one who leans on his crozier
constexpr FCut CopeCut[] = {{207, -2, 10, 13}, {200, -3, 16, 27}, {188, -4, 21, 39}, {165, -5, 25, 46}, {130, -7, 29, 50}, {80, -10, 37, 57}, {25, -14, 46, 67}, {2, -16, 50, 73}};
constexpr FCut AlbCut[] = {{204, 3, 8, 9}, {193, 1, 13, 24}, {175, 0, 16, 27}, {130, 0, 16, 22}, {80, 1, 21, 27}, {30, 2, 27, 33}, {3, 3, 30, 37}};

inline void BuildStanding(FMesh& M)
{
	const auto Alb = [](float Phi, float Z) { return Drape(AlbCut, Phi, Z, Lerp(3.4f, 0.6f, Ease(20, 170, Z)), 19.f, 61.f); };
	M.Sheet(64, 22, false, true, [&](float U, float V)
	{
		const float Phi = (U * 2 - 1) * 2.0f, Low = Hem(Phi * 1.3f, 23.f) * 0.7f, Z = Lerp(203.f, Low, V);
		const FCloth C = Alb(Phi, Z);
		return FMesh::FSpot{Hunch(C.P), 0.66f + 0.36f * C.Fold, 0.5f + 0.4f * C.Fold};
	}, [](float U, float V) { return V > 0.80f && V < 0.90f ? (static_cast<int>(U * 64) % 4 < 2 ? EMat::Gold : Band) : Soiled(U, V, 1) ? Grime : Linen; });

	const auto Gap = [](float Z) { return Lerp(0.70f, 0.40f, Ease(20, 186, Z)); };
	const auto Cope = [&](float U, float V, float In)
	{
		const float S = U * 2 - 1, Low = Hem(S * 2.6f, 29.f), Z = 206.f + (Low - 206.f) * std::pow(V, 0.9f), Phi = Pi + S * (Pi - Gap(Z));
		const FCloth C = Drape(CopeCut, Phi, Z, Lerp(6.f, 0.6f, Ease(20, 190, Z)), 15.f, 52.f);
		const FCut K = Section(CopeCut, Z);
		P3 Q = C.P - Unit({std::cos(Phi) / K.A, std::sin(Phi) / K.B, 0}) * (In * Sat((1.f - std::fabs(S)) * 40.f));
		Q.X -= Ease(26, 2, Z) * Sat(-std::cos(Phi)) * 26.f;
		return FMesh::FSpot{Hunch(Q), (0.62f + 0.4f * C.Fold) * (In > 0 ? 0.4f : 1.f), 0.5f + 0.4f * C.Fold};
	};
	M.Sheet(120, 20, false, true, [&](float U, float V) { return Cope(U, V, 0.f); }, [](float U, float V)
	{
		const float E = std::min(U, 1.f - U) * 120.f; // columns from the front edge
		if (E < 1.f || (E > 5.f && E < 6.f)) { return EMat::Gold; }
		if (E < 5.f) { return static_cast<int>(V * 20) % 3 == 0 && E > 1.f && E < 5.f ? EMat::Gold : Band; }
		return V > 0.86f && V < 0.90f ? EMat::Gold : Soiled(U * 2.f, V, 2) ? Grime : Robe;
	});
	M.Sheet(120, 10, false, false, [&](float U, float V) { return Cope(U, V, 1.8f); }, [](float, float) { return Band; });
	// Clasp of the cope
	const P3 Clasp = Hunch({21.f, 0, 184.f});
	M.Tube({Clasp - P3{3, 0, 0}, Clasp, Clasp + P3{1.4f, 0, 0}, Clasp + P3{2.6f, 0, 0}}, {7.6f, 8.2f, 6.4f, 1.5f}, 8, EMat::Gold, 0.8f);
	M.Tube({Clasp + P3{1.6f, 0, 0}, Clasp + P3{4.2f, 0, 0}}, {2.8f, 1.2f}, 6, Band, 1.f);
	const auto Front = [&](float Y, float Z) { const FCut S = Section(AlbCut, Z); return Hunch(Alb(std::asin(std::min(std::max(Y / S.B, -0.9f), 0.9f)), Z).P).X; };
	Strip(M, 8.f, 12.f, 186.f, 52.f, 4.2f, Front, Band, 28);
	Strip(M, -8.f, -11.f, 186.f, 40.f, 4.2f, Front, Band, 28);
	PectoralCross(M, {Front(0, 150) + 3.f, 1.f, 146.f}, 15.f, Hunch({15, -9, 188}), Hunch({15, 9, 188}));
	Amice(M, Hunch({2.f, 0, 206.f}), 9.5f, 11.f, 4.6f, 3);
	Shoe(M, {14, 12, 0}, 0.15f); Shoe(M, {10, -13, 0}, -0.2f);
	const FFrame R = Hold(0, 1.f).At, L = Hold(0, -1.f).At;
	BellSleeve(M, {10, 20, 178}, {4, 55, 148}, R.O - Unit(R.X) * 4.f, 9.f, 12.f, 20.f, 3.f, Linen);
	BellSleeve(M, {10, -20, 178}, {16, -55, 146}, L.O - Unit(L.X) * 4.f, 9.f, 12.f, 18.f, 7.f, Linen);
}

inline void BuildCrozier(FMesh& M)
{
	const P3 Foot{55, 43, 0}; const float Y = 43;
	M.Tube({Foot, {54, Y, 60}, {53.5f, Y, 150}, {53, Y, 222}}, {1.0f, 1.7f, 1.7f, 1.7f}, 8, Throne, 0.8f);
	for (const float Z : {8.f, 95.f, 172.f}) { M.Lathe({54.f - Z * 0.004f, Y, Z}, {{1.8f, -2}, {2.7f, -1}, {2.7f, 1}, {1.8f, 2}}, 8, EMat::Gold, 0.6f); }
	M.Lathe({53, Y, 222}, {{1.8f, 0}, {3.0f, 2}, {2.2f, 4}, {5.2f, 9}, {5.6f, 12}, {5.0f, 15}, {2.4f, 20}, {3.2f, 22}, {2.0f, 24}}, 8, EMat::Gold, 0.7f);
	// The crook winds in on itself; thorns grow on its back
	std::vector<P3> Way{{53, Y, 244}, {53, Y, 256}}; std::vector<float> R{2.2f, 2.2f};
	const P3 C{53, Y - 15.f, 268};
	for (int K = 0; K <= 34; ++K)
	{
		const float T = K / 34.f, A = -0.15f + T * 2 * Pi * 1.55f, Rad = 15.5f * (1.f - 0.80f * T);
		const P3 Q = C + P3{0, std::cos(A) * Rad, std::sin(A) * Rad};
		Way.push_back(Q); R.push_back(Lerp(2.2f, 1.0f, T));
		if (K % 4 == 1 && T < 0.62f) { const P3 Out = Unit(Q - C); M.Tube({Q + Out, Q + Out * 4.f + P3{0, Out.Z * 1.2f, -Out.Y * 1.2f}, Q + Out * 6.f + P3{0, Out.Z * 3.5f, -Out.Y * 3.5f}}, {1.2f, 1.0f, 0.1f}, 4, EMat::Gold, 0.5f); }
	}
	M.Tube(Way, R, 7, EMat::Gold, 0.7f);
	M.Tube({Way.back() - P3{1.6f, 0, 0}, Way.back() + P3{1.6f, 0, 0}}, {2.6f, 2.6f}, 7, Band, 1.f);
}

// ---------------------------------------------------------------- 1: the one on the throne
inline void BuildSeated(FMesh& M)
{
	// One cloth from the neck over the lap to the floor: a side view (x, z) and a half width
	const std::vector<P3> Way{{9, 0, 178}, {17, 0, 168}, {23, 0, 150}, {23, 0, 124}, {24, 0, 102}, {38, 0, 90}, {55, 0, 89}, {69, 0, 84}, {76, 0, 66}, {78, 0, 42}, {81, 0, 17}};
	const std::vector<float> Wide{11, 27, 35, 34, 36, 40, 41, 42, 43, 44, 46}, Deep{11, 20, 26, 26, 22, 26, 34, 32, 26, 28, 30};
	const auto Cloth = [&](float U, float V, float Grow, float Low)
	{
		const float T = V * 10.f, S = U * 2 - 1, A = S * (0.6f + 0.4f * std::fabs(S)) * 1.75f; // finer in the middle
		const P3 C = Curve(Way, T), D = Unit(Curve(Way, std::min(T + 0.1f, 10.f)) - Curve(Way, std::max(T - 0.1f, 0.f)));
		const P3 N{-D.Z, 0, D.X}; // outwards: forward on the chest, up on the lap
		const float Y = std::sin(A) * (Curve(Wide, T) + Grow), Lap = Ease(4.2f, 6.f, T), K1 = (std::fabs(Y) - 20.f) / 12.f;
		const float Knee = Lap * (8.f * std::exp(-K1 * K1) - 7.f * std::exp(-Y * Y / 90.f)) * (T > 8.f ? Ease(11.f, 8.f, T) : 1.f);
		const float N1 = Noise({Y * 0.10f + 0.6f * Noise({T * 0.5f, 2, 2}), T * (T > 7.f ? 0.12f : 0.4f), 8.f});
		const float Hang = std::sin((std::fabs(Y) < 24.f ? 1.f : 0.6f) * T * 2.1f + Y * Y * 0.006f) * Ease(3.2f, 1.6f, T) * Ease(0.5f, 1.2f, T); // catenary folds on the chest
		const float Fold = std::min(std::max((1.f - 2.2f * std::fabs(N1)) * 0.8f * Ease(1.f, 4.f, T) + Hang * 0.5f, -1.f), 1.f);
		P3 Q = C + N * ((std::cos(A) - 1.f) * Curve(Deep, T) + Knee + Fold * Lerp(1.f, 3.4f, Ease(3, 9, T)) + Grow);
		Q.Y += Y;
		if (V > 0.97f) { Q.Z += Low * (0.3f + Hem(Y * 0.05f, 31.f) / 14.f); }
		return FMesh::FSpot{{Q.X, Q.Y, std::max(Q.Z, 1.f)}, 0.66f + 0.38f * Fold, 0.5f + 0.4f * Fold};
	};
	M.Sheet(60, 46, false, true, [&](float U, float V) { return Cloth(U, V * 0.90f, 0.f, 0.f); }, [&](float U, float V)
	{
		const FMesh::FSpot Q = Cloth(U, V * 0.90f, 0.f, 0.f);
		const float A = std::fabs(Q.P.Y), T = V * 9.f, Bar = std::fabs(T - 2.35f); // a wide cross from the neck to the hem
		if (V > 0.965f) { return EMat::Gold; }
		if (T < 4.6f && A < 9.f && Noise({U * 60.f, T * 0.35f, 4.f}) > 0.05f + 0.10f * T) { return Grime; } // it ran out of his mouth
		if (Soiled(U, 0.35f + V * 0.6f, 9)) { return Grime; }
		if (A < 5.2f || (Bar < 0.30f && A < 26.f)) { const int I = static_cast<int>(V * 46.f), H = static_cast<int>(U * 60.f); return I % 5 == 2 && H % 4 != 1 ? EMat::Gold : Linen; }
		if (A < 7.6f || (Bar < 0.44f && A < 28.f)) { return EMat::Gold; }
		return Robe;
	});
	M.Sheet(48, 12, false, true, [&](float U, float V) { return Cloth(U, 0.70f + 0.30f * V, -2.6f, 6.f); }, [](float U, float V) { return Soiled(U, V, 3) ? Grime : Linen; });
	PectoralCross(M, {31.f, 0, 128.f}, 17.f, {20, -13, 165}, {20, 13, 165});
	Amice(M, {5.f, 0, 177.f}, 9.5f, 11.f, 4.8f, 6);
	Shoe(M, {72, 19, 7}, 0.2f); Shoe(M, {72, -19, 7}, -0.2f);
	for (const float S : {-1.f, 1.f})
	{
		const FFrame H = Hold(1, S).At;
		BellSleeve(M, {4, 12 * S, 152}, {-6, 49 * S, 128}, H.O - Unit(H.X) * 4.f, 10.f, 11.f, 14.f, 11.f + S, Linen);
	}
}

inline void BuildThrone(FMesh& M)
{
	const auto Block = [&](P3 A, P3 B, float Tone) { const P3 C = (A + B) * 0.5f; Beam(M, {C.X, C.Y, A.Z}, {C.X, C.Y, B.Z}, {1, 0, 0}, (B.X - A.X) * 0.5f, (B.Y - A.Y) * 0.5f, Throne, Tone); };
	Block({-52, -72, 0}, {112, 72, 7}, 0.3f);
	Block({-40, -46, 7}, {44, 46, 74}, 0.4f);
	// The back: a pointed window of black oak
	const auto Top = [](float S) { return 236.f + 106.f * std::pow(std::max(0.f, 1.f - std::fabs(S)), 0.68f); };
	const auto Back = [&](float U, float V, float X) { const float S = U * 2 - 1; return FMesh::FSpot{{X, S * 47.f, Lerp(7.f, Top(S), V)}, 0.8f, 0.45f + 0.3f * Noise({S * 9.f, V * 2.f, X})}; };
	M.Sheet(24, 12, false, false, [&](float U, float V) { return Back(U, V, -38.f); }, [](float, float) { return Throne; });
	M.Sheet(24, 12, false, true, [&](float U, float V) { return Back(U, V, -50.f); }, [](float, float) { return Throne; });
	M.Sheet(24, 1, false, false, [&](float U, float V) { return Back(U, 1.f, V > 0.5f ? -50.f : -38.f); }, [](float, float) { return EMat::Gold; });
	for (const float K : {1.f, 0.72f}) // mouldings follow the arch
	{
		std::vector<P3> Way; std::vector<float> R;
		for (int I = 0; I <= 24; ++I) { const float S = (I / 24.f) * 2 - 1; Way.push_back({-37.f, S * 45.f * K, 236.f * (0.7f + 0.3f * K) + (Top(S) - 240.f) * K}); R.push_back(K == 1.f ? 2.6f : 1.7f); }
		Way.insert(Way.begin(), {-37.f, -45.f * K, 80.f}); Way.push_back({-37.f, 45.f * K, 80.f}); R.push_back(R[0]); R.push_back(R[0]);
		M.Tube(Way, R, 5, K == 1.f ? Throne : EMat::Gold, 0.9f);
	}
	for (int K = 0; K < 3; ++K) // a rose of three rings under the point
	{
		const P3 C = K == 0 ? P3{-37, 0, 297} : P3{-37, K == 1 ? 13.f : -13.f, 274};
		std::vector<P3> Way; std::vector<float> R;
		for (int I = 0; I <= 12; ++I) { const float A = I * 2 * Pi / 12; Way.push_back(C + P3{0, std::cos(A) * 9.5f, std::sin(A) * 9.5f}); R.push_back(1.5f); }
		M.Tube(Way, R, 4, EMat::Gold, 0.6f);
		M.Tube({C - P3{2, 0, 0}, C + P3{0.8f, 0, 0}}, {8.6f, 8.6f}, 10, EMat::Dark, 0.f);
	}
	for (const float S : {-1.f, 1.f})
	{
		// Corner towers with spires and leaves of iron
		Beam(M, {-44, 54 * S, 0}, {-44, 54 * S, 262}, {1, 0, 0}, 7.5f, 7.5f, Throne, 0.6f);
		Beam(M, {-44, 54 * S, 256}, {-44, 54 * S, 264}, {1, 0, 0}, 9.5f, 9.5f, Throne, 0.9f);
		Beam(M, {-44, 54 * S, 264}, {-44, 54 * S, 322}, {1, 0, 0}, 7.f, 7.f, Throne, 0.7f, 0.06f);
		for (int K = 0; K < 4; ++K) { for (const float A : {0.f, 1.f, 2.f, 3.f}) { const P3 D{std::cos((A + 0.5f) * Pi / 2), std::sin((A + 0.5f) * Pi / 2), 0}; const float R = 8.4f * (1.f - K * 0.23f); const P3 Q = P3{-44, 54 * S, 268.f + K * 13.f} + D * R; M.Tube({Q - D * 1.5f, Q + D * 2.5f + P3{0, 0, 1.5f}, Q + D * 3.2f + P3{0, 0, 5.f}}, {1.4f, 1.2f, 0.1f}, 4, EMat::Gold, 0.5f); } }
		for (int K = 0; K < 6; ++K) { const float U = 0.10f + K * 0.145f, Sy = S * (1.f - U); const P3 Q{-44, Sy * 47.f, Top(Sy)}; M.Tube({Q - P3{0, 0, 1}, Q + P3{0, S * 3.5f, 4.f}, Q + P3{0, S * 7.f, 5.f}, Q + P3{0, S * 8.f, 9.f}}, {2.f, 1.8f, 1.6f, 0.2f}, 4, Throne, 0.8f); }
		// Arms, their panels and posts
		Beam(M, {-38, 50 * S, 105}, {48, 50 * S, 105}, {0, 1, 0}, 6.5f, 4.f, Throne, 0.8f);
		Beam(M, {-38, 50 * S, 54}, {40, 50 * S, 54}, {0, 1, 0}, 2.5f, 47.f, Throne, 0.35f);
		Beam(M, {42, 50 * S, 0}, {42, 50 * S, 102}, {1, 0, 0}, 5.5f, 5.5f, Throne, 0.6f);
		for (const float X : {-18.f, 2.f, 22.f}) { M.Tube({{X - 8, 53.2f * S, 20}, {X - 8, 53.2f * S, 70}, {X - 4.5f, 53.2f * S, 82}, {X, 53.2f * S, 90}, {X + 4.5f, 53.2f * S, 82}, {X + 8, 53.2f * S, 70}, {X + 8, 53.2f * S, 20}}, {1, 1, 1, 1, 1, 1, 1}, 4, EMat::Gold, 0.4f); }
	}
	M.Tube({{-44, 0, 338}, {-44, 0, 344}, {-44, 0, 352}}, {2.4f, 3.6f, 0.3f}, 6, EMat::Gold, 0.8f);
}

// ---------------------------------------------------------------- 2: the one who hangs in the air
constexpr FCut ShroudCut[] = {{216, 4, 8, 9}, {206, 2, 13, 22}, {180, 1, 15, 22}, {140, 0, 14, 18}, {90, -3, 15, 19}, {40, -8, 13, 17}, {15, -10, 10, 13}};

inline void BuildHanging(FMesh& M)
{
	// Linen that ends in rags: there is nobody in it below the waist
	const auto Rag = [](float Phi) { const float C = std::fabs(Noise({Phi * 4.2f, 3.f, 6.f})); return 26.f + 30.f * std::fabs(Noise({Phi * 2.1f, 1.f, 2.f})) + 72.f * std::pow(Sat(1.f - C * 4.5f), 1.3f); };
	const auto Shroud = [&](float U, float V, float In)
	{
		const float Phi = U * 2 * Pi, Z = Lerp(214.f, Rag(std::sin(Phi) * 1.7f + std::cos(Phi) * 2.3f), V);
		const FCloth C = Drape(ShroudCut, Phi, Z, Lerp(3.6f, 0.6f, Ease(40, 190, Z)), 13.f, 71.f);
		const float L = std::max(std::hypot(C.P.X, C.P.Y), 1.f);
		return FMesh::FSpot{{C.P.X * (1.f - In / L), C.P.Y * (1.f - In / L), Z}, (0.66f + 0.36f * C.Fold) * (In > 0 ? 0.3f : 1.f), 0.5f + 0.4f * C.Fold};
	};
	M.Sheet(84, 18, true, true, [&](float U, float V) { return Shroud(U, V, 0.f); }, [](float U, float V) { return Soiled(U, V, 4) ? Grime : Linen; });
	M.Sheet(84, 9, true, true, [&](float U, float V) { return Shroud(U, V, 1.2f); }, [](float, float) { return Band; });
	FDice Dice{91};
	for (int K = 0; K < 16; ++K) // loose strips
	{
		const float A = K * 2.4f, R = Dice.In(5.f, 14.f), Z = Dice.In(70.f, 100.f), L = Dice.In(45.f, 78.f), W = Dice.In(1.2f, 3.0f), B = Dice.In(-6.f, 6.f);
		const P3 Q{-4.f + R * std::cos(A), R * 1.2f * std::sin(A), Z};
		M.Tube({Q, Q + P3{B * 0.3f, -B * 0.2f, -L * 0.35f}, Q + P3{-B * 0.2f - 2.f, B * 0.4f, -L * 0.7f}, Q + P3{B * 0.4f - 5.f, B * 0.2f, -L}}, {W, W * 1.2f, W, 0.2f}, 4, K % 4 == 0 ? Band : Linen, Dice.In(0, 1), 0.4f, 1.f, 0.25f, {1, 0, 0});
	}
	// The chasuble: down the chest and the back, and out along both arms like wings
	float Crease = 4.2f;
	const auto Wing = [&](float U, float V, float In)
	{
		const float S0 = U * 2 * Pi, Phi = S0 - 0.16f * std::sin(4.f * S0), Cp = std::cos(Phi), Sp = std::sin(Phi), Out = std::pow(std::fabs(Sp), 2.6f), S = Sp < 0 ? -1.f : 1.f;
		const float Tear = 1.f - 0.30f * std::pow(Sat(1.f - std::fabs(Noise({Phi * 5.3f, 4.f, 8.f})) * 5.5f), 1.4f) - 0.10f * std::fabs(Noise({Phi * 3.f, 7.f, 1.f}));
		const float T = V * Tear;
		const P3 Down{2.f + Cp * Lerp(9.f, 24.f, std::pow(T, 0.45f)), Sp * Lerp(10.f, 46.f, std::pow(T, 0.6f)), 219.f - 128.f * std::pow(T, 1.05f) - 6.f * Ease(0, 0.15f, T)};
		const float Arm = Sat(T / 0.55f), Fall = Sat((T - 0.55f) / 0.45f);
		const P3 Side{4.f + 12.f * Arm * Arm + Cp * Lerp(9.f, 13.f, T), S * (10.f + 76.f * Arm + 5.f * Fall), 219.f - 9.f * Ease(0, 0.5f, Arm) + 6.f * Arm * Arm - 84.f * Fall};
		const float N1 = Noise({Phi * 4.5f, T * 0.8f, 12.f}), Fold = std::min(std::max((1.f - 2.2f * std::fabs(N1)) * 0.8f + 0.3f * Noise({Phi * 11.f, T * 1.2f, 3.f}), -1.f), 1.f);
		P3 Q = Lerp(Down, Side, Out);
		Q = Q + Unit({Cp, Sp * 0.5f, 0.25f}) * (Fold * Crease * Ease(0.05f, 0.7f, T) * (0.35f + 0.65f * Ease(0.15f, 0.5f, std::fabs(Sp))) - In);
		return FMesh::FSpot{Q, (0.64f + 0.4f * Fold) * (In > 0 ? 0.35f : 1.f), 0.5f + 0.4f * Fold};
	};
	M.Sheet(112, 24, true, true, [&](float U, float V) { return Wing(U, V, 0.f); }, [&](float U, float V)
	{
		if (V > 0.95f) { return EMat::Gold; }
		if (V > 0.9f && Soiled(U * 5.f, V, 5)) { return Grime; }
		const float A = std::min(std::fabs(U - 0.5f), std::min(U, 1.f - U)) * 112.f; // columns from the middle of the chest and of the back
		const int Row = static_cast<int>(V * 24.f);
		if (Soiled(U * 4.f, 0.25f + V * 0.7f, 6)) { return Grime; }
		return A < 3.f ? (Row % 4 == 1 && A < 2.f ? EMat::Gold : Linen) : A < 4.f ? EMat::Gold : Robe;
	});
	M.Sheet(112, 11, true, false, [&](float U, float V) { return Wing(U, V, 1.6f); }, [](float, float) { return Band; });
	Crease = 0.f;
	std::vector<P3> Chest; // where the cloth is, for the bands sewn on it
	for (int I = 0; I <= 60; ++I) { for (int K = 0; K <= 60; ++K) { const float U = (I - 30) / 200.f; Chest.push_back(Wing(U - std::floor(U), K / 80.f, 0.f).P); } }
	const auto Front = [&](float Y, float Z)
	{
		float X = 0.f, Sum = 1e-4f;
		for (const P3& P : Chest) { const float D = (P.Y - Y) * (P.Y - Y) + (P.Z - Z) * (P.Z - Z), W = 1.f / (1.f + D * D * 0.02f); X += P.X * W; Sum += W; }
		return X / Sum + 3.4f;
	};
	for (const float S : {-1.f, 1.f}) { Strip(M, 26.f * S, 5.f * S, 205.f, 158.f, 4.6f, Front, Linen, 14); }
	PectoralCross(M, {31.f, 0, 158.f}, 16.f, {15, -11, 209}, {15, 11, 209});
	Amice(M, {4.f, 0, 220.f}, 9.5f, 11.f, 4.6f, 9);
	for (const float S : {-1.f, 1.f})
	{
		FFrame H = Hold(2, S).At;
		H.O.Z -= Aloft;
		BellSleeve(M, {0, 24 * S, 196}, {3, 70 * S, 200}, H.O - Unit(H.X) * 6.f + P3{0, -4.f * S, 0}, 8.f, 11.f, 30.f, 21.f + S, Linen);
	}
}

// ---------------------------------------------------------------- all together
inline P3 Pivot(int Kind, EPiece Piece) { return Piece == EPiece::Head ? Neck(Kind) : P3{}; }

/** Points are measured from Pivot(). The hanging one has no Still part. */
inline FMesh Build(int Kind, EPiece Piece)
{
	FMesh M;
	if (Piece == EPiece::Head)
	{
		BuildFace(M, Kind);
		static constexpr float Down[3] = {0.24f, 0.10f, 0.30f}, Tip[3] = {0.10f, -0.13f, 0.05f}, Size = 1.2f;
		FFrame F;
		F.X = {std::cos(Down[Kind]), 0, -std::sin(Down[Kind])};
		F.Y = Unit(P3{0, std::cos(Tip[Kind]), std::sin(Tip[Kind])});
		F.Z = Unit(Cross(F.X, F.Y)); F.Y = Cross(F.Z, F.X);
		F.X = F.X * Size; F.Y = F.Y * Size; F.Z = F.Z * Size;
		F.O = Neck(Kind) + P3{Kind == 0 ? 15.f : 12.f, 0, Kind == 0 ? 22.f : 25.f};
		F.Apply(M, 0, 0);
	}
	else if (Piece == EPiece::Body) { if (Kind == 0) { BuildStanding(M); } else if (Kind == 1) { BuildSeated(M); } else { BuildHanging(M); for (P3& P : M.P) { P.Z += Aloft; } } }
	else if (Kind == 0) { BuildCrozier(M); }
	else if (Kind == 1) { BuildThrone(M); }
	const P3 O = Pivot(Kind, Piece);
	for (P3& P : M.P) { P = P - O; }
	M.Finish();
	return M;
}
} // namespace ash::bishop
