#include "AshFigureMeshes.h"

#include "AshMeshBuilder.h"
#include "AshUtil.h"
#include "UObject/Package.h"

// Everything above the "engine side" line is pure geometry: no UObjects, so it can be previewed outside Unreal.
namespace AshFigure
{
namespace
{
	double Hash(int32 X, int32 Y, int32 Z)
	{
		uint32 N = static_cast<uint32>(X) * 73856093u ^ static_cast<uint32>(Y) * 19349663u ^ static_cast<uint32>(Z) * 83492791u;
		N = (N ^ (N >> 13)) * 1274126177u;
		N ^= N >> 16;
		return (N & 0xffffu) / 65535.0;
	}

	/** Smooth value noise, -1..1. */
	double Noise(const FVector& P)
	{
		const int32 X = FMath::FloorToInt32(P.X), Y = FMath::FloorToInt32(P.Y), Z = FMath::FloorToInt32(P.Z);
		auto Fade = [](double T) { return T * T * (3.0 - 2.0 * T); };
		const double U = Fade(P.X - X), V = Fade(P.Y - Y), W = Fade(P.Z - Z);
		double Sum = 0.0;
		for (int32 I = 0; I < 8; ++I)
		{
			const int32 A = I & 1, B = (I >> 1) & 1, C = I >> 2;
			Sum += Hash(X + A, Y + B, Z + C) * (A ? U : 1.0 - U) * (B ? V : 1.0 - V) * (C ? W : 1.0 - W);
		}
		return Sum * 2.0 - 1.0;
	}

	double SignedPow(double V, double E) { return (V < 0.0 ? -1.0 : 1.0) * FMath::Pow(FMath::Abs(V), E); }
	double Smooth(double A, double B, double V) { const double T = FMath::Clamp((V - A) / (B - A), 0.0, 1.0); return T * T * (3.0 - 2.0 * T); }

	struct FDice
	{
		int32 Seed = 0, Count = 0;
		double Next() { return Hash(Seed, ++Count, 77); }
		double Range(double A, double B) { return A + (B - A) * Next(); }
	};

	struct FFrame
	{
		FVector O = FVector(0, 0, 0), X = FVector(1, 0, 0), Y = FVector(0, 1, 0), Z = FVector(0, 0, 1);

		FFrame() {}
		explicit FFrame(const FVector& At) : O(At) {}
		/** Z points along Out, Y stays as close to Up as it can. */
		FFrame(const FVector& At, const FVector& Out, const FVector& Up) : O(At)
		{
			Z = Out.GetSafeNormal();
			X = FVector::CrossProduct(Up, Z).GetSafeNormal();
			Y = FVector::CrossProduct(Z, X);
		}
		FVector To(const FVector& P) const { return O + X * P.X + Y * P.Y + Z * P.Z; }
		FVector Dir(const FVector& P) const { return X * P.X + Y * P.Y + Z * P.Z; }
		FVector From(const FVector& P) const
		{
			const FVector D = P - O;
			return FVector(FVector::DotProduct(D, X), FVector::DotProduct(D, Y), FVector::DotProduct(D, Z));
		}
		/** Tilts around the X, then the Y, then the Z axis of the parent, degrees. */
		FFrame& Tilt(double Rx, double Ry, double Rz)
		{
			for (FVector* V : {&X, &Y, &Z})
			{
				const double Cx = FMath::Cos(Rx * UE_DOUBLE_PI / 180.0), Sx = FMath::Sin(Rx * UE_DOUBLE_PI / 180.0);
				const double Cy = FMath::Cos(Ry * UE_DOUBLE_PI / 180.0), Sy = FMath::Sin(Ry * UE_DOUBLE_PI / 180.0);
				const double Cz = FMath::Cos(Rz * UE_DOUBLE_PI / 180.0), Sz = FMath::Sin(Rz * UE_DOUBLE_PI / 180.0);
				*V = FVector(V->X, V->Y * Cx - V->Z * Sx, V->Y * Sx + V->Z * Cx);
				*V = FVector(V->X * Cy + V->Z * Sy, V->Y, -V->X * Sy + V->Z * Cy);
				*V = FVector(V->X * Cz - V->Y * Sz, V->X * Sz + V->Y * Cz, V->Z);
			}
			return *this;
		}
	};

	/** One cross-section of a loft. */
	struct FRing
	{
		FVector C, U, V; // centre and the two half-axes
	};

	class FSculpt
	{
		struct FTri { int32 V[3]; EMat Mat; };
		struct FMass { FFrame F; FVector Half; double Round, Taper = 1.0, Waist = 0.0; TArray<FVector4> Planes; };

	public:
		int32 Vert(const FVector& P, double Tone = 0.5) { Points.Add(P); Tones.Add(Tone); Owners.Add(INDEX_NONE); return Points.Num() - 1; }

		/** The triangle is turned so that it faces Out. */
		void Tri(int32 A, int32 B, int32 C, EMat Mat, const FVector& Out)
		{
			const FVector N = FVector::CrossProduct(Points[B] - Points[A], Points[C] - Points[A]);
			if (N.SizeSquared() < 1e-9) { return; }
			if (FVector::DotProduct(N, Out) < 0.0) { Swap(B, C); }
			Tris.Add(FTri{{A, B, C}, Mat});
		}
		void Quad(int32 A, int32 B, int32 C, int32 D, EMat Mat, const FVector& Out) { Tri(A, B, C, Mat, Out); Tri(A, C, D, Mat, Out); }

		/**
		 * A boulder: rounded box, chipped by random planes and roughened. Taper scales the -Z end, Waist pinches the middle.
		 * Cell is the wanted edge length.
		 */
		void Rock(const FFrame& F, const FVector& Half, double Round, double Cell, EMat Mat, double Rough = 0.03, int32 Chips = 7, double Taper = 1.0, double Waist = 0.0)
		{
			FDice Dice{++Seed};
			const double Small = FMath::Min(Half.X, FMath::Min(Half.Y, Half.Z)), R = FMath::Min(Round, Small * 0.98), Tone = Dice.Range(0.25, 0.8);
			TArray<FVector4> Planes;
			for (int32 I = 0; I < Chips; ++I)
			{
				const FVector D = FVector(Dice.Range(-1, 1), Dice.Range(-1, 1), Dice.Range(-1, 1)).GetSafeNormal();
				const double Reach = FMath::Abs(D.X) * (Half.X - R) + FMath::Abs(D.Y) * (Half.Y - R) + FMath::Abs(D.Z) * (Half.Z - R) + R;
				Planes.Add(FVector4(D.X, D.Y, D.Z, Reach - Small * Dice.Range(0.04, 0.34)));
			}
			const FVector Shift(Dice.Range(0, 90), Dice.Range(0, 90), Dice.Range(0, 90));
			int32 N[3];
			for (int32 K = 0; K < 3; ++K) { N[K] = FMath::Clamp(FMath::CeilToInt32(2.0 * Half[K] / Cell), 2, 24); }
			const int32 FirstPoint = Points.Num();
			TMap<int32, int32> Index;
			auto At = [&](int32 I, int32 J, int32 K)
			{
				const int32 Key = I + 64 * (J + 64 * K);
				if (const int32* Old = Index.Find(Key)) { return *Old; }
				FVector Q;
				const int32 C[3] = {I, J, K};
				for (int32 A = 0; A < 3; ++A)
				{
					const double T = 2.0 * C[A] / N[A] - 1.0;
					Q[A] = Half[A] * FMath::Lerp(T, FMath::Sin(T * UE_DOUBLE_HALF_PI), 0.55); // denser near the edges, where it bends
				}
				const FVector Core(FMath::Clamp(Q.X, R - Half.X, Half.X - R), FMath::Clamp(Q.Y, R - Half.Y, Half.Y - R), FMath::Clamp(Q.Z, R - Half.Z, Half.Z - R));
				FVector P = Core + (Q - Core).GetSafeNormal() * R;
				for (const FVector4& H : Planes)
				{
					const double Over = P.X * H.X + P.Y * H.Y + P.Z * H.Z - H.W;
					if (Over > 0.0) { P -= FVector(H.X, H.Y, H.Z) * Over; }
				}
				const double Z = P.Z / Half.Z;
				const double Scale = Squeeze(Z, Taper, Waist);
				P.X *= Scale; P.Y *= Scale;
				const FVector G = P / (Small * 0.9) + Shift;
				P += P.GetSafeNormal() * (Small * Rough * 1.5 * (Noise(G) + 0.6 * Noise(G * 2.3)));
				const int32 New = Vert(F.To(P), FMath::Clamp(Tone + 0.12 * Noise(G * 1.7), 0.0, 1.0));
				Index.Add(Key, New);
				return New;
			};
			auto Face = [&](int32 A, int32 B, int32 C, int32 D)
			{
				const FVector Mid = (Points[A] + Points[B] + Points[C] + Points[D]) * 0.25 - F.O;
				// split along the shorter diagonal, it keeps the facets clean
				if (FVector::DistSquared(Points[A], Points[C]) <= FVector::DistSquared(Points[B], Points[D])) { Quad(A, B, C, D, Mat, Mid); }
				else { Quad(B, C, D, A, Mat, Mid); }
			};
			for (int32 Side = 0; Side < 2; ++Side)
			{
				for (int32 A = 0; A < N[0]; ++A) { for (int32 B = 0; B < N[1]; ++B) { const int32 K = Side * N[2]; Face(At(A, B, K), At(A + 1, B, K), At(A + 1, B + 1, K), At(A, B + 1, K)); } }
				for (int32 A = 0; A < N[0]; ++A) { for (int32 B = 0; B < N[2]; ++B) { const int32 J = Side * N[1]; Face(At(A, J, B), At(A + 1, J, B), At(A + 1, J, B + 1), At(A, J, B + 1)); } }
				for (int32 A = 0; A < N[1]; ++A) { for (int32 B = 0; B < N[2]; ++B) { const int32 I = Side * N[0]; Face(At(I, A, B), At(I, A + 1, B), At(I, A + 1, B + 1), At(I, A, B + 1)); } }
			}
			for (int32 I = FirstPoint; I < Points.Num(); ++I) { Owners[I] = Masses.Num(); }
			Masses.Add(FMass{F, Half, R, Taper, Waist, Planes});
		}

		/**
		 * A worn armour plate with thickness, bevel and raised rim. F.Z is the outward side, F.Y is up; the origin is the middle of the front.
		 * Point narrows the lower end, Bend curls the sides back (depth at the edge / half width), Edge < 1 squares the outline.
		 */
		void Plate(const FFrame& F, double Width, double Height, double Thick, EMat Mat, double Edge = 0.45, double Point = 0.0, double Bend = 0.25, double Wear = 0.03, int32 Sides = 16)
		{
			FDice Dice{++Seed};
			const double Tone = Dice.Range(0.3, 0.75), W = Width * 0.5, H = Height * 0.5, Small = FMath::Min(W, H);
			const double Bevel = FMath::Min(Thick * 0.35, Small * 0.09), Rim = Small * 0.1, Shift = Dice.Range(0, 50);
			constexpr int32 Count = 7;
			const double Rings[Count][2] = {{0.0, -Thick}, {0.0, -Bevel}, {Bevel, 0.0}, {Bevel + Rim, 0.0}, {1.7 * Bevel + Rim, -Bevel * 0.8}, {Small * 0.6, -Bevel * 0.5}, {Small, -Bevel * 0.3}};
			const int32 Start = Points.Num();
			int32 Old = 0;
			for (int32 R = 0; R < Count; ++R)
			{
				if (R == 5 && Bend < 0.16) { continue; } // nearly flat plates need no middle ring
				const int32 First = Points.Num();
				for (int32 I = 0; I < Sides; ++I)
				{
					const double A = 2.0 * UE_DOUBLE_PI * I / Sides;
					double Nick = 1.0 - Wear * (0.5 + 0.5 * Noise(FVector(FMath::Cos(A) * 2.6 + Shift, FMath::Sin(A) * 2.6, Shift))) * 2.0;
					if (Wear > 0.0 && Noise(FVector(FMath::Cos(A) * 3.1, FMath::Sin(A) * 3.1, Shift * 1.7)) > 0.42) { Nick -= Wear * 2.6; } // a broken-off bite
					double Px = SignedPow(FMath::Cos(A), Edge) * Nick, Py = SignedPow(FMath::Sin(A), Edge) * Nick;
					Px *= 1.0 - Point * Smooth(0.25, -1.0, Py);
					const double In = 1.0 - Rings[R][0] / Small;
					const double X = Px * W * In, Y = Py * H * In;
					const double Curl = (X / W) * (X / W) * Bend * W + (Y / H) * (Y / H) * Bend * 0.3 * H;
					Vert(F.To(FVector(X, Y, Rings[R][1] - Curl)), FMath::Clamp(Tone + 0.15 * Noise(FVector(X, Y, Shift * 40.0) / (Small * 0.4)), 0.0, 1.0));
				}
				for (int32 I = 0; R > 0 && I < Sides; ++I)
				{
					const int32 J = (I + 1) % Sides;
					const FVector Side = (Points[First + I] + Points[First + J]) * 0.5 - F.O;
					const FVector Out = R == 1 ? Side - F.Z * FVector::DotProduct(Side, F.Z) : F.Z;
					Quad(Old + I, Old + J, First + J, First + I, Mat, Out);
				}
				Old = First;
			}
			const int32 Back = Vert(F.To(FVector(0, 0, -Thick)), Tone); // seen where a plate hangs free
			for (int32 I = 0; I < Sides; ++I) { Tri(Start + I, Start + (I + 1) % Sides, Back, Mat, F.Z * -1.0); }
			FFrame Mid = F;
			Mid.O = F.O - F.Z * (Thick * 0.5 + Bend * W * 0.6);
			for (int32 I = Start; I < Points.Num(); ++I) { Owners[I] = Masses.Num(); }
			Masses.Add(FMass{Mid, FVector(W * 0.95, H * 0.95, Thick * 0.45), Thick * 0.2});
		}

