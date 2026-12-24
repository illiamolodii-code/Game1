#include "AshDead.h"

#include "AshMeshBuilder.h"
#include "AshUtil.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr float M = 100.f;
	constexpr double CloseTo = 3000.0, WideTo = 15000.0, Again = 700.0; // cm: full detail, cheap model, how far to walk before looking again

	UStaticMesh* Painted(UObject* Outer, const ash::FPaintMesh& In, UMaterialInterface* Mat)
	{
		FAshMeshBuilder B;
		for (size_t K = 0; K < In.P.size(); ++K)
		{
			const int32 V = B.Vert(FVector(In.P[K].X, In.P[K].Y, In.P[K].Z) * M, FVector2D::ZeroVector, FLinearColor(In.C[K].X, In.C[K].Y, In.C[K].Z));
			B.SetNormal(V, FVector(In.N[K].X, In.N[K].Y, In.N[K].Z));
		}
		for (size_t K = 0; K + 2 < In.I.size(); K += 3) { B.Tri(In.I[K], In.I[K + 2], In.I[K + 1]); }
		return B.Finish(Outer, {Mat}, false);
	}

	FTransform Place(const FVector& At, const ash::V3& Up, float Yaw, float Size)
	{
		const FVector N(Up.X, Up.Y, Up.Z), X = FRotator(0.f, Yaw, 0.f).Vector();
		return FTransform(FRotationMatrix::MakeFromZX(N, X).ToQuat(), At, FVector(Size));
	}
}

AAshDead::AAshDead() { SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root"))); }

UInstancedStaticMeshComponent* AAshDead::Crowd(UStaticMesh* Mesh, bool bShadow)
{
	UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this);
	Ism->SetMobility(EComponentMobility::Movable);
	Ism->SetStaticMesh(Mesh);
	Ism->SetupAttachment(GetRootComponent());
	Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ism->SetCastShadow(bShadow);
	Ism->bAffectDynamicIndirectLighting = false;
	Ism->bAffectDistanceFieldLighting = false;
	Ism->RegisterComponent();
	return Ism;
}

void AAshDead::Build(const ash::FWorld& World, int32 InSeed)
{
	using namespace ash;
	Core = &World;
	UMaterialInstanceDynamic* Skin = AshU::MakeMaterial(this, TEXT("M_Dead"), FLinearColor(1.5f, 1.45f, 1.4f));
	Skin->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
	for (int32 K = 0; K < dead::NumPoses; ++K)
	{
		Close.Add(Crowd(Painted(this, dead::Corpse(K, 0.045f), Skin), true));
		Wide.Add(Crowd(Painted(this, dead::Corpse(K, 0.095f), Skin), false));
	}

	// Heaps: bodies over a solid mound
	UMaterialInstanceDynamic* Gore = AshU::MakeMaterial(this, TEXT("M_Dead"), FLinearColor(0.16f, 0.055f, 0.050f));
	const FHellMesh Mound = dead::Mound(static_cast<uint32>(InSeed) + 5u);
	TArray<FTransform> Perch;
	FRand Rng(static_cast<uint32>(InSeed) * 7u + 77u);
	int32 Index = 0;
	for (const V2& H : HeapsAt)
	{
		const float Ground = World.Height(H.X, H.Y);
		TArray<FVector> Verts, Normals;
		TArray<int32> Tris;
		TArray<FLinearColor> Colors;
		for (size_t K = 0; K < Mound.P.size(); ++K)
		{
			const V3 P = Mound.P[K];
			Verts.Emplace((H.X + P.X) * M, (H.Y + P.Y) * M, (World.Height(H.X + P.X, H.Y + P.Y) + P.Z) * M);
			Normals.Emplace(Mound.N[K].X, Mound.N[K].Y, Mound.N[K].Z);
			const float Lit = Mound.Ao[K] * (0.6f + 0.6f * Mound.Tone[K]);
			Colors.Emplace(Lit, Lit, Lit);
		}
		for (const int32_t V : Mound.I) { Tris.Add(V); }
		UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(this);
		Part->SetupAttachment(GetRootComponent());
		Part->bUseAsyncCooking = false;
		Part->SetCollisionProfileName(TEXT("BlockAll"));
		Part->RegisterComponent();
		Part->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), true);
		Part->SetMaterial(0, Gore);

		for (const FDead& D : HeapBodies(Index++, static_cast<uint32>(InSeed)))
		{
			const float X = H.X + D.P.X, Y = H.Y + D.P.Y;
			HeapAt[D.Kind].Add(Place(FVector(X, Y, World.Height(X, Y) + D.P.Z) * M, D.Up, D.Yaw, D.Size));
		}
		for (int32 K = 0; K < 9; ++K)
		{
			Flock.Add(FBird{FVector(H.X, H.Y, Ground) * M, Rng.In(9.f, 34.f) * M, Rng.In(13.f, 38.f) * M, Rng.In(0.f, 6.28f), Rng.In(6.5f, 10.f) * M, Rng.In(1.25f, 1.8f)});
		}
		for (int32 K = 0; K < 4; ++K) // a few of them eat
		{
			const float A = Rng.In(0.f, 6.28f), R = Rng.In(0.5f, 5.f), X = H.X + R * FMath::Cos(A), Y = H.Y + R * FMath::Sin(A);
			Perch.Emplace(FRotator(K == 0 ? -32.f : 0.f, Rng.In(0.f, 360.f), 0.f), FVector(X, Y, World.Height(X, Y) + dead::MoundTop(R) + 0.35f) * M, FVector(Rng.In(1.1f, 1.45f)));
		}
	}
	UMaterialInstanceDynamic* Feather = AshU::MakeMaterial(this, TEXT("M_Pixel"), FLinearColor(1.f, 1.f, 1.f));
	Feather->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
	Feather->SetScalarParameterValue(TEXT("Rough"), 0.6f);
	Sitting = Crowd(Painted(this, dead::Vulture(true), Feather), true);
	Sitting->AddInstances(Perch, false);
	Birds = Crowd(Painted(this, dead::Vulture(false), Feather), false);
	TArray<FTransform> Sky;
	Sky.Init(FTransform::Identity, Flock.Num());
	Birds->AddInstances(Sky, false);
}

