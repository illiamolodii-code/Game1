// The hell under the world: shape of the caves, bones and where things stand. Pure C++, metres, tested by Tests/.
//
// AUTHORED: the maw in the meadow, the shaft, three rooms, two tunnels, the giant skull. Edit the numbers in namespace hell.
// PROCEDURAL (seeded): folds of the flesh, mouths, scars, sprouts, arms, faces, blisters, spikes, cocoons, heaps of skulls.
//
// The caves are one distance field: Air(P) < 0 where there is air. Net() turns it into triangles ("surface nets").
#pragma once

#include "AshWorldCore.h"

#include <array>

namespace ash
{
inline V3 operator+(V3 A, V3 B) { return {A.X + B.X, A.Y + B.Y, A.Z + B.Z}; }
inline V3 operator-(V3 A, V3 B) { return {A.X - B.X, A.Y - B.Y, A.Z - B.Z}; }
inline V3 operator*(V3 A, float S) { return {A.X * S, A.Y * S, A.Z * S}; }
inline float Dot(V3 A, V3 B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
inline V3 Cross(V3 A, V3 B) { return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X}; }
inline float Len(V3 A) { return std::sqrt(Dot(A, A)); }
inline V3 Unit(V3 A) { const float L = Len(A); return L > 1e-6f ? A * (1.f / L) : V3{0, 0, 1}; }
inline float SMin(float A, float B, float K) { const float H = std::max(K - std::fabs(A - B), 0.f) / K; return std::min(A, B) - H * H * K * 0.25f; }
inline float SMax(float A, float B, float K) { return -SMin(-A, -B, K); }

inline float Noise3(V3 P, uint32_t Seed) // -1..1
{
	const float FX = std::floor(P.X), FY = std::floor(P.Y), FZ = std::floor(P.Z);
	const int32_t X = static_cast<int32_t>(FX), Y = static_cast<int32_t>(FY), Z = static_cast<int32_t>(FZ);
	const float TX = Smooth(P.X - FX), TY = Smooth(P.Y - FY), TZ = Smooth(P.Z - FZ);
	float S[2];
	for (int K = 0; K < 2; ++K)
	{
		const uint32_t L = Seed + static_cast<uint32_t>(Z + K) * 7919u;
		S[K] = Mix(Mix(Hash01(X, Y, L), Hash01(X + 1, Y, L), TX), Mix(Hash01(X, Y + 1, L), Hash01(X + 1, Y + 1, L), TX), TY);
	}
	return Mix(S[0], S[1], TZ) * 2.f - 1.f;
}

/** Plain triangles. Clockwise seen from outside, as Unreal's procedural meshes want them. */
struct FHellMesh
{
	std::vector<V3> P, N;
	std::vector<float> Ao, Tone;
	std::vector<float> Zone, Free;       // Zone: kind of tissue, -1 = as the place says (FHell::Zone). Free: 1 = sways, 0 = grown to the wall
	float PenZone = -1.f, PenFree = 0.f; // given to new vertices
	std::vector<int32_t> I;

	int32_t Vert(V3 Pos, V3 Nrm, float InAo, float InTone)
	{
		P.push_back(Pos); N.push_back(Nrm); Ao.push_back(InAo); Tone.push_back(InTone); Zone.push_back(PenZone); Free.push_back(PenFree);
		return static_cast<int32_t>(P.size()) - 1;
	}
	void Tri(int32_t A, int32_t B, int32_t C)
	{
		const V3 F = Cross(P[B] - P[A], P[C] - P[A]);
		if (Dot(F, F) < 1e-10f) { return; }
		if (Dot(F, N[A] + N[B] + N[C]) > 0) { std::swap(B, C); }
		I.push_back(A); I.push_back(B); I.push_back(C);
	}
	/** A bent, tapering tube: ribs, fangs, spikes, veins, cocoons. */
	void Tube(const std::vector<V3>& Path, const std::vector<float>& R, int Sides, float InTone)
	{
		const int Num = static_cast<int>(Path.size());
		V3 Side = Unit(Cross(Unit(Path[1] - Path[0]), std::fabs(Unit(Path[1] - Path[0]).Z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0}));
		const int32_t Base = static_cast<int32_t>(P.size());
		for (int K = 0; K < Num; ++K)
		{
			const V3 Dir = Unit(Path[std::min(K + 1, Num - 1)] - Path[std::max(K - 1, 0)]);
			Side = Unit(Side - Dir * Dot(Side, Dir));
			const V3 Up = Cross(Dir, Side);
			for (int S = 0; S < Sides; ++S)
			{
				const float A = 6.28319f * S / Sides;
				const V3 Out = Side * std::cos(A) + Up * std::sin(A);
				Vert(Path[K] + Out * R[K], Out, Mix(0.45f, 1.f, Smooth(K * 3.f / Num)), InTone);
			}
		}
		for (int K = 0; K + 1 < Num; ++K)
		{
			for (int S = 0; S < Sides; ++S)
			{
				const int32_t A = Base + K * Sides + S, B = Base + K * Sides + (S + 1) % Sides;
				Tri(A, B, A + Sides); Tri(B, B + Sides, A + Sides);
			}
		}
	}
};

/** Surface nets over NX x NY x NZ cells. Neighbouring blocks meet without seams. Normals point to where F < 0 when bInside. */
template <typename FField, typename FKeep>
void Net(const FField& F, V3 Low, int NX, int NY, int NZ, float Cell, bool bInside, uint32_t Seed, FHellMesh& Out, const FKeep& Keep)
{
	const int SX = NX + 2, SY = NY + 2, SZ = NZ + 2; // samples from -1 to N
	std::vector<float> D(static_cast<size_t>(SX) * SY * SZ);
	const auto At = [&](int X, int Y, int Z) { return static_cast<size_t>((Z + 1) * SY + Y + 1) * SX + X + 1; };
	const auto Pos = [&](float X, float Y, float Z) { return V3{Low.X + X * Cell, Low.Y + Y * Cell, Low.Z + Z * Cell}; };
	bool bNeg = false, bPos = false;
	for (int Z = -1; Z <= NZ; ++Z) { for (int Y = -1; Y <= NY; ++Y) { for (int X = -1; X <= NX; ++X)
	{
		const float V = F(Pos(static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z)));
		D[At(X, Y, Z)] = V;
		(V < 0 ? bNeg : bPos) = true;
	} } }
	if (!bNeg || !bPos) { return; }