		/**
		 * Skin over a row of cross-sections. Outline is in the units of the half-axes, around the edge.
		 * The outside follows from the direction the row runs in; Turn = 1 sets it by hand for flat rings that run inwards and face U x V.
		 */
		void Loft(const TArray<FRing>& Rings, const TArray<FVector2D>& Outline, EMat Mat, bool bCapStart = true, bool bCapEnd = true, double Tone = 0.5, double Turn = 0.0)
		{
			const int32 N = Outline.Num(), Base = Points.Num();
			for (const FRing& R : Rings) { for (const FVector2D& Q : Outline) { Vert(R.C + R.U * Q.X + R.V * Q.Y, Tone); } }
			double Area = 0.0;
			for (int32 I = 0; I < N; ++I) { const FVector2D& A = Outline[I]; const FVector2D& B = Outline[(I + 1) % N]; Area += A.X * B.Y - A.Y * B.X; }
			for (int32 R = 0; Turn != 1.0 && R + 1 < Rings.Num(); ++R) { Turn += FVector::DotProduct(Rings[R + 1].C - Rings[R].C, FVector::CrossProduct(Rings[R].U, Rings[R].V)) * 1e-6; }
			const bool bFlip = (Area < 0.0) != (Turn < 0.0);
			auto Add = [&](int32 A, int32 B, int32 C)
			{
				if (FVector::CrossProduct(Points[B] - Points[A], Points[C] - Points[A]).SizeSquared() < 1e-9) { return; }
				Tris.Add(bFlip ? FTri{{A, C, B}, Mat} : FTri{{A, B, C}, Mat});
			};
			for (int32 R = 0; R + 1 < Rings.Num(); ++R)
			{
				for (int32 I = 0; I < N; ++I)
				{
					const int32 J = (I + 1) % N, A = Base + R * N, B = A + N;
					Add(A + I, A + J, B + J);
					Add(A + I, B + J, B + I);
				}
			}
			for (int32 End = 0; End < 2; ++End)
			{
				if (!(End ? bCapEnd : bCapStart)) { continue; }
				const int32 Mid = Vert(End ? Rings.Last().C : Rings[0].C, Tone), First = Base + (End ? (Rings.Num() - 1) * N : 0);
				for (int32 I = 0; I < N; ++I)
				{
					const int32 J = (I + 1) % N;
					if (End) { Add(First + I, First + J, Mid); } else { Add(First + J, First + I, Mid); }
				}
			}
		}

		/** Shapes turned around the F.Z axis: pairs of radius and height. Squash < 1 squares the outline. */
		void Lathe(const FFrame& F, const TArray<FVector2D>& Profile, const FVector2D& Radii, int32 Sides, EMat Mat, double Square = 1.0, bool bCaps = true)
		{
			TArray<FRing> Rings;
			for (const FVector2D& P : Profile) { Rings.Add(FRing{F.O + F.Z * P.Y, F.X * (P.X * Radii.X), F.Y * (P.X * Radii.Y)}); }
			Loft(Rings, Circle(Sides, Square), Mat, bCaps, bCaps, FDice{++Seed}.Range(0.35, 0.7));
		}

		static TArray<FVector2D> Circle(int32 Sides, double Square = 1.0)
		{
			TArray<FVector2D> Out;
			for (int32 I = 0; I < Sides; ++I)
			{
				const double A = 2.0 * UE_DOUBLE_PI * (I + 0.5) / Sides;
				Out.Add(FVector2D(SignedPow(FMath::Cos(A), Square), SignedPow(FMath::Sin(A), Square)));
			}
			return Out;
		}

		/** Round bar through the given points; radius per point. */
		void Tube(const TArray<FVector>& Path, const TArray<double>& Radius, int32 Sides, EMat Mat, double Tone = 0.5)
		{
			TArray<FRing> Rings;
			FVector Side(0, 0, 0);
			for (int32 I = 0; I < Path.Num(); ++I)
			{
				const FVector T = (Path[FMath::Min(I + 1, Path.Num() - 1)] - Path[FMath::Max(I - 1, 0)]).GetSafeNormal();
				if (I == 0) { Side = FVector::CrossProduct(T, FMath::Abs(T.Z) < 0.8 ? FVector(0, 0, 1) : FVector(1, 0, 0)).GetSafeNormal(); }
				else { Side = (Side - T * FVector::DotProduct(Side, T)).GetSafeNormal(); }
				Rings.Add(FRing{Path[I], Side * Radius[I], FVector::CrossProduct(T, Side) * Radius[I]});
			}
			Loft(Rings, Circle(Sides), Mat, true, true, Tone);
		}

		/** A flat line lying on a surface; used for the glowing runes. */
		void Stroke(const FVector& A, const FVector& B, const FVector& Out, double Width, EMat Mat)
		{
			const FVector S = FVector::CrossProduct(B - A, Out).GetSafeNormal() * (Width * 0.5);
			const int32 V = Points.Num();
			Vert(A - S); Vert(B - S); Vert(B + S); Vert(A + S);
			Quad(V, V + 1, V + 2, V + 3, Mat, Out);
		}

		/** Moss on the upper sides, by triangle. Scale is the size of a patch, Amount 0..1. */
		void GrowMoss(double Scale, double Amount)
		{
			for (FTri& T : Tris)
			{
				if (T.Mat != EMat::Stone) { continue; }
				const FVector A = Points[T.V[0]], B = Points[T.V[1]], C = Points[T.V[2]];
				const FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
				if (N.Z > 0.35 && Noise((A + B + C) / (3.0 * Scale)) * 0.6 + N.Z > 1.35 - Amount) { T.Mat = EMat::Moss; }
			}
		}

		/** A shaggy lock of moss or root that hangs from At: a thin ragged blade, seen from both sides. */
		void Lock(const FVector& At, const FVector& Out, double Length, double Width)
		{
			FDice Dice{++Seed};
			const FVector Side = FVector::CrossProduct(Out, FVector(0, 0, 1)).GetSafeNormal(), Away = FVector::CrossProduct(FVector(0, 0, 1), Side);
			const double Lean = Dice.Range(-0.12, 0.12), Tone = Dice.Range(0.1, 0.9);
			TArray<FRing> Rings;
			for (int32 I = 0; I <= 3; ++I)
			{
				const double T = I / 3.0, W = Width * (I == 0 ? 0.7 : I == 3 ? 0.06 : 1.0 - 0.45 * T) * Dice.Range(0.8, 1.15);
				Rings.Add(FRing{At + Away * (Width * 0.35 * FMath::Sin(T * 2.6)) + Side * (Lean * Length * T + Dice.Range(-0.12, 0.12) * Width) - FVector(0, 0, Length * T), Side * W, Away * (W * 0.3)});
			}
			Loft(Rings, {{0.5, -0.4}, {0.0, 0.9}, {-0.5, -0.4}}, EMat::Moss, false, false, Tone);
		}

		/** Moves everything added since a mark; used to pose a hand. */
		struct FMark { int32 Point, Tri, Mass; };
		FMark Mark() const { return FMark{Points.Num(), Tris.Num(), Masses.Num()}; }
		void Place(const FMark& From, const FFrame& F)
		{
			for (int32 I = From.Point; I < Points.Num(); ++I) { Points[I] = F.To(Points[I]); }
			for (int32 I = From.Mass; I < Masses.Num(); ++I) { FFrame& M = Masses[I].F; M.O = F.To(M.O); M.X = F.Dir(M.X); M.Y = F.Dir(M.Y); M.Z = F.Dir(M.Z); }
		}
		/** Right hand to left hand. */
		void Mirror(const FMark& From)
		{
			for (int32 I = From.Point; I < Points.Num(); ++I) { Points[I].Y = -Points[I].Y; }
			for (int32 I = From.Tri; I < Tris.Num(); ++I) { Swap(Tris[I].V[1], Tris[I].V[2]); }
			for (int32 I = From.Mass; I < Masses.Num(); ++I) { FFrame& M = Masses[I].F; for (FVector* V : {&M.O, &M.X, &M.Y, &M.Z}) { V->Y = -V->Y; } }
		}

		static double Squeeze(double Z, double Taper, double Waist) { return FMath::Lerp(Taper, 1.0, Z * 0.5 + 0.5) * (1.0 - Waist * (1.0 - Z * Z)); }

		static double Depth(const FMass& M, const FVector& P)
		{
			FVector Q = M.F.From(P);
			const double Z = FMath::Clamp(Q.Z / M.Half.Z, -1.0, 1.0), Scale = Squeeze(Z, M.Taper, M.Waist);
			Q.X /= Scale; Q.Y /= Scale;
			const FVector D(FMath::Abs(Q.X) - M.Half.X + M.Round, FMath::Abs(Q.Y) - M.Half.Y + M.Round, FMath::Abs(Q.Z) - M.Half.Z + M.Round);
			const FVector Pos(FMath::Max(D.X, 0.0), FMath::Max(D.Y, 0.0), FMath::Max(D.Z, 0.0));
			double Own = Pos.Size() + FMath::Min(FMath::Max(D.X, FMath::Max(D.Y, D.Z)), 0.0) - M.Round;
			for (const FVector4& H : M.Planes) { Own = FMath::Max(Own, Q.X * H.X + Q.Y * H.Y + Q.Z * H.Z - H.W); }
			return Own;
		}

		/** Distance to the nearest mass other than Skip, negative inside. Slack: how far the real skin of each mass sinks below its ideal shape. */
		double Depth(const FVector& P, int32 Skip, const TArray<double>* Slack = nullptr) const
		{
			double Best = Solid && !Slack ? Solid(P) : 1e9;
			for (int32 I = 0; I < Masses.Num(); ++I)
			{
				if (I != Skip) { Best = FMath::Min(Best, Depth(Masses[I], P) + (Slack ? (*Slack)[I] : 0.0)); }
			}
			return Best;
		}

