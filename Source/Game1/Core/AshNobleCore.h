// The undead nobleman: his whole figure as triangles. Pure C++, centimetres, he looks along +X, +Y is his right hand side, feet on z = 0.
//
// Skin (head, hands) is a distance field turned into triangles; cloth is a set of folded sheets; fur and hair are single locks.
// Everything is in Unreal's axes. Tri(A, B, C) faces the side where (B-A)x(C-A) points, as FAshMeshBuilder wants it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ash::noble
{
struct P3
{
	float X = 0, Y = 0, Z = 0;
	P3 operator+(P3 B) const { return {X + B.X, Y + B.Y, Z + B.Z}; }
	P3 operator-(P3 B) const { return {X - B.X, Y - B.Y, Z - B.Z}; }
	P3 operator*(float S) const { return {X * S, Y * S, Z * S}; }
};
inline float Dot(P3 A, P3 B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
inline P3 Cross(P3 A, P3 B) { return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X}; }
inline float Len(P3 A) { return std::sqrt(Dot(A, A)); }
inline P3 Unit(P3 A) { const float L = Len(A); return L > 1e-6f ? A * (1.f / L) : P3{0, 0, 1}; }
inline float Lerp(float A, float B, float T) { return A + (B - A) * T; }
inline P3 Lerp(P3 A, P3 B, float T) { return A + (B - A) * T; }
inline float Sat(float V) { return std::min(std::max(V, 0.f), 1.f); }
inline float Ease(float A, float B, float V) { const float T = Sat((V - A) / (B - A)); return T * T * (3.f - 2.f * T); }
constexpr float Pi = 3.14159265f;

inline float Rand(int X, int Y, int Z) // 0..1
{
	uint32_t N = static_cast<uint32_t>(X) * 73856093u ^ static_cast<uint32_t>(Y) * 19349663u ^ static_cast<uint32_t>(Z) * 83492791u;
	N = (N ^ (N >> 13)) * 1274126177u;
	N ^= N >> 16;
	return (N & 0xffffu) / 65535.f;
}
inline float Noise(P3 P) // -1..1
{
	const float FX = std::floor(P.X), FY = std::floor(P.Y), FZ = std::floor(P.Z);
	const int X = static_cast<int>(FX), Y = static_cast<int>(FY), Z = static_cast<int>(FZ);
	const auto Fade = [](float T) { return T * T * (3.f - 2.f * T); };
	const float U = Fade(P.X - FX), V = Fade(P.Y - FY), W = Fade(P.Z - FZ);
	float S[2];
	for (int K = 0; K < 2; ++K)
	{
		S[K] = Lerp(Lerp(Rand(X, Y, Z + K), Rand(X + 1, Y, Z + K), U), Lerp(Rand(X, Y + 1, Z + K), Rand(X + 1, Y + 1, Z + K), U), V);
	}
	return Lerp(S[0], S[1], W) * 2.f - 1.f;
}
struct FDice
{
	int Seed = 0, Count = 0;
	float In(float A, float B) { return A + (B - A) * Rand(Seed, ++Count, 77); }
};

enum class EMat : uint8_t
{
	Skin, Rot,        // waxy skin; its dark, spoiled places
	Dark,             // the inside of eye sockets, nostrils and mouth
	Coat, Zhupan, Crimson, Boot,
	Gold, Fur, Hair, Bone, Eye, Wax, Flame, Num
};
/** Separate meshes, so that head and hands can stir. Points are measured from Pivot(part). The stand carries the candles. */
enum class EPart : uint8_t { Body, Head, HandR, HandL, Stand, Num };

// ---------------------------------------------------------------- triangles
struct FMesh
{
	struct FTri { int V[3]; EMat Mat; };
	std::vector<P3> P, N; // a zero normal is worked out from the triangles by Finish()
	std::vector<float> Ao, Tone;
	std::vector<FTri> T;

	int Vert(P3 Pos, float InAo = 1.f, float InTone = 0.5f, P3 Nrm = {})
	{
		P.push_back(Pos); N.push_back(Nrm); Ao.push_back(InAo); Tone.push_back(InTone);
		return static_cast<int>(P.size()) - 1;
	}
	void Tri(int A, int B, int C, EMat M)
	{
		const P3 F = Cross(P[B] - P[A], P[C] - P[A]);
		if (Dot(F, F) > 1e-9f) { T.push_back({{A, B, C}, M}); }
	}
	void Quad(int A, int B, int C, int D, EMat M) // split along the shorter diagonal
	{
		const P3 D1 = P[A] - P[C], D2 = P[B] - P[D];
		if (Dot(D1, D1) <= Dot(D2, D2)) { Tri(A, B, C, M); Tri(A, C, D, M); }
		else { Tri(B, C, D, M); Tri(B, D, A, M); }
	}

	struct FSpot { P3 P; float Ao = 1.f, Tone = 0.5f; };
	/** A sheet of NU x NV cells. F(u, v) with u, v in 0..1. The front is where dP/du x dP/dv points, or the back of it with bFlip. */
	template <typename FShape, typename FPaint>
	void Sheet(int NU, int NV, bool bRound, bool bFlip, const FShape& F, const FPaint& Paint)
	{
		const int Base = static_cast<int>(P.size()), Row = bRound ? NU : NU + 1;
		for (int J = 0; J <= NV; ++J) { for (int I = 0; I < Row; ++I)
		{
			const FSpot S = F(static_cast<float>(I) / NU, static_cast<float>(J) / NV);
			Vert(S.P, Sat(S.Ao), Sat(S.Tone));
		} }
		for (int J = 0; J < NV; ++J) { for (int I = 0; I < NU; ++I)
		{
			const int A = Base + J * Row + I, B = Base + J * Row + (I + 1) % Row, C = B + Row, D = A + Row;
			const EMat M = Paint((I + 0.5f) / NU, (J + 0.5f) / NV);
			if (bFlip) { Quad(A, D, C, B, M); } else { Quad(A, B, C, D, M); }
		} }
	}

	/** A bar through the points with a radius at each; ends closed. Flat squeezes it along Up. */
	void Tube(const std::vector<P3>& Path, const std::vector<float>& R, int Sides, EMat M, float InTone = 0.5f, float Ao0 = 1.f, float Ao1 = 1.f, float Flat = 1.f, P3 Up = {0, 0, 1})
	{
		const int Num = static_cast<int>(Path.size()), Base = static_cast<int>(P.size());
		P3 Side{};
		for (int K = 0; K < Num; ++K)
		{
			const P3 D = Unit(Path[std::min(K + 1, Num - 1)] - Path[std::max(K - 1, 0)]);
			if (K == 0 || Flat != 1.f) { Side = Unit(Cross(D, std::fabs(Dot(D, Up)) < 0.95f ? Up : P3{Up.Z, Up.X, Up.Y})); }
			else { Side = Unit(Side - D * Dot(Side, D)); }
			const P3 V = Cross(D, Side);
			for (int S = 0; S < Sides; ++S)
			{
				const float A = 2.f * Pi * (S + 0.5f) / Sides;
				Vert(Path[K] + Side * (std::cos(A) * R[K]) + V * (std::sin(A) * R[K] * Flat), Lerp(Ao0, Ao1, K / (Num - 1.f)), InTone);
			}
		}
		for (int K = 0; K + 1 < Num; ++K) { for (int S = 0; S < Sides; ++S)
		{
			const int A = Base + K * Sides + S, B = Base + K * Sides + (S + 1) % Sides;
			Quad(A, B, B + Sides, A + Sides, M);
		} }
		for (int End = 0; End < 2; ++End)
		{
			const int K = End ? Num - 1 : 0, Ring = Base + K * Sides;
			if (R[K] < 0.06f) { continue; }
			const int Mid = Vert(Path[K], End ? Ao1 : Ao0, InTone);
			for (int S = 0; S < Sides; ++S) { const int A = Ring + S, B = Ring + (S + 1) % Sides; if (End) { Tri(A, B, Mid, M); } else { Tri(B, A, Mid, M); } }
		}
	}

	/** Turned around the vertical axis through C: pairs of radius and height, from the bottom up. */
	void Lathe(P3 C, const std::vector<std::pair<float, float>>& Shape, int Sides, EMat M, float InTone = 0.5f)
	{
		Sheet(Sides, static_cast<int>(Shape.size()) - 1, true, false, [&](float U, float V)
		{
			const auto& Q = Shape[static_cast<size_t>(std::lround(V * (Shape.size() - 1)))];
			return FSpot{C + P3{std::cos(U * 2 * Pi) * Q.first, std::sin(U * 2 * Pi) * Q.first, Q.second}, 1.f, InTone};
		}, [&](float, float) { return M; });
	}

	void Finish()
	{
		std::vector<int> New(P.size(), -1); // drop the points no triangle uses
		int Num = 0;
		for (const FTri& Q : T) { for (const int V : Q.V) { New[V] = 0; } }
		for (size_t I = 0; I < P.size(); ++I) { if (New[I] == 0) { P[Num] = P[I]; N[Num] = N[I]; Ao[Num] = Ao[I]; Tone[Num] = Tone[I]; New[I] = Num++; } }
		P.resize(Num); N.resize(Num); Ao.resize(Num); Tone.resize(Num);
		for (FTri& Q : T) { for (int& V : Q.V) { V = New[V]; } }
		std::vector<P3> Sum(P.size());
		for (const FTri& Q : T)
		{
			const P3 F = Cross(P[Q.V[1]] - P[Q.V[0]], P[Q.V[2]] - P[Q.V[0]]);
			for (const int V : Q.V) { Sum[V] = Sum[V] + F; }
		}
		for (size_t I = 0; I < P.size(); ++I) { if (Dot(N[I], N[I]) < 0.5f) { N[I] = Unit(Sum[I]); } }
	}
};

/** Axes may be mirrored: a left hand is a right hand in a mirrored frame. */
struct FFrame
{
	P3 O, X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
	P3 To(P3 Q) const { return O + X * Q.X + Y * Q.Y + Z * Q.Z; }
	P3 Dir(P3 Q) const { return X * Q.X + Y * Q.Y + Z * Q.Z; }
	bool Mirrored() const { return Dot(Cross(X, Y), Z) < 0; }
	void Apply(FMesh& M, size_t FromVert, size_t FromTri) const
	{
		for (size_t I = FromVert; I < M.P.size(); ++I) { M.P[I] = To(M.P[I]); M.N[I] = Dot(M.N[I], M.N[I]) > 0.5f ? Unit(Dir(M.N[I])) : P3{}; }
		if (Mirrored()) { for (size_t I = FromTri; I < M.T.size(); ++I) { std::swap(M.T[I].V[1], M.T[I].V[2]); } }
	}
};

/** Surface nets over a box: the skin where F = 0, solid where F < 0. */
template <typename FField, typename FPaint>
void Net(const FField& F, P3 Low, P3 High, float Cell, float Flat, FMesh& Out, const FPaint& Paint)
{
	constexpr int Step = 4; // far from the skin only every fourth sample is taken
	const auto Cells = [&](float A, float B) { return (static_cast<int>((B - A) / Cell) / Step + 1) * Step; };
	const int NX = Cells(Low.X, High.X), NY = Cells(Low.Y, High.Y), NZ = Cells(Low.Z, High.Z), SX = NX + 1, SY = NY + 1, SZ = NZ + 1;
	const auto Id = [&](int X, int Y, int Z) { return static_cast<size_t>(Z * SY + Y) * SX + X; };
	const auto Pos = [&](float X, float Y, float Z) { return P3{Low.X + X * Cell, Low.Y + Y * Cell, Low.Z + Z * Cell}; };
	std::vector<float> D(static_cast<size_t>(SX) * SY * SZ, 1e9f);
	std::vector<uint8_t> Live(static_cast<size_t>(NX / Step) * (NY / Step) * (NZ / Step), 0);
	const auto Sample = [&](int X, int Y, int Z) { float& V = D[Id(X, Y, Z)]; if (V == 1e9f) { V = F(Pos(static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z))); } return V; };
	for (int Z = 0; Z < NZ; Z += Step) { for (int Y = 0; Y < NY; Y += Step) { for (int X = 0; X < NX; X += Step)
	{
		const float Mid = F(Pos(X + Step * 0.5f, Y + Step * 0.5f, Z + Step * 0.5f));
		if (std::fabs(Mid) > Cell * Step * 1.5f) { continue; }
		Live[(static_cast<size_t>(Z / Step) * (NY / Step) + Y / Step) * (NX / Step) + X / Step] = 1;
		for (int K = 0; K <= Step; ++K) { for (int J = 0; J <= Step; ++J) { for (int I = 0; I <= Step; ++I) { Sample(X + I, Y + J, Z + K); } } }
	} } }
	std::vector<int> Own(D.size(), -1);
	const auto IsLive = [&](int X, int Y, int Z) { return Live[(static_cast<size_t>(Z / Step) * (NY / Step) + Y / Step) * (NX / Step) + X / Step] != 0; };
	for (int Z = 0; Z < NZ; ++Z) { for (int Y = 0; Y < NY; ++Y) { for (int X = 0; X < NX; ++X)
	{
		if (!IsLive(X, Y, Z)) { continue; }
		P3 Sum; int Num = 0;
		for (int E = 0; E < 12; ++E)
		{
			const int Ax = E / 4, B1 = E & 1, B2 = (E >> 1) & 1;
			const int X0 = Ax == 0 ? 0 : B1, Y0 = Ax == 1 ? 0 : Ax == 0 ? B1 : B2, Z0 = Ax == 2 ? 0 : B2;
			const int X1 = X0 + (Ax == 0), Y1 = Y0 + (Ax == 1), Z1 = Z0 + (Ax == 2);
			const float A = D[Id(X + X0, Y + Y0, Z + Z0)], B = D[Id(X + X1, Y + Y1, Z + Z1)];
			if ((A < 0) == (B < 0)) { continue; }
			const float T = A / (A - B);
			Sum = Sum + P3{X + Lerp(X0, X1, T), Y + Lerp(Y0, Y1, T), Z + Lerp(Z0, Z1, T)};
			++Num;
		}
		if (!Num) { continue; }
		const P3 Q = Pos(Sum.X / Num, Sum.Y / Num, Sum.Z / Num);
		const float E = Cell * 0.45f;
		const P3 G = Unit({F(Q + P3{E, 0, 0}) - F(Q - P3{E, 0, 0}), F(Q + P3{0, E, 0}) - F(Q - P3{0, E, 0}), F(Q + P3{0, 0, E}) - F(Q - P3{0, 0, E})});
		const float Open = 0.5f * Sat(F(Q + G * 1.2f) / 1.2f) + 0.5f * Sat(F(Q + G * 3.f) / 3.f);
		Own[Id(X, Y, Z)] = Out.Vert(Q, 0.12f + 0.88f * Open, 0.5f + 0.5f * Noise(Q * 0.21f), G);
	} } }
	// Where the skin is nearly flat, the points of 2 x 2 x 2 cells become one
	for (int Z = 0; Z < NZ; Z += 2) { for (int Y = 0; Y < NY; Y += 2) { for (int X = 0; X < NX; X += 2)
	{
		if (!IsLive(X, Y, Z)) { continue; }
		int V[8], Num = 0;
		P3 Mid, Nrm; float Ao = 0;
		for (int K = 0; K < 8; ++K) { const int I = Own[Id(X + (K & 1), Y + ((K >> 1) & 1), Z + (K >> 2))]; if (I >= 0) { V[Num++] = I; Mid = Mid + Out.P[I]; Nrm = Nrm + Out.N[I]; Ao += Out.Ao[I]; } }
		if (Num < 2) { continue; }
		Nrm = Unit(Nrm); Mid = Mid * (1.f / Num);
		bool bFlat = true;
		for (int K = 0; K < Num; ++K) { bFlat = bFlat && Dot(Out.N[V[K]], Nrm) > Flat && std::fabs(Dot(Out.P[V[K]] - Mid, Nrm)) < Cell * 0.35f; }
		if (!bFlat) { continue; }
		Out.P[V[0]] = Mid; Out.N[V[0]] = Nrm; Out.Ao[V[0]] = Ao / Num;
		for (int K = 0; K < 8; ++K) { int& I = Own[Id(X + (K & 1), Y + ((K >> 1) & 1), Z + (K >> 2))]; if (I >= 0) { I = V[0]; } }
	} } }
	for (int Z = 1; Z < NZ; ++Z) { for (int Y = 1; Y < NY; ++Y) { for (int X = 1; X < NX; ++X)
	{
		const float A = D[Id(X, Y, Z)];
		if (A == 1e9f) { continue; }
		for (int Ax = 0; Ax < 3; ++Ax)
		{
			const float B = D[Id(X + (Ax == 0), Y + (Ax == 1), Z + (Ax == 2))];
			if (B == 1e9f || (A < 0) == (B < 0)) { continue; }
			const int UX = Ax == 1, UY = Ax == 2, UZ = Ax == 0, WX = Ax == 2, WY = Ax == 0, WZ = Ax == 1;
			const int V0 = Own[Id(X, Y, Z)], V1 = Own[Id(X - UX, Y - UY, Z - UZ)], V2 = Own[Id(X - UX - WX, Y - UY - WY, Z - UZ - WZ)], V3 = Own[Id(X - WX, Y - WY, Z - WZ)];
			if (V0 < 0 || V1 < 0 || V2 < 0 || V3 < 0) { continue; }
			const EMat M = Paint((Out.P[V0] + Out.P[V1] + Out.P[V2] + Out.P[V3]) * 0.25f);
			const bool bOut = A >= 0; // solid on the far side: this order looks towards -axis
			if (bOut) { Out.Quad(V0, V1, V2, V3, M); } else { Out.Quad(V3, V2, V1, V0, M); }
		}
	} } }
}