	std::vector<int32_t> Id(D.size(), -1);
	for (int Z = -1; Z < NZ; ++Z) { for (int Y = -1; Y < NY; ++Y) { for (int X = -1; X < NX; ++X)
	{
		V3 Sum; int Num = 0;
		for (int E = 0; E < 12; ++E) // edges of the cell: axis E / 4, corner bits E % 4
		{
			const int Ax = E / 4, B1 = E & 1, B2 = (E >> 1) & 1;
			const int X0 = Ax == 0 ? 0 : B1, Y0 = Ax == 1 ? 0 : Ax == 0 ? B1 : B2, Z0 = Ax == 2 ? 0 : B2;
			const int X1 = X0 + (Ax == 0), Y1 = Y0 + (Ax == 1), Z1 = Z0 + (Ax == 2);
			const float A = D[At(X + X0, Y + Y0, Z + Z0)], B = D[At(X + X1, Y + Y1, Z + Z1)];
			if ((A < 0) == (B < 0)) { continue; }
			const float T = A / (A - B);
			Sum = Sum + V3{X + Mix(static_cast<float>(X0), static_cast<float>(X1), T), Y + Mix(static_cast<float>(Y0), static_cast<float>(Y1), T), Z + Mix(static_cast<float>(Z0), static_cast<float>(Z1), T)};
			++Num;
		}
		if (!Num) { continue; }
		const V3 Q = Pos(Sum.X / Num, Sum.Y / Num, Sum.Z / Num);
		const float Eps = Cell * 0.5f;
		V3 G = Unit({F(Q + V3{Eps, 0, 0}) - F(Q - V3{Eps, 0, 0}), F(Q + V3{0, Eps, 0}) - F(Q - V3{0, Eps, 0}), F(Q + V3{0, 0, Eps}) - F(Q - V3{0, 0, Eps})});
		if (bInside) { G = G * -1.f; }
		const float Open = std::fabs(F(Q + G * (Cell * 2.5f))) / (Cell * 2.5f); // tight folds are dark
		Id[At(X, Y, Z)] = Out.Vert(Q, G, 0.3f + 0.7f * Clamp01(Open), 0.5f + 0.5f * Noise3(Q * (0.35f / Cell), Seed));
	} } }
	for (int Z = 0; Z < NZ; ++Z) { for (int Y = 0; Y < NY; ++Y) { for (int X = 0; X < NX; ++X)
	{
		const float A = D[At(X, Y, Z)];
		for (int Ax = 0; Ax < 3; ++Ax)
		{
			const float B = D[At(X + (Ax == 0), Y + (Ax == 1), Z + (Ax == 2))];
			if ((A < 0) == (B < 0)) { continue; }
			const int UX = Ax == 1 ? 1 : 0, UY = Ax == 2 ? 1 : 0, UZ = Ax == 0 ? 1 : 0; // the two other axes
			const int WX = Ax == 2 ? 1 : 0, WY = Ax == 0 ? 1 : 0, WZ = Ax == 1 ? 1 : 0;
			const int32_t V0 = Id[At(X, Y, Z)], V1 = Id[At(X - UX, Y - UY, Z - UZ)], V2 = Id[At(X - UX - WX, Y - UY - WY, Z - UZ - WZ)], V3I = Id[At(X - WX, Y - WY, Z - WZ)];
			if (V0 < 0 || V1 < 0 || V2 < 0 || V3I < 0 || !Keep(Out.P[V0])) { continue; }
			Out.Tri(V0, V1, V2); Out.Tri(V0, V2, V3I);
		}
	} } }
}

namespace hell
{
	inline constexpr float Deep = -110.f;       // height of the first floor
	inline constexpr float ShaftR = 5.5f;
	inline constexpr float HoleR = 10.f;        // terrain cells closer than this are cut out
	inline constexpr float LipR = 16.f;         // the flesh around the maw ends here, under the grass
	// Everything below is measured from the foot of the shaft
	struct FRoom { V3 C; V3 R; float Pool; float PoolR; };         // C.Z is the floor; the pool is a dish in it
	struct FTunnel { V3 A, B; float R; };                          // A.Z and B.Z are the floor
	inline constexpr FRoom Hall{{0, 0, 0}, {21, 19, 17}, 1.2f, 11.f};
	inline constexpr FRoom Nave{{122, 10, -8}, {47, 40, 40}, 1.6f, 33.f};
	inline constexpr FRoom Altar{{164, -104, 3}, {23, 21, 20}, 0.f, 1.f};
	inline constexpr FTunnel Ribs{{12, 0, 0}, {78, 7, -8}, 7.f};
	inline constexpr FTunnel Throat{{133, -24, -8}, {158, -90, 3}, 5.5f};
	inline constexpr float HallBlood = -0.35f, NaveBlood = -8.45f;
	inline constexpr V3 SkullP{133.5f, -25.f, -8.6f};              // the exit of the nave leads through its mouth
	inline constexpr V3 HeartP{122, 10, 11};
	inline constexpr V3 Columns[] = {{98, 28, 0}, {106, -14, 0}, {146, 32, 0}, {152, 0, 0}, {124, 41, 0}};
	inline constexpr V3 ExitP{170, -112, 3};
	inline constexpr V3 ShrineP{11, 0, 0};
	/** The way through, checked by the tests. */
	inline constexpr V3 Way[] = {{0, 0, 0}, {12, 0, 0}, {45, 3.5f, -4}, {80, 7, -8}, {112, -4, -8}, {128, -10, -8}, {133.5f, -25, -8}, {145.5f, -57, -2.5f}, {158, -90, 3}, {170, -112, 3}};
}

struct FBent { V3 P; V3 Dir; float Size = 1; float Turn = 0; }; // a thing on a wall or on the floor

struct FHell
{
	uint32_t Seed;
	V3 O; // foot of the shaft in the world
	explicit FHell(uint32_t InSeed = 1337) : Seed(InSeed), O{Maw.P.X, Maw.P.Y, hell::Deep} {}

	static float Mound(float R) { return Maw.H - 0.7f + 2.1f * Smooth((hell::LipR - R) / 7.f); } // height of the flesh lip