		/** Drops hidden triangles, bakes ambient occlusion, splits hard edges and writes everything out. Used lists the material of each slot. */
		void Emit(FAshMeshBuilder& Out, TArray<EMat>& Used, double Reach, double Crease) const
		{
			TArray<double> Slack;
			Slack.SetNumZeroed(Masses.Num());
			for (const FTri& T : Tris)
			{
				const int32 M = Owners[T.V[0]];
				if (M == INDEX_NONE) { continue; }
				const FVector A = Points[T.V[0]], B = Points[T.V[1]], C = Points[T.V[2]];
				for (const FVector& P : {A, B, C, (A + B + C) / 3.0}) { Slack[M] = FMath::Max(Slack[M], -Depth(Masses[M], P)); }
			}
			TArray<bool> Buried;
			for (int32 I = 0; I < Points.Num(); ++I) { Buried.Add(Depth(Points[I], Owners[I], &Slack) < -Reach * 0.01); }

			TArray<FTri> Kept;
			TArray<FVector> Faces;
			TArray<int32> Start, List;
			Start.SetNumZeroed(Points.Num() + 1);
			for (const FTri& T : Tris)
			{
				if (Buried[T.V[0]] && Buried[T.V[1]] && Buried[T.V[2]] && T.Mat != EMat::Glow)
				{
					// the corners of a big triangle can hide in three different stones while its middle is in the open
					const FVector A = Points[T.V[0]], B = Points[T.V[1]], C = Points[T.V[2]];
					bool bHidden = true;
					for (const FVector& P : {(A + B + C) / 3.0, (A + B) * 0.5, (B + C) * 0.5, (C + A) * 0.5}) { bHidden = bHidden && Depth(P, Owners[T.V[0]], &Slack) < 0.0; }
					if (bHidden) { continue; }
				}
				Kept.Add(T);
				Faces.Add(FVector::CrossProduct(Points[T.V[1]] - Points[T.V[0]], Points[T.V[2]] - Points[T.V[0]]));
				for (const int32 V : T.V) { ++Start[V + 1]; }
			}
			for (int32 I = 0; I < Points.Num(); ++I) { Start[I + 1] += Start[I]; }
			TArray<int32> Fill = Start;
			List.SetNumZeroed(Kept.Num() * 3);
			for (int32 T = 0; T < Kept.Num(); ++T) { for (const int32 V : Kept[T].V) { List[Fill[V]++] = T; } }

			struct FMade { FVector N; int32 Id; };
			TArray<TArray<FMade>> Made;
			Made.SetNum(Points.Num());
			for (int32 T = 0; T < Kept.Num(); ++T)
			{
				const FVector Own = Faces[T].GetSafeNormal();
				int32 Ids[3];
				for (int32 K = 0; K < 3; ++K)
				{
					const int32 V = Kept[T].V[K];
					FVector N(0, 0, 0);
					for (int32 L = Start[V]; L < Start[V + 1]; ++L)
					{
						const FVector& Other = Faces[List[L]];
						if (FVector::DotProduct(Own, Other.GetSafeNormal()) > Crease) { N += Other; }
					}
					N = N.GetSafeNormal();
					Ids[K] = -1;
					for (const FMade& M : Made[V]) { if (FVector::DotProduct(M.N, N) > 0.999) { Ids[K] = M.Id; break; } }
					if (Ids[K] >= 0) { continue; }
					double Ao = 1.0;
					for (int32 S = 1; S <= 4 && (Masses.Num() > 0 || Solid); ++S)
					{
						const double Step = Reach * S * S / 16.0;
						Ao -= FMath::Clamp((Step - Depth(Points[V] + N * (Step + Reach * 0.02), Owners[V])) / Step, 0.0, 1.0) * 0.3;
					}
					Ids[K] = Out.Vert(Points[V], FVector2D::ZeroVector, FLinearColor(static_cast<float>(FMath::Clamp(Ao, 0.18, 1.0)), static_cast<float>(Tones[V]), 1.f, 1.f));
					Out.SetNormal(Ids[K], N);
					Made[V].Add(FMade{N, Ids[K]});
				}
				int32 Slot = Used.Find(Kept[T].Mat);
				if (Slot == INDEX_NONE) { Slot = Used.Add(Kept[T].Mat); }
				Out.Tri(Ids[0], Ids[1], Ids[2], Slot);
			}
		}

		TFunction<double(const FVector&)> Solid; // carved body, if there is one: darkens what is close to it
		int32 Seed = 0;

	private:
		TArray<FVector> Points;
		TArray<double> Tones;
		TArray<int32> Owners; // the mass a point belongs to
		TArray<FTri> Tris;
		TArray<FMass> Masses;
	};

	FFrame Leaning(const FVector& At, double Rx, double Ry, double Rz) { FFrame F(At); F.Tilt(Rx, Ry, Rz); return F; }

	/** A rune of a few straight strokes inside a 2 x 2 square, x right and y up. */
	void Rune(FSculpt& S, const FFrame& F, double Scale, double Width, int32 Which)
	{
		static const double Lines[8][4][4] = {
			{{-0.5, -1, -0.5, 1}, {-0.5, 1, 0.6, 0.3}, {-0.5, 0.35, 0.6, -0.35}, {0, 0, 0, 0}},
			{{0, -1, 0, 1}, {0, 1, 0.65, 0.35}, {0, 1, -0.65, 0.35}, {0, 0, 0, 0}},
			{{-0.55, -1, -0.55, 1}, {0.55, -1, 0.55, 1}, {-0.55, 0.45, 0.55, -0.45}, {0, 0, 0, 0}},
			{{-0.6, -1, 0.6, 1}, {-0.6, 1, 0.6, -1}, {-0.6, 1, -0.6, -1}, {0, 0, 0, 0}},
			{{0, -1, 0, 1}, {-0.6, 0.6, 0.6, -0.1}, {-0.6, -0.1, 0, -0.45}, {0, 0, 0, 0}},
			{{-0.5, -1, -0.5, 0.9}, {-0.5, 0.9, 0.5, 0.4}, {0.5, 0.4, -0.5, -0.1}, {-0.5, -0.1, 0.55, -1}},
			{{0, 1, 0.65, 0}, {0.65, 0, 0, -1}, {0, -1, -0.65, 0}, {-0.65, 0, 0, 1}},
			{{-0.6, 0.9, 0, 0.1}, {0.6, 0.9, 0, 0.1}, {0, 0.1, 0, -1}, {0, 0, 0, 0}}};
		for (const double (&L)[4] : Lines[Which % 8])
		{
			if (L[0] == L[2] && L[1] == L[3]) { continue; }
			S.Stroke(F.To(FVector(L[0], L[1], 0) * Scale), F.To(FVector(L[2], L[3], 0) * Scale), F.Z, Width, EMat::Glow);
		}
	}

	// --------------------------------------------------------------------------------------- weapons
	/** A solid described by its distance field: smoothly joined limbs, boulders and slabs, then broken into plates of rock. */
	class FCarving
	{
	public:
		/** Limb from A to B with its own radius at each end. Blend rounds the joint with what is already there. */
		void Limb(const FVector& A, double Ra, const FVector& B, double Rb, double Blend, bool bCut = false) { Add(FPart{EKind::Limb, FFrame(A), B - A, Ra, Rb, Blend, bCut}); }
		void Slab(const FFrame& F, const FVector& Half, double Round, double Blend, bool bCut = false) { Add(FPart{EKind::Slab, F, Half, Round, 0.0, Blend, bCut}); }
		void Boulder(const FFrame& F, const FVector& Half, double Blend, bool bCut = false) { Add(FPart{EKind::Boulder, F, Half, 0.0, 0.0, Blend, bCut}); }

		double Plates = 170.0;  // size of the plates the rock splits into
		double Split = 24.0;    // depth of the cracks
		double Tilt = 0.16;     // how unevenly the plates lie
		double Strata = 9.0;    // depth of the bedding lines
		double Layer = 105.0;   // their spacing
		double Flat = 0.13;     // how far a plate may leave the smooth shape, in plate sizes
		double Shift = 0.0;     // another piece of the same cliff

		double Smoothed(const FVector& P) const
		{
			double D = 1e6;
			for (const FPart& Q : Parts)
			{
				const double E = Distance(Q, P), K = Q.Blend;
				if (Q.bCut)
				{
					const double H = FMath::Max(K - FMath::Abs(D + E), 0.0) / K;
					D = FMath::Max(D, -E) + H * H * K * 0.25;
				}
				else
				{
					const double H = FMath::Max(K - FMath::Abs(D - E), 0.0) / K;
					D = FMath::Min(D, E) - H * H * K * 0.25;
				}
			}
			return D;
		}

		double operator()(const FVector& P) const
		{
			const double D = Smoothed(P);
			if (FMath::Abs(D) > Split * 2.0 + Plates * (Tilt * 1.2 + Flat)) { return D; }
			// Plates: the nearest and the second nearest seed; the border between them is a crack
			const FVector Warp(Noise(P / (Plates * 0.7) + FVector(Shift, 3, 7)), Noise(P / (Plates * 0.7) + FVector(9, Shift, 1)), Noise(P / (Plates * 0.7) + FVector(4, 8, Shift)));
			const FVector G = FVector(P.X, P.Y, P.Z * 0.8) / Plates + Warp * 0.22 + FVector(Shift, Shift * 0.7, Shift * 0.3);
			const int32 X = FMath::FloorToInt32(G.X), Y = FMath::FloorToInt32(G.Y), Z = FMath::FloorToInt32(G.Z);
			double First = 1e9, Second = 1e9;
			FVector To(0, 0, 0);
			int32 Id[3] = {0, 0, 0};
			for (int32 I = X - 1; I <= X + 1; ++I) { for (int32 J = Y - 1; J <= Y + 1; ++J) { for (int32 K = Z - 1; K <= Z + 1; ++K)
			{
				const FVector S(I + 0.1 + 0.8 * Hash(I, J, K), J + 0.1 + 0.8 * Hash(I + 57, J, K), K + 0.1 + 0.8 * Hash(I, J + 91, K));
				const double E = (G - S).Size();
				if (E < First) { Second = First; First = E; To = G - S; Id[0] = I; Id[1] = J; Id[2] = K; }
				else if (E < Second) { Second = E; }
			} } }
			const FVector Slope(Hash(Id[0], Id[1], Id[2] + 13) - 0.5, Hash(Id[0], Id[1] + 29, Id[2]) - 0.5, Hash(Id[0] + 31, Id[1], Id[2]) - 0.5);
			// Each plate is nearly flat: the plane that touches the smooth body at its seed
			const double Bent = FMath::Clamp(Facet(Id[0], Id[1], Id[2], P) - D, -Plates * Flat, Plates * Flat) * 0.85;
			double Out = -Bent + FVector::DotProduct(To, Slope) * 2.0 * Tilt * Plates + (Hash(Id[0] + 7, Id[1] + 3, Id[2]) - 0.5) * Tilt * Plates * 0.7;
			Out -= Split * (1.0 - Smooth(0.02, 0.24, Second - First));
			// Bedding: ledges that run round the body, slightly tilted
			const double Bed = (P.Z + P.Y * 0.13 + P.X * 0.08) / Layer + 0.35 * Noise(P / 260.0 + FVector(Shift, 0, 0)), Step = Bed - FMath::FloorToInt32(Bed);
			Out += Strata * (Step < 0.8 ? 0.5 - Step * 0.6 : -0.9 + (Step - 0.8) * 7.0) * (0.4 + 0.6 * Hash(FMath::FloorToInt32(Bed), 5, 5));
			Out += Split * 0.16 * Noise(P / (Plates * 0.3));
			return D - Out;
		}

		FVector Normal(const FVector& P, double E) const
		{
			const FCarving& F = *this;
			return FVector(F(P + FVector(E, 0, 0)) - F(P - FVector(E, 0, 0)), F(P + FVector(0, E, 0)) - F(P - FVector(0, E, 0)), F(P + FVector(0, 0, E)) - F(P - FVector(0, 0, E))).GetSafeNormal();
		}

		/** Where a ray from outside meets the rock. */
		FVector Hit(FVector From, const FVector& Dir) const
		{
			for (int32 I = 0; I < 160; ++I)
			{
				const double D = (*this)(From);
				if (D < 1.0) { break; }
				From += Dir * FMath::Clamp(D * 0.5, 1.5, 60.0);
			}
			return From;
		}

	private:
		enum class EKind : uint8 { Limb, Slab, Boulder };
		struct FPart { EKind Kind; FFrame F; FVector Half; double A, B, Blend; bool bCut; };
		TArray<FPart> Parts;
		mutable TMap<int32, FVector4> Facets;

		double Facet(int32 I, int32 J, int32 K, const FVector& P) const
		{
			const FVector C = FVector(I + 0.1 + 0.8 * Hash(I, J, K), J + 0.1 + 0.8 * Hash(I + 57, J, K), K + 0.1 + 0.8 * Hash(I, J + 91, K)) - FVector(Shift, Shift * 0.7, Shift * 0.3);
			const FVector Seed(C.X * Plates, C.Y * Plates, C.Z * Plates / 0.8);
			const int32 Key = (I + 512) + 1024 * ((J + 512) + 1024 * (K + 512));
			const FVector4* Old = Facets.Find(Key);
			FVector4 Plane(0, 0, 0, 0);
			if (Old) { Plane = *Old; }
			else
			{
				const double E = Plates * 0.12, D = Smoothed(Seed);
				const FVector G = FVector(Smoothed(Seed + FVector(E, 0, 0)) - Smoothed(Seed - FVector(E, 0, 0)), Smoothed(Seed + FVector(0, E, 0)) - Smoothed(Seed - FVector(0, E, 0)), Smoothed(Seed + FVector(0, 0, E)) - Smoothed(Seed - FVector(0, 0, E))).GetSafeNormal();
				Plane = FVector4(G.X, G.Y, G.Z, D - FVector::DotProduct(G, Seed));
				Facets.Add(Key, Plane);
			}
			return P.X * Plane.X + P.Y * Plane.Y + P.Z * Plane.Z + Plane.W;
		}

		void Add(const FPart& P) { Parts.Add(P); }