void AAshDead::AddPerch(const FVector& At, float Yaw) { Sitting->AddInstance(FTransform(FRotator(0.f, Yaw, 0.f), At, FVector(1.5f)), true); }

void AAshDead::AddFlock(const FVector& Centre, int32 Num)
{
	ash::FRand Rng(Num * 77u + 5u);
	for (int32 K = 0; K < Num; ++K)
	{
		Flock.Add(FBird{Centre, Rng.In(16.f, 46.f) * M, Rng.In(6.f, 34.f) * M, Rng.In(0.f, 6.28f), Rng.In(6.5f, 10.f) * M, Rng.In(1.3f, 1.9f)});
		Birds->AddInstance(FTransform::Identity);
	}
}

void AAshDead::Gather(const FVector& Eye)
{
	using namespace ash;
	TArray<FTransform> A[dead::NumPoses], B[dead::NumPoses];
	const auto Sort = [&](int32 Kind, const FTransform& T)
	{
		const double D = FVector::Dist2D(T.GetLocation(), Eye);
		if (D < CloseTo) { A[Kind].Add(T); } else if (D < WideTo) { B[Kind].Add(T); }
	};
	for (int32 K = 0; K < dead::NumPoses; ++K) { for (const FTransform& T : HeapAt[K]) { Sort(K, T); } }
	const int32 N = FMath::CeilToInt32(WideTo / M / FWorld::DeadCell);
	const int32 CX = FMath::FloorToInt32(Eye.X / M / FWorld::DeadCell), CY = FMath::FloorToInt32(Eye.Y / M / FWorld::DeadCell);
	for (int32 Y = CY - N; Y <= CY + N; ++Y)
	{
		for (int32 X = CX - N; X <= CX + N; ++X)
		{
			V2 P; float Roll;
			if (!Core->DeadIn(X, Y, P, Roll) || !Core->DeadFits(P)) { continue; }
			const V3 Slope = Core->Normal(P.X, P.Y);
			const bool bStake = Roll > 0.84f;
			const int32 Kind = bStake ? dead::Stake : FMath::Min(static_cast<int32>(Roll / 0.84f * dead::Lying), dead::Lying - 1);
			const float Yaw = 360.f * Hash01(X, Y, Core->Seed + 64u), Size = bStake ? 1.f + 0.3f * Hash01(X, Y, Core->Seed + 65u) : 0.95f + 0.13f * Hash01(X, Y, Core->Seed + 65u);
			Sort(Kind, Place(FVector(P.X, P.Y, Core->Height(P.X, P.Y)) * M, bStake ? Unit(Slope * 0.15f + V3{0, 0, 1}) : Slope, Yaw, Size));
		}
	}
	for (int32 K = 0; K < dead::NumPoses; ++K)
	{
		Close[K]->ClearInstances(); Close[K]->AddInstances(A[K], false);
		Wide[K]->ClearInstances(); Wide[K]->AddInstances(B[K], false);
	}
}

void AAshDead::Update(float Dt, const FVector& Eye, bool bUnderground)
{
	Clock += Dt;
	if (bUnderground) { return; }
	if (FVector::Dist2D(Last, Eye) > Again) { Last = Eye; Gather(Eye); }

	TArray<FTransform> Now;
	Now.Reserve(Flock.Num());
	for (int32 I = 0; I < Flock.Num(); ++I)
	{
		const FBird& F = Flock[I];
		const float Way = I % 5 == 0 ? -1.f : 1.f, A = F.Turn + Way * Clock * F.Speed / F.R, Wave = FMath::Sin(Clock * 0.23f + I * 1.7f);
		const float R = F.R * (1.f + 0.18f * Wave);
		const FVector At = F.Centre + FVector(R * FMath::Cos(A), R * FMath::Sin(A), F.Z + 260.f * FMath::Sin(Clock * 0.31f + I));
		// They glide, and beat their wings a few times now and then: the raised wings of the model go up and down with its height
		const float Beat = FMath::Clamp(FMath::Sin(Clock * 0.7f + I * 2.1f) * 3.f - 2.f, 0.f, 1.f);
		const float Flap = 0.75f + 0.12f * Wave + Beat * 1.7f * FMath::Sin(Clock * 9.f + I);
		const float Bank = -Way * FMath::Clamp(900.f / F.R * 22.f, 8.f, 30.f);
		Now.Emplace(FRotator(2.f * Wave, FMath::RadiansToDegrees(A) + 90.f * Way, Bank), At, FVector(1.f, 1.f, Flap) * F.Size);
	}
	Birds->BatchUpdateInstancesTransforms(0, Now, true, true, true);
}