	/** Q from the foot of the shaft. Negative in the air. */
	float AirLocal(V3 Q) const
	{
		using namespace hell;
		float D = 1e9f, Wsum = 0, Fsum = 0;
		const auto Add = [&](float Shell, float Floor, float K)
		{
			const float E = SMax(Shell, Floor - Q.Z, 1.5f);
			D = SMin(D, E, K);
			const float W = std::exp(-std::max(E, -6.f) * 0.5f);
			Wsum += W; Fsum += W * Floor;
		};
		for (const FRoom* R : {&Hall, &Nave, &Altar})
		{
			const V3 L{(Q.X - R->C.X) / R->R.X, (Q.Y - R->C.Y) / R->R.Y, (Q.Z - R->C.Z - 2.f) / R->R.Z};
			const float Mid = std::hypot(Q.X - R->C.X, Q.Y - R->C.Y);
			Add((Len(L) - 1.f) * std::min({R->R.X, R->R.Y, R->R.Z}), R->C.Z - R->Pool * Smooth((R->PoolR - Mid) / 5.f), 5.f);
		}
		for (const FTunnel* U : {&Ribs, &Throat})
		{
			const float Up = U->R * 0.55f;
			const V3 A = U->A + V3{0, 0, Up}, B = U->B + V3{0, 0, Up}, AB = B - A;
			const float T = Clamp01(Dot(Q - A, AB) / Dot(AB, AB));
			Add(Len(Q - (A + AB * T)) - U->R, Mix(U->A.Z, U->B.Z, T), 3.f);
		}
		const float R2 = std::hypot(Q.X, Q.Y), Top = Maw.H - Deep;
		if (Q.Z > 8.f && Q.Z < Top + 30.f) // the shaft: a gullet with swallowing rings, wider at the bottom
		{
			const float Ring = 0.55f * std::sin(Q.Z * 1.15f + std::sin(Q.Z * 0.31f) * 2.f);
			D = SMin(D, std::max(R2 - ShaftR - Ring * Smooth((Top - 3.f - Q.Z) / 6.f), 8.f - Q.Z), 4.f);
			if (Q.Z > Top - 12.f) { D = SMin(D, Mound(R2) - Deep - Q.Z, 2.2f); }
		}
		for (const V3& C : Columns)
		{
			if (Q.Z > 45.f) { break; }
			const float Z = (Q.Z - 9.f) / 17.f; // thin in the middle, spread at both ends
			D = SMax(D, (1.7f + 2.9f * Z * Z - std::hypot(Q.X - C.X, Q.Y - C.Y)) * 0.8f, 3.f);
		}
		if (std::fabs(D) > 4.f) { return D; }

		// Folds and sinews on walls and ceilings, only soft swells underfoot
		const float Floor = Wsum > 1e-6f ? Fsum / Wsum : -1e9f;
		const float Wall = Q.Z > Top - 14.f ? 0.25f : 0.16f + 0.84f * Smooth((Q.Z - Floor - 0.6f) / 3.f);
		const float Lump = Noise3(Q * 0.115f, Seed + 11) * 1.5f + Noise3(Q * 0.27f, Seed + 12) * 0.75f;
		const float Cord = 1.f - std::fabs(Noise3({Q.X * 0.34f, Q.Y * 0.34f, Q.Z * 0.10f}, Seed + 13)); // long hanging strands
		const float Z = Zone(Q);
		const float Belly = Clamp01(1.f - std::fabs(Z - 0.5f) * 4.f), Rot = Smooth((Z - 0.7f) * 4.f);
		const float Rugae = std::sin(Q.Z * 1.25f + Lump * 2.2f + std::sin(Q.X * 0.21f) * 1.5f);            // the hall is a stomach
		const float Pit = Smooth((Noise3(Q * 0.36f, Seed + 14) - 0.05f) * 3.f);                              // the altar is eaten away
		return D + Wall * (Lump * 0.8f + (Cord * Cord * Cord - 0.4f) * 1.1f * (1.f - Rot) + Belly * 0.55f * Rugae - Rot * 1.3f * Pit);
	}
	/** What the flesh is like at Q: 0 = raw and red, 0.5 = sallow fat, 1 = bruised and rotting. */
	static float Zone(V3 Q)
	{
		const float X = Smooth((Q.X - 60.f) / 30.f), Y = Smooth((-Q.Y - 26.f) / 50.f);
		return Mix(Mix(0.5f, 0.f, X), 1.f, Q.Z > 45.f ? 0.f : Y);
	}
	float Air(V3 P) const { return AirLocal(P - O); }

	/** Walks from an airy point until it meets flesh. False when nothing is met. */
	bool Hit(V3 From, V3 Dir, float Reach, V3& Out) const
	{
		for (float T = 0; T < Reach; )
		{
			const V3 Q = From + Dir * T;
			const float D = AirLocal(Q);
			if (D > -0.03f) { Out = Q; return T > 0; }
			T += std::max(0.05f, -D * 0.45f);
		}
		return false;
	}
	V3 Inward(V3 Q) const // from the wall into the air
	{
		const float E = 0.5f;
		return Unit({AirLocal(Q - V3{E, 0, 0}) - AirLocal(Q + V3{E, 0, 0}), AirLocal(Q - V3{0, E, 0}) - AirLocal(Q + V3{0, E, 0}), AirLocal(Q - V3{0, 0, E}) - AirLocal(Q + V3{0, 0, E})});
	}

	/** The walls, in pieces of about 26 m: Emit(mesh) in world metres. */
	template <typename FEmit> void Walls(const FEmit& Emit) const
	{
		constexpr float Cell = 1.f, Block = Cell * 16;
		const float Top = Maw.H - hell::Deep;
		const auto Field = [this](V3 Q) { return AirLocal(Q); };
		const auto Keep = [&](V3 Q) { return Q.Z < Top - 6.f || std::hypot(Q.X, Q.Y) < hell::LipR; };
		for (int CZ = -1; CZ < 6; ++CZ) { for (int CY = -6; CY < 3; ++CY) { for (int CX = -2; CX < 9; ++CX)
		{
			FHellMesh Out;
			for (int K = 0; K < 8; ++K)
			{
				const V3 Low{(CX * 2 + (K & 1)) * Block, (CY * 2 + ((K >> 1) & 1)) * Block, (CZ * 2 + (K >> 2)) * Block};
				const V3 Mid = Low + V3{Block, Block, Block} * 0.5f;
				if (Mid.Z > 55.f && std::hypot(Mid.X, Mid.Y) > hell::LipR + Block * 0.75f) { continue; }
				if (Low.Z > Top + 6.f || std::fabs(AirLocal(Mid)) > Block * 1.5f + 3.f) { continue; }
				Net(Field, Low, 16, 16, 16, Cell, true, Seed, Out, Keep);
			}
			if (!Out.I.empty()) { Shift(Out); Emit(Out); }
		} } }
	}
	void Shift(FHellMesh& M) const { for (V3& P : M.P) { P = P + O; } }