		static double Distance(const FPart& Q, const FVector& P)
		{
			if (Q.Kind == EKind::Limb)
			{
				const FVector D = P - Q.F.O;
				const double T = FMath::Clamp(FVector::DotProduct(D, Q.Half) / FMath::Max(Q.Half.SizeSquared(), 1e-6), 0.0, 1.0);
				return (D - Q.Half * T).Size() - FMath::Lerp(Q.A, Q.B, T);
			}
			const FVector L = Q.F.From(P);
			if (Q.Kind == EKind::Boulder)
			{
				const FVector U(L.X / Q.Half.X, L.Y / Q.Half.Y, L.Z / Q.Half.Z), V(U.X / Q.Half.X, U.Y / Q.Half.Y, U.Z / Q.Half.Z);
				const double K0 = U.Size(), K1 = V.Size();
				return K1 < 1e-9 ? -FMath::Min(Q.Half.X, FMath::Min(Q.Half.Y, Q.Half.Z)) : K0 * (K0 - 1.0) / K1;
			}
			const FVector D(FMath::Abs(L.X) - Q.Half.X + Q.A, FMath::Abs(L.Y) - Q.Half.Y + Q.A, FMath::Abs(L.Z) - Q.Half.Z + Q.A);
			return FVector(FMath::Max(D.X, 0.0), FMath::Max(D.Y, 0.0), FMath::Max(D.Z, 0.0)).Size() + FMath::Min(FMath::Max(D.X, FMath::Max(D.Y, D.Z)), 0.0) - Q.A;
		}
	};

	/** Skin of a carving: surface nets on a grid, then edges are collapsed where the rock is flat until Budget triangles are left. */
	void Skin(FSculpt& S, const FCarving& Body, const FVector& Low, const FVector& High, double Cell, int32 Budget)
	{
		int32 N[3];
		for (int32 K = 0; K < 3; ++K) { N[K] = FMath::CeilToInt32((High[K] - Low[K]) / Cell) + 1; }
		auto At = [&N](int32 X, int32 Y, int32 Z) { return X + N[0] * (Y + N[1] * Z); };
		TArray<double> D;
		D.SetNumZeroed(N[0] * N[1] * N[2]);
		for (int32 Z = 0; Z < N[2]; ++Z) { for (int32 Y = 0; Y < N[1]; ++Y) { for (int32 X = 0; X < N[0]; ++X)
		{
			const bool bRim = X == 0 || Y == 0 || Z == 0 || X == N[0] - 1 || Y == N[1] - 1 || Z == N[2] - 1;
			const double V = Body(Low + FVector(X, Y, Z) * Cell);
			D[At(X, Y, Z)] = bRim ? FMath::Max(V, 0.1) : V; // always closed
		} } }

		TArray<FVector> P;
		TArray<int32> Cells;
		Cells.SetNumZeroed(D.Num());
		for (int32 Z = 0; Z + 1 < N[2]; ++Z) { for (int32 Y = 0; Y + 1 < N[1]; ++Y) { for (int32 X = 0; X + 1 < N[0]; ++X)
		{
			FVector Sum(0, 0, 0);
			int32 Count = 0;
			for (int32 E = 0; E < 12; ++E)
			{
				const int32 Axis = E / 4, U = E & 1, V = (E >> 1) & 1;
				int32 A[3] = {0, 0, 0};
				A[(Axis + 1) % 3] = U; A[(Axis + 2) % 3] = V;
				int32 B[3] = {A[0], A[1], A[2]};
				B[Axis] = 1;
				const double Da = D[At(X + A[0], Y + A[1], Z + A[2])], Db = D[At(X + B[0], Y + B[1], Z + B[2])];
				if ((Da < 0.0) == (Db < 0.0)) { continue; }
				const double T = Da / (Da - Db);
				Sum += FVector(X + A[0], Y + A[1], Z + A[2]) + FVector(B[0] - A[0], B[1] - A[1], B[2] - A[2]) * T;
				++Count;
			}
			Cells[At(X, Y, Z)] = Count ? P.Add(Low + Sum * (Cell / Count)) : INDEX_NONE;
		} } }

		struct FFace { int32 V[3]; bool bGone; };
		TArray<FFace> Faces;
		for (int32 Z = 1; Z + 1 < N[2]; ++Z) { for (int32 Y = 1; Y + 1 < N[1]; ++Y) { for (int32 X = 1; X + 1 < N[0]; ++X)
		{
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				int32 B[3] = {X, Y, Z};
				++B[Axis];
				const bool bIn = D[At(X, Y, Z)] < 0.0;
				if (bIn == (D[At(B[0], B[1], B[2])] < 0.0)) { continue; }
				int32 U[3] = {0, 0, 0}, V[3] = {0, 0, 0};
				U[(Axis + 1) % 3] = 1; V[(Axis + 2) % 3] = 1;
				const int32 Q[4] = {Cells[At(X, Y, Z)], Cells[At(X - U[0], Y - U[1], Z - U[2])], Cells[At(X - U[0] - V[0], Y - U[1] - V[1], Z - U[2] - V[2])], Cells[At(X - V[0], Y - V[1], Z - V[2])]};
				if (bIn) { Faces.Add(FFace{{Q[0], Q[1], Q[2]}, false}); Faces.Add(FFace{{Q[0], Q[2], Q[3]}, false}); }
				else { Faces.Add(FFace{{Q[0], Q[2], Q[1]}, false}); Faces.Add(FFace{{Q[0], Q[3], Q[2]}, false}); }
			}
		} } }

		// Quadric error collapse
		struct FQuadric
		{
			double M[10] = {};
			void Plane(const FVector& Q, double W, double Weight)
			{
				const double V[4] = {Q.X, Q.Y, Q.Z, W};
				for (int32 I = 0, K = 0; I < 4; ++I) { for (int32 J = I; J < 4; ++J) { M[K++] += V[I] * V[J] * Weight; } }
			}
			double Error(const FVector& Q) const
			{
				return M[0] * Q.X * Q.X + 2 * M[1] * Q.X * Q.Y + 2 * M[2] * Q.X * Q.Z + 2 * M[3] * Q.X + M[4] * Q.Y * Q.Y + 2 * M[5] * Q.Y * Q.Z + 2 * M[6] * Q.Y + M[7] * Q.Z * Q.Z + 2 * M[8] * Q.Z + M[9];
			}
			void Join(const FQuadric& O) { for (int32 I = 0; I < 10; ++I) { M[I] += O.M[I]; } }
		};
		TArray<FQuadric> Quads;
		Quads.SetNum(P.Num());
		TArray<TArray<int32>> Around;
		Around.SetNum(P.Num());
		TArray<int32> Stamp;
		Stamp.SetNumZeroed(P.Num());
		for (int32 F = 0; F < Faces.Num(); ++F)
		{
			const int32* V = Faces[F].V;
			const FVector Cross = FVector::CrossProduct(P[V[1]] - P[V[0]], P[V[2]] - P[V[0]]), Unit = Cross.GetSafeNormal();
			for (int32 K = 0; K < 3; ++K) { Quads[V[K]].Plane(Unit, -FVector::DotProduct(Unit, P[V[0]]), Cross.Size()); Around[V[K]].Add(F); }
		}
		struct FMerge { double Cost; int32 A, B, Sa, Sb; FVector To; };
		auto Cheaper = [](const FMerge& A, const FMerge& B) { return A.Cost < B.Cost; };
		TArray<FMerge> Heap;
		auto Offer = [&](int32 A, int32 B)
		{
			FQuadric Q = Quads[A];
			Q.Join(Quads[B]);
			const FVector Mid = (P[A] + P[B]) * 0.5;
			FMerge M{1e30, A, B, Stamp[A], Stamp[B], Mid};
			for (const FVector& T : {P[A], P[B], Mid}) { const double E = Q.Error(T); if (E < M.Cost) { M.Cost = E; M.To = T; } }
			M.Cost = FMath::Max(M.Cost, 0.0) + (P[A] - P[B]).SizeSquared() * Cell * Cell * 0.0005; // short edges first, long needles last
			Heap.HeapPush(M, Cheaper);
		};
		for (const FFace& F : Faces) { for (int32 K = 0; K < 3; ++K) { if (F.V[K] < F.V[(K + 1) % 3]) { Offer(F.V[K], F.V[(K + 1) % 3]); } } }
		int32 Left = Faces.Num();
		while (Left > Budget && Heap.Num() > 0)
		{
			FMerge M;
			Heap.HeapPop(M, Cheaper);
			if (M.Sa != Stamp[M.A] || M.Sb != Stamp[M.B]) { continue; }
			// Refuse to fold the skin over or to pinch it
			bool bBad = false;
			int32 Shared = 0;
			TArray<int32> RingA, RingB;
			for (int32 Pass = 0; Pass < 2; ++Pass)
			{
				const int32 Own = Pass ? M.B : M.A, Other = Pass ? M.A : M.B;
				for (const int32 F : Around[Own])
				{
					if (Faces[F].bGone) { continue; }
					const int32* V = Faces[F].V;
					for (int32 K = 0; K < 3; ++K) { if (V[K] != Own) { (Pass ? RingB : RingA).AddUnique(V[K]); } }
					if (V[0] == Other || V[1] == Other || V[2] == Other) { Shared += Pass; continue; }
					FVector T[3];
					for (int32 K = 0; K < 3; ++K) { T[K] = V[K] == Own ? M.To : P[V[K]]; }
					const FVector Old = FVector::CrossProduct(P[V[1]] - P[V[0]], P[V[2]] - P[V[0]]), New = FVector::CrossProduct(T[1] - T[0], T[2] - T[0]);
					bBad = bBad || FVector::DotProduct(Old, New) < 0.25 * Old.Size() * New.Size() || New.Size() < Cell * 0.5;
				}
			}
			int32 Common = 0;
			for (const int32 V : RingA) { Common += RingB.Contains(V) ? 1 : 0; }
			if (bBad || Shared != 2 || Common != 2) { continue; }

			P[M.A] = M.To;
			Quads[M.A].Join(Quads[M.B]);
			++Stamp[M.A];
			++Stamp[M.B];
			for (const int32 F : Around[M.B])
			{
				if (Faces[F].bGone) { continue; }
				int32* V = Faces[F].V;
				if (V[0] == M.A || V[1] == M.A || V[2] == M.A) { Faces[F].bGone = true; --Left; continue; }
				for (int32 K = 0; K < 3; ++K) { if (V[K] == M.B) { V[K] = M.A; } }
				Around[M.A].Add(F);
			}
			RingA.Reset();
			for (const int32 F : Around[M.A]) { if (!Faces[F].bGone) { for (const int32 V : Faces[F].V) { if (V != M.A) { RingA.AddUnique(V); } } } }
			for (const int32 V : RingA) { Offer(M.A, V); }
		}

		TArray<int32> Map;
		for (int32 I = 0; I < P.Num(); ++I) { Map.Add(INDEX_NONE); }
		for (const FFace& F : Faces)
		{
			if (F.bGone) { continue; }
			int32 V[3];
			for (int32 K = 0; K < 3; ++K)
			{
				int32& M = Map[F.V[K]];
				const FVector& Q = P[F.V[K]];
				if (M == INDEX_NONE) { M = S.Vert(Q, FMath::Clamp(0.5 + 0.45 * Noise(Q / (Body.Plates * 1.1) + FVector(Body.Shift, 2, 2)), 0.0, 1.0)); }
				V[K] = M;
			}
			S.Tri(V[0], V[1], V[2], EMat::Stone, FVector::CrossProduct(P[F.V[1]] - P[F.V[0]], P[F.V[2]] - P[F.V[0]]));
		}
		S.Solid = Body;
	}

	/** Locks of moss along a line on the rock. Dir points from outside towards it. */
	void Fringe(FSculpt& S, const FCarving& Body, const FVector& A, const FVector& B, const FVector& Dir, int32 Count, double Length, double Width)
	{
		FDice Dice{++S.Seed};
		for (int32 I = 0; I < Count; ++I)
		{
			const double T = FMath::Clamp((I + Dice.Range(-0.9, 0.9)) / Count, 0.0, 1.0), Long = Dice.Next();
			const FVector On = Body.Hit(A + (B - A) * T - FVector(0, 0, Dice.Range(-0.15, 0.15) * Length), Dir);
			S.Lock(On + Dir * 4.0, Dir * -1.0, Length * (0.3 + 1.2 * Long * Long), Width * Dice.Range(0.6, 1.0 + Long));
		}
	}

	/** Cuff and vambrace along F.Z, wrist at the origin. */
	void Vambrace(FSculpt& S, const FFrame& F, double ArmLength)
	{
		S.Lathe(F, {{2.4, -1.4}, {2.55, 0.4}, {2.4, 1.4}, {2.8, 4.0}, {3.6, 7.4}, {3.8, 7.8}, {3.65, 8.1}, {2.9, 7.7}}, FVector2D(1.08, 0.86), 12, EMat::Steel, 0.9, false);
		S.Lathe(F, {{2.6, 5.0}, {2.9, 8.0}, {3.4, ArmLength * 0.6}, {3.7, ArmLength}}, FVector2D(1.05, 0.9), 10, EMat::Leather, 1.0, true);
		{ const double Z = 11.0, R = 3.0; S.Lathe(F, {{R, Z}, {R + 0.4, Z + 0.25}, {R + 0.45, Z + 1.35}, {R, Z + 1.6}}, FVector2D(1.05, 0.9), 10, EMat::Steel, 1.0, false); }
	}