// ---------------------------------------------------------------- distance fields
inline float SMin(float A, float B, float K) { const float H = std::max(K - std::fabs(A - B), 0.f) / K; return std::min(A, B) - H * H * K * 0.25f; }
inline float SMax(float A, float B, float K) { return -SMin(-A, -B, K); }
inline float Ball(P3 P, P3 C, P3 R)
{
	const P3 L{(P.X - C.X) / R.X, (P.Y - C.Y) / R.Y, (P.Z - C.Z) / R.Z}, G{L.X / R.X, L.Y / R.Y, L.Z / R.Z};
	const float K0 = Len(L), K1 = Len(G);
	return K1 < 1e-5f ? -std::min({R.X, R.Y, R.Z}) : K0 * (K0 - 1.f) / K1;
}
inline float Rod(P3 P, P3 A, P3 B, float Ra, float Rb)
{
	const P3 AB = B - A;
	const float T = Sat(Dot(P - A, AB) / Dot(AB, AB));
	return Len(P - (A + AB * T)) - Lerp(Ra, Rb, T);
}

// ---------------------------------------------------------------- head: origin in the middle of the skull, looking along +X
inline float HeadField(P3 P)
{
	const float Side = P.Y;            // the left half of the face (Y < 0) is the spoiled one
	P3 Q = P; Q.Y = std::fabs(P.Y);
	const float Far = Ball(Q, {0, 0, 0}, {17, 14, 21});
	if (Far > 9.f) { return Far - 2.f; }

	float D = Ball(Q, {-2.5f, 0, 6.5f}, {13.2f, 9.9f, 11.6f});                    // tall narrow skull
	D = SMin(D, Ball(Q, {-6.5f, 0, 2.5f}, {9.5f, 9.4f, 9.5f}), 4.f);              // back of the head
	D = SMin(D, Ball(Q, {4.2f, 0, -4.5f}, {8.0f, 6.6f, 10.5f}), 4.f);             // face
	D = SMin(D, Rod(Q, {-2.0f, 6.9f, -6.5f}, {0.8f, 5.9f, -11.5f}, 1.4f, 1.3f), 3.0f); // jaw
	D = SMin(D, Rod(Q, {0.8f, 5.9f, -11.5f}, {9.0f, 1.7f, -17.0f}, 1.4f, 1.45f), 2.4f);
	D = SMin(D, Ball(Q, {9.9f, 0.9f, -17.6f}, {2.0f, 1.3f, 2.1f}), 1.2f);         // sharp cleft chin
	D = SMax(D, -Ball(Q, {12.0f, 0, -14.9f}, {1.7f, 3.4f, 1.0f}), 1.2f);          // the hollow under the lip
	D = SMin(D, Rod(Q, {10.4f, 1.0f, 3.2f}, {7.4f, 7.4f, 3.7f}, 1.6f, 1.45f), 1.8f);  // heavy brows
	D = SMin(D, Rod(Q, {9.4f, 4.6f, -4.0f}, {2.8f, 8.3f, -2.8f}, 1.6f, 1.5f), 2.6f); // cheekbones
	D = SMax(D, -Ball(Q, {4.5f, 11.6f, 6.0f}, {5.5f, 2.9f, 5.0f}), 3.f);          // sunken temples
	D = SMax(D, -Ball(Q, {6.2f, 9.1f, -9.6f}, {4.8f, 3.2f, 4.4f}), 2.8f);         // sunken cheeks
	D = SMax(D, -Ball(Q, {11.4f, 4.1f, -0.7f}, {4.0f, 2.95f, 2.45f}), 1.0f);      // eye sockets
	D = SMax(D, -Ball(Q, {9.2f, 6.2f, -1.0f}, {2.4f, 1.8f, 1.7f}), 1.0f);         // which run down and outwards
	// Nose: a high beak
	D = SMin(D, Rod(Q, {10.6f, 0, 1.6f}, {14.2f, 0, -2.2f}, 1.05f, 1.2f), 1.4f);
	D = SMin(D, Rod(Q, {14.2f, 0, -2.2f}, {15.6f, 0, -7.4f}, 1.15f, 0.95f), 1.0f);
	D = SMin(D, Ball(Q, {11.4f, 0, -5.0f}, {3.4f, 1.7f, 3.9f}), 1.2f);
	D = SMin(D, Ball(Q, {12.8f, 1.35f, -6.9f}, {2.1f, 1.05f, 1.15f}), 0.9f);
	D = SMax(D, -Ball(Q, {13.0f, 0.95f, -8.1f}, {1.3f, 0.5f, 0.9f}), 0.3f);
	// Mouth: a lipless slit, slightly open
	D = SMin(D, Ball(Q, {10.2f, 0, -11.8f}, {2.6f, 4.0f, 2.6f}), 1.6f);
	D = SMax(D, -Ball(Q, {12.4f, 0, -12.2f}, {3.2f, 3.5f, 0.85f}), 0.5f);
	// Deep lines from the nose, under the eyes and across the forehead
	D = SMax(D, -Rod(Q, {12.3f, 2.5f, -6.4f}, {9.9f, 5.2f, -12.0f}, 0.35f, 0.55f), 0.9f);
	D = SMax(D, -Rod(Q, {11.2f, 2.2f, -3.4f}, {8.6f, 7.0f, -4.8f}, 0.25f, 0.3f), 0.8f);
	if (P.X > 3.f && P.Z > 4.f && P.Z < 13.f)
	{
		const float Bend = P.Z + Q.Y * Q.Y * 0.035f + 0.7f * Noise({P.Y * 0.25f, 3, P.Z * 0.2f});
		D += 0.42f * Ease(3, 6, P.X) * Ease(4, 6, P.Z) * Ease(13, 11, P.Z) * std::max(0.f, std::sin(Bend * 2.9f));
	}
	if (P.X > 8.f && Q.Y < 2.f) { D = SMax(D, -Rod(Q, {12.2f, 0.75f, 2.8f}, {11.2f, 1.0f, 5.6f}, 0.3f, 0.2f), 0.6f); } // the frown
	// Eyelids that hang half closed over the balls
	const float Eye = Ball(Q, {7.6f, 4.1f, -0.5f}, {1.95f, 1.95f, 1.95f});
	D = std::min(D, std::max(Eye - 0.4f, -(P.Z + 0.35f - 0.25f * (Q.Y - 4.1f))));
	// Large withered ears, torn on the left
	{
		const P3 E{Q.X + 3.2f, Q.Y - 10.4f, Q.Z + 1.2f};
		const P3 L{E.X * 0.86f + E.Y * 0.5f, E.Y * 0.86f - E.X * 0.5f + 0.02f * E.Z, E.Z - E.X * 0.22f}; // turned to the front and tipped back
		if (Len(L) < 12.f)
		{
			const float Up = Sat((L.Z + 7.f) / 14.f), Wide = Lerp(1.9f, 4.1f, std::sqrt(Up));
			float Ear = Ball(L, {-1.6f, 0.9f, 0.6f}, {Wide, 1.5f, 7.8f});
			Ear = SMax(Ear, -Ball(L, {-1.0f, 2.6f, 1.4f}, {Wide * 0.72f, 1.4f, 5.6f}), 0.5f);
			Ear = SMin(Ear, Rod(L, {-0.3f, 1.0f, -3.6f}, {-1.9f, 1.2f, 3.4f}, 0.45f, 0.35f), 0.7f);
			if (Side < 0) { Ear = SMax(Ear, -Ball(L, {-4.6f, 1.0f, 5.2f}, {2.2f, 3.f, 1.3f}), 0.3f); }
			D = SMin(D, Ear, 1.1f);
		}
	}
	// The rotten cheek: skin is gone, teeth show
	if (Side < 0) { D = SMax(D, -Ball(P, {8.6f, -5.0f, -11.9f}, {3.4f, 2.3f, 1.75f}) + 0.35f * Noise(P * 0.9f), 0.35f); }
	// Swollen veins on the temples and the crown
	D = SMin(D, Rod(P, {3.5f, 8.8f, 5.0f}, {1.5f, 8.9f, 11.5f}, 0.42f, 0.3f), 0.7f);
	D = SMin(D, Rod(P, {1.5f, 8.9f, 11.5f}, {5.0f, 5.6f, 14.2f}, 0.32f, 0.2f), 0.7f);
	D = SMin(D, Rod(P, {4.5f, -8.4f, 7.0f}, {3.5f, -7.0f, 13.2f}, 0.42f, 0.25f), 0.7f);
	// Neck: a windpipe and two cords; it disappears in the collar
	D = SMin(D, Rod(P, {-3.5f, 0, -8.f}, {-9.5f, 0, -28.f}, 5.0f, 5.4f), 3.f);
	D = SMin(D, Rod(P, {3.0f, 0, -13.f}, {-3.8f, 0, -28.f}, 1.7f, 1.6f), 1.8f);
	D = SMin(D, Ball(P, {0.6f, 0, -19.5f}, {1.9f, 1.4f, 1.6f}), 1.0f);
	D = SMin(D, Rod(Q, {-3.0f, 7.0f, -7.f}, {-4.6f, 2.2f, -28.f}, 1.3f, 1.2f), 0.9f);

	if (P.X > 2.f && P.Z < 0.f && P.Z > -15.f) // the cheeks hang in long folds
	{
		const float Fold = std::sin((Q.Y * 1.0f - P.X * 0.55f + P.Z * 0.16f + 0.8f * Noise(P * 0.22f)) * 2.5f);
		D += 0.26f * Ease(2, 5, P.X) * Ease(3, 5, Q.Y) * Ease(0, -3, P.Z) * Ease(-15, -12, P.Z) * std::max(0.f, Fold);
	}
	if (std::fabs(D) < 1.5f) { D += 0.16f * Noise(P * 0.55f) + 0.16f * std::fabs(Noise(P * 1.0f)); } // shrunken, uneven skin
	return D;
}