	/** Unit skull looking along +X, chin on z = 0, 18 high. The mouth is a gate 6 wide. Negative inside the bone. */
	static float Skull(V3 P)
	{
		P.Y = std::fabs(P.Y);
		const auto Ball = [&](V3 C, V3 R) { const V3 L{(P.X - C.X) / R.X, (P.Y - C.Y) / R.Y, (P.Z - C.Z) / R.Z}; return (Len(L) - 1.f) * std::min({R.X, R.Y, R.Z}); };
		const auto Box = [&](V3 C, V3 H, float R)
		{
			const V3 E{std::fabs(P.X - C.X) - H.X + R, std::fabs(P.Y - C.Y) - H.Y + R, std::fabs(P.Z - C.Z) - H.Z + R};
			return Len({std::max(E.X, 0.f), std::max(E.Y, 0.f), std::max(E.Z, 0.f)}) + std::min(std::max({E.X, E.Y, E.Z}), 0.f) - R;
		};
		float D = Ball({-1.5f, 0, 11.5f}, {8.2f, 6.9f, 6.6f});
		D = SMin(D, Box({3.2f, 0, 6.2f}, {3.6f, 4.0f, 4.0f}, 1.5f), 2.f);          // face
		D = SMin(D, Box({2.2f, 4.0f, 2.8f}, {3.6f, 1.1f, 3.4f}, 0.8f), 1.2f);      // jaw, both sides
		D = SMin(D, Ball({5.0f, 4.2f, 7.6f}, {2.2f, 1.6f, 1.3f}), 1.2f);           // cheekbones
		D = SMin(D, Ball({5.6f, 2.4f, 12.0f}, {1.6f, 2.8f, 0.9f}), 1.2f);          // brows
		D = SMax(D, -Ball({6.4f, 2.45f, 9.7f}, {3.4f, 1.75f, 1.75f}), 0.6f);       // eye sockets
		D = SMax(D, -Ball({7.4f, 0.55f, 7.2f}, {1.8f, 0.65f, 1.2f}), 0.4f);        // nose
		D = SMax(D, -Box({0, 0, 1.6f}, {30.f, 3.0f, 3.5f}, 1.2f), 0.5f);           // mouth, all the way through
		for (float Y : {0.42f, 1.26f, 2.1f, 2.85f}) { D = SMin(D, Box({6.2f - Y * Y * 0.12f, Y, 5.0f - Y * 0.05f}, {0.4f, 0.36f, 0.95f}, 0.25f), 0.15f); }
		return D;
	}
	/** A heart with its stumps of vessels, about 9 high around the origin. */
	static float Heart(V3 P)
	{
		const auto Ball = [&](V3 C, V3 R) { const V3 L{(P.X - C.X) / R.X, (P.Y - C.Y) / R.Y, (P.Z - C.Z) / R.Z}; return (Len(L) - 1.f) * std::min({R.X, R.Y, R.Z}); };
		const auto Rod = [&](V3 A, V3 B, float R) { const V3 AB = B - A; return Len(P - (A + AB * Clamp01(Dot(P - A, AB) / Dot(AB, AB)))) - R; };
		float D = SMin(Ball({0, 0, 0}, {2.7f, 3.0f, 3.4f}), Ball({0.4f, 0.8f, -2.6f}, {1.7f, 1.8f, 2.3f}), 2.2f);
		D = SMin(D, Ball({-0.4f, -2.0f, 1.9f}, {1.7f, 1.6f, 1.6f}), 1.f);
		D = SMin(D, Ball({-0.2f, 2.0f, 2.0f}, {1.5f, 1.5f, 1.5f}), 1.f);
		D = SMin(D, Rod({0, 0.2f, 2}, {0.3f, 1.2f, 5.4f}, 0.85f), 0.8f);
		D = SMin(D, Rod({0.2f, -0.6f, 2}, {-0.6f, -1.7f, 5.2f}, 0.6f), 0.8f);
		D = SMin(D, Rod({-0.4f, 2.2f, 2.4f}, {-0.6f, 3.8f, 4.2f}, 0.45f), 0.6f);
		const float Vein = 1.f - std::fabs(Noise3(P * 0.75f, 5));
		return D - 0.28f * Vein * Vein * Vein * Vein;
	}

	/** Everything made of bone that the player bumps into, room by room so that it can be culled. */
	std::array<FHellMesh, 4> Bones() const
	{
		using namespace hell;
		std::array<FHellMesh, 4> Out; // maw, ribs, nave, throat and altar
		FRand Rng(Seed * 13u + 7u);
		const auto Fang = [&](FHellMesh& M, V3 Root, V3 Dir, V3 Bend, float L, float R)
		{
			std::vector<V3> P; std::vector<float> W;
			for (int K = 0; K <= 7; ++K)
			{
				const float T = K / 7.f;
				P.push_back(Root + Dir * (L * T) + Bend * (L * T * T));
				W.push_back(R * std::pow(1.f - T * 0.97f, 0.75f));
			}
			M.Tube(P, W, 8, Rng.In(0.2f, 1.f));
		};
		// The maw: long fangs that lean over the hole, a broken outer row that leans away
		const float Top = Maw.H - Deep;
		for (int I = 0; I < 15; ++I)
		{
			const float A = I * 6.28319f / 15 + Rng.In(-0.06f, 0.06f), R = 8.6f;
			const V3 In{-std::cos(A), -std::sin(A), 0};
			Fang(Out[0], {R * -In.X, R * -In.Y, Mound(R) - Deep - 1.2f}, Unit(In * -0.12f + V3{0, 0, 1}), In * 0.42f, Rng.In(5.2f, 8.4f), Rng.In(0.55f, 0.8f));
			const float B = A + 0.21f, R3 = Rng.In(11.f, 13.f);
			const V3 Off{std::cos(B), std::sin(B), 0};
			Fang(Out[0], {R3 * Off.X, R3 * Off.Y, Mound(R3) - Deep - 0.8f}, Unit(Off * 0.3f + V3{0, 0, 1}), Off * 0.25f, Rng.In(1.6f, 3.4f), Rng.In(0.25f, 0.45f));
		}
		for (int K = 0; K < 5; ++K) // more teeth down the gullet; they stay near the wall
		{
			const float Z = Top - 16.f - K * 17.f;
			for (int I = 0; I < 11; ++I)
			{
				const float A = I * 6.28319f / 11 + K * 0.5f;
				const V3 In{-std::cos(A), -std::sin(A), 0};
				Fang(Out[0], {-In.X * (ShaftR + 0.9f), -In.Y * (ShaftR + 0.9f), Z}, Unit(In + V3{0, 0, 0.5f}), V3{0, 0, -0.55f}, 2.5f, 0.32f);
			}
		}
		// A chest to walk through
		const V3 RA = Ribs.A + V3{0, 0, Ribs.R * 0.55f}, RD = Ribs.B - Ribs.A;
		const V3 Fwd = Unit(RD), Right = Unit(Cross(Fwd, {0, 0, 1})), Up = Cross(Right, Fwd);
		std::vector<V3> Spine; std::vector<float> SpineR;
		const int NumRibs = 17;
		for (int I = 0; I < NumRibs; ++I)
		{
			const V3 C = RA + RD * (0.12f + 0.80f * I / (NumRibs - 1));
			for (float S : {-1.f, 1.f})
			{
				std::vector<V3> P; std::vector<float> W;
				for (int K = 0; K <= 12; ++K)
				{
					const float T = K / 12.f, A = Mix(1.45f, -0.75f, T), R = 5.9f + 0.35f * std::sin(T * 3.14f);
					P.push_back(C + Right * (S * R * std::cos(A)) + Up * (R * std::sin(A)) - Fwd * (1.6f * T * T));
					W.push_back(Mix(0.42f, 0.24f, T));
				}
				if (Hash01(I, S > 0, Seed + 40) < 0.13f) { P.resize(8); W.resize(8); W.back() = 0.05f; } // snapped off
				Out[1].Tube(P, W, 8, Rng.In(0.2f, 1.f));
			}
			for (int K = 0; K < 3; ++K) { Spine.push_back(C + Up * 6.0f + Fwd * (K * 0.9f - 0.9f)); SpineR.push_back(K == 1 ? 0.95f : 0.5f); }
			Fang(Out[1], C + Up * 5.7f, Up * -1.f, Fwd * 0.3f, 1.3f, 0.35f);
		}
		Out[1].Tube(Spine, SpineR, 8, 0.6f);
		// Spikes that grow out of floors and ceilings, never on the way
		const auto Clear = [&](V3 Q) { float Best = 1e9f, T; for (size_t K = 0; K + 1 < std::size(Way); ++K) { Best = std::min(Best, SegDist({Q.X, Q.Y}, {Way[K].X, Way[K].Y}, {Way[K + 1].X, Way[K + 1].Y}, T)); } return Best; };
		const auto Spikes = [&](FHellMesh& M, const FRoom& R, int Num)
		{
			for (int I = 0; I < Num; ++I)
			{
				const float A = Rng.In(0, 6.28f), K = std::sqrt(Rng.In(0.25f, 0.85f));
				const V3 From{R.C.X + R.R.X * K * std::cos(A), R.C.Y + R.R.Y * K * std::sin(A), R.C.Z + 6.f};
				const bool bUp = I % 3 != 0; // two of three hang from above
				V3 Q;
				if (AirLocal(From) > -1.f || (!bUp && Clear(From) < 5.f) || !Hit(From, {0, 0, bUp ? 1.f : -1.f}, 60.f, Q)) { continue; }
				const V3 Lean{Rng.In(-0.3f, 0.3f), Rng.In(-0.3f, 0.3f), 0};
				const V3 Dir = Unit(Lean + V3{0, 0, bUp ? -1.f : 1.f});
				Fang(M, Q - Dir * 0.8f, Dir, Lean * 0.6f, bUp ? Rng.In(2.5f, 8.f) : Rng.In(2.f, 6.f), Rng.In(0.3f, 0.75f));
			}
		};
		Spikes(Out[1], Hall, 34); Spikes(Out[2], Nave, 90); Spikes(Out[3], Altar, 34);
		// Rings of teeth in the throat: from the walls and above, the floor stays free
		const V3 TA = Throat.A + V3{0, 0, Throat.R * 0.55f}, TD = Throat.B - Throat.A, TF = Unit(TD), TR = Unit(Cross(TF, {0, 0, 1})), TU = Cross(TR, TF);
		for (float K : {0.42f, 0.58f, 0.74f, 0.90f})
		{
			for (int I = 0; I < 11; ++I)
			{
				const float A = Mix(-0.45f, 3.59f, I / 10.f);
				const V3 Off = TR * std::cos(A) + TU * std::sin(A);
				Fang(Out[3], TA + TD * K + Off * (Throat.R + 0.6f), Off * -1.f, TF * -0.35f, Rng.In(2.0f, 3.2f), 0.4f);
			}
		}
		for (FHellMesh& M : Out) { Shift(M); }
		return Out;
	}

