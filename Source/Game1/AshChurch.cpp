#include "AshChurch.h"

#include "AshBishop.h"
#include "AshDead.h"
#include "AshMeshBuilder.h"
#include "AshUtil.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Core/AshChurchCore.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr float M = 100.f;
	FVector Cm(const ash::V3& P) { return FVector(P.X, P.Y, P.Z) * M; }

	/** A few candles of different height that melted together. Slot 0 wax, slot 1 flames. */
	UStaticMesh* CandleCluster(UObject* Outer, UMaterialInterface* Wax, UMaterialInterface* Flame)
	{
		FAshMeshBuilder B;
		const auto Turned = [&](const FVector& Foot, std::initializer_list<FVector2D> Shape, int32 Slot)
		{
			constexpr int32 Sides = 6;
			int32 Last = INDEX_NONE;
			for (const FVector2D& S : Shape)
			{
				const int32 Row = B.NumVerts();
				for (int32 I = 0; I < Sides; ++I) { const float A = I * UE_TWO_PI / Sides; B.Vert(Foot + FVector(S.X * FMath::Cos(A), S.X * FMath::Sin(A), S.Y), FVector2D::ZeroVector, FLinearColor(1.f, 0.8f, 1.f)); }
				if (Last != INDEX_NONE) { for (int32 I = 0; I < Sides; ++I) { const int32 N = (I + 1) % Sides; B.Quad(Last + I, Last + N, Row + N, Row + I, Slot); } }
				Last = Row;
			}
		};
		ash::FRand Rng(404u);
		for (int32 K = 0; K < 11; ++K)
		{
			const float A = K * 2.4f, R = 8.f * FMath::Sqrt(static_cast<float>(K)), H = Rng.In(10.f, 44.f) * (1.f - R / 60.f), W = Rng.In(2.4f, 3.8f);
			const FVector Foot(R * FMath::Cos(A), R * FMath::Sin(A), 0.f);
			Turned(Foot, {{W * 2.2f, 0.f}, {W * 1.2f, 2.5f}, {W, H}, {W * 0.4f, H - 1.f}}, 0);
			if (K % 4 != 3) { Turned(Foot + FVector(0, 0, H), {{0.3f, 0.f}, {1.7f, 3.f}, {0.9f, 7.f}, {0.05f, 11.f}}, 1); }
		}
		return B.Finish(Outer, {Wax, Flame}, false);
	}
}