inline EMat HeadPaint(P3 P)
{
	const float A = std::fabs(P.Y);
	const float Eye = Ball({P.X, A, P.Z}, {10.4f, 4.4f, -0.8f}, {4.2f, 3.1f, 2.6f});
	if (Eye < 0.f && P.X < 9.9f - A * 0.15f) { return EMat::Dark; }
	if (Ball({P.X, A, P.Z}, {13.0f, 0.95f, -8.0f}, {1.2f, 0.6f, 0.9f}) < 0.f) { return EMat::Dark; }
	if (Ball(P, {10.0f, 0, -12.2f}, {4.0f, 3.9f, 0.9f}) < 0.f) { return EMat::Dark; }
	if (Ball(P, {7.6f, -4.6f, -11.9f}, {3.4f, 2.2f, 1.9f}) < 0.05f) { return EMat::Dark; }
	const float Vein = std::min({Rod(P, {3.5f, 8.8f, 5.0f}, {1.5f, 8.9f, 11.5f}, 0, 0), Rod(P, {1.5f, 8.9f, 11.5f}, {5.0f, 5.6f, 14.2f}, 0, 0), Rod(P, {4.5f, -8.4f, 7.0f}, {3.5f, -7.0f, 13.2f}, 0, 0)});
	if (Vein < 0.62f) { return EMat::Rot; }
	const P3 Q{P.X, A, P.Z}; // the deepest lines are dark: they have to read at 240 rows of pixels
	const float Line = std::min({Rod(Q, {12.3f, 2.6f, -6.4f}, {9.9f, 5.2f, -12.0f}, 0.1f, 0.35f), Rod(Q, {11.2f, 2.2f, -3.4f}, {8.6f, 7.0f, -4.8f}, 0, 0), Rod(Q, {11.9f, 0.8f, 2.8f}, {11.3f, 1.0f, 5.6f}, 0, 0), Rod(Q, {11.2f, 0.4f, -15.0f}, {9.6f, 3.0f, -14.8f}, 0, 0)});
	if (Line < 0.62f) { return EMat::Rot; }
	const float Stain = 0.55f * Noise(P * 0.35f) + 0.45f * Noise(P * 0.9f);
	if (Eye < 1.15f + Stain * 1.3f) { return EMat::Rot; }                                     // shadows around the eyes
	if (Ball(P, {7.6f, -5.2f, -11.9f}, {4.8f, 3.6f, 3.0f}) < 0.2f + Stain) { return EMat::Rot; } // the edge of the wound
	if (Ball({P.X, A, P.Z}, {6.0f, 7.6f, -9.4f}, {4.0f, 3.0f, 3.6f}) < Stain * 2.2f - 0.1f) { return EMat::Rot; }
	if (P.Z < -16.f - Stain * 3.f && P.X < 5.f) { return EMat::Rot; }
	return Stain > (P.Z > 8.f ? 0.44f : 0.55f) ? EMat::Rot : EMat::Skin;
}