	/** Veins that hold the heart, cocoons on cords: the same flesh as the walls. */
	FHellMesh Sinews() const
	{
		using namespace hell;
		FHellMesh Out;
		FRand Rng(Seed * 17u + 5u);
		for (int I = 0; I < 13; ++I) // from the heart to the ceiling and the walls
		{
			const float A = I * 0.4833f * 1.0f + Rng.In(-0.15f, 0.15f);
			const V3 Dir = Unit({std::cos(A), std::sin(A), I % 3 == 0 ? 1.6f : Rng.In(0.1f, 0.8f)});
			V3 End;
			const V3 From = HeartP + V3{0, 0, 2.f} + Dir * 1.5f;
			if (!Hit(From, Dir, 90.f, End)) { continue; }
			End = End + Dir * 1.5f;
			std::vector<V3> P; std::vector<float> W;
			const float Sag = Rng.In(1.f, 6.f), R = Rng.In(0.18f, 0.5f);
			for (int K = 0; K <= 14; ++K)
			{
				const float T = K / 14.f;
				P.push_back(From + (End - From) * T - V3{0, 0, Sag * 4.f * T * (1.f - T)});
				W.push_back(R * (0.7f + 1.3f * std::pow(std::fabs(T * 2.f - 1.f), 4.f)) * Rng.In(0.85f, 1.2f));
			}
			Out.Tube(P, W, 7, Rng.Next());
		}
		for (const FRoom* Rm : {&Hall, &Nave, &Nave, &Nave, &Altar})
		{
			for (int I = 0; I < 7; ++I)
			{
				const float A = Rng.In(0, 6.28f), K = std::sqrt(Rng.In(0.1f, 0.7f));
				const V3 From{Rm->C.X + Rm->R.X * K * std::cos(A), Rm->C.Y + Rm->R.Y * K * std::sin(A), Rm->C.Z + 7.f};
				V3 Q;
				if (AirLocal(From) > -2.f || std::hypot(From.X - HeartP.X, From.Y - HeartP.Y) < 8.f || (Rm == &Hall && K < 0.45f) || !Hit(From, {0, 0, 1}, 60.f, Q)) { continue; }
				const float Room = Q.Z - From.Z, Cord = Room * Rng.In(0.15f, 0.75f), Fat = Rng.In(0.55f, 1.1f);
				std::vector<V3> P; std::vector<float> W;
				for (int N = 0; N <= 6; ++N) { P.push_back(Q + V3{0, 0, 0.8f - (Cord + 0.8f) * N / 6.f}); W.push_back(N == 0 ? 0.5f : 0.09f); }
				for (int N = 1; N <= 8; ++N) // the sac: something the size of a person hangs in it
				{
					const float T = N / 8.f;
					P.push_back(Q - V3{0, 0, Cord + T * Fat * 3.4f});
					W.push_back(std::max(0.03f, Fat * std::sin(3.14159f * std::pow(T, 0.8f)) * (0.85f + 0.2f * std::sin(T * 13.f + I))));
				}
				Out.Tube(P, W, 9, Rng.Next());
			}
		}
		Shift(Out);
		return Out;
	}

	/** Distance from the way through, in plan. */
	static float FromWay(V3 Q)
	{
		float Best = 1e9f, T;
		for (size_t K = 0; K + 1 < std::size(hell::Way); ++K) { Best = std::min(Best, SegDist({Q.X, Q.Y}, {hell::Way[K].X, hell::Way[K].Y}, {hell::Way[K + 1].X, hell::Way[K + 1].Y}, T)); }
		return Best;
	}
	/** A line drawn on the wall as seen from C: Turn = angles in radians, Up = height of the look. */
	std::vector<FBent> Trace(V3 C, float From, float To, float Up, float Wave, int Num) const
	{
		std::vector<FBent> Out;
		for (int K = 0; K < Num; ++K)
		{
			const float T = K / (Num - 1.f), A = Mix(From, To, T);
			V3 Q;
			if (!Hit(C, Unit({std::cos(A), std::sin(A), Up + Wave * std::sin(T * 9.f + From * 3.f)}), 70.f, Q)) { break; }
			if (!Out.empty() && Len(Q - Out.back().P) > 3.5f) { break; } // the wall turned away
			Out.push_back({Q, Inward(Q)});
		}
		return Out;
	}

