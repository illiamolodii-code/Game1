#include "AshNatureMeshes.h"

#include "AshMeshBuilder.h"

#include <cmath>
#include <unordered_map>
#include <vector>

// The generators below only use FVector, FMath and FAshMeshBuilder, so they can be drawn without the engine.
namespace
{
using ash::FRand;

constexpr float Tau = 6.2831853f;

FVector Axis(int32 A, double S = 1.0) { return FVector(A == 0 ? S : 0.0, A == 1 ? S : 0.0, A == 2 ? S : 0.0); }
FVector Around(float A, double R = 1.0, double Z = 0.0) { return FVector(R * std::cos(A), R * std::sin(A), Z); }

/** Mesh colours, exactly as the shader sees them: FAshMeshBuilder takes care of the engine's sRGB step. */
FLinearColor Paint(float R, float G, float B = 1.f) { return FLinearColor(ash::Clamp01(R), ash::Clamp01(G), ash::Clamp01(B), 1.f); }

float Noise3(const FVector& P, uint32_t Seed) // -1..1
{
	const double FX = std::floor(P.X), FY = std::floor(P.Y), FZ = std::floor(P.Z);
	const int32_t X = static_cast<int32_t>(FX), Y = static_cast<int32_t>(FY), Z = static_cast<int32_t>(FZ);
	const float TX = ash::Smooth(static_cast<float>(P.X - FX)), TY = ash::Smooth(static_cast<float>(P.Y - FY)), TZ = ash::Smooth(static_cast<float>(P.Z - FZ));
	float L[2];
	for (int32_t K = 0; K < 2; ++K)
	{
		const uint32_t S = Seed + static_cast<uint32_t>(Z + K) * 7919u;
		L[K] = ash::Mix(ash::Mix(ash::Hash01(X, Y, S), ash::Hash01(X + 1, Y, S), TX), ash::Mix(ash::Hash01(X, Y + 1, S), ash::Hash01(X + 1, Y + 1, S), TX), TY);
	}
	return ash::Mix(L[0], L[1], TZ) * 2.f - 1.f;
}

FVector RandomDir(FRand& Rng)
{
	const float Z = Rng.In(-1.f, 1.f);
	return Around(Rng.In(0.f, Tau), std::sqrt(1.f - Z * Z), Z);
}

// ------------------------------------------------------------------------------------------ shared solid
/** Welded triangles. Normals are found at the end: smooth, weighted by area, split where the angle is sharp. */
struct FSolid
{
	struct FFace { int32 V[3]; };
	std::vector<FVector> P;
	std::vector<float> Ao, Tone;
	std::vector<FFace> Faces;
	std::unordered_map<uint64_t, int32> Lookup;

	int32 Vert(const FVector& Q, float InAo, float InTone)
	{
		auto Cell = [](double V) { return static_cast<uint64_t>(static_cast<int64_t>(std::llround(V * 20.0)) & 0x1fffff); };
		const uint64_t Key = Cell(Q.X) | Cell(Q.Y) << 21 | Cell(Q.Z) << 42;
		const auto [It, bNew] = Lookup.try_emplace(Key, static_cast<int32>(P.size()));
		if (bNew) { P.push_back(Q); Ao.push_back(InAo); Tone.push_back(InTone); }
		return It->second;
	}

	/** Out: any direction roughly away from the solid; the winding follows it. */
	void Tri(int32 A, int32 B, int32 C, const FVector& Out)
	{
		if (A == B || B == C || A == C) { return; }
		const FVector N = FVector::CrossProduct(P[B] - P[A], P[C] - P[A]);
		if (N.SizeSquared() < 1e-6) { return; }
		if (FVector::DotProduct(N, Out) < 0.0) { Faces.push_back({{A, C, B}}); }
		else { Faces.push_back({{A, B, C}}); }
	}
	void Quad(int32 A, int32 B, int32 C, int32 D, const FVector& Out) // A B C D around the edge
	{
		// the shorter diagonal folds less
		if ((P[A] - P[C]).SizeSquared() <= (P[B] - P[D]).SizeSquared()) { Tri(A, B, C, Out); Tri(A, C, D, Out); }
		else { Tri(A, B, D, Out); Tri(B, C, D, Out); }
	}

	/** Stretches the bounds to exactly this box, so the collision (made from the bounds) is the full box. */
	void Fit(const FVector& Lo, const FVector& Hi)
	{
		FVector A = P[0], B = P[0];
		for (const FVector& Q : P)
		{
			A = FVector(FMath::Min(A.X, Q.X), FMath::Min(A.Y, Q.Y), FMath::Min(A.Z, Q.Z));
			B = FVector(FMath::Max(B.X, Q.X), FMath::Max(B.Y, Q.Y), FMath::Max(B.Z, Q.Z));
		}
		for (FVector& Q : P)
		{
			Q = FVector(Lo.X + (Q.X - A.X) * (Hi.X - Lo.X) / (B.X - A.X), Lo.Y + (Q.Y - A.Y) * (Hi.Y - Lo.Y) / (B.Y - A.Y),
				Lo.Z + (Q.Z - A.Z) * (Hi.Z - Lo.Z) / (B.Z - A.Z));
		}
	}

	/** Ray-cast occlusion. Only for small meshes: the cost is vertices x faces x rays. */
	void BakeAo(double Reach, double GroundZ)
	{
		constexpr int32 Rays = 40;
		std::vector<FVector> N(P.size(), FVector::ZeroVector);
		for (const FFace& F : Faces)
		{
			const FVector C = FVector::CrossProduct(P[F.V[1]] - P[F.V[0]], P[F.V[2]] - P[F.V[0]]);
			for (const int32 V : F.V) { N[V] += C; }
		}
		for (size_t V = 0; V < P.size(); ++V)
		{
			const FVector Nrm = N[V].GetSafeNormal(), From = P[V] + Nrm * Reach * 0.01;
			FRand Rng(static_cast<uint32_t>(V) + 17u);
			float Open = 0.f;
			for (int32 R = 0; R < Rays; ++R)
			{
				const FVector D = (Nrm + RandomDir(Rng) * 0.98).GetSafeNormal(); // cosine weighted
				double Hit = Reach;
				if (D.Z < -1e-3) { Hit = FMath::Min(Hit, FMath::Max(0.0, (GroundZ - From.Z) / D.Z)); }
				for (const FFace& F : Faces)
				{
					const FVector E1 = P[F.V[1]] - P[F.V[0]], E2 = P[F.V[2]] - P[F.V[0]], H = FVector::CrossProduct(D, E2);
					const double Det = FVector::DotProduct(E1, H);
					if (std::fabs(Det) < 1e-9) { continue; }
					const FVector S = From - P[F.V[0]];
					const double U = FVector::DotProduct(S, H) / Det;
					if (U < 0.0 || U > 1.0) { continue; }
					const FVector Q = FVector::CrossProduct(S, E1);
					const double W = FVector::DotProduct(D, Q) / Det, T = FVector::DotProduct(E2, Q) / Det;
					if (W >= 0.0 && U + W <= 1.0 && T > 0.0) { Hit = FMath::Min(Hit, T); }
				}
				Open += static_cast<float>(Hit / Reach);
			}
			Ao[V] *= 0.25f + 0.75f * Open / Rays;
		}
	}