	/**
	 * Right gauntlet closed around a bar along Z, centred on it. The back of the hand looks to +Y, the fingers go round the +X side.
	 * The wrist is at (-3.2, Grip + 1.2, -0.6).
	 */
	void Gauntlet(FSculpt& S, double Grip)
	{
		// Fingers: overlapping steel lames over the leather glove
		for (int32 I = 0; I < 4; ++I)
		{
			const double Z = 3.3 - 2.15 * I, Fat = I == 3 ? 0.86 : 1.0;
			TArray<FVector> Path;
			TArray<double> Radius;
			for (int32 K = 0; K <= 7; ++K)
			{
				const double A = FMath::Lerp(1.15, -2.55, K / 7.0); // from the knuckle over +X to the finger tip
				const double R = Grip + 1.05 + 0.75 * Smooth(0.45, 1.15, A);
				Path.Add(FVector(R * FMath::Cos(A), R * FMath::Sin(A), Z - 0.25 * Smooth(0.0, -2.5, A)));
				Radius.Add(Fat * (K == 7 ? 0.6 : 1.14 - 0.12 * (K % 2) - 0.024 * K));
			}
			S.Tube(Path, Radius, 6, EMat::Steel, 0.35 + 0.1 * I);
			S.Lathe(FFrame(FVector((Grip + 1.9) * FMath::Cos(1.05), (Grip + 1.9) * FMath::Sin(1.05), Z), FVector(0.7, 0.75, 0), FVector(0, 0, 1)), {{1.0, -0.5}, {0.9, 0.35}, {0.45, 0.75}}, FVector2D(1.1, 1.1), 5, EMat::Steel);
		}
		// Thumb lies across the near side
		S.Tube({FVector(-2.6, 2.4, 0.6), FVector(-Grip - 1.6, 1.2, 2.0), FVector(-Grip - 1.4, -0.6, 3.2), FVector(-Grip - 0.7, -2.0, 3.9), FVector(-Grip - 0.2, -2.7, 4.1)}, {1.45, 1.35, 1.2, 1.1, 0.6}, 8, EMat::Leather, 0.4);
		S.Plate(FFrame(FVector(-Grip - 3.05, 0.2, 2.75), FVector(-1, -0.1, 0.15), FVector(0, 1, -0.7)), 2.3, 3.4, 0.5, EMat::Steel, 0.7, 0.2, 0.5, 0.0, 12);
		// Palm and the plate on the back of the hand
		S.Rock(FFrame(FVector(-1.1, Grip + 1.3, 0.1)), FVector(3.0, 1.6, 4.4), 1.5, 3.0, EMat::Leather, 0.02, 0);
		S.Plate(FFrame(FVector(-0.7, Grip + 3.5, 0.1), FVector(-0.18, 1, 0.05), FVector(1, 0.1, 0)), 8.6, 6.2, 0.9, EMat::Steel, 0.6, 0.15, 0.4, 0.0, 14);
	}

	void Sword(FSculpt& S)
	{
		// Blade: diamond with a fuller; the outline is x = half width, y = half thickness
		const double Length = 98.0;
		TArray<FRing> Rings;
		const double Stops[] = {0.0, 0.04, 0.3, 0.55, 0.64, 0.7, 0.86, 0.93, 0.97, 0.99, 1.0};
		int32 Prev = -1;
		constexpr int32 N = 16;
		for (const double T : Stops)
		{
			const double Tip = Smooth(1.0, 0.86, T), Z = 2.5 + Length * T;
			const double W = FMath::Max(0.03, FMath::Lerp(2.9, 2.0, T) * (T > 0.86 ? FMath::Pow(FMath::Max(0.0, (1.0 - T) / 0.14), 0.72) : 1.0)), H = FMath::Lerp(0.5, 0.3, T) * FMath::Lerp(0.25, 1.0, Tip);
			const double Cut = 1.0 - 0.62 * Smooth(0.68, 0.6, T); // floor of the fuller
			const double Ox[N] = {1.0, 0.66, 0.34, 0.24, 0.0, -0.24, -0.34, -0.66, -1.0, -0.66, -0.34, -0.24, 0.0, 0.24, 0.34, 0.66};
			const double Oy[N] = {0.0, 0.66, 1.0, Cut, Cut, Cut, 1.0, 0.66, 0.0, -0.66, -1.0, -Cut, -Cut, -Cut, -1.0, -0.66};
			const int32 First = S.Mark().Point;
			for (int32 I = 0; I < N; ++I) { S.Vert(FVector(Oy[I] * H, Ox[I] * W, Z), 0.5); }
			for (int32 I = 0; Prev >= 0 && I < N; ++I)
			{
				const int32 J = (I + 1) % N;
				S.Quad(Prev + I, Prev + J, First + J, First + I, EMat::Steel, FVector(Oy[I] + Oy[J], (Ox[I] + Ox[J]) * 0.35, 0));
			}
			Prev = First;
		}
		for (const double Side : {-1.0, 1.0})
		{
			const double X = Side * 0.24;
			const FVector Out(Side, 0, 0);
			S.Stroke(FVector(X, 0, 10), FVector(X * 0.93, 0, 60), Out, 0.13, EMat::Glow);
			for (int32 I = 0; I < 9; ++I) { Rune(S, FFrame(FVector(X * 1.02, 0, 13.5 + 5.2 * I), Out, FVector(0, 0, 1)), 0.95 * 0.62, 0.14, I * 5 + 2); }
		}
		S.Plate(FFrame(FVector(-0.75, 0, 5.2), FVector(-1, 0, 0), FVector(0, 0, -1)), 4.6, 6.5, 0.8, EMat::Leather, 0.6, 0.45, 0.1, 0.0, 12); // rain guard
		S.Plate(FFrame(FVector(0.75, 0, 5.2), FVector(1, 0, 0), FVector(0, 0, -1)), 4.6, 6.5, 0.8, EMat::Leather, 0.6, 0.45, 0.1, 0.0, 12);

		// Crossguard: slim arms that dip and flare into spade ends
		TArray<FRing> Guard;
		const double Ys[] = {-15.6, -15.2, -14.0, -12.6, -11.4, -8.0, -3.4, -2.4, 0.0, 2.4, 3.4, 8.0, 11.4, 12.6, 14.0, 15.2, 15.6};
		for (const double Y : Ys)
		{
			const double A = FMath::Abs(Y), Flare = Smooth(10.8, 14.2, A) * Smooth(15.9, 15.0, A);
			const double High = A < 3.0 ? 1.75 : FMath::Lerp(1.05, 0.72, Smooth(3.0, 11.0, A)) + 1.25 * Flare - (A > 15.4 ? 0.35 : 0.0);
			const double Deep = A < 3.0 ? 1.55 : FMath::Lerp(1.0, 0.7, Smooth(3.0, 11.0, A)) + 0.25 * Flare - (A > 15.4 ? 0.3 : 0.0);
			Guard.Add(FRing{FVector(0, Y, 1.2 + 2.6 * FMath::Square(A / 15.6)), FVector(Deep, 0, 0), FVector(0, 0, High)});
		}
		S.Loft(Guard, FSculpt::Circle(8, 0.7), EMat::Steel);
		S.Lathe(FFrame(FVector(-1.5, 0, 1.2), FVector(-1, 0, 0), FVector(0, 0, 1)), {{1.35, -0.3}, {1.3, 0.25}, {0.9, 0.4}, {0.85, 0.2}, {0.4, 0.25}}, FVector2D(1, 1), 7, EMat::Steel);

		// Grip: leather wrap. The rings are tilted, so the turns run at an angle like a real cord wrap
		TArray<FRing> Grip;
		for (int32 I = 0; I <= 18; ++I)
		{
			const double T = I / 18.0, Z = -0.4 - 25.0 * T, R = (1.62 - 0.35 * T + 0.22 * Smooth(0.12, 0.0, FMath::Abs(T - 0.48))) * (I % 2 ? 1.07 : 0.97);
			Grip.Add(FRing{FVector(0, 0, Z), FVector(R * 0.82, 0, 0), FVector(0, R, 0.45)});
		}
		S.Loft(Grip, FSculpt::Circle(8), EMat::Leather);
		for (const double Z : {-0.9, -25.2}) { S.Lathe(FFrame(FVector(0, 0, Z)), {{1.6, -0.7}, {1.95, -0.45}, {1.95, 0.45}, {1.6, 0.7}}, FVector2D(0.85, 1), 10, EMat::Steel); }
		// Scent-stopper pommel
		S.Lathe(FFrame(FVector(0, 0, -26)), {{1.2, 0.4}, {1.5, -0.4}, {2.45, -3.4}, {2.75, -4.6}, {2.45, -5.6}, {1.3, -6.1}, {1.1, -6.1}, {0.9, -6.7}, {0.3, -6.9}}, FVector2D(0.9, 1), 8, EMat::Steel);

		const FSculpt::FMark Hand = S.Mark();
		Gauntlet(S, 1.5);
		S.Place(Hand, FFrame(FVector(0, 0, -7.2)));
	}