	/** Grins of human teeth as long as a cart, and stitched scars. Gum and Scar are flesh, Teeth are bone. World metres. */
	void Grins(FHellMesh& Flesh, FHellMesh& Teeth) const
	{
		using namespace hell;
		FRand Rng(Seed * 29u + 1u);
		const struct { V3 C; float A0, A1, Up; } At[] = {
			{Hall.C + V3{0, 0, 4}, 0.75f, 1.75f, 0.10f}, {Hall.C + V3{0, 0, 4}, 2.9f, 3.9f, 0.16f}, {Hall.C + V3{0, 0, 5}, -1.9f, -0.9f, 0.05f},
			{Nave.C + V3{0, 0, 6}, 0.35f, 0.85f, 0.10f}, {Nave.C + V3{0, 0, 6}, 1.75f, 2.25f, 0.04f}, {Nave.C + V3{0, 0, 8}, -2.6f, -2.1f, 0.12f}, {Nave.C + V3{0, 0, 6}, -0.75f, -0.35f, 0.06f},
			{Altar.C + V3{0, 0, 5}, -0.9f, 0.15f, 0.12f}, {Altar.C + V3{0, 0, 5}, 2.7f, 3.7f, 0.10f}};
		for (const auto& G : At)
		{
			const std::vector<FBent> L = Trace(G.C, G.A0, G.A1, G.Up, 0.03f, 25);
			if (L.size() < 8) { continue; }
			const float Big = Rng.In(0.8f, 1.15f);
			std::vector<V3> P[2]; std::vector<float> W;
			const int Num = static_cast<int>(L.size());
			for (int K = 0; K < Num; ++K)
			{
				const float T = K / (Num - 1.f), Gape = Big * (0.25f + 1.05f * std::sin(T * 3.14159f)) * 0.95f;
				const V3 Up = Unit(V3{0, 0, 1} - L[K].Dir * L[K].Dir.Z);
				for (int S = 0; S < 2; ++S) { P[S].push_back(L[K].P + L[K].Dir * 0.25f + Up * ((S ? -1.f : 1.f) * Gape)); }
				W.push_back(Big * (0.18f + 0.42f * std::sin(T * 3.14159f)));
			}
			Flesh.PenZone = 0.12f;
			for (int S = 0; S < 2; ++S) { Flesh.Tube(P[S], W, 8, 0.9f); }
			Flesh.PenZone = -1.f;
			for (int S = 0; S < 2; ++S) // the teeth, crooked, some missing
			{
				float Done = 0.45f * S;
				for (int K = 1; K + 1 < Num; ++K)
				{
					Done += Len(P[S][K] - P[S][K - 1]);
					const float Wide = Big * 0.62f;
					if (Done < Wide) { continue; }
					Done = 0;
					if (Rng.Next() < 0.12f) { continue; }
					const V3 Other = P[1 - S][K], To = Unit(Other - P[S][K] + V3{Rng.In(-.15f, .15f), Rng.In(-.15f, .15f), 0});
					const float Long = Len(Other - P[S][K]) * Rng.In(0.42f, 0.55f), R = Wide * 0.5f;
					const V3 Root = P[S][K] + L[K].Dir * 0.12f;
					Teeth.Tube({Root, Root + To * (Long * 0.35f), Root + To * (Long * 0.75f), Root + To * (Long * 0.95f), Root + To * Long}, {R * .72f, R * .92f, R, R * .78f, R * .2f}, 8, Rng.In(0.35f, 1.f));
				}
			}
		}
		// Scars: two swollen lips with a seam between them, sewn with cord
		const V3 Rooms[] = {Hall.C + V3{0, 0, 7}, Nave.C + V3{0, 0, 12}, Nave.C + V3{0, 0, 9}, Altar.C + V3{0, 0, 8}};
		for (int I = 0; I < 26; ++I)
		{
			const float A = I * 1.7f + Rng.In(-.4f, .4f), Span = Rng.In(0.4f, 0.9f);
			const std::vector<FBent> L = Trace(Rooms[I % 4], A, A + Span, Rng.In(-0.05f, 0.75f), 0.10f, 30);
			const int Num = static_cast<int>(L.size());
			if (Num < 8) { continue; }
			std::vector<V3> P[2]; std::vector<float> W;
			const float Fat = Rng.In(0.16f, 0.34f);
			for (int K = 0; K < Num; ++K)
			{
				const V3 Along = Unit(L[std::min(K + 1, Num - 1)].P - L[std::max(K - 1, 0)].P), Side = Unit(Cross(Along, L[K].Dir));
				const float T = K / (Num - 1.f), R = Fat * (0.25f + std::sin(T * 3.14159f)) * Rng.In(0.85f, 1.2f);
				for (int S = 0; S < 2; ++S) { P[S].push_back(L[K].P + L[K].Dir * (R * 0.3f) + Side * ((S ? -1.f : 1.f) * R * 0.95f)); }
				W.push_back(R);
				if (K % 2 == 1 && K + 2 < Num)
				{
					const V3 X = Side * (R * 2.6f), Lift = L[K].Dir * (R * 1.5f), Skew = Along * (R * Rng.In(-.8f, .8f));
					Flesh.PenZone = 0.95f;
					Flesh.Tube({L[K].P - X - Skew - Lift * .2f, L[K].P - X * .6f - Skew * .5f + Lift, L[K].P + Lift * 1.1f, L[K].P + X * .6f + Skew * .5f + Lift, L[K].P + X + Skew - Lift * .2f}, {.05f, .05f, .055f, .05f, .05f}, 5, 0.f);
				}
			}
			Flesh.PenZone = 0.38f;
			for (int S = 0; S < 2; ++S) { Flesh.Tube(P[S], W, 7, 1.f); }
			Flesh.PenZone = -1.f;
		}
		// Sprouts as tall as trees: bent stalks that branch and end in buds
		for (int I = 0, Made = 0; I < 120 && Made < 20; ++I)
		{
			const FRoom& R = I % 5 < 2 ? Nave : I % 5 < 4 ? Altar : Hall;
			const float A = Rng.In(0, 6.28f), K = Rng.In(0.4f, 0.85f);
			const V3 From{R.C.X + R.R.X * K * std::cos(A), R.C.Y + R.R.Y * K * std::sin(A), R.C.Z + 5.f};
			V3 Q;
			if (FromWay(From) < 5.f || AirLocal(From) > -1.5f || !Hit(From, {0, 0, -1}, 12.f, Q)) { continue; }
			++Made;
			const float Tall = Rng.In(2.5f, 6.5f);
			const auto Grow = [&](const auto& Self, V3 At, V3 Dir, float L, float W, int Depth) -> void
			{
				std::vector<V3> P{At}; std::vector<float> Rr{W};
				V3 D = Dir;
				for (int N = 1; N <= 7; ++N)
				{
					D = Unit(D + V3{Rng.In(-.35f, .35f), Rng.In(-.35f, .35f), Depth == 0 ? 0.15f : -0.12f});
					P.push_back(P.back() + D * (L / 7.f));
					Rr.push_back(W * (1.f - 0.075f * N) * (N % 2 ? 1.12f : 0.9f));
					if (Depth < 2 && N > 2 && Rng.Next() < 0.55f) { Self(Self, P.back(), Unit(D + V3{Rng.In(-1, 1), Rng.In(-1, 1), Rng.In(-.2f, .6f)}), L * Rng.In(.35f, .6f), W * .5f, Depth + 1); }
				}
				const float B = W * Rng.In(1.5f, 2.6f);
				for (float T : {.25f, .6f, .9f, 1.f}) { P.push_back(P[7] + D * (B * 2.2f * T)); Rr.push_back(std::max(.01f, B * std::sin(T * 3.1f + .02f))); }
				Flesh.Tube(P, Rr, 7, Rng.Next());
			};
			Grow(Grow, Q - V3{0, 0, .4f}, {0, 0, 1}, Tall, Tall * .075f, 0);
		}
		Shift(Flesh); Shift(Teeth);
	}