/** Curve through the points (Catmull-Rom), T in 0..Num-1. */
template <typename FValue> FValue Curve(const std::vector<FValue>& K, float T)
{
	const int N = static_cast<int>(K.size()), I = std::min(std::max(static_cast<int>(std::floor(T)), 0), N - 2);
	const float U = T - I;
	const FValue A = K[std::max(I - 1, 0)], B = K[I], C = K[I + 1], D = K[std::min(I + 2, N - 1)];
	return (B * 2.f + (C - A) * U + (A * 2.f - B * 5.f + C * 4.f - D) * (U * U) + (B * 3.f - A - C * 3.f + D) * (U * U * U)) * 0.5f;
}

/** A tress: many thin pointed locks that wind along one curve. */
inline void Tress(FMesh& M, const std::vector<P3>& Way, const std::vector<float>& Fat, int Locks, float Thick, int Steps, float Twist, int Seed, EMat Mat)
{
	FDice Dice{Seed};
	const float End = Way.size() - 1.f;
	for (int L = 0; L < Locks; ++L)
	{
		const float A0 = L * 2.399f, Out = L == 0 ? 0.f : std::sqrt((L + 0.3f) / Locks), Reach = Dice.In(0.72f, 1.f), Wild = Dice.In(0.2f, 1.f), Tone = Dice.In(0.f, 1.f);
		std::vector<P3> Path; std::vector<float> R;
		P3 Side{};
		for (int K = 0; K <= Steps; ++K)
		{
			const float S = static_cast<float>(K) / Steps, T = S * Reach * End;
			const P3 C = Curve(Way, T), D = Unit(Curve(Way, std::min(T + 0.05f, End)) - Curve(Way, std::max(T - 0.05f, 0.f)));
			Side = K == 0 ? Unit(Cross(D, std::fabs(D.X) < 0.8f ? P3{1, 0, 0} : P3{0, 1, 0})) : Unit(Side - D * Dot(Side, D));
			const float A = A0 + Twist * S + 0.6f * Noise({S * 3.f, L * 1.7f, 5.f}), F = Curve(Fat, T) * Out * (1.f + 0.5f * Wild * S * Noise({S * 4.f, 9.f, L * 2.3f}));
			Path.push_back(C + Side * (std::cos(A) * F) + Cross(D, Side) * (std::sin(A) * F));
			R.push_back(std::max(0.05f, Thick * (K == 0 ? 0.8f : 1.f) * std::pow(1.f - S * 0.98f, 0.55f)));
		}
		M.Tube(Path, R, 3, Mat, Tone, 0.55f, 1.f);
	}
}

inline void BuildHead(FMesh& M)
{
	Net(HeadField, {-18.f, -16.5f, -28.f}, {18.f, 16.5f, 20.f}, 0.78f, 0.925f, M, HeadPaint);
	for (const float S : {-1.f, 1.f})
	{
		// A dead ball in the socket, and deep in it a cold spark
		const P3 E{7.6f, 4.1f * S, -0.5f};
		std::vector<std::pair<float, float>> Shape;
		for (int K = 0; K <= 6; ++K) { const float A = Pi * (K / 6.f - 0.5f); Shape.push_back({1.9f * std::cos(A), 1.9f * std::sin(A)}); }
		M.Lathe(E, Shape, 10, EMat::Dark);
		M.Tube({E + P3{1.5f, -0.2f * S, -0.5f}, E + P3{2.05f, -0.25f * S, -0.55f}}, {0.36f, 0.24f}, 5, EMat::Eye);
		// Shaggy brows
		for (int K = 0; K < 10; ++K)
		{
			const float T = K / 9.f, H = Rand(K, S > 0, 3), L = 0.8f + 0.7f * H;
			const P3 A = Lerp(P3{11.9f, 1.1f, 4.0f}, P3{8.2f, 7.6f, 4.6f}, T) + P3{0, 0, 0.8f * std::sin(T * Pi) - 0.7f * (K % 2)};
			const P3 B = A + P3{0.55f - 0.7f * T, 1.7f, 0.5f - 0.5f * T} * L, C = B + P3{-0.3f - 0.6f * T, 1.7f, -1.0f - 1.0f * T} * L;
			M.Tube({{A.X - 0.5f, A.Y * S, A.Z}, {B.X, B.Y * S, B.Z}, {C.X, C.Y * S, C.Z}}, {0.36f, 0.33f, 0.05f}, 3, EMat::Fur, 0.4f + 0.6f * Rand(K, 2, 5));
		}
		// The moustache falls below the chin
		Tress(M, {{13.2f, 0.5f * S, -9.4f}, {13.6f, 3.0f * S, -9.7f}, {12.4f, 5.9f * S, -12.6f}, {11.7f, 7.3f * S, -18.f}, {11.9f, 7.7f * S, -24.5f}, {12.9f, 7.2f * S, -31.5f}},
			{0.8f, 1.5f, 1.75f, 1.5f, 1.15f, 0.7f}, 12, 0.72f, 9, 2.2f * S, S > 0 ? 31 : 32, EMat::Hair);
	}
	// Teeth: long, uneven, some missing; also seen through the cheek
	for (int K = 0; K < 11; ++K)
	{
		const float A = (K - 7.5f) * 0.235f, X = 5.6f + 5.4f * std::cos(A), Y = 3.8f * std::sin(A);
		if (K == 5) { continue; }
		const float L = 1.15f + 0.7f * Rand(K, 8, 1), Lean = 0.3f * (Rand(K, 8, 2) - 0.5f);
		M.Tube({{X, Y, -10.6f}, {X + 0.15f, Y + Lean * 0.5f, -11.5f}, {X + 0.1f, Y + Lean, -11.2f - L}}, {0.48f, 0.5f, 0.2f}, 5, EMat::Bone, Rand(K, 8, 3), 0.5f, 0.9f);
		if (K % 4 != 1) { M.Tube({{X - 0.3f, Y, -14.f}, {X - 0.2f, Y - Lean, -12.6f - 0.3f * L}}, {0.45f, 0.25f}, 5, EMat::Bone, Rand(K, 8, 4), 0.5f, 0.9f); }
	}
	// The scalp-lock: bound at the root, thrown over to the right
	Tress(M, {{-0.5f, 0.4f, 16.5f}, {0.2f, 2.2f, 19.4f}, {0.8f, 7.4f, 18.8f}, {1.4f, 12.0f, 13.5f}, {1.4f, 14.6f, 5.0f}, {2.2f, 15.8f, -5.f}, {4.2f, 16.6f, -14.f}, {6.8f, 17.0f, -23.f}, {9.2f, 16.6f, -32.f}},
		{0.9f, 1.2f, 1.9f, 2.4f, 2.6f, 2.6f, 2.4f, 1.9f, 0.9f}, 20, 1.2f, 13, 5.f, 33, EMat::Hair);
	M.Tube({{-0.4f, 0.6f, 17.6f}, {0.2f, 1.3f, 19.4f}}, {2.0f, 1.75f}, 8, EMat::Gold);
}

// ---------------------------------------------------------------- hand: wrist at the origin, fingers along +X, thumb at +Y, back of the hand +Z
struct FGrip { float Curl[4][3]; float Spread[4]; float Thumb; }; // degrees
struct FFinger { P3 J[5]; float R; }; // knuckle, two joints, tip, end of the nail

inline void Fingers(const FGrip& G, FFinger (&Out)[5])
{
	static constexpr float Y[4] = {4.3f, 1.5f, -1.4f, -4.1f}, X[4] = {16.2f, 16.8f, 16.0f, 14.4f}, Size[4] = {0.95f, 1.08f, 1.0f, 0.82f}, Bone[4] = {11.f, 7.6f, 5.4f, 5.6f};
	for (int F = 0; F < 4; ++F)
	{
		FFinger& Q = Out[F];
		Q.R = Size[F] * 1.28f;
		Q.J[0] = {X[F], Y[F], 0};
		float Down = 0;
		const float Side = G.Spread[F] * Pi / 180.f;
		for (int K = 0; K < 4; ++K)
		{
			if (K < 3) { Down += G.Curl[F][K] * Pi / 180.f; } else { Down += 0.18f; }
			const P3 Dir{std::cos(Down) * std::cos(Side), std::cos(Down) * std::sin(Side), -std::sin(Down)};
			Q.J[K + 1] = Q.J[K] + Dir * (Bone[K] * Size[F]);
		}
	}
	FFinger& T = Out[4];
	const float A = G.Thumb * Pi / 180.f;
	T.R = 1.35f;
	T.J[0] = {4.0f, 3.6f, -0.8f};
	T.J[1] = T.J[0] + Unit({std::cos(A), std::sin(A), -0.35f}) * 8.f;
	T.J[2] = T.J[1] + Unit({std::cos(A * 0.65f), std::sin(A * 0.65f), -0.45f}) * 7.f;
	T.J[3] = T.J[2] + Unit({std::cos(A * 0.4f), std::sin(A * 0.4f), -0.6f}) * 5.f;
	T.J[4] = T.J[3] + Unit({std::cos(A * 0.3f), std::sin(A * 0.3f), -0.75f}) * 5.f;
}