	void Emit(FAshMeshBuilder& B, float CreaseDeg, double UvPerCm, int32 Slot = 0) const
	{
		const double Limit = std::cos(CreaseDeg / 57.29578f);
		std::vector<FVector> Area(Faces.size()), Unit(Faces.size());
		std::vector<std::vector<int32>> Around(P.size());
		for (size_t F = 0; F < Faces.size(); ++F)
		{
			const FFace& T = Faces[F];
			Area[F] = FVector::CrossProduct(P[T.V[1]] - P[T.V[0]], P[T.V[2]] - P[T.V[0]]);
			Unit[F] = Area[F].GetSafeNormal();
			for (const int32 V : T.V) { Around[V].push_back(static_cast<int32>(F)); }
		}
		struct FMade { FVector N; int32 Ax, Index; };
		std::vector<std::vector<FMade>> Made(P.size());
		for (size_t F = 0; F < Faces.size(); ++F)
		{
			const FVector& U = Unit[F];
			const double AX = std::fabs(U.X), AY = std::fabs(U.Y), AZ = std::fabs(U.Z);
			const int32 Ax = AZ >= AX && AZ >= AY ? 2 : AX >= AY ? 0 : 1;
			int32 Ids[3];
			for (int32 K = 0; K < 3; ++K)
			{
				const int32 V = Faces[F].V[K];
				FVector N = FVector::ZeroVector;
				for (const int32 O : Around[V]) { if (FVector::DotProduct(Unit[O], U) > Limit) { N += Area[O]; } }
				N = N.GetSafeNormal();
				Ids[K] = -1;
				for (const FMade& M : Made[V]) { if (M.Ax == Ax && FVector::DotProduct(M.N, N) > 0.9995) { Ids[K] = M.Index; } }
				if (Ids[K] < 0)
				{
					const FVector& Q = P[V];
					const FVector2D Uv = Ax == 2 ? FVector2D(Q.X, Q.Y) : Ax == 0 ? FVector2D(Q.Y, -Q.Z) : FVector2D(Q.X, -Q.Z);
					Ids[K] = B.Vert(Q, Uv * UvPerCm, Paint(Ao[V], Tone[V]));
					B.SetNormal(Ids[K], N);
					Made[V].push_back({N, Ax, Ids[K]});
				}
			}
			B.Tri(Ids[0], Ids[1], Ids[2], Slot);
		}
	}
};

// ------------------------------------------------------------------------------------------ boulders
/** Unit icosphere with every edge cut into Freq parts: 20 x Freq x Freq triangles. */
void Geodesic(int32 Freq, std::vector<FVector>& Dirs, std::vector<FSolid::FFace>& Faces)
{
	const double T = 1.6180339887;
	const FVector C[12] = {{-1, T, 0}, {1, T, 0}, {-1, -T, 0}, {1, -T, 0}, {0, -1, T}, {0, 1, T}, {0, -1, -T}, {0, 1, -T}, {T, 0, -1}, {T, 0, 1}, {-T, 0, -1}, {-T, 0, 1}};
	const int32 F[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
		{3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
	FSolid Weld;
	for (const auto& Q : F)
	{
		auto At = [&](int32 I, int32 J)
		{
			const FVector P = C[Q[0]] + (C[Q[1]] - C[Q[0]]) * (static_cast<double>(I) / Freq) + (C[Q[2]] - C[Q[0]]) * (static_cast<double>(J) / Freq);
			return Weld.Vert(P.GetSafeNormal() * 100.0, 1.f, 1.f);
		};
		for (int32 I = 0; I < Freq; ++I)
		{
			for (int32 J = 0; J < Freq - I; ++J)
			{
				Faces.push_back({{At(I, J), At(I + 1, J), At(I, J + 1)}});
				if (I + J < Freq - 1) { Faces.push_back({{At(I + 1, J), At(I + 1, J + 1), At(I, J + 1)}}); }
			}
		}
	}
	for (const FVector& P : Weld.P) { Dirs.push_back(P * 0.01); }
}

/** Adds one stone of half size Half at Centre. */
void AddBoulder(FSolid& Out, int32 Freq, uint32_t Seed, const FVector& Centre, const FVector& Half, float Tone, bool bBake)
{
	FRand Rng(Seed);
	std::vector<FVector> Dirs;
	std::vector<FSolid::FFace> Faces;
	Geodesic(Freq, Dirs, Faces);

	// Cleavage planes: a few large ones share a tilted grain, the rest are random breaks
	struct FCut { FVector N; double H; };
	std::vector<FCut> Cuts;
	const FVector Grain = (FVector(0, 0, 1) + RandomDir(Rng) * 0.45).GetSafeNormal();
	const FVector Side = FVector::CrossProduct(Grain, RandomDir(Rng)).GetSafeNormal(), Other = FVector::CrossProduct(Grain, Side);
	Cuts.push_back({Grain, Rng.In(0.6f, 0.76f)});
	for (int32 I = 0; I < 4; ++I)
	{
		const FVector N = (I & 1 ? Other : Side) * (I & 2 ? -1.0 : 1.0);
		Cuts.push_back({(N + RandomDir(Rng) * 0.42).GetSafeNormal(), Rng.In(0.66f, 0.86f)});
	}
	for (int32 I = 0; I < 7; ++I)
	{
		FVector N = RandomDir(Rng);
		N.Z = std::fabs(N.Z) * 0.8 - 0.1;
		Cuts.push_back({N.GetSafeNormal(), Rng.In(0.74f, 0.96f)});
	}
	const double Spacing = 1.1 / Freq;
	const FVector Shift = RandomDir(Rng) * 40.0;

	std::vector<FVector> P;
	for (FVector D : Dirs)
	{
		int32 A = 0, B = 0;
		double RA = 1e9, RB = 1e9;
		for (int32 I = 0; I < static_cast<int32>(Cuts.size()); ++I)
		{
			const double C = FVector::DotProduct(Cuts[I].N, D), R = C > 0.05 ? Cuts[I].H / C : 1e9;
			if (R < RA) { B = A; RB = RA; A = I; RA = R; }
			else if (R < RB) { B = I; RB = R; }
		}
		if (RB < 1.05) // near an edge between two cuts: slide onto it, so the edge is a clean line
		{
			const FVector M = (Cuts[A].N * (1.0 / Cuts[A].H) - Cuts[B].N * (1.0 / Cuts[B].H)).GetSafeNormal();
			const double Off = FVector::DotProduct(M, D);
			if (std::fabs(Off) < Spacing * 0.42)
			{
				D = (D - M * Off).GetSafeNormal();
				RA = Cuts[A].H / FMath::Max(0.05, FVector::DotProduct(Cuts[A].N, D));
			}
		}
		const double Round = 0.97 + 0.13 * Noise3(D * 1.3 + Shift, Seed);
		double R = FMath::Min(Round, RA);
		R += 0.035 * Noise3(D * 3.1 + Shift, Seed + 3) + 0.018 * Noise3(D * 6.7 + Shift, Seed + 5);
		// a weathered ledge running with the grain
		const double Layer = FVector::DotProduct(D * R, Grain) * 3.4 + 0.5 * Noise3(D * 2.0 + Shift, Seed + 7);
		R -= 0.05 * ash::Smooth(static_cast<float>((std::fabs(Layer - std::floor(Layer) - 0.5) - 0.3) / 0.15));
		FVector Q = D * R;
		Q.Z = FMath::Max(Q.Z, -0.6 + 0.02 * Noise3(D * 4.0, Seed + 9));
		P.push_back(Q);
	}
	FVector Lo = P[0], Hi = P[0];
	for (const FVector& Q : P)
	{
		Lo = FVector(FMath::Min(Lo.X, Q.X), FMath::Min(Lo.Y, Q.Y), FMath::Min(Lo.Z, Q.Z));
		Hi = FVector(FMath::Max(Hi.X, Q.X), FMath::Max(Hi.Y, Q.Y), FMath::Max(Hi.Z, Q.Z));
	}
	std::vector<int32> Ids;
	FSolid Own;
	for (const FVector& Q : P)
	{
		const FVector N((Q.X - Lo.X) / (Hi.X - Lo.X) * 2.0 - 1.0, (Q.Y - Lo.Y) / (Hi.Y - Lo.Y) * 2.0 - 1.0, (Q.Z - Lo.Z) / (Hi.Z - Lo.Z) * 2.0 - 1.0);
		Own.P.push_back(FVector(N.X * Half.X, N.Y * Half.Y, N.Z * Half.Z));
		Own.Ao.push_back(1.f);
		Own.Tone.push_back(Tone);
	}
	for (const FSolid::FFace& F : Faces) { Own.Faces.push_back(F); }
	if (bBake) { Own.BakeAo(Half.Z * 1.3, -Half.Z * 0.75); }
	for (size_t V = 0; V < Own.P.size(); ++V)
	{
		Ids.push_back(static_cast<int32>(Out.P.size()));
		Out.P.push_back(Own.P[V] + Centre);
		Out.Ao.push_back(Own.Ao[V]);
		Out.Tone.push_back(Tone);
	}
	for (const FSolid::FFace& F : Faces) { Out.Faces.push_back({{Ids[F.V[0]], Ids[F.V[1]], Ids[F.V[2]]}}); }
}

// ------------------------------------------------------------------------------------------ hewn blocks
struct FHewn
{
	double Bevel = 5.0;   // width of the worn edge, cm
	double Uneven = 3.0;  // how far a visible face may sit back
	double Joint = 8.0;   // depth of the groove between neighbours; more than Uneven, so there are no holes
	double Rough = 0.0;   // small bumps
	float Chip = 0.2f;    // chance that a corner is broken off
	double ChipSize = 3.0;// in bevels
	double Cell = 1e9;    // longest face segment
};

/**
 * One stone filling Lo..Hi. Open[axis * 2 + (high side)]: that side is visible; the other sides touch neighbours
 * and only get the groove. Nothing leaves the box, and the top face stays exactly at Hi.Z.
 */
void AddHewn(FSolid& S, const FVector& Lo, const FVector& Hi, const bool (&Open)[6], const FHewn& L, uint32_t Seed)
{
	FRand Rng(Seed);
	const float Tone = Rng.In(0.6f, 1.f);
	const FVector Size = Hi - Lo;
	const double Small = FMath::Min(Size.X, FMath::Min(Size.Y, Size.Z));
	double Inset[8][3], Back[8][3]; // per corner: along each axis, edge width and how far that axis' face sits back
	int32 Seg[3];
	for (int32 A = 0; A < 3; ++A) { Seg[A] = FMath::Clamp(static_cast<int32>(std::ceil(Size[A] / L.Cell)), 1, 7); }
	for (int32 C = 0; C < 8; ++C)
	{
		const bool bChip = Rng.Next() < L.Chip;
		for (int32 A = 0; A < 3; ++A)
		{
			Back[C][A] = A == 2 && (C & 4) ? 0.0 : L.Uneven * Rng.Next();
			// measured from the setback of the face next door, so the worn edge never turns inside out
			const double Clear = Open[A * 2 + (C >> A & 1)] ? Back[C][A] + L.Rough * 0.9 : 0.0;
			Inset[C][A] = Clear + FMath::Min(Small * 0.25, L.Bevel * Rng.In(0.6f, 1.5f) * (bChip ? L.ChipSize * Rng.In(0.5f, 1.2f) : 1.0));
		}
	}
	const FVector Edge[2] = {Lo, Hi};
	constexpr double Overlap = 0.5;
	auto Bit = [](int32 C, int32 A) { return C >> A & 1; };

	// Corner C of the face across axis A
	auto FaceCorner = [&](int32 C, int32 A)
	{
		FVector P;
		for (int32 K = 0; K < 3; ++K)
		{
			const int32 H = Bit(C, K);
			P[K] = Edge[H][K] - (H ? 1.0 : -1.0) * (K == A ? Back[C][K] : Inset[C][K]);
		}
		return P;
	};
	auto FacePoint = [&](int32 A, int32 Side, int32 I, int32 J)
	{
		const int32 U = (A + 1) % 3, V = (A + 2) % 3;
		const double TU = static_cast<double>(I) / Seg[U], TV = static_cast<double>(J) / Seg[V];
		const int32 C = Side << A;
		FVector P = FMath::Lerp(FMath::Lerp(FaceCorner(C, A), FaceCorner(C | 1 << U, A), TU), FMath::Lerp(FaceCorner(C | 1 << V, A), FaceCorner(C | 1 << U | 1 << V, A), TU), TV);
		const bool bRimU = I == 0 || I == Seg[U], bRimV = J == 0 || J == Seg[V];
		if (L.Rough > 0.0)
		{
			const double In = Side ? -1.0 : 1.0, N = 0.5 + 0.5 * Noise3(P * 0.045, Seed);
			// faces sink a little at the rim, edges wander in the plane; the walkable top only at its rim
			const bool bTop = A == 2 && Side == 1;
			P[A] += In * L.Rough * (bTop ? (bRimU || bRimV ? 0.35 * N : 0.0) : N * (bRimU || bRimV ? 1.3 : 0.6));
			if (bRimU && !bRimV) { P[U] += (I == 0 ? 1.0 : -1.0) * L.Rough * 1.6 * FMath::Max(0.f, Noise3(P * 0.07, Seed + 1)); }
			if (bRimV && !bRimU) { P[V] += (J == 0 ? 1.0 : -1.0) * L.Rough * 1.6 * FMath::Max(0.f, Noise3(P * 0.07, Seed + 2)); }
		}
		const float Low = A == 2 && Side == 0 ? 0.5f : 1.f;
		return S.Vert(P, Low, Tone);
	};
	auto OnFace = [&](int32 A, int32 SideA, int32 B, int32 SideB, int32 T) // point T of face A's edge towards B
	{
		const int32 U = (A + 1) % 3, E = SideB ? Seg[B] : 0;
		return B == U ? FacePoint(A, SideA, E, T) : FacePoint(A, SideA, T, E);
	};
	// Bottom of the groove between face A and the neighbour behind side B, at the end EndK of axis K
	auto GrooveEnd = [&](int32 A, int32 SideA, int32 B, int32 SideB, int32 K, int32 EndK)
	{
		FVector P;
		P[A] = Edge[SideA][A] - (SideA ? 1.0 : -1.0) * L.Joint;
		P[B] = Edge[SideB][B] + (SideB ? Overlap : -Overlap); // past the joint: no pinholes where three stones meet
		P[K] = Edge[EndK][K] - (EndK ? 1.0 : -1.0) * (Open[K * 2 + EndK] ? L.Joint : -Overlap);
		return P;
	};

	for (int32 A = 0; A < 3; ++A)
	{
		const int32 U = (A + 1) % 3, V = (A + 2) % 3;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (!Open[A * 2 + Side]) { continue; }
			const FVector Out = Axis(A, Side ? 1.0 : -1.0);
			for (int32 I = 0; I < Seg[U]; ++I)
			{
				for (int32 J = 0; J < Seg[V]; ++J)
				{
					S.Quad(FacePoint(A, Side, I, J), FacePoint(A, Side, I + 1, J), FacePoint(A, Side, I + 1, J + 1), FacePoint(A, Side, I, J + 1), Out);
				}
			}
			for (int32 B = 0; B < 3; ++B)
			{
				if (B == A) { continue; }
				const int32 K = 3 - A - B;
				for (int32 SB = 0; SB < 2; ++SB)
				{
					const FVector Slope = Out + Axis(B, SB ? 1.0 : -1.0);
					const bool bOpenB = Open[B * 2 + SB];
					if (bOpenB && B < A) { continue; } // that worn edge is made once
					const FVector G0 = GrooveEnd(A, Side, B, SB, K, 0), G1 = GrooveEnd(A, Side, B, SB, K, 1);
					for (int32 T = 0; T < Seg[K]; ++T)
					{
						auto Far = [&](int32 At) { return bOpenB ? OnFace(B, SB, A, Side, At) : S.Vert(FMath::Lerp(G0, G1, static_cast<double>(At) / Seg[K]), 0.3f, Tone); };
						S.Quad(OnFace(A, Side, B, SB, T), OnFace(A, Side, B, SB, T + 1), Far(T + 1), Far(T), Slope);
					}
				}
			}
		}
	}
	for (int32 C = 0; C < 8; ++C)
	{
		int32 Ids[3], Count = 0, Hidden = -1;
		FVector Out = FVector::ZeroVector;
		for (int32 A = 0; A < 3; ++A)
		{
			Out += Axis(A, Bit(C, A) ? 1.0 : -1.0);
			if (!Open[A * 2 + Bit(C, A)]) { Hidden = A; continue; }
			const int32 U = (A + 1) % 3, V = (A + 2) % 3;
			Ids[Count++] = FacePoint(A, Bit(C, A), Bit(C, U) * Seg[U], Bit(C, V) * Seg[V]);
		}
		if (Count == 2)
		{
			const int32 A = (Hidden + 1) % 3, K = (Hidden + 2) % 3;
			Ids[Count++] = S.Vert(GrooveEnd(A, Bit(C, A), Hidden, Bit(C, Hidden), K, Bit(C, K)), 0.3f, Tone);
		}
		if (Count == 3) { S.Tri(Ids[0], Ids[1], Ids[2], Out); }
	}
}

/** Cuts 0..Length into Count uneven parts, centred on the origin. */
std::vector<double> Split(double Length, int32 Count, float Vary, FRand& Rng)
{
	std::vector<double> Out{0.0};
	double Sum = 0.0;
	for (int32 I = 0; I < Count; ++I) { Sum += 1.0 + Rng.In(-Vary, Vary); Out.push_back(Sum); }
	for (double& V : Out) { V = (V / Sum - 0.5) * Length; }
	return Out;
}
int32 Parts(double Length, double Each) { return FMath::Max(1, static_cast<int32>(std::lround(Length / Each))); }

void BuildSlab(FSolid& S, const FVector& Size, uint32_t Seed)
{
	FRand Rng(Seed);
	const bool bLongX = Size.X >= Size.Y;
	const double Long = FMath::Max(Size.X, Size.Y), Short = FMath::Min(Size.X, Size.Y);
	const bool bBeam = Short < 220.0;
	const std::vector<double> A = Split(Long, Parts(Long, bBeam ? 460.0 : 260.0), 0.22f, Rng);
	FHewn L;
	L.Bevel = 5.0; L.Uneven = bBeam ? 4.0 : 9.0; L.Joint = L.Uneven + 5.0; L.Rough = 2.6; L.Chip = 0.3f; L.ChipSize = 2.6; L.Cell = 125.0;
	const int32 Rows = Parts(Short, 270.0);
	for (size_t I = 0; I + 1 < A.size(); ++I)
	{
		const std::vector<double> B = Split(Short, Rows, 0.25f, Rng);
		for (int32 J = 0; J < Rows; ++J)
		{
			const bool bA0 = I == 0, bA1 = I + 2 == A.size(), bB0 = J == 0, bB1 = J == Rows - 1;
			const FVector Lo = bLongX ? FVector(A[I], B[J], -Size.Z * 0.5) : FVector(B[J], A[I], -Size.Z * 0.5);
			const FVector Hi = bLongX ? FVector(A[I + 1], B[J + 1], Size.Z * 0.5) : FVector(B[J + 1], A[I + 1], Size.Z * 0.5);
			const bool Open[6] = {bLongX ? bA0 : bB0, bLongX ? bA1 : bB1, bLongX ? bB0 : bA0, bLongX ? bB1 : bA1, true, true};
			AddHewn(S, Lo, Hi, Open, L, Rng.S);
			Rng.Next();
		}
	}
}

void BuildMasonry(FSolid& S, const FVector& Size, uint32_t Seed)
{
	FRand Rng(Seed);
	const double Wide = FMath::Max(Size.X, Size.Y);
	const double CourseH = Wide > 1000.0 && Size.Z > 2000.0 ? 175.0 : Wide > 600.0 ? 105.0 : 120.0;
	const double Length = CourseH * 1.95;
	FHewn L;
	L.Bevel = 5.0 + CourseH * 0.015; L.Uneven = 5.0 + CourseH * 0.03; L.Joint = L.Uneven + 6.0; L.Chip = 0.16f; L.ChipSize = 2.4;
	const std::vector<double> Z = Split(Size.Z, Parts(Size.Z, CourseH), 0.18f, Rng);
	for (size_t K = 0; K + 1 < Z.size(); ++K)
	{
		const bool bTop = K + 2 == Z.size();
		// odd courses have one stone more or less, so the vertical joints do not line up
		auto Cuts = [&](double Len) { const int32 N = Parts(Len, Length); return Split(Len, N > 1 ? N + (K & 1 ? 1 : 0) : (Len > Length * 0.75 && K & 1 ? 2 : 1), 0.2f, Rng); };
		const std::vector<double> X = Cuts(Size.X), Y = Cuts(Size.Y);
		for (size_t I = 0; I + 1 < X.size(); ++I)
		{
			for (size_t J = 0; J + 1 < Y.size(); ++J)
			{
				const bool Open[6] = {I == 0, I + 2 == X.size(), J == 0, J + 2 == Y.size(), false, bTop};
				Rng.Next();
				if (Open[0] || Open[1] || Open[2] || Open[3] || bTop) { AddHewn(S, FVector(X[I], Y[J], Z[K]), FVector(X[I + 1], Y[J + 1], Z[K + 1]), Open, L, Rng.S); }
			}
		}
	}
}

void BuildColumn(FSolid& S, const FVector& Size, bool bCapital, uint32_t Seed)
{
	constexpr int32 Sides = 14;
	FRand Rng(Seed);
	const double W = FMath::Min(Size.X, Size.Y);
	double Top = Size.Z * 0.5;
	const double Bottom = -Top;
	if (bCapital)
	{
		const double H = FMath::Clamp(W * 0.3, 30.0, 90.0);
		FHewn L;
		L.Bevel = 3.5 + W * 0.01; L.Uneven = W * 0.012; L.Rough = 1.5; L.Chip = 0.35f; L.ChipSize = 3.2; L.Cell = W * 0.55;
		const bool Open[6] = {true, true, true, true, true, true};
		AddHewn(S, FVector(-Size.X * 0.5, -Size.Y * 0.5, Top - H), FVector(Size.X * 0.5, Size.Y * 0.5, Top), Open, L, Rng.S);
		Rng.Next();
		Top -= H * 0.97;
	}
	const double Full = W * (bCapital ? 0.44 : 0.49), Depth = W * 0.055, Bevel = 2.5 + W * 0.015;
	const std::vector<double> Z = Split(Top - Bottom, Parts(Top - Bottom, FMath::Max(85.0, W * 0.8)), 0.22f, Rng);
	const double Mid = (Top + Bottom) * 0.5;
	for (size_t K = 0; K + 1 < Z.size(); ++K)
	{
		const double Z0 = Z[K] + Mid, Z1 = Z[K + 1] + Mid;
		const bool bTop = K + 2 == Z.size(), bNeck = bTop && bCapital;
		const FVector Off = Around(Rng.In(0.f, Tau), W * 0.018 * Rng.Next());
		const double R = Full - W * 0.022 * Rng.Next();
		const float Tone = Rng.In(0.6f, 1.f), Bite = Rng.In(0.f, Tau), BiteDeep = Rng.Next() < 0.45f ? Rng.In(0.04f, 0.1f) : 0.f;
		const bool bBiteTop = Rng.Next() < 0.5f;
		int32 Ring[4][Sides];
		for (int32 I = 0; I < Sides; ++I)
		{
			const float A = I * Tau / Sides;
			const double Local = W * (0.012 * Noise3(Around(A, 1.6, Z0 * 0.01), Seed));
			// a bite is missing from the upper or the lower rim
			const double Hole = BiteDeep * W * ash::Smooth(static_cast<float>((std::cos(A - Bite) - 0.55) / 0.35));
			const double RLo = R - FMath::Abs(Local) - (bBiteTop ? 0.0 : Hole), RHi = (bNeck ? Full * 1.07 : R) - FMath::Abs(Local) - (bBiteTop ? Hole : 0.0);
			Ring[0][I] = S.Vert(Around(A, Full - Depth, Z0), 0.3f, Tone);
			Ring[1][I] = S.Vert(Off + Around(A, RLo, Z0 + Bevel + (bBiteTop ? 0.0 : Hole * 1.4)), 0.95f, Tone);
			Ring[2][I] = S.Vert(Off + Around(A, RHi, Z1 - Bevel - (bBiteTop ? Hole * 1.4 : 0.0)), bNeck ? 0.6f : 0.95f, Tone);
			Ring[3][I] = S.Vert(Around(A, Full - Depth, Z1), bTop ? 1.f : 0.3f, Tone);
		}
		for (int32 I = 0; I < Sides; ++I)
		{
			const int32 N = (I + 1) % Sides;
			const FVector Out = Around((I + 0.5f) * Tau / Sides);
			for (int32 Q = 0; Q < 3; ++Q) { S.Quad(Ring[Q][I], Ring[Q][N], Ring[Q + 1][N], Ring[Q + 1][I], Out + Axis(2, 0.4 * (Q - 1))); }
		}
		if (bTop && !bCapital)
		{
			const int32 C = S.Vert(FVector(0, 0, Z1), 1.f, Tone);
			for (int32 I = 0; I < Sides; ++I) { S.Tri(C, Ring[3][I], Ring[3][(I + 1) % Sides], Axis(2)); }
		}
	}
}

void BuildMonolith(FSolid& S, const FVector& Size, uint32_t Seed)
{
	constexpr int32 Sides = 18;
	FRand Rng(Seed);
	const int32 Rings = FMath::Clamp(Parts(Size.Z, FMath::Min(Size.X, Size.Y) * 0.36), 8, 12);
	struct FCut { FVector N; double H; };
	std::vector<FCut> Cuts;
	const double Tall = Size.Z / FMath::Min(Size.X, Size.Y);
	for (int32 I = 0; I < 9; ++I)
	{
		const float A = (I + Rng.In(-0.35f, 0.35f)) * Tau / 9.f;
		const FVector N = (Around(A) + Axis(2, Rng.In(-0.02f, 0.16f))).GetSafeNormal();
		Cuts.push_back({N, Rng.In(0.80f, 0.98f)});
	}
	for (int32 I = 0; I < 5; ++I) // the broken head
	{
		const FVector N = (Around(Rng.In(0.f, Tau)) + Axis(2, Rng.In(0.35f, 1.1f))).GetSafeNormal();
		Cuts.push_back({N, N.Z * Tall + Rng.In(0.35f, 0.7f) * std::sqrt(1.0 - N.Z * N.Z)});
	}
	const float Tone = Rng.In(0.7f, 1.f), Turn = Rng.In(0.f, Tau);
	std::vector<std::vector<int32>> Ring(Rings + 1);
	for (int32 K = 0; K <= Rings; ++K)
	{
		const double T = static_cast<double>(K) / Rings, Z = (T * 2.0 - 1.0) * Tall;
		for (int32 I = 0; I < Sides; ++I)
		{
			const float A = Turn + (I + 0.5f * (K & 1)) * Tau / Sides;
			const FVector D = Around(A);
			const double Box = std::pow(std::pow(std::fabs(D.X), 5.0) + std::pow(std::fabs(D.Y), 5.0), -0.2);
			double R = Box * (1.0 - 0.10 * T * T);
			for (const FCut& C : Cuts)
			{
				const double Dot = FVector::DotProduct(C.N, D);
				if (Dot > 0.05) { R = FMath::Min(R, FMath::Max(0.3, (C.H - C.N.Z * Z) / Dot)); }
			}
			const FVector Q(D.X * R, D.Y * R, Z);
			R -= 0.05 + 0.05 * Noise3(Q * 1.4, Seed) + 0.03 * Noise3(Q * 3.3, Seed + 1);
			Ring[K].push_back(S.Vert(FVector(D.X * R * Size.X * 0.5, D.Y * R * Size.Y * 0.5, Z / Tall * Size.Z * 0.5 - (K == Rings ? 0.1 * Size.X * FMath::Max(0.f, Noise3(Q * 2.0, Seed + 2)) : 0.0)),
				0.95f, Tone));
		}
	}
	for (int32 K = 0; K < Rings; ++K)
	{
		for (int32 I = 0; I < Sides; ++I)
		{
			const int32 N = (I + 1) % Sides;
			const FVector Out = Around(Turn + (I + 0.5f) * Tau / Sides);
			if (K & 1) { S.Tri(Ring[K][I], Ring[K][N], Ring[K + 1][N], Out); S.Tri(Ring[K][I], Ring[K + 1][N], Ring[K + 1][I], Out); }
			else { S.Tri(Ring[K][I], Ring[K][N], Ring[K + 1][I], Out); S.Tri(Ring[K][N], Ring[K + 1][N], Ring[K + 1][I], Out); }
		}
	}
	const int32 C = S.Vert(FVector(0, 0, Size.Z * 0.5), 1.f, Tone);
	for (int32 I = 0; I < Sides; ++I) { S.Tri(C, Ring[Rings][I], Ring[Rings][(I + 1) % Sides], Axis(2)); }
}

// ------------------------------------------------------------------------------------------ wood
/** Tapered round stick through the given points. The last radius may be 0: then it ends in a point. */
void AddStick(FAshMeshBuilder& B, const std::vector<FVector>& P, const std::vector<double>& R, int32 Sides, int32 Slot, float Tone, float Flare, uint32_t Seed, bool bPlant, float Shade = 1.f)
{
	const int32 Last = static_cast<int32>(P.size()) - 1;
	std::vector<std::vector<int32>> Ring(P.size());
	const FVector Dir = (P[Last] - P[0]).GetSafeNormal();
	const FVector X = FVector::CrossProduct(Dir, std::fabs(Dir.Z) > 0.8 ? FVector(1, 0, 0) : FVector(0, 0, 1)).GetSafeNormal(), Y = FVector::CrossProduct(Dir, X);
	double Along = 0.0;
	for (int32 K = 0; K <= Last; ++K)
	{
		if (K > 0) { Along += (P[K] - P[K - 1]).Size(); }
		const float T = static_cast<float>(K) / Last;
		const FLinearColor Col = bPlant ? Paint(T, Tone) : Paint(ash::Mix(1.f, Shade, ash::Smooth(T * 4.f)), Tone, 0.f);
		if (R[K] <= 0.0) { Ring[K].assign(Sides + 1, B.Vert(P[K], FVector2D(0.5, Along * 0.1), Col)); continue; }
		for (int32 I = 0; I <= Sides; ++I) // the seam is doubled for the UVs
		{
			const float A = (I % Sides) * Tau / Sides;
			const FVector N = X * std::cos(A) + Y * std::sin(A);
			const double Lobe = 1.0 + (K == 0 ? Flare * (0.5 + 0.5 * Noise3(N * 2.2, Seed)) : 0.05 * Noise3(N * 2.0 + Dir * K, Seed + 1));
			Ring[K].push_back(B.Vert(P[K] + N * R[K] * Lobe, FVector2D(static_cast<double>(I) / Sides, Along * 0.1), Col));
			B.SetNormal(Ring[K].back(), N);
		}
	}
	for (int32 K = 0; K < Last; ++K)
	{
		for (int32 I = 0; I < Sides; ++I)
		{
			B.Tri(Ring[K][I], Ring[K][I + 1], Ring[K + 1][I + 1], Slot);
			B.Tri(Ring[K][I], Ring[K + 1][I + 1], Ring[K + 1][I], Slot);
		}
	}
}

struct FTreeShape
{
	FRand Rng;
	uint32_t Seed;
	float Lean, LeanDir, Bow, BowDir, Radius, CrownLow, WindDir, Flag, Ragged;
	explicit FTreeShape(int32 Variant) : Rng(Variant * 6151u + 77u), Seed(Variant * 6151u + 77u)
	{
		Lean = Rng.In(0.5f, 3.f); LeanDir = Rng.In(0.f, Tau); Bow = Rng.In(0.4f, 1.8f); BowDir = Rng.In(0.f, Tau);
		Radius = Rng.In(18.f, 21.5f); CrownLow = Rng.In(13.f, 25.f); WindDir = Rng.In(0.f, Tau);
		Flag = Rng.In(0.1f, 0.4f); Ragged = Rng.In(0.15f, 0.32f);
	}
	FVector Axis(float Z) const
	{
		const float T = Z / 100.f;
		return Around(LeanDir, Lean * T * T) + Around(BowDir, Bow * std::sin(T * 6.f)) + FVector(0, 0, Z);
	}
	double Trunk(float Z) const { return 1.75 * std::pow(FMath::Max(0.0, 1.0 - Z / 101.0), 0.85) + 0.06; }
	/** Crown radius: narrow spire, widest low down, shorter against the wind. */
	float Reach(float Z, float A) const
	{
		const float T = ash::Clamp01((Z - CrownLow) / (99.f - CrownLow));
		const float Shape = std::pow(1.f - T, 0.8f) * (0.72f + 0.28f * ash::Smooth(T / 0.16f));
		return (1.2f + Radius * Shape) * (1.f - Flag * (0.5f + 0.5f * std::cos(A - WindDir)));
	}
	float Slope(float Z) const { return ash::Mix(-0.34f, 0.62f, ash::Clamp01((Z - CrownLow) / (100.f - CrownLow))); } // rise per length
};

/** A card hanging from a drooping rib. Detail 2: folded and bent, 8 triangles; 1: only folded, 4; 0: flat, 2. */
void AddBranch(FAshMeshBuilder& B, const FTreeShape& Tree, float Z, float A, float Len, float Rise, double Width, double Fold, float Roll, float Tone, int32 Detail)
{
	const FVector Root = Tree.Axis(Z), Dir = Around(A), Flat = Around(A + Tau * 0.25f);
	const FVector Side = (Flat * std::cos(Roll) + FVector(0, 0, 1) * std::sin(Roll)).GetSafeNormal();
	const int32 Rows = Detail == 2 ? 2 : 1, Cols = Detail > 0 ? 2 : 1;
	int32 Ids[3][3];
	for (int32 K = 0; K <= Rows; ++K)
	{
		const float T = static_cast<float>(K) / Rows;
		// leaves the trunk upwards, sags under its weight, lifts again at the tip
		const double H = Len * (Rise * T - 0.42f * T * (1.f - T) * (1.f - Rise));
		const FVector Rib = Root + Dir * (Len * T * (1.f - 0.12f * std::fabs(Rise))) + FVector(0, 0, H);
		const double Half = Width * 0.5 * (K == 0 ? 0.8 : 1.0);
		for (int32 C = 0; C <= Cols; ++C)
		{
			const double U = static_cast<double>(C) / Cols, S = U * 2.0 - 1.0;
			const FVector P = Rib + Side * (S * Half) - FVector(0, 0, Fold * Half * std::fabs(S) * (0.6 + 0.4 * T));
			const FVector Axis = Tree.Axis(FMath::Clamp(static_cast<float>(P.Z), 0.f, 100.f));
			const FVector Away = FVector(P.X - Axis.X, P.Y - Axis.Y, 0.0) * (1.0 / FMath::Max(4.0, static_cast<double>(Tree.Radius)));
			const float Depth = ash::Clamp01(static_cast<float>(Away.Size()) * 20.f / FMath::Max(3.f, Tree.Reach(Z, A)));
			const float Ao = (0.38f + 0.62f * std::pow(Depth, 0.8f)) * (0.72f + 0.28f * ash::Clamp01(Z / 80.f));
			Ids[K][C] = B.Vert(P, FVector2D(U, T), Paint(Ao, Tone, T * ash::Clamp01(0.35f + Z / 130.f)));
			B.SetNormal(Ids[K][C], Away.GetSafeNormal() * (0.35 + 0.65 * Depth) + Dir * 0.25 + FVector(0, 0, 0.5 + 0.35 * Z / 100.0));
		}
	}
	for (int32 K = 0; K < Rows; ++K) { for (int32 C = 0; C < Cols; ++C) { B.Quad(Ids[K][C], Ids[K + 1][C], Ids[K + 1][C + 1], Ids[K][C + 1], 1); } }
}

/** The top shoot: upright sprays, two of them crossed. */
void AddLeader(FAshMeshBuilder& B, const FTreeShape& Tree, float From, double Half, int32 Count)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector Low = Tree.Axis(From), High = Tree.Axis(100.f), Side = Around(I * Tau * 0.25f + 0.4f, Half);
		const FLinearColor C0 = Paint(0.8f, 0.5f, 0.5f), C1 = Paint(1.f, 0.5f, 1.f);
		const int32 V[4] = {B.Vert(Low - Side, FVector2D(0, 0), C0), B.Vert(Low + Side, FVector2D(1, 0), C0), B.Vert(High + Side, FVector2D(1, 1), C1), B.Vert(High - Side, FVector2D(0, 1), C1)};
		for (int32 K = 0; K < 4; ++K) { B.SetNormal(V[K], (K == 1 || K == 2 ? Side : Side * -1.0) * 0.4 + FVector(0, 0, 1)); }
		B.Quad(V[0], V[1], V[2], V[3], 1);
	}
}

