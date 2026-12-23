#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "MeshDescriptionBuilder.h"
#include "StaticMeshAttributes.h"

/**
 * Builds a UStaticMesh from code at run time. Units are centimetres.
 * Winding: Tri(A, B, C) faces the side from which A, B, C look COUNTER-CLOCKWISE; the normal is (B-A)x(C-A).
 * Smooth surfaces share vertices (Vert once, reuse the index); hard edges use separate vertices.
 */
class FAshMeshBuilder
{
public:
	FAshMeshBuilder()
	{
		FStaticMeshAttributes(Desc).Register();
	}

	/** Colour channels are free for the material: AO in R, random tone in G, and so on. */
	int32 Vert(const FVector& P, const FVector2D& UV = FVector2D::ZeroVector, const FLinearColor& Color = FLinearColor::White)
	{
		Points.Add(P);
		Uvs.Add(UV);
		Colors.Add(Color);
		Normals.Add(FVector::ZeroVector);
		Tangents.Add(FVector::ZeroVector);
		return Points.Num() - 1;
	}

	void Tri(int32 A, int32 B, int32 C, int32 Slot = 0)
	{
		const FVector N = FVector::CrossProduct(Points[B] - Points[A], Points[C] - Points[A]); // area-weighted
		if (N.SizeSquared() < 1e-8) { return; }
		Normals[A] += N; Normals[B] += N; Normals[C] += N;
		Tris.Add(FTri{A, B, C, Slot});

		// Direction of +U across the triangle, for normal maps
		const FVector2D U1 = Uvs[B] - Uvs[A], U2 = Uvs[C] - Uvs[A];
		const double Det = U1.X * U2.Y - U2.X * U1.Y;
		if (FMath::Abs(Det) > 1e-10)
		{
			const FVector T = (((Points[B] - Points[A]) * U2.Y - (Points[C] - Points[A]) * U1.Y) / Det).GetSafeNormal() * N.Size();
			Tangents[A] += T; Tangents[B] += T; Tangents[C] += T;
			Mirror += Det > 0.0 ? 1 : -1;
		}
	}

	void Quad(int32 A, int32 B, int32 C, int32 D, int32 Slot = 0) { Tri(A, B, C, Slot); Tri(A, C, D, Slot); } // A B C D around the edge

	/** Optional: replaces the computed normal of one vertex, e.g. to make foliage shade softly. */
	void SetNormal(int32 V, const FVector& N) { Fixed.Add(V, N.GetSafeNormal()); }

	const FVector& Point(int32 V) const { return Points[V]; }
	int32 NumVerts() const { return Points.Num(); }
	int32 NumTris() const { return Tris.Num(); }

	/** One material per slot. With bCollide the collision is a simple box around the bounds. */
	UStaticMesh* Finish(UObject* Outer, const TArray<UMaterialInterface*>& Materials, bool bCollide)
	{
		FMeshDescriptionBuilder B;
		B.SetMeshDescription(&Desc);
		B.EnablePolyGroups();
		B.SetNumUVLayers(1);
		TArray<FPolygonGroupID> Groups;
		TPolygonGroupAttributesRef<FName> SlotNames = FStaticMeshAttributes(Desc).GetPolygonGroupMaterialSlotNames();
		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer);
		for (int32 I = 0; I < Materials.Num(); ++I)
		{
			const FName Name(*FString::Printf(TEXT("Slot%d"), I));
			Groups.Add(B.AppendPolygonGroup());
			SlotNames[Groups.Last()] = Name;
			Mesh->GetStaticMaterials().Add(FStaticMaterial(Materials[I], Name));
		}
		TArray<FVertexInstanceID> Ids;
		Ids.Reserve(Points.Num());
		for (int32 V = 0; V < Points.Num(); ++V)
		{
			const FVertexInstanceID Id = B.AppendInstance(B.AppendVertex(Points[V]));
			const FVector* Own = Fixed.Find(V);
			const FVector N = Own ? *Own : Normals[V].GetSafeNormal(1e-8, FVector::UpVector);
			FVector T = (Tangents[V] - N * FVector::DotProduct(Tangents[V], N)).GetSafeNormal(1e-8, FVector::ZeroVector);
			if (T.IsZero()) { FVector Side; N.FindBestAxisVectors(T, Side); }
			B.SetInstanceTangentSpace(Id, N, T, Mirror >= 0 ? 1.f : -1.f);
			B.SetInstanceUV(Id, Uvs[V], 0);
			// The engine stores vertex colours sRGB-encoded and materials read them raw: undo that, so shaders see the values given here
			const FLinearColor& C = Colors[V];
			const auto Raw = [](float X) { return X <= 0.04045f ? X / 12.92f : FMath::Pow((X + 0.055f) / 1.055f, 2.4f); };
			B.SetInstanceColor(Id, FVector4f(Raw(C.R), Raw(C.G), Raw(C.B), C.A));
			Ids.Add(Id);
		}
		// Unreal's front faces are clockwise, so the counter-clockwise input is flipped here, once
		for (const FTri& T : Tris) { B.AppendTriangle(Ids[T.A], Ids[T.C], Ids[T.B], Groups[FMath::Clamp(T.Slot, 0, Groups.Num() - 1)]); }

		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = bCollide;
		Params.bFastBuild = true;
		// Only the simple box exists at run time, so precise traces must use it too
		Mesh->CreateBodySetup();
		Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		Mesh->BuildFromMeshDescriptions({&Desc}, Params);
		return Mesh;
	}

private:
	struct FTri { int32 A, B, C, Slot; };
	FMeshDescription Desc;
	TArray<FVector> Points, Normals, Tangents;
	TArray<FVector2D> Uvs;
	TArray<FLinearColor> Colors;
	TArray<FTri> Tris;
	TMap<int32, FVector> Fixed;
	int32 Mirror = 0;
};