inline void BuildHand(FMesh& M, const FGrip& G, const FFrame& At, bool bRing)
{
	const size_t V0 = M.P.size(), T0 = M.T.size();
	FFinger Q[5];
	Fingers(G, Q);
	P3 Low{-9, -6, -4}, High{18, 7, 4};
	for (const FFinger& F : Q) { for (int K = 0; K < 4; ++K)
	{
		Low = {std::min(Low.X, F.J[K].X - 2.2f), std::min(Low.Y, F.J[K].Y - 2.2f), std::min(Low.Z, F.J[K].Z - 2.2f)};
		High = {std::max(High.X, F.J[K].X + 2.2f), std::max(High.Y, F.J[K].Y + 2.2f), std::max(High.Z, F.J[K].Z + 2.2f)};
	} }
	const auto Field = [&](P3 P)
	{
		float D = Rod(P, {-18, 0, 0}, {-2, 0, 0}, 2.9f, 2.3f);
		D = SMax(D, std::fabs(P.Z) - 2.0f, 1.5f);
		D = SMin(D, Rod(P, {-16, -1.9f, 0.6f}, {-1, -2.1f, 0.7f}, 1.1f, 1.35f), 1.0f); // ulna and its knob
		float Palm = Ball(P, {8.f, 0, -0.5f}, {9.0f, 4.9f, 1.55f});
		for (int F = 0; F < 4; ++F)
		{
			const P3 K = Q[F].J[0];
			Palm = SMin(Palm, Rod(P, {0.5f, K.Y * 0.42f, 0.35f}, K, 0.95f, 1.15f), 0.75f); // the bones of the palm stand out
		}
		D = SMin(D, Palm, 1.6f);
		for (int F = 0; F < 5; ++F)
		{
			const FFinger& U = Q[F];
			float E = 1e9f;
			for (int K = 0; K < 3; ++K) { E = SMin(E, Rod(P, U.J[K], U.J[K + 1], U.R * (0.86f - 0.08f * K), U.R * (0.80f - 0.08f * K)), 0.4f); }
			for (int K = 0; K < 3; ++K) { const float R = U.R * (K == 0 ? 1.32f : 1.22f - 0.08f * K); E = SMin(E, Len(P - U.J[K]) - R, 0.55f); } // swollen joints
			D = SMin(D, E, F == 4 ? 1.4f : 0.55f);
		}
		D = SMin(D, Rod(P, {1.5f, 2.4f, -0.8f}, Q[4].J[1], 1.6f, 1.1f), 1.5f); // ball of the thumb
		if (std::fabs(D) < 1.2f) { D += 0.12f * Noise(P * 0.8f) + 0.07f * std::sin(P.X * 2.4f + Noise(P * 0.6f) * 2.f); }
		return D;
	};
	Net(Field, Low, High, 0.68f, 0.915f, M, [&](P3 P)
	{
		float Tip = 1e9f;
		for (const FFinger& F : Q) { Tip = std::min(Tip, Len(P - F.J[3])); }
		return Tip < 3.6f + 2.f * Noise(P * 0.7f) || Noise(P * 0.3f + P3{7, 0, 0}) > 0.62f ? EMat::Rot : EMat::Skin; // the finger ends are dead
	});
	for (const FFinger& F : Q)
	{
		const P3 D = Unit(F.J[3] - F.J[2]), E = Unit(F.J[4] - F.J[3]);
		const P3 Back = Unit(Cross(Cross(D, P3{0, 0, 1}), D)); // the side of the nail
		const P3 A = F.J[3] - D * 1.6f + Back * (F.R * 0.42f);
		M.Tube({A, F.J[3] + D * 0.4f + Back * (F.R * 0.45f), F.J[3] + E * 2.4f + Back * 0.25f, F.J[4] - E * 0.4f, F.J[4] + E * 1.0f - Back * 0.5f},
			{F.R * 0.5f, F.R * 0.68f, F.R * 0.55f, F.R * 0.34f, 0.05f}, 6, EMat::Bone, 0.4f, 0.8f, 1.f, 0.5f, Back);
	}
	if (bRing)
	{
		const FFinger& F = Q[1];
		const P3 D = Unit(F.J[1] - F.J[0]), C = F.J[0] + D * 5.2f, S = Unit(Cross(D, P3{0, 0, 1})), U = Cross(S, D);
		M.Sheet(12, 6, true, true, [&](float A, float B)
		{
			const float Ca = std::cos(A * 2 * Pi), Sa = std::sin(A * 2 * Pi), Cb = std::cos(B * 2 * Pi), Sb = std::sin(B * 2 * Pi);
			return FMesh::FSpot{C + (S * Ca + U * Sa) * (F.R * 1.12f + 0.42f * Cb) + D * (0.85f * Sb), 0.9f, 0.7f};
		}, [](float, float) { return EMat::Gold; });
		const P3 Top = C + U * (F.R * 1.12f + 0.3f);
		M.Tube({Top - U * 0.2f, Top + U * 0.9f}, {1.35f, 1.6f}, 8, EMat::Gold, 0.7f);
		M.Tube({Top + U * 0.8f, Top + U * 1.35f, Top + U * 1.7f}, {1.25f, 1.0f, 0.4f}, 6, EMat::Crimson, 1.f);
	}
	At.Apply(M, V0, T0);
}

// ---------------------------------------------------------------- clothes
/** The back is bent: everything above the waist leans forward. */
inline P3 Hunch(P3 P) { const float T = std::max(0.f, (P.Z - 130.f) / 100.f); P.X += 16.f * T * T; return P; }

/** Height, middle, half depth and half width of a cross-section. */
struct FCut { float Z, C, A, B; };
template <size_t Num> FCut Section(const FCut (&T)[Num], float Z)
{
	size_t I = 0;
	while (I + 2 < Num && Z < T[I + 1].Z) { ++I; } // the tables run from the top down
	const FCut &P = T[I], &Q = T[I + 1];
	const FCut &O = T[I ? I - 1 : 0], &R = T[I + 2 < Num ? I + 2 : I + 1];
	const float U = Sat((P.Z - Z) / (P.Z - Q.Z)), H = P.Z - Q.Z;
	const auto Go = [&](float Vo, float Vp, float Vq, float Vr)
	{
		const float Mp = I ? (Vq - Vo) / (O.Z - Q.Z) * H : Vq - Vp, Mq = I + 2 < Num ? (Vr - Vp) / (P.Z - R.Z) * H : Vq - Vp, U2 = U * U, U3 = U2 * U;
		return Vp * (2 * U3 - 3 * U2 + 1) + Mp * (U3 - 2 * U2 + U) + Vq * (3 * U2 - 2 * U3) + Mq * (U3 - U2);
	};
	return {Z, Go(O.C, P.C, Q.C, R.C), Go(O.A, P.A, Q.A, R.A), Go(O.B, P.B, Q.B, R.B)};
}
constexpr FCut ZhupanCut[] = {{229, 3, 7.5f, 8.5f}, {222, 1, 11, 18}, {213, 0, 14, 29}, {192, 0, 16.5f, 28}, {166, 1, 14.5f, 23}, {143, 1, 13, 19.5f}, {122, 0, 16, 23}, {80, 1, 21, 28}, {30, 2, 27, 33}, {3, 2, 30, 36}};
constexpr FCut CoatCut[] = {{232, -3, 11, 14}, {224, -4, 16, 28}, {214, -5, 20, 38}, {195, -5, 23, 41}, {160, -6, 23, 40}, {110, -8, 28, 45}, {60, -11, 36, 53}, {18, -15, 44, 61}, {1, -17, 48, 66}};

struct FCloth { P3 P; float Fold; }; // Fold: -1 in a valley, 1 on a ridge
template <size_t Num> FCloth Drape(const FCut (&Table)[Num], float Phi, float Z, float Amp, float Folds, float Seed)
{
	const FCut S = Section(Table, Z);
	const float Swing = 0.35f * Noise({Z * 0.012f, Seed, Phi * 0.8f});
	const float N1 = Noise({(Phi + Swing) * Folds / (2 * Pi) * 2.f, Seed + 7.f, Z * 0.006f}), N2 = Noise({(Phi + Swing * 0.5f) * Folds / (2 * Pi) * 4.6f, Seed + 3.f, Z * 0.011f});
	const float F = std::min(std::max((1.f - 2.2f * std::fabs(N1)) * 0.75f + N2 * 0.4f, -1.f), 1.f); // sharp ridges, round valleys
	const float Cp = std::cos(Phi), Sp = std::sin(Phi);
	const P3 Out = Unit({Cp / S.A, Sp / S.B, 0});
	return {P3{S.C + S.A * Cp, S.B * Sp, Z} + Out * (Amp * F), F};
}

inline float CoatGap(float Z) { return (Z > 190.f ? Lerp(33.f, 26.f, Ease(190, 228, Z)) : Lerp(30.f, 33.f, Ease(20, 170, Z))) * Pi / 180.f; }
inline FCloth CoatAt(float Phi, float Z) { return Drape(CoatCut, Phi, Z, Lerp(6.2f, 0.7f, Ease(20, 212, Z)), 17.f, 40.f); }
inline FCloth ZhupanAt(float Phi, float Z) { return Drape(ZhupanCut, Phi, Z, Z > 143.f ? Lerp(0.45f, 1.0f, Ease(200, 150, Z)) : Lerp(0.8f, 3.6f, Ease(140, 20, Z)), 15.f, 11.f); }