void AddTrunk(FAshMeshBuilder& B, const FTreeShape& Tree, const std::vector<float>& Heights, int32 Sides, float Flare)
{
	std::vector<FVector> P;
	std::vector<double> R;
	for (const float Z : Heights) { P.push_back(Tree.Axis(Z)); R.push_back(Z >= 97.f ? 0.0 : Tree.Trunk(Z)); }
	AddStick(B, P, R, Sides, 0, 0.8f, Flare, Tree.Seed, false, 0.5f);
}
} // namespace

// ============================================================================================ public
UStaticMesh* AshMesh::Rock(UObject* Outer, UMaterialInterface* Mat, int32 Variant)
{
	FSolid S;
	AddBoulder(S, 4, Variant * 7349u + 11u, FVector::ZeroVector, FVector(50, 50, 50), 0.7f + 0.3f * ash::Hash01(Variant, 3, 7), true);
	FAshMeshBuilder B;
	S.Emit(B, 32.f, 0.01);
	return B.Finish(Outer, {Mat}, true);
}

UStaticMesh* AshMesh::Conifer(UObject* Outer, UMaterialInterface* BarkMat, UMaterialInterface* LeafMat, int32 Variant)
{
	FTreeShape Tree(Variant);
	FRand Rng(Tree.Seed + 5u);
	FAshMeshBuilder B;
	AddTrunk(B, Tree, {-3.f, 3.5f, 22.f, 45.f, 70.f, 98.f}, 6, 1.1f);

	// Dead lower branches: bare, broken, hanging
	const int32 Dead = 5;
	for (int32 I = 0; I < Dead; ++I)
	{
		const float Z = ash::Mix(7.f, Tree.CrownLow + 8.f, (I + Rng.Next()) / Dead), A = I * 2.4f + Rng.In(-0.5f, 0.5f), Len = Rng.In(4.f, 11.f);
		const FVector Root = Tree.Axis(Z), Dir = Around(A);
		AddStick(B, {Root, Root + Dir * Len * 0.55 + FVector(0, 0, Len * Rng.In(-0.12f, 0.1f)), Root + Around(A + Rng.In(-0.3f, 0.3f)) * Len + FVector(0, 0, -Len * Rng.In(0.1f, 0.45f))},
			{0.42, 0.24, 0.0}, 3, 0, 0.9f, 0.f, Tree.Seed, false);
	}

	// Living branches climb the trunk in a spiral, loosely gathered into whorls
	constexpr int32 Branches = 74;
	const float Start = Rng.In(0.f, Tau);
	for (int32 I = 0; I < Branches; ++I)
	{
		const float T = (I + 0.5f) / Branches, Row = std::pow(T, 1.12f) * 13.f;
		const float Gathered = std::floor(Row) + ash::Mix(Row - std::floor(Row), 0.5f, 0.35f);
		const float Z = ash::Mix(Tree.CrownLow, 95.f, Gathered / 13.f) + Rng.In(-1.6f, 1.6f), A = Start + I * 2.39996f + Rng.In(-0.35f, 0.35f);
		const float Loss = Rng.Next(), Vary = Rng.In(1.f - Tree.Ragged, 1.f + Tree.Ragged * 0.5f), Rise = Tree.Slope(Z) + Rng.In(-0.14f, 0.14f);
		const float Roll = Rng.In(-0.5f, 0.5f), Tone = Rng.Next(), Wide = Rng.In(0.8f, 1.05f);
		if (Loss < Tree.Ragged * 0.3f && T < 0.8f) { continue; } // torn off by the wind
		const float Len = Tree.Reach(Z, A) * Vary;
		AddBranch(B, Tree, Z, A, Len, Rise, FMath::Max(4.5f, Len * Wide), 0.85, Roll, Tone, T < 0.72f ? 2 : 1);
	}
	AddLeader(B, Tree, 88.f, 1.9, 2);
	return B.Finish(Outer, {BarkMat, LeafMat}, false);
}