	void Crossbow(FSculpt& S)
	{
		// Stock along +X: butt, narrow wrist, deep belly, slim fore-end
		struct FStop { double X, Low, High, Half; };
		const FStop Stops[] = {{-30, -6.2, 0.4, 1.3}, {-29.4, -6.8, 0.9, 1.7}, {-24, -6.4, 1.0, 1.75}, {-18, -4.6, 0.7, 1.55}, {-13.5, -3.0, 0.6, 1.4}, {-9, -3.1, 1.3, 1.6}, {-4, -3.5, 1.8, 1.9}, {4, -3.0, 1.8, 1.9}, {12, -2.1, 1.7, 1.7}, {19, -1.7, 1.6, 1.6}, {23.5, -1.6, 1.5, 1.6}, {24.2, -1.1, 1.0, 1.2}};
		TArray<FRing> Rings;
		for (const FStop& P : Stops) { Rings.Add(FRing{FVector(P.X, 0, (P.Low + P.High) * 0.5), FVector(0, P.Half, 0), FVector(0, 0, (P.High - P.Low) * 0.5)}); }
		S.Loft(Rings, FSculpt::Circle(12, 0.62), EMat::Wood);
		// Metal: butt cap, side plates, bolt channel, bands and rivets
		S.Lathe(FFrame(FVector(-29.2, 0, -2.9), FVector(-1, 0, 0), FVector(0, 0, 1)), {{1.0, -1.4}, {1.04, -1.2}, {1.04, 0.6}, {0.8, 1.1}}, FVector2D(1.85, 4.0), 12, EMat::Steel, 0.7);
		for (const double Side : {-1.0, 1.0})
		{
			S.Plate(FFrame(FVector(1.0, Side * 2.15, -0.7), FVector(0, Side, 0), FVector(0, 0, 1)), 13.0, 3.0, 0.5, EMat::Steel, 0.6, 0.3, 0.02, 0.0, 12);
			for (const double X : {-4.0, 1.0, 6.0}) { S.Lathe(FFrame(FVector(X, Side * 2.1, -0.6), FVector(0, Side, 0), FVector(0, 0, 1)), {{0.42, 0}, {0.36, 0.22}, {0.15, 0.32}}, FVector2D(1, 1), 5, EMat::Steel); }
			S.Lathe(FFrame(FVector(13.5, Side * 0.75, 1.85), FVector(1, 0, 0), FVector(0, 0, 1)), {{0.34, -9.4}, {0.34, 9.4}}, FVector2D(1, 1), 5, EMat::Steel);
		}
		for (const double X : {10.5, 21.6}) { S.Lathe(FFrame(FVector(X, 0, -0.15), FVector(1, 0, 0), FVector(0, 0, 1)), {{1.0, -0.8}, {1.1, -0.6}, {1.1, 0.6}, {1.0, 0.8}}, FVector2D(1.75, 1.95), 10, EMat::Steel, 0.65); }

		// Recurve limbs: flat steel, thick at the root, tips turn forward
		auto Limb = [](double T) { return FVector(18.6 - 7.6 * FMath::Pow(T, 1.7) + 3.6 * Smooth(0.78, 1.05, T), 21.0 * T, 0.1 + 0.8 * T); };
		for (const double Side : {-1.0, 1.0})
		{
			TArray<FRing> Bow;
			for (int32 I = 0; I <= 9; ++I)
			{
				const double T = I / 9.0;
				const FVector A = Limb(FMath::Max(0.0, T - 0.03)), B = Limb(T + 0.03), Along = (B - A).GetSafeNormal(), P = Limb(T);
				const FVector Thick = FVector(Along.Y, -Along.X, 0).GetSafeNormal() * (FMath::Lerp(0.85, 0.36, T) + (I == 9 ? 0.12 : 0.0));
				const double High = FMath::Lerp(1.55, 0.62, FMath::Pow(T, 0.8)) + (I == 9 ? 0.18 : 0.0);
				Bow.Add(FRing{FVector(P.X, P.Y * Side, P.Z), FVector(Thick.X, Thick.Y * Side, 0), FVector(0, 0, High)});
			}
			S.Loft(Bow, {{1, 0.45}, {0.35, 1}, {-0.55, 1}, {-1, 0.55}, {-1, -0.55}, {-0.55, -1}, {0.35, -1}, {1, -0.45}}, EMat::Steel);
			const FVector Tip = Limb(0.93);
			S.Tube({FVector(Tip.X - 0.45, Tip.Y * Side, Tip.Z), FVector(3.2, 0.55 * Side, 2.35), FVector(2.9, 0, 2.35)}, {0.17, 0.17, 0.17}, 5, EMat::Cord);
			S.Tube({Limb(0.905) * FVector(1, Side, 1), Limb(0.955) * FVector(1, Side, 1)}, {0.62, 0.6}, 7, EMat::Cord);
			// Lashing that ties the bow to the stock
			S.Tube({FVector(16.4, 1.75 * Side, 1.4), FVector(19.2, 2.6 * Side, 1.75), FVector(21.4, 1.7 * Side, -1.3)}, {0.4, 0.45, 0.4}, 4, EMat::Leather);
			S.Tube({FVector(16.4, 1.75 * Side, -1.5), FVector(19.4, 2.7 * Side, -1.6), FVector(21.4, 1.7 * Side, 1.2)}, {0.4, 0.45, 0.4}, 4, EMat::Leather);
		}
		// Nut, trigger and stirrup
		S.Lathe(FFrame(FVector(2.4, 0, 1.6), FVector(0, 1, 0), FVector(0, 0, 1)), {{1.0, -0.75}, {1.15, -0.6}, {1.15, 0.6}, {1.0, 0.75}}, FVector2D(1, 1), 10, EMat::Steel);
		S.Tube({FVector(-1.5, 0, -3.2), FVector(-3.0, 0, -5.6), FVector(-7.5, 0, -6.6), FVector(-13.0, 0, -5.6), FVector(-15.5, 0, -6.2)}, {0.42, 0.42, 0.4, 0.36, 0.42}, 5, EMat::Steel);
		TArray<FVector> Loop;
		TArray<double> Thin;
		for (int32 I = 0; I <= 9; ++I) { const double A = -2.35 + 4.7 * I / 9.0; Loop.Add(FVector(26.6 + 3.0 * FMath::Cos(A), 2.7 * FMath::Sin(A), -0.1)); Thin.Add(0.34); }
		S.Tube(Loop, Thin, 5, EMat::Steel);

		// Loaded bolt
		S.Tube({FVector(3.4, 0, 2.45), FVector(24.5, 0, 2.45)}, {0.3, 0.27}, 6, EMat::Wood, 0.9);
		S.Loft({FRing{FVector(24.0, 0, 2.45), FVector(0, 0.32, 0), FVector(0, 0, 0.32)}, FRing{FVector(24.8, 0, 2.45), FVector(0, 0.95, 0), FVector(0, 0, 0.3)}, FRing{FVector(28.6, 0, 2.45), FVector(0, 0.03, 0), FVector(0, 0, 0.03)}}, FSculpt::Circle(6), EMat::Steel);
		for (const double A : {0.5, 2.64, -1.57}) // feathers, thin prisms so that both sides are visible
		{
			const FVector Out(0, FMath::Cos(A), FMath::Sin(A)), Wide(0, -Out.Z * 0.05, Out.Y * 0.05);
			S.Loft({FRing{FVector(4.4, 0, 2.45) + Out * 0.55, Out * 0.45, Wide}, FRing{FVector(5.4, 0, 2.45) + Out * 0.75, Out * 0.6, Wide}, FRing{FVector(9.6, 0, 2.45) + Out * 0.35, Out * 0.12, Wide}}, FSculpt::Circle(4), EMat::Cord);
		}

		// Left hand under the wrist of the stock
		const FSculpt::FMark Hand = S.Mark();
		Gauntlet(S, 2.0);
		Vambrace(S, FFrame(FVector(-3.2, 3.2, -0.6), FVector(-0.45, 0.3, -0.95), FVector(0, 0, 1)), 30.0);
		S.Mirror(Hand);
		FFrame Hold(FVector(-10.5, 0, -2.6));
		Hold.Tilt(0, 62, 0);
		S.Place(Hand, Hold);
	}

	void QuarrelShot(FSculpt& S)
	{
		S.Tube({FVector(-34, 0, 0), FVector(26, 0, 0)}, {0.9, 0.8}, 6, EMat::Glow);
		S.Loft({FRing{FVector(24, 0, 0), FVector(0, 1, 0), FVector(0, 0, 1)}, FRing{FVector(27, 0, 0), FVector(0, 2.8, 0), FVector(0, 0, 1)}, FRing{FVector(38, 0, 0), FVector(0, 0.1, 0), FVector(0, 0, 0.1)}}, FSculpt::Circle(6), EMat::Glow);
		for (const double A : {0.5, 2.64, -1.57})
		{
			const FVector Out(0, FMath::Cos(A), FMath::Sin(A)), Wide(0, -Out.Z * 0.15, Out.Y * 0.15);
			S.Loft({FRing{FVector(-34, 0, 0) + Out * 1.6, Out * 1.4, Wide}, FRing{FVector(-31, 0, 0) + Out * 2.2, Out * 1.8, Wide}, FRing{FVector(-18, 0, 0) + Out, Out * 0.3, Wide}}, FSculpt::Circle(4), EMat::Glow);
		}
	}

	// --------------------------------------------------------------------------------------- giant
	// The masses follow the collision boxes of AAshColossus: keep both in step.
	// Every joint is a boulder on both sides of it, larger than the limb, so that no pose opens a gap.
	void Pelvis(FSculpt& S)
	{
		FCarving B;
		B.Shift = 1.3;
		B.Slab(FFrame(FVector(0, 0, 60)), FVector(245, 372, 165), 130, 60);
		B.Boulder(FFrame(FVector(0, 0, 215)), FVector(265, 370, 175), 90); // waist
		for (const double Y : {-1.0, 1.0}) { B.Boulder(FFrame(FVector(0, Y * 250, 5)), FVector(222, 200, 215), 90); }
		B.Slab(Leaning(FVector(0, 0, 186), 1.5, -1, 0), FVector(306, 446, 38), 26, 45); // ledge to rest on
		B.Boulder(FFrame(FVector(130, 20, -70)), FVector(130, 130, 150), 80);
		B.Slab(Leaning(FVector(260, -330, 190), 0, 0, 40), FVector(70, 130, 70), 10, 20, true); // the ledge has broken away here
		Skin(S, B, FVector(-380, -530, -300), FVector(390, 530, 460), 27, 1500);
		S.GrowMoss(170, 0.62);
		Fringe(S, B, FVector(600, -300, 150), FVector(600, 400, 150), FVector(-1, 0, 0), 15, 230, 29);
		Fringe(S, B, FVector(-600, -400, 150), FVector(-600, 400, 150), FVector(1, 0, 0), 15, 230, 29);
		for (const double Y : {-1.0, 1.0}) { Fringe(S, B, FVector(-230, Y * 700, 150), FVector(230, Y * 700, 150), FVector(0, -Y, 0), 8, 220, 29); }
	}

	void Torso(FSculpt& S)
	{
		FCarving B;
		B.Plates = 215;
		B.Split = 30;
		B.Strata = 12;
		B.Layer = 135;
		B.Shift = 4.6;
		B.Limb(FVector(-15, 0, -30), 275, FVector(-20, 0, 330), 270, 40);
		B.Slab(FFrame(FVector(-20, 0, 220)), FVector(225, 335, 240), 150, 90);
		B.Slab(FFrame(FVector(0, 0, 675)), FVector(305, 480, 270), 170, 140);
		B.Boulder(Leaning(FVector(170, -215, 700), 0, -8, -12), FVector(185, 275, 205), 60); // breast, uneven
		B.Boulder(Leaning(FVector(165, 235, 720), 0, -8, 14), FVector(190, 265, 185), 60);
		B.Boulder(FFrame(FVector(-150, 0, 930)), FVector(235, 400, 200), 120);                 // hunched back
		B.Limb(FVector(-40, 0, 960), 190, FVector(80, 0, 1050), 165, 80);                       // neck
		// Shoulders: the one at +Y carries a slab of the old cliff
		B.Limb(FVector(-10, -380, 820), 225, FVector(-5, -640, 860), 205, 110);
		B.Limb(FVector(-10, 380, 830), 240, FVector(-5, 640, 865), 225, 110);
		B.Slab(Leaning(FVector(-30, 560, 960), -10, 7, 9), FVector(240, 260, 120), 85, 60);
		B.Slab(Leaning(FVector(-110, 370, 1020), -22, 6, -14), FVector(150, 150, 95), 40, 40);
		for (int32 I = 0; I < 4; ++I) { B.Slab(Leaning(FVector(-322, 6 * (I % 2), 170 + 210 * I), 4 * (I % 2) - 2, 3, 0), FVector(82, 68, 46), 16, 40); } // spine: steps for the climb
		B.Slab(FFrame(FVector(-455, 210, 640)), FVector(108, 125, 125), 10, 20, true); // seat of the sigil
		// What the ages took away
		B.Slab(Leaning(FVector(200, -510, 520), 28, 10, 30), FVector(190, 130, 130), 12, 24, true);
		B.Slab(Leaning(FVector(290, 300, 380), -14, 0, 20), FVector(110, 150, 60), 10, 24, true);
		// A cleft over the heart that still burns
		const double Path[11][2] = {{52, 588}, {30, 622}, {38, 664}, {6, 690}, {2, 742}, {-14, 768}, {4, 800}, {-3, 846}, {14, 868}, {64, 700}, {-52, 782}};
		const int32 Links[9][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {5, 6}, {6, 7}, {7, 8}, {2, 9}, {5, 10}};
		TArray<FVector> Cleft;
		for (const double (&Q)[2] : Path) { Cleft.Add(B.Hit(FVector(700, Q[0], Q[1]), FVector(-1, 0, 0))); }
		for (const int32 (&L)[2] : Links) { B.Limb(Cleft[L[0]], 24, Cleft[L[1]], 24, 12, true); }
		Skin(S, B, FVector(-490, -960, -400), FVector(470, 980, 1300), 33, 3500);
		for (FVector& Q : Cleft) { Q.X -= 2; }
		for (const int32 (&L)[2] : Links) { S.Tube({Cleft[L[0]], (Cleft[L[0]] + Cleft[L[1]]) * 0.5 + FVector(0, 5, 3), Cleft[L[1]]}, {3.0, 10.0, 4.0}, 4, EMat::Glow); }
		S.GrowMoss(230, 0.58);
		Fringe(S, B, FVector(-250, 1100, 905), FVector(170, 1100, 905), FVector(0, -1, 0), 12, 250, 32);
		Fringe(S, B, FVector(-190, -1100, 850), FVector(150, -1100, 850), FVector(0, 1, 0), 8, 200, 30);
		Fringe(S, B, FVector(700, 330, 960), FVector(700, 720, 990), FVector(-1, 0, 0), 11, 260, 31);
		Fringe(S, B, FVector(-800, 330, 960), FVector(-800, 720, 990), FVector(1, 0, 0), 11, 300, 31);
		Fringe(S, B, FVector(-800, -430, 900), FVector(-800, 60, 900), FVector(1, 0, 0), 9, 210, 30);
		Fringe(S, B, FVector(700, -420, 560), FVector(700, 420, 560), FVector(-1, 0, 0), 12, 170, 29);
	}