AAshChurch::AAshChurch()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AAshChurch::Build(const ash::FWorld& World, int32 Seed, AAshDead* Dead)
{
	using namespace ash;
	const double Start = FPlatformTime::Seconds();
	const auto Paint = [this](const TCHAR* Name, const FLinearColor& Color, float Rough, float Tile, float Puddles)
	{
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, Name, Color);
		Mat->SetScalarParameterValue(TEXT("Rough"), Rough);
		Mat->SetScalarParameterValue(TEXT("Tile"), Tile);
		Mat->SetScalarParameterValue(TEXT("Puddles"), Puddles);
		return Mat;
	};
	UMaterialInstanceDynamic* Stone = Paint(TEXT("M_Stone"), FLinearColor(0.36f, 0.35f, 0.33f), 0.72f, 260.f, 0.f);
	Stone->SetScalarParameterValue(TEXT("Brick"), 46.f);
	UMaterialInstanceDynamic* Floor = Paint(TEXT("M_Stone"), FLinearColor(0.23f, 0.22f, 0.21f), 0.5f, 260.f, 0.6f);
	Floor->SetScalarParameterValue(TEXT("Brick"), 90.f);
	UMaterialInstanceDynamic* Wood = Paint(TEXT("M_Wood"), FLinearColor(0.13f, 0.080f, 0.050f), 0.7f, 60.f, 0.f);
	UMaterialInstanceDynamic* Iron = Paint(TEXT("M_Rock"), FLinearColor(0.055f, 0.050f, 0.050f), 0.5f, 60.f, 0.f);
	const auto Glow = [this](const FLinearColor& Color, float Shine) { UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), Color); Mat->SetScalarParameterValue(TEXT("Power"), Shine); return Mat; };
	UMaterialInstanceDynamic* Red = Glow(FLinearColor(0.55f, 0.030f, 0.030f), 0.5f);
	UMaterialInstanceDynamic* Blue = Glow(FLinearColor(0.055f, 0.115f, 0.30f), 0.6f);
	UStaticMesh* Candles = CandleCluster(this, Paint(TEXT("M_Leather"), FLinearColor(0.62f, 0.54f, 0.38f), 0.5f, 40.f, 0.f), Glow(FLinearColor(1.f, 0.55f, 0.16f), 9.f));

	int32 Index = 0, NumTris = 0;
	for (const FChurchSite& Site : Churches)
	{
		const FChurch Shape = church::Build(static_cast<uint32>(Seed), Index++);
		const FTransform At(FRotator(0.f, Site.Yaw, 0.f), FVector(Site.P.X, Site.P.Y, World.Height(Site.P.X, Site.P.Y)) * M);
		// Vertices go to world space: the stone pattern is laid along the axes of the mesh, so it stays in the frame of the church
		const auto Piece = [&](const FHellMesh& Mesh, UMaterialInterface* Mat, bool bSolid, float Tone = -1.f)
		{
			TArray<FVector> Verts, Normals;
			TArray<int32> Tris;
			TArray<FLinearColor> Colors;
			for (size_t K = 0; K < Mesh.P.size(); ++K) { Verts.Add(Cm(Mesh.P[K])); Normals.Emplace(Mesh.N[K].X, Mesh.N[K].Y, Mesh.N[K].Z); Colors.Emplace(Mesh.Ao[K], Mesh.Tone[K], 1.f); }
			for (size_t K = 0; K + 2 < Mesh.I.size(); K += 3)
			{
				if (Tone >= 0.f && FMath::Abs(Mesh.Tone[Mesh.I[K]] - Tone) > 0.5f) { continue; }
				// front faces are clockwise from outside: turn every triangle to its normal
				const int32 A = Mesh.I[K], B = Mesh.I[K + 1], C = Mesh.I[K + 2];
				const bool bTurn = FVector::DotProduct(FVector::CrossProduct(Verts[B] - Verts[A], Verts[C] - Verts[A]), Normals[A] + Normals[B] + Normals[C]) > 0.0;
				Tris.Append({A, bTurn ? C : B, bTurn ? B : C});
			}
			if (Tris.IsEmpty()) { return; }
			NumTris += Tris.Num() / 3;
			UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(this);
			Part->SetupAttachment(GetRootComponent());
			Part->SetRelativeTransform(At);
			Part->bUseAsyncCooking = false;
			if (bSolid) { Part->SetCollisionProfileName(TEXT("BlockAll")); } else { Part->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
			Part->RegisterComponent();
			Part->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), bSolid);
			Part->SetMaterial(0, Mat);
		};
		Piece(Shape.Stone, Stone, true);
		Piece(Shape.Floor, Floor, true);
		Piece(Shape.Wood, Wood, true);
		Piece(Shape.Iron, Iron, false);
		Piece(Shape.Glass, Red, false, 1.f);
		Piece(Shape.Glass, Blue, false, 0.f);

		for (const FDead& D : Shape.Bodies)
		{
			const FVector Up = At.TransformVectorNoScale(FVector(D.Up.X, D.Up.Y, D.Up.Z));
			FVector Foot = At.TransformPosition(Cm(D.P));
			if (D.Kind == dead::Stake) { Foot.Z = World.Height(Foot.X / M, Foot.Y / M) * M; } // these stand out in the field
			Dead->Add(D.Kind, FTransform(FRotationMatrix::MakeFromZX(Up, FRotator(0.f, D.Yaw, 0.f).Vector()).ToQuat(), Foot, FVector(D.Size)));
		}
		for (const V3& P : Shape.Perches) { Dead->AddPerch(At.TransformPosition(Cm(P)), Site.Yaw + 50.f * P.X); }

		UInstancedStaticMeshComponent* Wax = NewObject<UInstancedStaticMeshComponent>(this);
		Wax->SetMobility(EComponentMobility::Movable);
		Wax->SetStaticMesh(Candles);
		Wax->SetupAttachment(GetRootComponent());
		Wax->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Wax->SetCastShadow(false); // the light stands right above the flames
		Wax->bAffectDynamicIndirectLighting = false;
		Wax->RegisterComponent();
		for (const V3& P : Shape.Candles) { Wax->AddInstance(FTransform(FRotator(0.f, P.Y * 77.f, 0.f), At.TransformPosition(Cm(P))), true); }

		const auto Light = [&](const V3& P, const FLinearColor& Color, float Candelas, float Radius, bool bShadow)
		{
			UPointLightComponent* L = NewObject<UPointLightComponent>(this);
			L->SetMobility(EComponentMobility::Movable);
			L->SetupAttachment(GetRootComponent());
			L->SetRelativeLocation(At.TransformPosition(Cm(P)));
			L->SetIntensityUnits(ELightUnits::Candelas);
			L->SetIntensity(Candelas);
			L->SetLightColor(Color);
			L->SetAttenuationRadius(Radius * M);
			L->SetSourceRadius(12.f);
			L->SetCastShadows(bShadow);
			L->SetVolumetricScatteringIntensity(0.6f);
			L->SetMaxDrawDistance(110.f * M);
			L->SetMaxDistanceFadeRange(30.f * M);
			L->RegisterComponent();
			Lights.Add(L);
			Power.Add(Candelas);
		};
		const FLinearColor Fire(1.f, 0.56f, 0.24f);
		const V3 Altar = Shape.Candles[0];
		Light({Altar.X, 0, Altar.Z + 2.2f}, Fire, 60.f, 17.f, true);
		Light({Shape.Candles[1].X, Shape.Candles[1].Y * 0.9f, 1.7f}, Fire, 26.f, 12.f, false);
		Light({Shape.Candles[1].X, Shape.Candles[1].Y * -0.9f, 1.7f}, Fire, 26.f, 12.f, false);
		Light({church::X0 - 3.4f, 0, 1.9f}, Fire, 30.f, 13.f, false);
		for (const FChurch::FSpot& B : Shape.Bishops)
		{
			AAshBishop* Bishop = GetWorld()->SpawnActor<AAshBishop>(At.TransformPosition(Cm(B.P)), FRotator(0.f, Site.Yaw + B.Yaw, 0.f));
			Bishop->Setup(B.Kind);
			Bishop->ForEachComponent<UPrimitiveComponent>(false, [](UPrimitiveComponent* C) { C->SetCullDistance(120.f * M); });
			const FVector To = FRotator(0.f, B.Yaw, 0.f).Vector();
			if (B.Kind != 1) { Light(B.P + V3{static_cast<float>(To.X) * 2.2f, static_cast<float>(To.Y) * 2.2f, 1.5f}, Fire, 16.f, 7.f, false); }
			else { Light({B.P.X - 2.2f, 0, B.P.Z + 1.3f}, Fire, 22.f, 8.f, false); }
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[Ash] %d churches, %d triangles, made in %.0f ms"), Index, NumTris, (FPlatformTime::Seconds() - Start) * 1000.0);
}

void AAshChurch::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (int32 I = 0; I < Lights.Num(); ++I)
	{
		const float T = Clock + I * 3.7f;
		Lights[I]->SetIntensity(Power[I] * (0.9f + 0.07f * FMath::Sin(T * 10.f) * FMath::Sin(T * 3.9f) + 0.04f * FMath::Sin(T * 21.f)));
	}
}