UStaticMesh* AshMesh::ConiferFar(UObject* Outer, UMaterialInterface* BarkMat, UMaterialInterface* LeafMat, int32 Variant)
{
	FTreeShape Tree(Variant);
	FRand Rng(Tree.Seed + 9u);
	FAshMeshBuilder B;
	AddTrunk(B, Tree, {-3.f, 97.f}, 3, 0.3f);
	constexpr int32 Layers = 7, Each = 4;
	const float Step = (88.f - Tree.CrownLow) / Layers;
	for (int32 I = 0; I < Layers * Each; ++I)
	{
		const float Row = (I + 0.5f) / Each, Z = Tree.CrownLow + Step * Row, A = I * 2.39996f + Rng.In(-0.2f, 0.2f), Len = Tree.Reach(Z, A) * Rng.In(1.f, 1.15f);
		// steep cards, tilted to both sides: from anywhere some of them face the viewer, also from a tower above
		AddBranch(B, Tree, Z, A, Len, Tree.Slope(Z) * 0.7f - 0.1f, FMath::Clamp(Len * 1.05f, 7.f, 17.f), 0.0, I & 1 ? 1.05f : -1.05f, Rng.Next(), 0);
	}
	AddLeader(B, Tree, 82.f, 3.2, 1);
	return B.Finish(Outer, {BarkMat, LeafMat}, false);
}