	enum class EGrowth { Mouth, Tendril, Arm, Face, Blister };
	/** Things that live on the walls: P on the surface, Dir into the room. World metres. */
	std::vector<FBent> Grown(EGrowth Kind) const
	{
		using namespace hell;
		std::vector<FBent> Out;
		FRand Rng(Seed * 31u + 100u * static_cast<uint32_t>(Kind) + 3u);
		struct FFrom { V3 C; int Num; float Low, High; }; // Low..High: how steep the look is
		const V3 T0 = Throat.A + V3{0, 0, 3}, TD = Throat.B - Throat.A, R0 = Ribs.A + V3{0, 0, 3}, RD = Ribs.B - Ribs.A;
		std::vector<FFrom> From;
		float Small = 1, Large = 1, Gap = 0; int Clump = 1; float Spread = 0;
		switch (Kind)
		{
		case EGrowth::Mouth:
			From = {{Hall.C + V3{0, 0, 6}, 5, -.1f, .6f}, {Nave.C + V3{-14, 0, 9}, 5, -.05f, .5f}, {Nave.C + V3{16, 4, 9}, 5, -.05f, .5f}, {Altar.C + V3{0, 0, 7}, 4, -.05f, .5f}};
			Small = .8f; Large = 2.3f; Gap = 2.f; break;
		case EGrowth::Tendril:
			From = {{Hall.C + V3{0, 0, 5}, 34, -.9f, .5f}, {Nave.C + V3{-18, 0, 7}, 26, -.6f, .4f}, {Nave.C + V3{18, 0, 7}, 26, -.6f, .4f}, {Altar.C + V3{0, 0, 5}, 30, -.8f, .6f}, {T0 + TD * .35f, 9, -1, 1}, {R0 + RD * .5f, 9, -1, .6f}};
			Small = .5f; Large = 2.2f; Clump = 9; Spread = .16f; break;
		case EGrowth::Arm:
			From = {{R0 + RD * .25f, 9, -.3f, .8f}, {R0 + RD * .45f, 11, -.3f, .8f}, {R0 + RD * .65f, 12, -.3f, .8f}, {T0 + TD * .25f, 14, -.3f, 1.f}, {T0 + TD * .5f, 16, -.3f, 1.f}, {T0 + TD * .82f, 16, -.3f, 1.f}, {Altar.C + V3{0, 0, 4}, 26, -.2f, .4f}};
			Small = 1.f; Large = 1.7f; Clump = 2; Spread = .12f; break;
		case EGrowth::Face:
			From = {{Altar.C + V3{0, 0, 6}, 11, -.1f, .7f}, {T0 + TD * .4f, 4, .0f, .8f}, {T0 + TD * .7f, 4, .0f, .8f}, {Nave.C + V3{0, -8, 9}, 8, -.05f, .6f}, {Hall.C + V3{0, 0, 7}, 4, .1f, .8f}};
			Small = 1.f; Large = 2.6f; Gap = 1.2f; break;
		case EGrowth::Blister:
			From = {{Hall.C + V3{0, 0, 6}, 16, -.6f, 1.f}, {Altar.C + V3{0, 0, 6}, 13, -.6f, 1.f}, {Nave.C + V3{10, 0, 9}, 9, -.4f, .6f}, {T0 + TD * .6f, 5, -.6f, 1.f}};
			Small = .16f; Large = .75f; Clump = 7; Spread = .13f; break;
		}
		for (const FFrom& F : From)
		{
			for (int I = 0, Made = 0; I < F.Num * 8 && Made < F.Num; ++I)
			{
				const float A = Rng.In(0, 6.28319f), Up = Rng.In(F.Low, F.High), Big = Mix(Small, Large, std::pow(Rng.Next(), 1.6f));
				bool bAny = false;
				for (int N = 0; N < Clump; ++N)
				{
					const float R = Spread * std::sqrt(static_cast<float>(N)), B = N * 2.39996f;
					V3 Q;
					if (!Hit(F.C, Unit({std::cos(A + R * std::cos(B)), std::sin(A + R * std::cos(B)), Up + R * std::sin(B)}), 60.f, Q)) { continue; }
					const float S = Big * (N == 0 ? 1.f : Rng.In(.45f, .95f));
					bool bFree = true;
					if (Kind == EGrowth::Mouth || Kind == EGrowth::Face) { bFree = Inward(Q).Z < .75f && FromWay(Q) > 2.f; }
					if (Gap > 0) { for (const FBent& E : Out) { bFree = bFree && Len(E.P - (Q + O)) > (E.Size + S) * Gap; } }
					if (!bFree) { continue; }
					Out.push_back({Q + O, Inward(Q), S, Rng.In(0, 360)});
					bAny = true;
				}
				Made += bAny;
			}
		}
		return Out;
	}