/** Where the rotten hem ends. */
inline float Hem(float Phi, float Seed)
{
	const float A = Noise({Phi * 3.1f, Seed, 1.f}), B = Noise({Phi * 11.f, Seed, 4.f}), C = std::fabs(Noise({Phi * 6.3f, Seed, 9.f}));
	return 1.5f + 5.f * Sat(A + 0.4f) + 7.f * std::fabs(B) + 34.f * std::pow(Sat(1.f - C * 7.f), 1.5f); // narrow tears that run high up
}

/** Shaggy fur along a curve: a dark core and pointed tufts that lie outwards and down. */
inline void FurRoll(FMesh& M, const std::vector<P3>& Way, const std::vector<float>& Fat, float Step, float Density, int Seed, float Tuft)
{
	FDice Dice{Seed};
	const float End = Way.size() - 1.f;
	std::vector<P3> C; std::vector<float> R;
	P3 Last = Way[0];
	C.push_back(Last); R.push_back(Curve(Fat, 0.f));
	for (float T = 0.02f; T < End; T += 0.02f) { const P3 Q = Curve(Way, T); if (Len(Q - Last) > Step) { C.push_back(Q); R.push_back(Curve(Fat, T)); Last = Q; } }
	const int Num = static_cast<int>(C.size());
	std::vector<float> Core = R;
	for (float& V : Core) { V *= 0.86f; }
	M.Tube(C, Core, 9, EMat::Fur, 0.f, 0.35f, 0.35f);
	P3 Side{};
	for (int K = 1; K + 1 < Num; ++K)
	{
		const P3 D = Unit(C[K + 1] - C[K - 1]);
		Side = K == 1 ? Unit(Cross(D, {0, 0, 1})) : Unit(Side - D * Dot(Side, D));
		const P3 Up = Cross(D, Side);
		const int Around = std::max(3, static_cast<int>(R[K] * 2 * Pi / Density));
		for (int S = 0; S < Around; ++S)
		{
			const float A = 2 * Pi * (S + Dice.In(0.f, 1.f)) / Around;
			const P3 Out = Side * std::cos(A) + Up * std::sin(A), Root = C[K] + D * (Step * Dice.In(-0.5f, 0.5f)) + Out * (R[K] * 0.74f);
			const float L = Tuft * std::sqrt(R[K] / 8.f) * Dice.In(0.6f, 1.35f), W = L * Dice.In(0.09f, 0.14f);
			const P3 Fall = Unit(P3{Dice.In(-0.3f, 0.3f), Dice.In(-0.3f, 0.3f), -1.f} - Out * (-0.15f - 0.75f * std::max(0.f, Out.Z)));
			const P3 Mid = Root + Unit(Out * 1.1f + Fall * 0.7f) * (L * 0.45f), Tip = Mid + Unit(Out * 0.4f + Fall * 1.2f) * (L * 0.7f);
			// a bent three-sided lock (nine triangles), and straight ones between them (three)
			const bool bBent = S % 2 == 0;
			const P3 Dir = Unit(Tip - Root), A1 = Unit(Cross(Dir, Out)), A2 = Cross(A1, Dir);
			const float Tone = Dice.In(0.f, 1.f);
			int V[7];
			for (int I = 0; I < 3; ++I)
			{
				const float B = 2 * Pi * I / 3 + Pi / 2;
				const P3 Off = A1 * std::cos(B) + A2 * std::sin(B);
				V[I] = M.Vert(Root + Off * (bBent ? W : W * 1.25f), 0.35f, Tone * 0.5f);
				if (bBent) { V[I + 3] = M.Vert(Mid + Off * (W * 0.85f), 0.85f, Tone); }
			}
			V[6] = M.Vert(bBent ? Tip : Lerp(Mid, Tip, 0.7f), 1.f, 0.3f + 0.7f * Tone);
			const bool bTurn = Dot(Cross(M.P[V[1]] - M.P[V[0]], M.P[V[2]] - M.P[V[0]]), Dir) < 0;
			for (int I = 0; I < 3; ++I)
			{
				const int J = (I + 1) % 3, From = bTurn ? J : I, To = bTurn ? I : J, Row = bBent ? 3 : 0;
				if (bBent) { M.Quad(V[From], V[To], V[To + 3], V[From + 3], EMat::Fur); }
				M.Tri(V[From + Row], V[To + Row], V[6], EMat::Fur);
			}
		}
	}
}

/** A sleeve over an arm: elbow creases, twist, a braided cuff. */
inline void Sleeve(FMesh& M, P3 Shoulder, P3 Elbow, P3 Wrist, float Seed)
{
	const std::vector<P3> Way{Shoulder, Lerp(Shoulder, Elbow, 0.5f) + P3{-1.5f, 0, 0}, Elbow, Lerp(Elbow, Wrist, 0.5f), Wrist};
	const std::vector<float> Fat{8.6f, 7.6f, 6.6f, 5.6f, 5.0f};
	P3 Side{};
	const int NV = 34;
	std::vector<FFrame> At;
	for (int K = 0; K <= NV; ++K)
	{
		const float T = 4.f * K / NV;
		const P3 D = Unit(Curve(Way, std::min(T + 0.05f, 4.f)) - Curve(Way, std::max(T - 0.05f, 0.f)));
		Side = K == 0 ? Unit(Cross(D, {1, 0, 0})) : Unit(Side - D * Dot(Side, D));
		At.push_back({Curve(Way, T), Side, Cross(D, Side), D});
	}
	const auto Skin = [&](float U, float V)
	{
		const FFrame& F = At[static_cast<size_t>(std::lround(V * NV))];
		const float A = U * 2 * Pi, T = V * 4.f;
		const float Crease = std::sin(T * 13.f + 1.6f * std::sin(A + Seed) + 2.2f * Noise({std::cos(A) * 1.3f, std::sin(A) * 1.3f, T * 1.5f + Seed}));
		const float Deep = 0.35f + 0.75f * std::exp(-(T - 2.f) * (T - 2.f) * 2.5f) + 0.55f * Ease(3.f, 3.8f, T);
		const float R = Curve(Fat, T) + Deep * Crease * 0.9f + 0.6f * Noise({std::cos(A) * 2.f, std::sin(A) * 2.f, T * 2.f + Seed});
		return FMesh::FSpot{F.O + F.X * (std::cos(A) * R) + F.Y * (std::sin(A) * R), 0.68f + 0.32f * Crease, 0.5f + 0.4f * Noise({T, A, Seed})};
	};
	M.Sheet(18, NV, true, false, Skin, [](float, float) { return EMat::Zhupan; });
	// Turned back cuff with braid on both edges, open at the end
	const FFrame W = At.back();
	const auto Ring = [&](float R, float Along, float U) { return W.O + W.X * (std::cos(U * 2 * Pi) * R) + W.Y * (std::sin(U * 2 * Pi) * R) + W.Z * (Along + 4.f); };
	static constexpr float Cuff[7][2] = {{5.2f, -11.f}, {7.2f, -11.4f}, {7.4f, -9.2f}, {7.0f, -4.f}, {7.6f, 0.8f}, {7.6f, 2.6f}, {6.7f, 2.6f}};
	M.Sheet(18, 6, true, false, [&](float U, float V) { const int K = static_cast<int>(std::lround(V * 6)); return FMesh::FSpot{Ring(Cuff[K][0] + 0.35f * Noise({U * 9.f, Seed, 2.f}), Cuff[K][1], U), 0.9f, 0.6f}; },
		[](float, float V) { const int K = static_cast<int>(V * 6); return K == 1 || K == 4 ? EMat::Gold : EMat::Crimson; });
	M.Sheet(18, 2, true, false, [&](float U, float V) { return FMesh::FSpot{Ring(Lerp(6.7f, 2.0f, V * V), Lerp(2.6f, -6.f, V), U), 0.5f - 0.4f * V, 0.f}; }, [](float, float V) { return V < 0.5f ? EMat::Crimson : EMat::Dark; });
}

/** The empty sleeve of the coat hangs from the shoulder to the shin. */
inline void HangingSleeve(FMesh& M, float S, float Seed)
{
	const std::vector<P3> Way{{-7, 33, 217}, {-8, 42, 206}, {-10, 49, 180}, {-13, 53, 145}, {-15, 56, 105}, {-17, 59, 58}};
	const std::vector<float> Wide{8.f, 11.f, 11.5f, 12.f, 13.f, 15.f}, Thin{7.f, 6.5f, 4.2f, 3.6f, 3.8f, 4.6f};
	const auto Skin = [&](float U, float V, float In)
	{
		const float A = U * 2 * Pi, T = V * 5.f, F = std::sin(A * 3.f + 2.f * Noise({V * 4.f, Seed, 1.f})) * 0.5f + Noise({std::cos(A) * 2.2f, std::sin(A) * 2.2f + Seed, V * 5.f});
		const P3 C = Curve(Way, T) + P3{3.f * Noise({V * 3.f, Seed, 7.f}), 0, 0};
		const float R = 1.f + 0.16f * F * Ease(0.05f, 0.4f, V);
		P3 Q = C + P3{std::cos(A) * (Curve(Wide, T) * R - In), std::sin(A) * (Curve(Thin, T) * R - In), 0};
		if (V > 0.96f) { Q.Z += 9.f * std::fabs(Noise({A * 2.6f, Seed, 3.f})) * (V - 0.96f) / 0.04f - 3.f; }
		return FMesh::FSpot{Hunch({Q.X, Q.Y * S, Q.Z}), (0.62f + 0.45f * F) * (In > 0 ? 0.4f : 1.f), 0.5f + 0.5f * F};
	};
	const auto Cloth = [](float, float V) { return V > 0.93f && V < 0.965f ? EMat::Gold : EMat::Coat; };
	M.Sheet(20, 24, true, S > 0, [&](float U, float V) { return Skin(U, V, 0.f); }, Cloth);
	M.Sheet(20, 6, true, S < 0, [&](float U, float V) { return Skin(U, 0.75f + 0.25f * V, 0.7f * (1.f - 0.9f * V * V)); }, [](float, float) { return EMat::Crimson; });
}