namespace
{
/** Trunk, limbs and twigs of one tree. Made once from the seed; near and far models draw more or less of it. */
struct FLimbs
{
	struct FStick { std::vector<FVector> P; std::vector<double> R; int32 Depth; };
	struct FTip { FVector P, Dir; double Size; };
	std::vector<FStick> Sticks;
	std::vector<FTip> Tips;
	FRand Rng;
	int32 Wood, Most;
	float Crook, Spread, Lift, Shorter;

	FLimbs(int32 InWood, int32 Variant) : Rng(Variant * 4177u + InWood * 911u + 31u), Wood(InWood)
	{
		Most = Wood == ash::Willow ? 3 : 4;
		Crook = Wood == ash::Dead ? 0.36f : Wood == ash::Oak ? 0.24f : 0.16f;
		Spread = Wood == ash::Dead ? 0.95f : Wood == ash::Oak ? 0.88f : 0.8f;
		Lift = Wood == ash::Dead ? 0.05f : Wood == ash::Oak ? 0.10f : 0.22f;
		Shorter = Wood == ash::Dead ? 0.78f : 0.76f;
		if (Wood == ash::Pine) { GrowPine(); }
		else { Grow(FVector(0, 0, -2), (FVector(0, 0, 1) + RandomDir(Rng) * 0.12).GetSafeNormal(), Wood == ash::Dead ? 27.0 : 22.0, Wood == ash::Dead ? 2.7 : 3.4, 0); }
		double Top = 1.0;
		for (const FStick& S : Sticks) { for (const FVector& Q : S.P) { Top = FMath::Max(Top, Q.Z); } }
		const double K = 100.0 / Top;
		for (FStick& S : Sticks) { for (FVector& Q : S.P) { Q = Q * K; } for (double& R : S.R) { R *= K; } }
		for (FTip& T : Tips) { T.P = T.P * K; T.Size *= K; }
	}
	void Grow(FVector P, FVector Dir, double Len, double R, int32 Depth)
	{
		const int32 Segs = Depth == 0 ? 4 : Depth < 3 ? 3 : 2;
		const bool bSnapped = Wood == ash::Dead && Depth > 0 && Rng.Next() < 0.16f, bLast = Depth == Most;
		FStick S;
		S.Depth = Depth;
		S.P.push_back(P); S.R.push_back(R);
		for (int32 K = 1; K <= Segs; ++K)
		{
			Dir = (Dir + RandomDir(Rng) * Crook + FVector(0, 0, Lift)).GetSafeNormal();
			P = P + Dir * (Len / Segs);
			S.P.push_back(P);
			S.R.push_back(bLast && K == Segs ? 0.0 : R * (1.0 - 0.38 * K / Segs));
			if (!bLast && Depth > 0 && K < Segs && Rng.Next() < 0.35f) { Branch(P, Dir, Len * 0.6, R * 0.42, FMath::Max(Depth + 1, Most - 1)); }
		}
		Sticks.push_back(S);
		if (bLast) { Tips.push_back({P, Dir, Len}); return; }
		if (bSnapped) { return; }
		const int32 Kids = Depth == 0 ? 3 : Rng.Next() < 0.4f ? 3 : 2;
		const float Turn = Rng.In(0.f, Tau);
		const FVector X = FVector::CrossProduct(Dir, std::fabs(Dir.Z) > 0.8 ? FVector(1, 0, 0) : FVector(0, 0, 1)).GetSafeNormal(), Y = FVector::CrossProduct(Dir, X);
		for (int32 K = 0; K < Kids; ++K)
		{
			const float A = Turn + K * Tau / Kids + Rng.In(-0.4f, 0.4f), Open = Spread * Rng.In(0.55f, 1.15f);
			Grow(P, (Dir + (X * std::cos(A) + Y * std::sin(A)) * Open).GetSafeNormal(), Len * Shorter * Rng.In(0.8f, 1.15f), R * 0.60, Depth + 1);
		}
	}
	void Branch(const FVector& P, const FVector& Dir, double Len, double R, int32 Depth) { Grow(P, (Dir * 0.4 + RandomDir(Rng)).GetSafeNormal(), Len, R, Depth); }
	void GrowPine() // a bare mast, limbs only near the top, flat clouds of needles
	{
		FStick Mast;
		Mast.Depth = 0;
		const float Lean = Rng.In(0.f, Tau), Bow = Rng.In(2.f, 7.f);
		const auto At = [&](float Z) { return Around(Lean, Bow * std::sin(Z * 0.02f) + 1.2 * std::sin(Z * 0.09f), Z); };
		for (const float Z : {-2.f, 14.f, 32.f, 50.f, 68.f, 84.f, 96.f}) { Mast.P.push_back(At(Z)); Mast.R.push_back(Z > 95.f ? 0.3 : 1.65 * (1.0 - Z * 0.0072)); }
		Sticks.push_back(Mast);
		constexpr int32 Num = 17;
		for (int32 K = 0; K < Num; ++K)
		{
			const float T = (K + Rng.Next()) / Num, Z = ash::Mix(56.f, 96.f, T), A = K * 2.39996f;
			const bool bBare = K < 3; // old broken stumps under the crown
			const double Len = (bBare ? 6.0 : ash::Mix(19.f, 8.f, T)) * Rng.In(0.75f, 1.2f);
			const FVector Dir = Around(A), Root = At(Z), Mid = Root + Dir * (Len * 0.55) + FVector(0, 0, Len * 0.10), End = Root + Dir * Len + FVector(0, 0, Len * Rng.In(0.2f, 0.45f));
			Sticks.push_back({{Root, Mid, End}, {0.55, 0.36, 0.0}, 2});
			if (!bBare) { Tips.push_back({End, Dir, 8.0}); Tips.push_back({Mid + FVector(0, 0, 1.5), (Dir + RandomDir(Rng) * 0.6).GetSafeNormal(), 7.0}); }
		}
		Tips.push_back({At(97.f), FVector(0.3, 0, 1), 7.0});
	}
};

/** A spray of leaves. Its light comes from the shape of the whole crown, not from the flat card. */
void AddSpray(FAshMeshBuilder& B, const FVector& Root, const FVector& Along, const FVector& Side, const FVector& Heart, float Tone, float Free)
{
	const FVector Out = (Root + Along * 0.5 - Heart).GetSafeNormal();
	const float Ao = ash::Clamp01(0.55f + 0.45f * static_cast<float>(Out.Z));
	const int32 V[4] = {B.Vert(Root - Side, FVector2D(0, 0), Paint(Ao * 0.8f, Tone, 0.3f)), B.Vert(Root + Side, FVector2D(1, 0), Paint(Ao * 0.8f, Tone, 0.3f)),
		B.Vert(Root + Along + Side, FVector2D(1, 1), Paint(Ao, Tone, Free)), B.Vert(Root + Along - Side, FVector2D(0, 1), Paint(Ao, Tone, Free))};
	for (const int32 I : V) { B.SetNormal(I, Out + FVector(0, 0, 0.5)); }
	B.Quad(V[0], V[1], V[2], V[3], 1);
}
}

