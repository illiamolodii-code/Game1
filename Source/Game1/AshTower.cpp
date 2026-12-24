#include "AshTower.h"

#include "AshFigureMeshes.h"
#include "AshUtil.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr double M = 100.0;
	constexpr float Refresh = 1.f / 14.f, BoltWide = 52.f; // seconds; metres: a little more than one pixel at this distance
	constexpr int32 PerHue = 120;                         // links kept for every colour
	const FLinearColor Colours[ash::tower::Hues] = {
		{0.55f, 0.10f, 1.f}, {0.05f, 0.85f, 1.f}, {1.f, 0.12f, 0.55f}, {0.15f, 1.f, 0.25f}, {1.f, 0.62f, 0.06f}, {0.12f, 0.28f, 1.f}, {1.f, 0.07f, 0.05f}, {0.75f, 0.95f, 1.f}};
	FVector Cm(const ash::V3& P) { return FVector(P.X, P.Y, P.Z) * M; }
}

AAshTower::AAshTower()
{
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	GetRootComponent()->SetMobility(EComponentMobility::Movable);
}

void AAshTower::Build()
{
	using namespace ash;
	SetActorLocation(FVector(tower::P.X * M, tower::P.Y * M, 0.0));
	SetActorScale3D(FVector(tower::Scale));

	Stone = AshU::MakeMaterial(this, TEXT("M_PixelTower"), FLinearColor(0.0040f, 0.0046f, 0.0080f));
	const FHellMesh Shape = tower::Body();
	TArray<FVector> Verts, Normals;
	TArray<int32> Tris;
	TArray<FLinearColor> Colors;
	for (size_t K = 0; K < Shape.P.size(); ++K) { Verts.Add(Cm(Shape.P[K])); Normals.Emplace(Shape.N[K].X, Shape.N[K].Y, Shape.N[K].Z); Colors.Emplace(Shape.Ao[K], Shape.Tone[K], 1.f); }
	for (size_t K = 0; K + 2 < Shape.I.size(); K += 3)
	{
		const int32 A = Shape.I[K], B = Shape.I[K + 1], C = Shape.I[K + 2];
		const bool bTurn = FVector::DotProduct(FVector::CrossProduct(Verts[B] - Verts[A], Verts[C] - Verts[A]), Normals[A] + Normals[B] + Normals[C]) > 0.0;
		Tris.Append({A, bTurn ? C : B, bTurn ? B : C});
	}
	UProceduralMeshComponent* Body = NewObject<UProceduralMeshComponent>(this);
	Body->SetupAttachment(GetRootComponent());
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(false);
	Body->bAffectDynamicIndirectLighting = false;
	Body->bAffectDistanceFieldLighting = false;
	Body->RegisterComponent();
	Body->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
	Body->SetMaterial(0, Stone);

	const auto Crowd = [this](UStaticMesh* Mesh, const FLinearColor& Color, float Power)
	{
		UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this);
		Ism->SetMobility(EComponentMobility::Movable);
		Ism->SetupAttachment(GetRootComponent());
		Ism->SetStaticMesh(Mesh);
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), Color);
		Mat->SetScalarParameterValue(TEXT("Power"), Power);
		Ism->SetMaterial(0, Mat);
		Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ism->SetCastShadow(false);
		Ism->bAffectDynamicIndirectLighting = false;
		Ism->bAffectDistanceFieldLighting = false;
		Ism->RegisterComponent();
		return Ism;
	};
	UStaticMesh* Ball = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UInstancedStaticMeshComponent* Eye = Crowd(Ball, FLinearColor(1.f, 0.045f, 0.02f), 2.2f);
	UInstancedStaticMeshComponent* Lit = Crowd(Ball, FLinearColor(1.f, 0.36f, 0.10f), 1.1f);
	bool bFirst = true;
	for (const tower::FPane& P : tower::Panes()) // flat discs on the wall
	{
		(bFirst ? Eye : Lit)->AddInstance(FTransform(FRotator(0.f, FMath::RadiansToDegrees(P.A), 0.f), Cm(P.P), FVector(P.R * 0.3, P.R * (bFirst ? 1.0 : 0.8), P.R * (bFirst ? 1.0 : 1.7)) * 2.0));
		bFirst = false;
	}

	for (int32 K = 0; K < tower::Hues; ++K)
	{
		Bolts.Add(Crowd(AshFigure::Mesh(AshFigure::EPart::Arc), Colours[K], 1.9f));
		Links[K].Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), PerHue);
		Bolts[K]->AddInstances(Links[K], false);
	}
	UE_LOG(LogTemp, Display, TEXT("[Ash] tower: %d triangles"), Tris.Num() / 3);
}