	void Skull(FSculpt& S)
	{
		FCarving B;
		B.Plates = 92;
		B.Flat = 0.09;
		B.Split = 8;
		B.Tilt = 0.12;
		B.Strata = 4;
		B.Layer = 46;
		B.Shift = 2.2;
		B.Boulder(FFrame(FVector(-25, 0, 195)), FVector(168, 158, 150), 30);
		B.Limb(FVector(-70, 0, -40), 150, FVector(-40, 0, 110), 135, 60);                      // neck
		B.Limb(FVector(60, 0, 130), 118, FVector(120, 0, 35), 78, 50);                         // face narrows to the chin
		for (const double Y : {-1.0, 1.0})
		{
			B.Limb(FVector(164, Y * 12, 222), 34, FVector(104, Y * 138, 256), 38, 20);           // brow, a heavy shelf
			B.Limb(FVector(142, Y * 88, 132), 30, FVector(40, Y * 150, 168), 34, 26);           // cheekbone
			B.Limb(FVector(105, Y * 72, 30), 36, FVector(-10, Y * 128, 95), 40, 30);            // jaw
			B.Boulder(Leaning(FVector(158, Y * 66, 178), Y * 14, 0, 0), FVector(84, 48, 34), 10, true); // socket
			B.Boulder(FFrame(FVector(118, Y * 128, 78)), FVector(60, 34, 46), 18, true);          // hollow cheek
		}
		B.Limb(FVector(152, 0, 215), 19, FVector(176, 3, 150), 21, 16);                         // what is left of the nose
		B.Boulder(Leaning(FVector(186, -4, 126), 8, 0, 0), FVector(26, 17, 24), 8, true);
		B.Slab(Leaning(FVector(190, 0, 84), 5, 8, 0), FVector(75, 66, 7), 5, 8, true);           // mouth
		Skin(S, B, FVector(-260, -240, -240), FVector(270, 240, 410), 12.5, 2500);
		for (const double Y : {-1.0, 1.0})
		{
			const FVector Eye = B.Hit(FVector(158, Y * 62, 180), FVector(-1, 0, 0));
			S.Rock(FFrame(Eye + FVector(14, 0, 0)), FVector(12, 15, 9), 8.5, 9, EMat::Glow, 0.0, 0);
		}
		S.GrowMoss(80, 0.5);

		// Crown: a band broken in two, thorns of different height. The five at the back are the ones that can be climbed
		auto Band = [&S](double From, double To, double Drop)
		{
			TArray<FRing> Rings;
			for (int32 I = 0; I <= 9; ++I)
			{
				const double A = FMath::Lerp(From, To, I / 9.0), End = I == 0 || I == 9 ? 0.6 : 1.0;
				const FVector Out(FMath::Cos(A), FMath::Sin(A), 0);
				Rings.Add(FRing{FVector(-14, 0, 292 - Drop * I / 9.0) + FVector(Out.X * 164, Out.Y * 157, 0), Out * 15, FVector(0, 0, (30 + 5 * Noise(FVector(A * 3, 1, 1))) * End)});
			}
			S.Loft(Rings, {{1.0, 0.55}, {1.25, 0.8}, {0.9, 1.0}, {-1.0, 1.0}, {-1.0, -1.0}, {0.9, -1.0}, {1.25, -0.8}, {1.0, -0.55}}, EMat::Armour);
		};
		Band(-0.55, 2.55, 0.0);
		Band(2.7, 5.25, 16.0);
		auto Thorn = [&S](double X, double Y, double Z, double High, double Fat, bool bBroken)
		{
			const FVector Out = FVector(X, Y, 0).GetSafeNormal();
			TArray<FVector> Path;
			TArray<double> Radius;
			for (int32 I = 0; I <= 5; ++I)
			{
				const double T = I / 5.0;
				Path.Add(FVector(X, Y, Z + High * T) + Out * (Fat * (0.6 * FMath::Sin(T * 3.4) - 0.3 * T)));
				Radius.Add(I == 5 ? (bBroken ? Fat * 0.35 : 1.0) : Fat * (1.0 - (bBroken ? 0.35 : 0.8) * T) * (I == 1 ? 1.12 : 1.0));
			}
			S.Tube(Path, Radius, 5, EMat::Armour);
		};
		const double Tall[5] = {225, 120, 262, 238, 190};
		for (int32 I = 0; I < 5; ++I) { const double A = (I - 2) * 0.62; Thorn(-150 * FMath::Cos(A), 168 * FMath::Sin(A), 270, Tall[I], 32, I == 1); }
		Thorn(146, 28, 285, 120, 22, false);
		Thorn(118, 104, 285, 78, 20, false);
		Thorn(116, -92, 268, 46, 21, true);
		// Beard of roots; it also hides the throat
		Fringe(S, B, FVector(400, -66, 14), FVector(400, 66, 14), FVector(-1, 0, 0), 12, 150, 17);
		for (const double Y : {-1.0, 1.0}) { Fringe(S, B, FVector(-20, Y * 400, 40), FVector(110, Y * 400, 20), FVector(0, -Y, 0), 8, 135, 17); }
		Fringe(S, B, FVector(-500, -110, 190), FVector(-500, 110, 190), FVector(1, 0, 0), 8, 190, 21);
	}

	void Thigh(FSculpt& S)
	{
		FCarving B;
		B.Shift = 7.1;
		B.Limb(FVector(0, 0, 0), 212, FVector(22, 14, -240), 200, 40);
		B.Limb(FVector(22, 14, -240), 200, FVector(0, 0, -700), 150, 40);
		B.Slab(Leaning(FVector(75, 45, -300), 4, -6, 10), FVector(135, 150, 185), 45, 50); // old thigh guard, now part of the rock
		B.Boulder(FFrame(FVector(-75, -10, -260)), FVector(125, 150, 230), 70);
		Skin(S, B, FVector(-300, -300, -950), FVector(330, 330, 300), 26, 900);
		S.GrowMoss(130, 0.55);
	}

	void Shin(FSculpt& S)
	{
		FCarving B;
		B.Plates = 140;
		B.Split = 21;
		B.Shift = 9.4;
		B.Limb(FVector(0, 0, 0), 160, FVector(-14, 0, -240), 162, 40);
		B.Limb(FVector(-14, 0, -240), 162, FVector(0, 0, -650), 112, 40);
		B.Boulder(Leaning(FVector(78, 0, 20), 0, 8, 0), FVector(136, 160, 122), 40);        // kneecap
		B.Limb(FVector(90, 0, -120), 85, FVector(48, 0, -560), 74, 50);                       // shin bone
		B.Slab(FFrame(FVector(-270, 0, -342)), FVector(135, 190, 165), 10, 20, true);          // seat of the sigil
		// Foot: a wedge of broken rock with four blunt toes
		B.Limb(FVector(-20, 0, -665), 135, FVector(150, 0, -735), 95, 60);
		B.Slab(Leaning(FVector(45, 0, -712), 0, 5, 0), FVector(235, 165, 60), 40, 50);
		for (int32 I = 0; I < 4; ++I)
		{
			const double Y = -138 + 90 * I + 6 * (I % 2), Long = I == 1 ? 36 : I == 0 ? 14 : I == 2 ? 22 : -16;
			B.Limb(FVector(170, Y * 0.85, -695), 52, FVector(272 + Long, Y, -722), 41 + 4 * (I == 1), 14);
		}
		B.Slab(FFrame(FVector(60, 0, -840)), FVector(500, 400, 68), 2, 6, true);               // flat sole
		Skin(S, B, FVector(-300, -290, -860), FVector(430, 290, 260), 24, 1350);
		S.GrowMoss(120, 0.6);
	}

	void Shoulder(FSculpt& S)
	{
		FCarving B;
		B.Shift = 12.7;
		B.Boulder(FFrame(FVector(0, 5, 45)), FVector(238, 218, 165), 50);
		B.Slab(Leaning(FVector(5, 25, 95), -10, 4, 6), FVector(225, 190, 88), 66, 60);       // shelf on top
		B.Slab(Leaning(FVector(-10, 120, -10), -16, 0, -8), FVector(205, 95, 105), 36, 40);  // and one that slid down the side
		B.Limb(FVector(0, 0, 0), 190, FVector(8, 6, -300), 158, 60);
		B.Limb(FVector(8, 6, -300), 158, FVector(0, 0, -650), 146, 40);
		Skin(S, B, FVector(-340, -320, -870), FVector(340, 350, 300), 26, 1150);
		S.GrowMoss(140, 0.66);
		Fringe(S, B, FVector(-190, 600, -70), FVector(190, 600, -70), FVector(0, -1, 0), 11, 210, 29);
		Fringe(S, B, FVector(600, -60, -20), FVector(600, 170, -40), FVector(-1, 0, 0), 7, 180, 27);
		Fringe(S, B, FVector(-600, -60, -20), FVector(-600, 170, -40), FVector(1, 0, 0), 7, 180, 27);
	}

	void Forearm(FSculpt& S)
	{
		FCarving B;
		B.Plates = 120;
		B.Split = 14;
		B.Flat = 0.07;
		B.Tilt = 0.12;
		B.Shift = 15.2;
		B.Limb(FVector(0, 0, 0), 152, FVector(6, 14, -230), 176, 40);
		B.Limb(FVector(6, 14, -230), 176, FVector(0, 0, -590), 122, 40);
		B.Slab(Leaning(FVector(0, 95, -290), 5, 0, 8), FVector(120, 75, 210), 34, 45);        // outer slab
		B.Slab(FFrame(FVector(0, 15, -672)), FVector(158, 98, 92), 52, 45);                     // palm
		for (int32 I = 0; I < 4; ++I) // half-closed fingers, thick and apart from each other
		{
			const double X = -126 + 84 * I, L = I == 0 ? 0.8 : I == 3 ? 0.92 : 1.0;
			B.Limb(FVector(X * 0.95, 52, -722), 45, FVector(X * 1.06, 78, -722 - 98 * L), 39, 12);
			B.Limb(FVector(X * 1.06, 78, -722 - 98 * L), 39, FVector(X * 1.06, 22, -722 - 172 * L), 35, 8);
			B.Limb(FVector(X * 1.06, 22, -722 - 172 * L), 35, FVector(X * 1.0, -48, -722 - 176 * L), 28, 8);
		}
		B.Limb(FVector(118, -20, -640), 56, FVector(178, -92, -735), 45, 16);                  // thumb
		B.Limb(FVector(178, -92, -735), 45, FVector(150, -128, -825), 33, 8);
		Skin(S, B, FVector(-270, -270, -1010), FVector(310, 300, 240), 18, 1700);
		S.GrowMoss(110, 0.55);
		Fringe(S, B, FVector(-120, 600, -160), FVector(130, 600, -160), FVector(0, -1, 0), 8, 230, 26);
		Fringe(S, B, FVector(-600, -90, -200), FVector(-600, 110, -200), FVector(1, 0, 0), 7, 230, 26);
	}

	/** Face at z = 0, radius 100. The rune and the rings glow at the bottom of cut channels. */
	void SigilDisc(FSculpt& S)
	{
		const FFrame F;
		auto Band = [&](const TArray<FVector2D>& P, EMat Mat)
		{
			TArray<FRing> Rings;
			for (const FVector2D& Q : P) { Rings.Add(FRing{FVector(0, 0, Q.Y), FVector(Q.X, 0, 0), FVector(0, Q.X, 0)}); }
			S.Loft(Rings, FSculpt::Circle(22), Mat, false, false, 0.4, 1.0);
		};
		Band({{92, -100}, {99, -14}, {96, -4}, {90, 0}, {79, 0}, {77, -6}}, EMat::Stone);
		Band({{77, -6}, {71, -6.5}}, EMat::Glow);
		Band({{71, -6}, {69, -1}, {60, -1}, {58, -6}}, EMat::Stone);
		// Inner field with a big rune, its strokes lie between raised chips
		Band({{58, -6}, {0.5, -6}}, EMat::Stone);
		Rune(S, FFrame(FVector(0, 0, -4.6)), 42, 10, 5);
		for (int32 I = 0; I < 12; ++I)
		{
			const double A = I * UE_DOUBLE_PI / 6.0;
			const FVector D(FMath::Cos(A), FMath::Sin(A), 0);
			if (I % 3 == 0) { S.Stroke(D * 60 + FVector(0, 0, -0.2), D * 68 + FVector(0, 0, -0.2), F.Z, 5, EMat::Glow); S.Stroke(D * 81 + FVector(0, 0, 0.8), D * 89 + FVector(0, 0, 0.8), F.Z, 6, EMat::Glow); }
			else { S.Stroke(D * 82 + FVector(0, 0, 0.8), D * 87 + FVector(0, 0, 0.8), F.Z, 2.5, EMat::Glow); }
		}
		for (const FVector& C : TArray<FVector>{{-34.0, 0.0, 11.0}, {-4.0, 21.0, 8.0}, {38.0, 26.0, 10.0}, {36.0, -8.0, 10.0}, {-3.0, -33.0, 9.0}, {-36.0, -30.0, 8.0}})
		{
			S.Lathe(FFrame(FVector(C.X, C.Y, -7)), {{1.15, 0}, {1.0, 5}, {0.6, 6}}, FVector2D(C.Z, C.Z), 5, EMat::Stone);
		}
	}