UStaticMesh* AshMesh::Tree(UObject* Outer, UMaterialInterface* BarkMat, UMaterialInterface* LeafMat, int32 Wood, int32 Variant, bool bFar)
{
	const FLimbs L(Wood, Variant);
	FAshMeshBuilder B;
	static constexpr int32 Sides[] = {7, 5, 4, 3, 3};
	const int32 Deepest = !bFar ? 9 : Wood == ash::Dead ? 3 : 2;
	for (const FLimbs::FStick& S : L.Sticks)
	{
		if (S.Depth > Deepest) { continue; }
		if (bFar) { AddStick(B, {S.P.front(), S.P.back()}, {S.R.front() * 1.15, S.R.back()}, 3, 0, 0.8f, 0.f, Variant + 3u, false, 0.8f); }
		else { AddStick(B, S.P, S.R, Sides[FMath::Min(S.Depth, 4)], 0, 0.85f, S.Depth == 0 ? 1.2f : 0.f, Variant + 3u, false, 0.8f); }
	}
	if (Wood == ash::Dead) { return B.Finish(Outer, {BarkMat}, false); }

	FRand Rng(Variant * 77u + Wood + 5u);
	const FVector Heart(0, 0, Wood == ash::Pine ? 72 : 55);
	for (size_t K = 0; K < L.Tips.size(); ++K)
	{
		if (bFar && K % 2) { continue; }
		const FLimbs::FTip& T = L.Tips[K];
		const double Big = bFar ? 1.55 : 1.0;
		const float Tone = Rng.Next(), A = Rng.In(0.f, Tau);
		if (Wood == ash::Willow) // long curtains
		{
			for (int32 C = 0; C < (bFar ? 1 : 3); ++C)
			{
				const FVector Root = T.P + RandomDir(Rng) * 3.0;
				const double Long = FMath::Min(Root.Z - 4.0, static_cast<double>(Rng.In(24.f, 46.f)));
				AddSpray(B, Root, Around(A + C, 3.0, -Long), Around(A + C * 1.1f, 4.2 * Big), Heart, Tone, 1.f);
			}
			continue;
		}
		const double Size = (Wood == ash::Pine ? 12.0 : 15.0) * Big;
		for (int32 C = 0; C < (bFar ? 2 : 4); ++C)
		{
			const float Turn = A + C * Tau * 0.25f;
			const FVector Way = (T.Dir * 0.5 + Around(Turn) + FVector(0, 0, Rng.In(-0.2f, 0.45f))).GetSafeNormal();
			const FVector Side = (Around(Turn + Tau * 0.25f) + FVector(0, 0, Wood == ash::Pine ? 0.3 : Rng.In(-0.9f, 0.9f))).GetSafeNormal();
			AddSpray(B, T.P - Way * Size * 0.35, Way * Size, Side * (Size * 0.46), Heart, Tone, 0.8f);
		}
	}
	return B.Finish(Outer, {BarkMat, LeafMat}, false);
}