inline void BuildClothes(FMesh& M, P3 ElbowR, P3 WristR, P3 ElbowL, P3 WristL)
{
	// ---- the coat over the shoulders: outside, then the lining
	const auto Coat = [](float U, float V, float In)
	{
		const float Side = U * 2.f - 1.f; // from the left front edge over the back to the right one
		const float Low = Hem(Side * 2.6f, 5.f);
		const float Z0 = 231.f + (Low - 231.f) * V, Gap = CoatGap(Z0), Phi = Pi + Side * (Pi - Gap);
		const FCloth C = CoatAt(Phi, Z0);
		P3 Q = C.P;
		const float Ground = Ease(26, 2, Q.Z), Back = Sat(-std::cos(Phi));
		Q.X -= Ground * Back * 22.f;                       // a short train
		const FCut S = Section(CoatCut, Z0);
		const P3 N = Unit({std::cos(Phi) / S.A, std::sin(Phi) / S.B, 0});
		Q = Q - N * (In * Sat((1.f - std::fabs(Side)) * 40.f));
		const float Wear = Noise({Phi * 4.f, Z0 * 0.03f, 2.f});
		return FMesh::FSpot{Hunch(Q), (0.60f + 0.42f * C.Fold) * (In > 0 ? 0.35f : 1.f), 0.5f + 0.35f * C.Fold + 0.3f * Wear};
	};
	M.Sheet(128, 22, false, true, [&](float U, float V) { return Coat(U, std::pow(V, 0.92f), 0.f); }, [](float, float) { return EMat::Coat; });
	M.Sheet(128, 11, false, false, [&](float U, float V) { return Coat(U, std::pow(V, 0.92f), 1.8f); }, [](float, float) { return EMat::Crimson; });

	// ---- the zhupan: closed to the waist, below it the skirts part
	const auto Dress = [](float Phi, float Z, float In)
	{
		const FCloth C = ZhupanAt(Phi, Z);
		P3 Q = C.P;
		const float L = std::max(std::hypot(Q.X, Q.Y), 1.f);
		Q.X -= In * Q.X / L; Q.Y -= In * Q.Y / L;
		if (Z > 146.f) { Q.X += 0.7f * std::exp(-Phi * Phi * 900.f); } // the closed edge
		return FMesh::FSpot{Hunch(Q), (0.72f + 0.3f * C.Fold) * (In > 0 ? 0.4f : 1.f), 0.5f + 0.4f * C.Fold};
	};
	M.Sheet(40, 15, false, true, [&](float U, float V) { const float S = U * 2 - 1; return Dress(S * std::sqrt(std::fabs(S)) * 1.75f, Lerp(228.f, 138.f, V), 0.f); }, [](float, float) { return EMat::Zhupan; });
	const auto Skirt = [&](float U, float V, float In)
	{
		const float S = U * 2 - 1, Low = 2.f + Hem(S * 3.f, 17.f);
		const float Z = Lerp(144.f, Low, V), Gap = 0.02f + 0.36f * Ease(127.f, 2.f, Z);
		return Dress(Pi + S * (Pi - Gap), Z, In * Sat((1.f - std::fabs(S)) * 30.f));
	};
	M.Sheet(72, 9, false, true, [&](float U, float V) { return Skirt(U, V, 0.f); }, [](float U, float) { return U < 0.012f || U > 0.988f ? EMat::Gold : EMat::Zhupan; });
	M.Sheet(72, 9, false, false, [&](float U, float V) { return Skirt(U, V, 0.8f); }, [](float, float) { return EMat::Crimson; });
	// Standing collar with a braided edge
	const auto Neck = [](float U, float V, float In)
	{
		const float A = 0.16f + U * (2 * Pi - 0.32f);
		const float R = 1.f + 0.05f * V;
		return FMesh::FSpot{Hunch({3.6f + V * 1.2f + std::cos(A) * (8.4f * R - In), std::sin(A) * (9.2f * R - In), 225.f + V * 9.5f - 1.6f * V * std::cos(A)}), In > 0 ? 0.35f : 0.8f, 0.5f};
	};
	M.Sheet(28, 5, false, false, [&](float U, float V) { return Neck(U, V, 0.f); }, [](float, float V) { return V > 0.78f ? EMat::Gold : EMat::Zhupan; });
	M.Sheet(28, 2, false, true, [&](float U, float V) { return Neck(U, V, 0.8f * (1.f - V * V * V)); }, [](float, float V) { return V > 0.5f ? EMat::Gold : EMat::Crimson; });

	// ---- frogs: double cords from a knot to a trefoil, on both sides of the edge
	const auto On = [&](float Y, float Z, float Lift) // a point on the chest
	{
		const FCut S = Section(ZhupanCut, Z);
		const float Phi = std::asin(std::min(std::max(Y / S.B, -0.95f), 0.95f));
		return Dress(Phi, Z, 0.f).P + Unit({std::cos(Phi) / S.A, std::sin(Phi) / S.B, 0.1f}) * Lift;
	};
	for (int Row = 0; Row < 7; ++Row)
	{
		const float Z = 211.f - Row * 9.6f, Half = Lerp(15.f, 10.5f, Row / 6.f), Tone = Rand(Row, 4, 4);
		for (const float S : {-1.f, 1.f})
		{
			if (Row == 4 && S > 0) { continue; } // one is torn off
			const float Sag = Row == 5 && S < 0 ? 3.5f : 0.f;
			std::vector<P3> Path; std::vector<float> R;
			const auto Add = [&](float Y, float Dz) { Path.push_back(On(Y * S, Z + Dz - Sag * Y / Half, 0.55f)); R.push_back(1.0f); };
			for (int K = 0; K <= 4; ++K) { Add(Lerp(0.8f, Half, K / 4.f), 1.05f); }
			Add(Half + 0.6f, 2.9f); Add(Half + 2.2f, 2.7f); Add(Half + 2.0f, 0.9f);
			Add(Half + 4.0f, 0.f);
			Add(Half + 2.0f, -0.9f); Add(Half + 2.2f, -2.7f); Add(Half + 0.6f, -2.9f);
			for (int K = 4; K >= 0; --K) { Add(Lerp(0.8f, Half, K / 4.f), -1.05f); }
			M.Tube(Path, R, 3, EMat::Gold, Tone, 0.9f, 0.9f);
		}
		const P3 C = On(0.f, Z, 1.0f), D = Unit(On(0.f, Z, 3.f) - C);
		M.Tube({C - D * 0.6f, C + D * 0.5f, C + D * 1.4f, C + D * 1.9f}, {1.2f, 2.1f, 1.7f, 0.6f}, 7, EMat::Gold, 0.9f);
	}

	// ---- the sash: many turns of cloth, a knot at the side and two long tails
	const auto Sash = [&](float U, float V)
	{
		const float Phi = (U * 2 - 1) * 1.9f, T = V * 2 - 1, Turn = T * 7.5f + 1.7f * std::sin(Phi * 1.3f + 0.6f) + 0.8f * Noise({Phi * 2.f, V * 3.f, 6.f});
		const float Wave = std::fabs(std::sin(Turn));
		const FCut S = Section(ZhupanCut, 143.f + T * 8.5f - 1.5f * std::sin(Phi));
		const float R = 1.6f + 1.9f * std::sqrt(std::max(0.f, 1.f - T * T)) + 0.85f * Wave;
		return FMesh::FSpot{Hunch({S.C + std::cos(Phi) * (S.A + R), std::sin(Phi) * (S.B + R), S.Z}), 0.42f + 0.6f * Wave, 0.4f + 0.5f * Wave};
	};
	M.Sheet(32, 16, false, false, Sash, [](float, float V) { return V < 0.06f || V > 0.94f ? EMat::Gold : EMat::Crimson; });
	const P3 Knot = Hunch({14.5f, -9.f, 141.f});
	M.Tube({Knot + P3{0, 5.f, 2.f}, Knot + P3{2.5f, 1.5f, 1.f}, Knot + P3{2.6f, -2.f, -1.f}, Knot + P3{0, -5.f, -2.5f}}, {2.4f, 4.0f, 3.8f, 2.0f}, 9, EMat::Crimson, 0.8f);
	for (int K = 0; K < 2; ++K)
	{
		const float L = K ? 58.f : 74.f, Y0 = K ? -6.5f : -11.f;
		const auto Tail = [&](float U, float V, float In)
		{
			const float S = U * 2 - 1, W = Lerp(2.4f, 6.4f, std::sqrt(V)), Z = 140.f - L * V, F = std::sin(S * 5.f + V * 3.f + K * 2.f);
			const FCut C = Section(ZhupanCut, Z);
			const float Y = Y0 - V * (K ? 1.f : 6.f) + S * W, X = C.C + C.A * std::sqrt(std::max(0.05f, 1.f - Y * Y / (C.B * C.B))) + 5.2f + K * 0.8f + 0.9f * F - In * (1.f - S * S);
			return FMesh::FSpot{Hunch({X, Y, Z + (V > 0.99f ? 2.f * Noise({S * 4.f, 1.f, K * 5.f}) : 0.f)}), (0.65f + 0.35f * F) * (In > 0 ? 0.5f : 1.f), 0.5f + 0.4f * F};
		};
		const auto Stripe = [](float, float V) { return V > 0.80f && V < 0.90f ? EMat::Gold : EMat::Crimson; };
		M.Sheet(8, 12, false, true, [&](float U, float V) { return Tail(U, V, 0.f); }, Stripe);
		M.Sheet(8, 12, false, false, [&](float U, float V) { return Tail(U, V, 0.5f); }, Stripe);
		for (int I = 0; I < 9; ++I) // fringe
		{
			const P3 A = Tail((I + 0.5f) / 9.f, 1.f, 0.25f).P;
			const float Drop = 6.f + 4.f * Rand(I, K, 9);
			M.Tube({A + P3{0, 0, 1.f}, A + P3{0.4f, 0.3f, -Drop * 0.5f}, A + P3{0.2f, 0.8f * (Rand(I, K, 2) - 0.5f), -Drop}}, {0.55f, 0.5f, 0.15f}, 4, EMat::Gold, Rand(I, K, 1));
		}
	}

	// ---- boots
	for (const float S : {-1.f, 1.f})
	{
		const P3 O{5.f, 11.f * S, 0};
		const float Out = 0.16f * S;
		M.Sheet(14, 18, true, true, [&](float U, float V) // from the knee down the shaft, then forward along the foot
		{
			const float A = U * 2 * Pi, T = V * 18.f;
			P3 C, X, Y; float Rx, Ry;
			if (T < 10.f) { const float K = T / 10.f; C = {-1.f + 0.6f * std::sin(K * 5.f), 0, Lerp(66.f, 13.f, K)}; X = {1, 0, 0}; Y = {0, 1, 0}; Rx = Lerp(8.6f, 6.2f, K) + 0.45f * std::sin(K * 22.f); Ry = Rx * 0.92f; }
			else
			{
				const float K = (T - 10.f) / 8.f, B = std::min(K * 2.2f, 1.f) * Pi * 0.5f;
				C = {Lerp(0.f, 31.f, std::pow(K, 1.15f)), 0, Lerp(11.f, 4.2f, std::sqrt(K)) + 6.f * std::pow(K, 5.f)};
				X = {std::cos(B), 0, std::sin(B)}; Y = {0, 1, 0};
				Rx = Lerp(6.4f, 3.6f, K) * (K > 0.99f ? 0.08f : 1.f - 0.55f * K * K); Ry = Lerp(5.8f, 5.0f, K) * (K > 0.99f ? 0.08f : 1.f - 0.45f * std::pow(K, 3.f));
			}
			const P3 Q = C + X * (std::cos(A) * Rx) + Y * (std::sin(A) * Ry);
			return FMesh::FSpot{O + P3{Q.X * std::cos(Out) - Q.Y * std::sin(Out), Q.Y * std::cos(Out) + Q.X * std::sin(Out), std::max(Q.Z, 0.4f)}, 0.75f, 0.4f + 0.3f * std::sin(T * 2.f)};
		}, [](float, float) { return EMat::Boot; });
		M.Tube({O + P3{-1, 0, 60}, O + P3{-2, -1.f * S, 100}, O + P3{-2, -2.f * S, 140}}, {7.6f, 9.f, 10.f}, 9, EMat::Dark, 0.f, 0.3f, 0.1f);
	}

	// ---- arms and the empty sleeves
	Sleeve(M, {10.f, 33.f, 206.f}, ElbowR, WristR, 1.f);
	Sleeve(M, {10.f, -33.f, 206.f}, ElbowL, WristL, 5.f);
	HangingSleeve(M, 1.f, 3.f);
	HangingSleeve(M, -1.f, 8.f);

	// ---- fur: a huge collar that runs down both edges of the coat
	std::vector<P3> Way; std::vector<float> Fat;
	const auto Edge = [&](float S, float Z) { P3 Q = CoatAt(S * CoatGap(Z), Z).P; Q.X += 1.5f; return Hunch(Q); };
	static constexpr float Low[7][2] = {{12, 2.8f}, {45, 3.0f}, {80, 3.3f}, {115, 3.7f}, {148, 4.8f}, {172, 6.6f}, {190, 8.4f}};
	static constexpr float Top[4][4] = {{13, 21, 206, 10.2f}, {5, 25, 222, 11.6f}, {-7, 21, 233, 12.0f}, {-14, 9, 238, 12.0f}};
	for (const auto& K : Low) { Way.push_back(Edge(-1.f, K[0])); Fat.push_back(K[1]); }
	for (const auto& K : Top) { Way.push_back(Hunch({K[0], -K[1], K[2]})); Fat.push_back(K[3]); }
	for (int I = 3; I >= 0; --I) { Way.push_back(Hunch({Top[I][0], Top[I][1], Top[I][2]})); Fat.push_back(Top[I][3]); }
	for (int I = 6; I >= 0; --I) { Way.push_back(Edge(1.f, Low[I][0])); Fat.push_back(Low[I][1]); }
	FurRoll(M, Way, Fat, 2.9f, 3.85f, 71, 10.f);
}