void AAshTower::Update(float Dt, float Storm, float Flash, bool bUnderground)
{
	using namespace ash;
	if (IsHidden() != bUnderground) { SetActorHiddenInGame(bUnderground); }
	if (bUnderground || !Stone) { return; }
	Clock += Dt;
	Stone->SetScalarParameterValue(TEXT("Storm"), Storm);
	Stone->SetScalarParameterValue(TEXT("Flash"), Flash);
	Stone->SetVectorParameterValue(TEXT("Spark"), Spark);
	for (FStrike& S : Strikes) { S.Age += Dt; }

	const int32 Now = FMath::FloorToInt32(Clock / Refresh);
	if (Now == Step) { return; }
	Step = Now;

	int32 Used[tower::Hues] = {};
	const auto Link = [&](int32 Hue, const FVector& A, const FVector& B, double Wide)
	{
		if (Used[Hue] >= PerHue) { return; }
		const FVector D = B - A;
		Links[Hue][Used[Hue]++] = FTransform(D.Rotation(), (A + B) * 0.5, FVector(D.Size() + Wide * M, Wide * M, Wide * M) / 100.0);
	};
	FLinearColor Light = FLinearColor::Black;
	for (int32 K = 0; K < tower::Runners; ++K)
	{
		const tower::FRunner B = tower::Runner(K);
		const float Pulse = 0.72f + 0.28f * FMath::Sin(Clock * (2.1f + 0.37f * K) + K);
		FVector Prev = Cm(tower::OnRunner(B, K, 0.f, Clock, Step));
		for (int32 J = 1; J <= tower::Links; ++J)
		{
			const float U = static_cast<float>(J) / tower::Links;
			const FVector Next = Cm(tower::OnRunner(B, K, U, Clock, Step));
			const double Wide = BoltWide * Pulse * FMath::Lerp(1.35f, 0.4f, U); // a bright head, a thin tail
			Link(B.Hue, Prev, Next, Wide);
			if (Hash01(J, Step + K * 77, 5u) < 0.12f) // a side branch
			{
				Link(B.Hue, Next, Next + FVector(Hash01(J, Step, 6u) - 0.5f, Hash01(J, Step, 7u) - 0.5f, Hash01(J, Step, 8u) - 0.5f) * 620.0 * M, Wide * 0.5);
			}
			Prev = Next;
		}
		// bolts on the near side light the wall
		const float A = B.A + B.Speed * Clock;
		Light += Colours[B.Hue] * (FMath::Max(0.f, -FMath::Cos(A)) * Pulse * 0.16f);
	}
	for (FStrike& S : Strikes) // and now and then one falls from the sky into the crown
	{
		if (S.Age > S.Life + S.Wait)
		{
			const float A = FMath::FRandRange(0.f, 2.f * UE_PI), R = FMath::FRandRange(900.f, 3000.f);
			S.From = FVector(R * FMath::Cos(A), R * FMath::Sin(A), FMath::FRandRange(7000.f, 8200.f)) * M;
			S.To = FVector(0.0, 0.0, FMath::FRandRange(5200.f, 6250.f)) * M;
			S.Age = 0.f; S.Life = FMath::FRandRange(0.18f, 0.45f); S.Wait = FMath::FRandRange(0.4f, 3.f);
			S.Hue = FMath::RandRange(0, tower::Hues - 1); S.Seed = FMath::Rand();
		}
		if (S.Age > S.Life) { continue; }
		FVector Prev = S.From;
		for (int32 J = 1; J <= 14; ++J)
		{
			const float U = J / 14.f;
			const auto H = [&](int32 N) { return Hash01(J * 3 + N, S.Seed + Step / 2, 99u) - 0.5f; };
			const FVector Next = FMath::Lerp(S.From, S.To, static_cast<double>(U)) + FVector(H(0), H(1), H(2)) * 420.0 * M * FMath::Sin(U * UE_PI);
			Link(S.Hue, Prev, Next, BoltWide * 1.2);
			Prev = Next;
		}
		Light += Colours[S.Hue] * 0.7f;
	}
	for (int32 K = 0; K < tower::Hues; ++K)
	{
		for (int32 I = Used[K]; I < PerHue; ++I) { Links[K][I].SetScale3D(FVector::ZeroVector); }
		Bolts[K]->BatchUpdateInstancesTransforms(0, Links[K], false, true, true);
	}
	Spark = FMath::Lerp(Spark, Light, 0.5f);
}