UStaticMesh* AshMesh::StoneBlock(UObject* Outer, UMaterialInterface* Mat, int32 Variant)
{
	FSolid S;
	FHewn L;
	L.Bevel = 2.6; L.Uneven = 1.8; L.Rough = 2.6; L.Chip = 0.45f; L.ChipSize = 3.4; L.Cell = 34.0;
	const bool Open[6] = {true, true, true, true, true, true};
	const FVector Half(50, 50, 50);
	AddHewn(S, Half * -1.0, Half, Open, L, Variant * 9176u + 5u);
	S.Fit(Half * -1.0, Half);
	FAshMeshBuilder B;
	S.Emit(B, 50.f, 0.01);
	return B.Finish(Outer, {Mat}, true);
}

namespace
{
	constexpr double StepLog = 0.3; // neighbouring sizes differ by e^0.3, so an instance is scaled by 0.86..1.16 at most
	double FromStep(int32 S) { return std::exp(S * StepLog); }
}

AshMesh::FStonePick AshMesh::PickStone(const FVector& SizeM, bool bCarries, int32 Hash)
{
	FStonePick Out;
	const double Wide = FMath::Max(SizeM.X, SizeM.Y), Thin = FMath::Min(SizeM.X, SizeM.Y), Tall = SizeM.Z;
	const bool bSquare = Wide < Thin * 1.25;
	if (Tall < Thin * 0.6 || (Tall < 2.0 && Wide > Thin * 2.0)) { Out.Kind = EStone::Slab; }
	else if (bSquare && Wide > 4.0 && Wide < 5.0 && Tall > Wide * 1.5) { Out.Kind = EStone::Monolith; }
	else if (bSquare && Wide < 3.3 && Tall > Wide * 1.6) { Out.Kind = bCarries ? EStone::Column : EStone::Broken; }
	else if (Wide > 3.0) { Out.Kind = EStone::Masonry; }
	const int32 Kinds = Out.Kind == EStone::Slab || Out.Kind == EStone::Monolith ? 3 : 2;
	Out.Variant = static_cast<int32>(ash::Hash(Hash, 5, 91) % static_cast<uint32_t>(Kinds));
	for (int32 A = 0; A < 3; ++A)
	{
		const int32 S = static_cast<int32>(std::lround(std::log(FMath::Max(0.1, SizeM[A])) / StepLog));
		Out.Steps[A] = S;
		Out.Scale[A] = SizeM[A] / FromStep(S);
	}
	return Out;
}

UStaticMesh* AshMesh::Stone(UObject* Outer, UMaterialInterface* Mat, const FStonePick& Pick)
{
	const FVector Size = FVector(FromStep(Pick.Steps.X), FromStep(Pick.Steps.Y), FromStep(Pick.Steps.Z)) * 100.0;
	const uint32_t Seed = static_cast<uint32_t>(Pick.Key() * 2654435761ull >> 16) + 1u;
	FSolid S;
	switch (Pick.Kind)
	{
	case EStone::Slab: BuildSlab(S, Size, Seed); break;
	case EStone::Column: BuildColumn(S, Size, true, Seed); break;
	case EStone::Broken: BuildColumn(S, Size, false, Seed); break;
	case EStone::Masonry: BuildMasonry(S, Size, Seed); break;
	case EStone::Monolith: BuildMonolith(S, Size, Seed); break;
	default:
	{
		FHewn L;
		L.Bevel = 5.0; L.Uneven = 3.0; L.Rough = 3.0; L.Chip = 0.4f; L.ChipSize = 3.2; L.Cell = FMath::Max(Size.X, FMath::Max(Size.Y, Size.Z)) / 2.9;
		const bool Open[6] = {true, true, true, true, true, true};
		AddHewn(S, Size * -0.5, Size * 0.5, Open, L, Seed);
	}
	}
	S.Fit(Size * -0.5, Size * 0.5);
	FAshMeshBuilder B;
	S.Emit(B, Pick.Kind == EStone::Monolith ? 34.f : 50.f, 0.01);
	return B.Finish(Outer, {Mat}, true);
}