// ---------------------------------------------------------------- the whole man
struct FPose
{
	P3 Neck{17, 0, 228}, Head{30.5f, 0, 254.f};
	P3 ElbowR{8, 50, 160}, WristR{31, 47, 117}, ElbowL{12, -51, 164}, WristL{46, -25, 171};
};
inline P3 Pivot(EPart Part)
{
	const FPose Q;
	switch (Part)
	{
	case EPart::Head: return Q.Neck;
	case EPart::HandR: return Q.WristR;
	case EPart::HandL: return Q.WristL;
	default: return {};
	}
}

inline FMesh Build(EPart Part)
{
	const FPose Q;
	FMesh M;
	const auto Frame = [](P3 O, P3 Fingers, P3 Back, float Hand, float Size) // Hand: 1 right, -1 left
	{
		FFrame F;
		F.X = Unit(Fingers); F.Z = Unit(Back - F.X * Dot(Back, F.X)); F.Y = Cross(F.Z, F.X) * Hand; F.O = O;
		F.X = F.X * Size; F.Y = F.Y * Size; F.Z = F.Z * Size;
		return F;
	};
	switch (Part)
	{
	case EPart::Body: BuildClothes(M, Q.ElbowR, Q.WristR, Q.ElbowL, Q.WristL); break;
	case EPart::Head:
	{
		BuildHead(M);
		FFrame F; // looks down his nose, tipped to one side
		const float Down = 0.15f, Tip = -0.07f;
		F.X = {std::cos(Down), 0, -std::sin(Down)};
		F.Y = Unit(P3{0, std::cos(Tip), std::sin(Tip)});
		F.Z = Unit(Cross(F.X, F.Y)); F.Y = Cross(F.Z, F.X); F.O = Q.Head;
		F.X = F.X * 1.25f; F.Y = F.Y * 1.25f; F.Z = F.Z * 1.25f;
		F.Apply(M, 0, 0);
		break;
	}
	case EPart::HandR: // hangs, the fingers half spread
		BuildHand(M, {{{14, 16, 14}, {20, 20, 18}, {24, 24, 20}, {30, 26, 22}}, {9, 2, -5, -13}, 38}, Frame(Q.WristR + Unit(Q.WristR - Q.ElbowR) * 9.f, {0.42f, -0.02f, -0.9f}, {0.25f, 1.f, 0.1f}, -1.f, 1.12f), false);
		break;
	case EPart::HandL: // held before the chest, limp, with the ring
		BuildHand(M, {{{26, 22, 16}, {34, 26, 20}, {40, 30, 22}, {48, 34, 26}}, {10, 3, -5, -14}, 30}, Frame(Q.WristL + Unit(Q.WristL - Q.ElbowL) * 9.f, {0.80f, 0.42f, -0.30f}, {0.35f, -0.1f, 1.f}, 1.f, 1.12f), true);
		break;
	case EPart::Stand:
	{
		M.Lathe({0, 0, 0}, {{0.1f, 9}, {1.6f, 9}, {1.1f, 14}, {1.0f, 58}, {2.6f, 62}, {2.6f, 65}, {1.0f, 69}, {0.9f, 118}, {2.2f, 122}, {1.1f, 126}, {1.5f, 134}, {8.0f, 138}, {8.8f, 140}, {7.8f, 140}, {0.1f, 139}}, 10, EMat::Boot, 0.6f);
		for (int K = 0; K < 3; ++K)
		{
			const float A = K * 2 * Pi / 3 + 0.4f;
			const P3 D{std::cos(A), std::sin(A), 0};
			M.Tube({P3{0, 0, 13}, D * 7.f + P3{0, 0, 14}, D * 14.f + P3{0, 0, 7}, D * 19.f + P3{0, 0, 0.5f}, D * 23.f + P3{0, 0, 1.5f}}, {1.1f, 1.1f, 1.0f, 1.0f, 0.6f}, 6, EMat::Boot);
			const P3 C = D * 4.2f + P3{0, 0, 139.5f};
			const float H = K == 0 ? 17.f : K == 1 ? 10.f : 6.f;
			M.Lathe(C, {{3.0f, -0.5f}, {2.5f, 1}, {2.0f, 3}, {2.05f, H * 0.6f}, {2.25f, H - 0.6f}, {1.7f, H}, {0.1f, H - 0.7f}}, 9, EMat::Wax, 0.7f);
			for (int I = 0; I < 3; ++I) { const float B = I * 2.2f + K; const P3 R = C + P3{std::cos(B) * 2.1f, std::sin(B) * 2.1f, H - 1.f}; M.Tube({R, R + P3{0, 0, -H * 0.4f}, R + P3{0, 0, -H * 0.6f}}, {0.35f, 0.4f, 0.55f}, 5, EMat::Wax); }
			M.Lathe(C + P3{0, 0, H}, {{0.1f, 0.4f}, {0.75f, 1.6f}, {0.6f, 3.0f}, {0.05f, 5.6f}}, 6, EMat::Flame);
		}
		break;
	}
	default: break;
	}
	const P3 O = Pivot(Part);
	for (P3& P : M.P) { P = P - O; }
	M.Finish();
	return M;
}
} // namespace ash::noble