	// --------------------------------------------------------------------------------------- wraith
	void Wraith(FSculpt& S)
	{
		// Skull looks along +X
		S.Rock(FFrame(FVector(-2, 0, 20)), FVector(27, 21, 21), 19.5, 9, EMat::Bone, 0.03, 3);
		S.Rock(FFrame(FVector(11, 0, 2)), FVector(13, 11.5, 12), 7, 7, EMat::Bone, 0.05, 5, 0.72);
		for (const double Y : {-1.0, 1.0})
		{
			S.Rock(Leaning(FVector(20.5, Y * 9.5, 22), Y * 14, 10, Y * 14), FVector(5, 9.5, 3.4), 2.6, 4.5, EMat::Bone, 0.05, 3); // brow
			S.Rock(Leaning(FVector(13.5, Y * 13.5, 5), Y * -16, 0, Y * 28), FVector(11, 5, 3.8), 3.4, 4.5, EMat::Bone, 0.05, 3);        // cheekbone
			S.Rock(FFrame(FVector(20.5, Y * 9, 13)), FVector(3.6, 7.2, 6.4), 3.4, 4.5, EMat::Cloth, 0.0, 0);                       // black socket
			S.Rock(FFrame(FVector(24.2, Y * 8.6, 12.8)), FVector(1.5, 2.6, 2.1), 1.5, 2.2, EMat::Glow, 0.0, 0);
			S.Rock(Leaning(FVector(12, Y * 11, -19), 0, -16, Y * 12), FVector(14, 2.6, 4.2), 2.2, 6, EMat::Bone, 0.05, 3);        // jaw, hanging open
			S.Rock(FFrame(FVector(-2, Y * 14, -8)), FVector(4, 2.8, 11), 2.4, 6, EMat::Bone, 0.05, 3);
			for (int32 I = 0; I < 3; ++I)
			{
				S.Tube({FVector(21 - 2.2 * I * I * 0.6, Y * (1.9 + 3.6 * I), -8), FVector(21.6 - 2.2 * I * I * 0.6, Y * (1.9 + 3.6 * I), -14.5 + I)}, {1.6, 0.8}, 4, EMat::Bone, 0.8);
				S.Tube({FVector(24 - 1.6 * I * I, Y * (1.8 + 3.4 * I), -24), FVector(24.6 - 1.6 * I * I, Y * (1.8 + 3.4 * I), -18.5)}, {1.4, 0.7}, 4, EMat::Bone, 0.8);
			}
			S.Stroke(FVector(24.4, Y * 1.2, 7.5), FVector(23.9, Y * 2.7, 0), FVector(1, 0, 0), 2.6, EMat::Cloth); // nose

			// Arms: two bones and long claws, reaching forward
			const FVector Elbow(6, Y * 34, -56), Wrist(44, Y * 27, -46);
			S.Tube({Elbow, Elbow + (Wrist - Elbow) * 0.12, Elbow + (Wrist - Elbow) * 0.5, Elbow + (Wrist - Elbow) * 0.9, Wrist}, {3.4, 2.4, 1.7, 2.1, 3.2}, 7, EMat::Bone);
			S.Rock(FFrame(FVector(49, Y * 26, -46)), FVector(6, 5.5, 2.6), 2.2, 5, EMat::Bone, 0.05, 3);
			for (int32 I = 0; I < 4; ++I)
			{
				const double Out = Y * (20.5 + 3.8 * I), Long = I == 0 || I == 3 ? 0.82 : 1.0;
				S.Tube({FVector(53, Out, -46), FVector(53 + 9 * Long, Out + Y * (I - 1.5) * 1.4, -42.5), FVector(53 + 17 * Long, Out + Y * (I - 1.5) * 2.2, -46), FVector(53 + 21 * Long, Out + Y * (I - 1.5) * 2.4, -54)}, {1.5, 1.35, 1.1, 0.2}, 5, EMat::Bone);
			}
			S.Tube({FVector(46, Y * 21.5, -47), FVector(53, Y * 16.5, -46), FVector(60, Y * 15, -51)}, {1.6, 1.3, 0.2}, 5, EMat::Bone);
		}
		S.Tube({FVector(-6, 0, 2), FVector(-9, 0, -20), FVector(-10, 0, -46)}, {6, 5, 7}, 7, EMat::Bone, 0.3);
		for (int32 I = 0; I < 3; ++I) // ribs in the opening of the cloak
		{
			for (const double Y : {-1.0, 1.0}) { S.Tube({FVector(-10, Y * 3, -38 - 9 * I), FVector(3, Y * (17 - I), -39 - 9 * I), FVector(13 - I, Y * 11, -43 - 9 * I), FVector(14 - I, Y * 3, -46 - 9 * I)}, {1.8, 1.7, 1.5, 1.0}, 5, EMat::Bone, 0.4); }
		}

		// Hooded cloak: a sheet wrapped around the back, open in front, torn at the hem
		constexpr int32 Across = 32, Down = 12;
		const int32 First = S.Mark().Point;
		TArray<FVector> Normals;
		for (int32 Layer = 0; Layer < 2; ++Layer)
		{
			for (int32 J = 0; J <= Down; ++J)
			{
				for (int32 I = 0; I <= Across; ++I)
				{
					const double U = 2.0 * I / Across - 1.0;
					// Every strip of the hem has its own length
					const double Tear = 0.62 + 0.24 * Hash(I / 2, 5, 1) + (I % 4 == 1 || I % 4 == 2 ? 0.16 : 0.0) + 0.14 * FMath::Cos(U * UE_DOUBLE_PI);
					double T = J / static_cast<double>(Down);
					if (T > 0.45) { T = 0.45 + (T - 0.45) * Tear; }
					const double Hood = Smooth(0.42, 0.2, T), Open = FMath::Lerp(0.42, 0.85, Hood), Angle = UE_DOUBLE_PI - U * (UE_DOUBLE_PI - Open);
					const double Z = T < 0.12 ? 57 - 13.1 * T / 0.12 * T / 0.12 : 43.9 - (T - 0.12) * 212.0;
					const double Dome = FMath::Sqrt(FMath::Clamp(T / 0.17, 0.0, 1.0));
					double R = 33.0 * Dome;
					R = FMath::Lerp(R, 24.0, Smooth(0.27, 0.38, T) * Smooth(0.52, 0.4, T));  // neck
					R = FMath::Lerp(R, 43.0, Smooth(0.42, 0.56, T));                            // shoulders
					const double Fold = Smooth(0.4, 1.0, T);
					R += Fold * (7.0 * FMath::Sin(U * 21.0 + 2.0 * T) + 4.0 * FMath::Sin(U * 37.0)) + 9.0 * Fold;
					const double Drift = 78.0 * FMath::Square(Smooth(0.42, 1.05, T)) + 14.0 * Fold * Noise(FVector(U * 3.0, T * 3.0, 4.0));
					FVector P(R * FMath::Cos(Angle) * (1.12 - 0.2 * Fold) - Drift - 2.0, R * FMath::Sin(Angle) * FMath::Lerp(1.0, 1.12, Smooth(0.42, 0.56, T)), Z);
					P.X += Hood * (13.0 * (1.0 - 0.6 * T / 0.4) + 12.0 * Smooth(0.3, 1.0, FMath::Abs(U)) * Dome); // the brim leans over the face
					P.Z -= Hood * 3.0 * Smooth(0.5, 1.0, FMath::Abs(U));
					const FVector In = (FVector(-Drift - 2.0, 0, Z - 14.0 * Hood) - P).GetSafeNormal();
					S.Vert(P + In * (Layer * 1.6), 0.35 + 0.3 * Hash(I, 3, 9) - 0.2 * T);
					if (Layer == 0) { Normals.Add(In * -1.0); }
				}
			}
		}
		const int32 Row = Across + 1, Sheet = Row * (Down + 1);
		for (int32 J = 0; J < Down - 2; ++J) // the two open edges
		{
			for (const int32 I : {0, Across})
			{
				const int32 A = First + J * Row + I;
				S.Quad(A, A + Row, A + Row + Sheet, A + Sheet, EMat::Cloth, FVector(1, I ? 0.3 : -0.3, 0));
			}
		}
		for (int32 J = 0; J < Down; ++J)
		{
			for (int32 I = 0; I < Across; ++I)
			{
				if (J >= Down - 2 && Hash(I, J, 41) > (J == Down - 1 ? 0.62 : 0.86)) { continue; } // holes
				const int32 A = J * Row + I;
				const FVector Out = Normals[A] + Normals[A + Row + 1];
				S.Quad(First + A, First + A + 1, First + A + Row + 1, First + A + Row, EMat::Cloth, Out);
				const int32 B = First + Sheet + A;
				S.Quad(B, B + 1, B + Row + 1, B + Row, EMat::Cloth, Out * -1.0);
			}
		}
	}

	void Build(FSculpt& S, EPart Part)
	{
		S.Seed = static_cast<int32>(Part) * 1000 + 11;
		switch (Part)
		{
		case EPart::Sword: Sword(S); break;
		case EPart::Crossbow: Crossbow(S); break;
		case EPart::SwordArm: Vambrace(S, FFrame(FVector(0, 0, 0), FVector(1, 0, 0), FVector(0, 0, 1)), 42.0); break;
		case EPart::Pelvis: Pelvis(S); break;
		case EPart::Torso: Torso(S); break;
		case EPart::Skull: Skull(S); break;
		case EPart::Thigh: Thigh(S); break;
		case EPart::Shin: Shin(S); break;
		case EPart::Shoulder: Shoulder(S); break;
		case EPart::Forearm: Forearm(S); break;
		case EPart::SigilDisc: SigilDisc(S); break;
		case EPart::Wraith: Wraith(S); break;
		case EPart::Quarrel: QuarrelShot(S); break;
		case EPart::Orb: S.Rock(FFrame(), FVector(48, 48, 48), 47, 18, EMat::Glow, 0.06, 6); break;
		case EPart::Shard: S.Rock(FFrame(), FVector(42, 50, 50), 16, 34, EMat::Glow, 0.12, 9, 1.0); break;
		case EPart::Arc: S.Loft({FRing{FVector(-50, 0, 0), FVector(0, 22, 0), FVector(0, 0, 22)}, FRing{FVector(-12, 0, 0), FVector(0, 50, 0), FVector(0, 0, 50)}, FRing{FVector(50, 0, 0), FVector(0, 22, 0), FVector(0, 0, 22)}}, FSculpt::Circle(5), EMat::Glow); break;
		case EPart::Num: break;
		}
	}

	/** Neighbouring faces closer than this cosine share a soft edge: rock keeps its facets, steel and cloth stay smooth. */
	double Crease(EPart Part) { return Part >= EPart::Pelvis && Part <= EPart::SigilDisc ? 0.86 : 0.72; }

	/** How far ambient occlusion looks, cm. */
	double OcclusionReach(EPart Part)
	{
		if (Part <= EPart::SwordArm) { return 4.0; }
		if (Part == EPart::Wraith) { return 16.0; }
		return Part == EPart::Skull ? 70.0 : 110.0;
	}
}
}

// ------------------------------------------------------------------------------------------- engine side
namespace AshFigure
{
namespace
{
	struct FCast
	{
		TWeakObjectPtr<UStaticMesh> Mesh; // rooted; weak only so that a stale pointer can never be used
		TArray<EMat> Slots;
	};

	const FCast& Shape(EPart Part)
	{
		static FCast Casts[static_cast<int32>(EPart::Num)];
		FCast& C = Casts[static_cast<int32>(Part)];
		if (!C.Mesh.IsValid())
		{
			FSculpt S;
			Build(S, Part);
			FAshMeshBuilder Builder;
			C.Slots.Reset();
			S.Emit(Builder, C.Slots, OcclusionReach(Part), Crease(Part));
			TArray<UMaterialInterface*> Blank; // every component brings its own materials
			Blank.SetNumZeroed(C.Slots.Num());
			UStaticMesh* Made = Builder.Finish(GetTransientPackage(), Blank, false);
			Made->AddToRoot(); // no reference to any world, so it is safe to keep between play sessions
			C.Mesh = Made;
			UE_LOG(LogTemp, Verbose, TEXT("[Ash] figure %d: %d triangles, %d slots"), static_cast<int32>(Part), Builder.NumTris(), C.Slots.Num());
		}
		return C;
	}
}

UStaticMesh* Mesh(EPart Part) { return Shape(Part).Mesh.Get(); }

UStaticMeshComponent* Attach(AActor* InOwner, USceneComponent* Parent, EPart Part, const FVector& At, const FVector& Scale, bool bShadow,
	TFunctionRef<UMaterialInterface*(EMat)> Paint)
{
	const FCast& C = Shape(Part);
	UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(InOwner);
	Body->SetMobility(EComponentMobility::Movable);
	Body->SetStaticMesh(C.Mesh.Get());
	for (int32 I = 0; I < C.Slots.Num(); ++I) { Body->SetMaterial(I, Paint(C.Slots[I])); }
	Body->SetupAttachment(Parent);
	Body->SetRelativeLocation(At);
	Body->SetRelativeScale3D(Scale);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);
	Body->SetCanEverAffectNavigation(false);
	Body->SetCastShadow(bShadow);
	Body->RegisterComponent();
	return Body;
}
}