UStaticMesh* AshMesh::GrassClump(UObject* Outer, UMaterialInterface* Mat, int32 Blades, float Radius, float Height, float Width, int32 Variant)
{
	FRand Rng(Blades * 31u + Variant * 4099u + 1u);
	FAshMeshBuilder B;
	const FVector Wind = Around(Rng.In(0.f, Tau)); // the whole clump leans a little one way
	for (int32 I = 0; I < Blades; ++I)
	{
		const float A = Rng.In(0.f, Tau), R = Radius * std::sqrt(Rng.Next()), Face = Rng.In(0.f, Tau), Tone = Rng.Next();
		const bool bSeed = Rng.Next() < 0.16f;
		const float H = Height * (bSeed ? Rng.In(0.95f, 1.15f) : Rng.In(0.45f, 1.05f));
		const double W = Width * Rng.In(0.7f, 1.2f) * 0.5;
		const FVector Foot = Around(A, R, -25.0), Side = Around(Face), Front = Around(Face + Tau * 0.25f);
		// mostly bends over its flat side, as real blades do
		const FVector Lean = Front * (H * (bSeed ? Rng.In(0.05f, 0.25f) : Rng.In(0.12f, 0.6f))) + Side * (H * Rng.In(-0.1f, 0.1f)) + Wind * (H * 0.1f);
		struct FRow { float T; double W; };
		const FRow Leaf[4] = {{0.f, 0.8}, {0.36f, 1.0}, {0.7f, 0.68}, {1.f, 0.0}}, Stalk[4] = {{0.f, 0.32}, {0.74f, 0.22}, {0.88f, 1.05}, {1.f, 0.0}};
		int32 Prev[2] = {0, 0};
		for (int32 K = 0; K < 4; ++K)
		{
			const FRow& Row = bSeed ? Stalk[K] : Leaf[K];
			const float T = Row.T;
			const double Bend = Lean.Size() / H;
			const FVector P = Foot + Lean * (T * T) + FVector(0, 0, H * T * (1.0 - 0.45 * Bend * Bend * T * T));
			const FVector N = Front * -0.45 + FVector(0, 0, 1.0);
			int32 Now[2];
			for (int32 E = 0; E < (K == 3 ? 1 : 2); ++E)
			{
				Now[E] = B.Vert(P + Side * (E ? Row.W * W : -Row.W * W), FVector2D(K == 3 ? 0.5 : E, T), Paint(T, Tone));
				B.SetNormal(Now[E], N + Side * (E ? 0.25 : -0.25)); // rounded across the blade
			}
			if (K == 3) { B.Tri(Prev[0], Prev[1], Now[0]); }
			else if (K > 0) { B.Quad(Prev[0], Prev[1], Now[1], Now[0]); }
			Prev[0] = Now[0]; Prev[1] = Now[1];
		}
	}
	return B.Finish(Outer, {Mat}, false);
}

UStaticMesh* AshMesh::Fern(UObject* Outer, UMaterialInterface* Mat, int32 Variant)
{
	FRand Rng(Variant * 811u + 3u);
	FAshMeshBuilder B;
	constexpr int32 Fronds = 7, Pairs = 8;
	for (int32 F = 0; F < Fronds; ++F)
	{
		const float A = (F + Rng.In(-0.3f, 0.3f)) * Tau / Fronds, Len = Rng.In(52.f, 78.f), Up = Rng.In(0.75f, 1.15f), Tone = Rng.Next();
		const FVector Dir = Around(A), Side = Around(A + Tau * 0.25f);
		auto Rib = [&](float T) { return Dir * (Len * (0.35f * T + 0.55f * T * T)) + FVector(0, 0, -8.0 + Len * Up * (1.25f * T - 0.78f * T * T * T)); };
		for (int32 K = 0; K < Pairs; ++K) // each leaflet is one long triangle
		{
			const float T0 = 0.2f + 0.8f * K / Pairs, T1 = T0 + 0.8f / Pairs * 0.95f;
			const double L = Len * 0.34 * std::sin(3.1416 * (0.2 + 0.78 * (K + 0.5) / Pairs));
			const FVector P0 = Rib(T0), P1 = Rib(T1);
			for (int32 E = 0; E < 2; ++E)
			{
				const FVector S = Side * (E ? 1.0 : -1.0);
				const FVector Tip = P1 + S * L + (P1 - P0) * 0.9 - FVector(0, 0, L * 0.3);
				const int32 V[3] = {B.Vert(P0, FVector2D(0.5, T0), Paint(T0 * 0.8f, Tone)), B.Vert(P1, FVector2D(0.5, T1), Paint(T1 * 0.8f, Tone)), B.Vert(Tip, FVector2D(E, T1), Paint(0.3f + 0.7f * T1, Tone))};
				for (const int32 Q : V) { B.SetNormal(Q, S * 0.35 + Dir * 0.3 + FVector(0, 0, 1)); }
				if (E) { B.Tri(V[0], V[2], V[1]); }
				else { B.Tri(V[0], V[1], V[2]); }
			}
		}
		// the stalk
		const FVector S0 = Side * 0.9, P0 = Rib(0.f), P1 = Rib(0.25f), P2 = Rib(0.6f);
		const int32 V[5] = {B.Vert(P0 - S0, FVector2D(0, 0), Paint(0.f, Tone)), B.Vert(P0 + S0, FVector2D(1, 0), Paint(0.f, Tone)), B.Vert(P1 + S0 * 0.8, FVector2D(1, 0.25), Paint(0.2f, Tone)),
			B.Vert(P1 - S0 * 0.8, FVector2D(0, 0.25), Paint(0.2f, Tone)), B.Vert(P2, FVector2D(0.5, 0.6), Paint(0.5f, Tone))};
		for (const int32 Q : V) { B.SetNormal(Q, Dir * -0.4 + FVector(0, 0, 1)); }
		B.Quad(V[0], V[1], V[2], V[3]);
		B.Tri(V[3], V[2], V[4]);
	}
	return B.Finish(Outer, {Mat}, false);
}

UStaticMesh* AshMesh::DeadBush(UObject* Outer, UMaterialInterface* Mat, int32 Variant)
{
	FRand Rng(Variant * 1543u + 9u);
	FAshMeshBuilder B;
	const int32 Stems = 5;
	for (int32 I = 0; I < Stems; ++I)
	{
		const float A = (I + Rng.In(-0.35f, 0.35f)) * Tau / Stems, Len = Rng.In(60.f, 100.f), Out = Rng.In(0.3f, 0.75f), Tone = Rng.Next();
		const FVector Root = Around(A, 4.0, -8.0), Elbow = Root + (Around(A, Out) + FVector(0, 0, 0.8)) * (Len * 0.5) + RandomDir(Rng) * 5.0;
		const FVector Tip = Elbow + (Around(A + Rng.In(-0.7f, 0.7f), Out * 1.1) + FVector(0, 0, 0.7)) * (Len * 0.5);
		AddStick(B, {Root, Elbow, Tip}, {1.7, 1.05, 0.0}, 3, 0, Tone, 0.4f, Variant, true);
		for (int32 K = 0; K < 4; ++K)
		{
			const float T = 0.3f + 0.2f * K + Rng.In(-0.05f, 0.05f);
			const FVector From = T < 0.5f ? FMath::Lerp(Root, Elbow, T * 2.0) : FMath::Lerp(Elbow, Tip, T * 2.0 - 1.0);
			const FVector Dir = (Around(A + (K & 1 ? 1.f : -1.f) * Rng.In(0.5f, 1.5f)) + FVector(0, 0, Rng.In(0.2f, 0.9f))).GetSafeNormal();
			const double L = Len * Rng.In(0.2f, 0.42f);
			const FVector Mid = From + Dir * L * 0.5 + RandomDir(Rng) * 3.0;
			AddStick(B, {From, Mid, Mid + (Dir + RandomDir(Rng) * 0.5).GetSafeNormal() * L * 0.5}, {0.75, 0.5, 0.0}, 3, 0, Tone, 0.f, Variant, true);
		}
	}
	return B.Finish(Outer, {Mat}, false);
}

UStaticMesh* AshMesh::Pebbles(UObject* Outer, UMaterialInterface* Mat, int32 Variant)
{
	FRand Rng(Variant * 2221u + 13u);
	FSolid S;
	for (int32 I = 0; I < 7; ++I)
	{
		const double R = I == 0 ? 12.0 : Rng.In(2.5f, 7.f);
		const FVector Half(R * Rng.In(0.8f, 1.25f), R * Rng.In(0.8f, 1.1f), R * Rng.In(0.5f, 0.75f));
		AddBoulder(S, I == 0 ? 2 : 1, Rng.S, Around(Rng.In(0.f, Tau), 70.0 * std::sqrt(Rng.Next()), Half.Z * 0.35), Half, Rng.In(0.6f, 1.f), false);
		Rng.Next();
	}
	FAshMeshBuilder B;
	S.Emit(B, 40.f, 0.01);
	return B.Finish(Outer, {Mat}, false);
}