	// ---- shapes of the growths: they grow along +X from the wall at x = 0, one metre long or one metre in radius
	static FHellMesh Tendril()
	{
		FHellMesh M;
		std::vector<V3> P; std::vector<float> W;
		for (int K = 0; K <= 10; ++K)
		{
			const float T = K / 10.f;
			P.push_back({T * .95f - .08f, .20f * std::sin(T * 3.6f), .10f * std::sin(T * 5.f + 1.f)});
			W.push_back(K == 9 ? .042f : K == 10 ? .012f : .075f * (1.f - .8f * T) * (K % 2 ? 1.12f : .92f));
		}
		M.Tube(P, W, 6, .8f);
		for (size_t K = 0; K < M.P.size(); ++K) { M.Free[K] = Clamp01(M.P[K].X); }
		return M;
	}
	static FHellMesh Arm()
	{
		FHellMesh M;
		M.Tube({{-.15f, 0, -.05f}, {.05f, 0, 0}, {.22f, .01f, .03f}, {.42f, .01f, .03f}, {.58f, 0, 0}, {.66f, 0, -.01f}}, {.085f, .068f, .062f, .052f, .036f, .034f}, 8, .7f);
		M.Tube({{.63f, 0, -.01f}, {.68f, 0, -.01f}, {.74f, 0, 0}, {.79f, 0, .01f}}, {.03f, .048f, .055f, .03f}, 8, .8f);
		for (int F = 0; F < 5; ++F) // spread, hooked fingers
		{
			const float A = F == 4 ? 1.15f : -.42f + .26f * F, L = F == 4 ? .062f : .078f - .008f * std::fabs(F - 1.5f);
			const V3 Out{std::cos(A), std::sin(A), 0};
			const V3 R0 = F == 4 ? V3{.69f, .045f, -.01f} : V3{.78f, -.040f + .027f * F, .005f};
			const V3 A1 = R0 + Out * L + V3{0, 0, .012f}, A2 = A1 + Out * (L * .72f) - V3{0, 0, .022f}, A3 = A2 + Out * (L * .4f) - V3{0, 0, .045f};
			M.Tube({R0 - Out * .02f, R0, A1, A2, A3}, {.012f, .0145f, .0135f, .011f, .003f}, 5, .55f);
		}
		for (size_t K = 0; K < M.P.size(); ++K) { M.Free[K] = Clamp01(M.P[K].X); }
		return M;
	}
	/** A face that presses through the wall and screams. */
	static float Face(V3 P)
	{
		const float Side = std::fabs(P.Y);
		const auto Ball = [&](V3 C, V3 R) { const V3 L{(P.X - C.X) / R.X, (Side - C.Y) / R.Y, (P.Z - C.Z) / R.Z}; return (Len(L) - 1.f) * std::min({R.X, R.Y, R.Z}); };
		float D = Ball({.08f, 0, .12f}, {.70f, .62f, .85f});
		D = SMin(D, Ball({.25f, 0, -.55f}, {.44f, .40f, .48f}), .25f);             // the jaw hangs open
		D = SMin(D, Ball({.60f, .25f, .40f}, {.15f, .30f, .09f}), .12f);           // brows
		D = SMin(D, Ball({.60f, .33f, .02f}, {.14f, .15f, .10f}), .14f);           // cheekbones
		D = SMin(D, Ball({.80f, 0, .10f}, {.12f, .075f, .20f}), .10f);             // nose
		D = SMax(D, -Ball({.78f, .25f, .22f}, {.22f, .165f, .125f}), .08f);        // hollow eyes
		D = SMax(D, -Ball({.74f, 0, -.48f}, {.55f, .20f, .30f}), .09f);            // the scream
		D = SMin(D, Ball({-.12f, 0, -.1f}, {.24f, 1.25f, 1.55f}), .42f);           // skin pulled from the wall around it
		return D + .018f * std::sin(P.Z * 26.f + Side * 9.f);
	}
	/** Swollen lips and a gullet, radius 1; the teeth are separate and move. */
	static FHellMesh Lips()
	{
		FHellMesh M;
		const auto Ring = [&](float R, float X, float W, float Wrinkle, float Ao, float Zn)
		{
			std::vector<V3> P; std::vector<float> Rr;
			for (int K = 0; K <= 28; ++K) { const float A = K * 6.28319f / 28; P.push_back({X, R * std::cos(A), R * std::sin(A)}); Rr.push_back(W * (1.f + Wrinkle * ((K % 28) % 2 ? 1.f : -1.f))); }
			const size_t First = M.P.size();
			M.PenZone = Zn;
			M.Tube(P, Rr, 9, .8f);
			for (size_t V = First; V < M.P.size(); ++V) { M.Ao[V] = Ao; }
		};
		Ring(1.24f, -.05f, .26f, .10f, .9f, .05f); Ring(1.02f, .06f, .20f, .22f, 1.f, .22f); Ring(.86f, -.18f, .20f, .1f, .5f, 0.f); Ring(.66f, -.42f, .22f, .1f, .25f, 0.f);
		const int32_t C = M.Vert({-.5f, 0, 0}, {1, 0, 0}, 0, 0);
		for (int K = 0; K <= 16; ++K) { const float A = K * 6.28319f / 16; M.Vert({-.5f, .8f * std::cos(A), .8f * std::sin(A)}, {1, 0, 0}, 0, 0); }
		for (int K = 1; K <= 16; ++K) { M.Tri(C, C + K, C + K + 1); }
		return M;
	}
	/** A tooth along +X, one long. */
	static FHellMesh Tooth()
	{
		FHellMesh M;
		M.Tube({{-.1f, 0, 0}, {.15f, 0, 0}, {.45f, 0, .02f}, {.78f, 0, .08f}, {1.f, 0, .17f}}, {.13f, .16f, .125f, .06f, .006f}, 6, .8f);
		return M;
	}

	/** Heaps of skulls along the walls. Size 1 = a human skull. */
	std::vector<FBent> Heaps() const
	{
		using namespace hell;
		std::vector<FBent> Out;
		FRand Rng(Seed * 23u + 9u);
		for (const FRoom* R : {&Hall, &Nave, &Nave, &Altar})
		{
			for (int I = 0; I < 9; ++I)
			{
				const float A = Rng.In(0, 6.28f), K = Rng.In(0.66f, 0.86f);
				const V3 C{R->C.X + R->R.X * K * std::cos(A), R->C.Y + R->R.Y * K * std::sin(A), R->C.Z + 3.f};
				const int Num = 8 + static_cast<int>(Rng.Next() * 16);
				for (int N = 0; N < Num; ++N)
				{
					const float D = std::sqrt(static_cast<float>(N)) * 0.32f, B = N * 2.4f;
					V3 Q;
					const V3 At{C.X + D * std::cos(B), C.Y + D * std::sin(B), C.Z};
					if (AirLocal(At) > -0.5f || !Hit(At, {0, 0, -1}, 8.f, Q)) { continue; }
					const float Lift = std::max(0.f, 0.9f - D * 0.55f) * Rng.In(0.f, 1.f);
					Out.push_back({Q + O + V3{0, 0, Lift - 0.05f}, Unit({Rng.In(-1, 1), Rng.In(-1, 1), Rng.In(-0.4f, 0.6f)}), Rng.In(0.85f, 1.3f), Rng.In(-50, 50)});
				}
			}
		}
		return Out;
	}
};
} // namespace ash
