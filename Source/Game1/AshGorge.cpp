#include "AshGorge.h"

#include "AshDead.h"
#include "AshUtil.h"
#include "Components/PointLightComponent.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr float M = 100.f;
	FVector Cm(const ash::V3& P) { return FVector(P.X, P.Y, P.Z) * M; }
}

AAshGorge::AAshGorge() { SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root"))); }

float AAshGorge::Inside(const ash::FWorld& World, const FVector& Eye) { return World.Canyon({static_cast<float>(Eye.X) / M, static_cast<float>(Eye.Y) / M}); }

void AAshGorge::Piece(ash::FHellMesh Mesh, UMaterialInterface* Mat, bool bCollide, bool bShadow)
{
	ash::gorge::Place(Mesh);
	TArray<FVector> Verts, Normals;
	TArray<int32> Tris;
	TArray<FLinearColor> Colors;
	for (size_t K = 0; K < Mesh.P.size(); ++K) { Verts.Add(Cm(Mesh.P[K])); Normals.Emplace(Mesh.N[K].X, Mesh.N[K].Y, Mesh.N[K].Z); Colors.Emplace(Mesh.Ao[K], Mesh.Tone[K], 0.f, 1.f); }
	for (const int32_t V : Mesh.I) { Tris.Add(V); }
	UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(this);
	Part->SetupAttachment(GetRootComponent());
	Part->bUseAsyncCooking = false;
	Part->bAffectDynamicIndirectLighting = false;
	Part->bAffectDistanceFieldLighting = false;
	Part->SetCastShadow(bShadow);
	if (bCollide) { Part->SetCollisionProfileName(TEXT("BlockAll")); } else { Part->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
	Part->RegisterComponent();
	Part->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), bCollide);
	Part->SetMaterial(0, Mat);
}

void AAshGorge::Build(const ash::FWorld& World, UMaterialInterface* Blood, AAshDead* Dead, TArray<TObjectPtr<UMaterialInstanceDynamic>>& WetMats)
{
	using namespace ash;
	const double Start = FPlatformTime::Seconds();
	const auto Paint = [this](const TCHAR* Name, const FLinearColor& Color, float Rough, float Tile)
	{
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, Name, Color);
		Mat->SetScalarParameterValue(TEXT("Rough"), Rough);
		Mat->SetScalarParameterValue(TEXT("Tile"), Tile);
		Mat->SetScalarParameterValue(TEXT("Puddles"), 0.f);
		return Mat;
	};
	UMaterialInstanceDynamic* Rock = Paint(TEXT("M_Rock"), FLinearColor(0.175f, 0.170f, 0.185f), 0.7f, 520.f);
	WetMats.Add(Rock);
	UMaterialInstanceDynamic* Bone = Paint(TEXT("M_Bone"), FLinearColor(0.50f, 0.43f, 0.33f), 0.6f, 420.f);
	Bone->SetVectorParameterValue(TEXT("Ambient"), FLinearColor(0.075f, 0.080f, 0.110f)); // night, not the glow of hell
	UMaterialInstanceDynamic* Iron = Paint(TEXT("M_Rock"), FLinearColor(0.075f, 0.066f, 0.066f), 0.5f, 60.f);

	constexpr int32 Cuts = 5; // so that only what is in sight is drawn
	for (int32 K = 0; K < Cuts; ++K)
	{
		const float X0 = FMath::Lerp(-gorge::Long, gorge::Long, K / float(Cuts)), X1 = FMath::Lerp(-gorge::Long, gorge::Long, (K + 1) / float(Cuts));
		for (const int32 Side : {-1, 1}) { Piece(gorge::Cliff(World, Side, X0, X1), Rock, true, true); }
	}
	Piece(gorge::Splinters(World), Rock, true, true);
	Piece(gorge::Bones(), Bone, true, true);
	Piece(gorge::SkullMesh(), Bone, true, true);
	Piece(gorge::Iron(), Iron, true, false);

	// The river: one flat sheet, the bed under it gives it its banks
	const V2 Way = gorge::Along();
	UStaticMeshComponent* River = AshU::AddBox(this, GetRootComponent(), Cm(gorge::Out({0, 0, CanyonRiver})) - FVector(0.0, 0.0, 10.0), FVector(350.0 * M, (CanyonHalf - 4.0) * 2.0 * M, 20.0), Blood, false);
	River->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)), 0.f));
	River->SetCastShadow(false);

	// The dead
	const auto Lay = [&](const FDead& D) { Dead->Add(D.Kind, FTransform(FRotationMatrix::MakeFromZX(FVector(D.Up.X, D.Up.Y, D.Up.Z), FRotator(0.f, D.Yaw, 0.f).Vector()).ToQuat(), Cm(D.P), FVector(D.Size))); };
	const std::vector<FDead> Lost = gorge::Bodies(World);
	for (const FDead& D : Lost) { Lay(D); }
	FHellMesh Ropes;
	const std::vector<gorge::FNoose> Nooses = gorge::Nooses(World);
	for (const gorge::FNoose& N : Nooses)
	{
		Ropes.Tube({N.P, {N.P.X, N.P.Y, N.Top}}, {0.05f, 0.05f}, 4, 0.5f);
		FDead D; D.P = gorge::Out(N.P); D.Up = {0, 0, 1}; D.Yaw = N.Yaw; D.Kind = dead::Hang;
		Lay(D);
	}
	Piece(MoveTemp(Ropes), Iron, false, false);
	Dead->AddFlock(Cm(gorge::Out({0, 0, gorge::DeckZ + 8.f})), 14);
	int32 Index = 0;
	for (const gorge::FRib& B : gorge::Ribs()) // they sit on the broken ribs
	{
		if (B.End < 1.f) { const V3 P = gorge::RibAt(B.X, B.Side, B.End, B.K); Dead->AddPerch(Cm(gorge::Out({P.X, P.Y, P.Z + 0.3f})), 47.f * Index); }
		++Index;
	}

	// A red glow without a source: it lifts the cliffs and the bones out of the dark
	const auto Lamp = [this](const V3& At, const FLinearColor& Color, float Candelas, float Radius)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this);
		L->SetMobility(EComponentMobility::Movable);
		L->SetupAttachment(GetRootComponent());
		L->SetRelativeLocation(Cm(gorge::Out(At)));
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Candelas);
		L->SetLightColor(Color);
		L->SetAttenuationRadius(Radius * M);
		L->SetSourceRadius(250.f);
		L->SetCastShadows(false);
		L->SetSpecularScale(0.04f); // no round glare on the river
		L->SetVolumetricScatteringIntensity(0.6f);
		L->SetMaxDrawDistance(23000.f);
		L->SetMaxDistanceFadeRange(4000.f);
		L->RegisterComponent();
	};
	for (int32 K = -2; K <= 2; ++K) { Lamp({K * 38.f + 6.f, 3.f * (K % 2), CanyonFloor + 8.f}, FLinearColor(1.f, 0.055f, 0.035f), 190.f, 46.f); }
	Lamp({gorge::SkullX - 2.f, 1.f, CanyonFloor + 12.f}, FLinearColor(1.f, 0.10f, 0.03f), 420.f, 34.f); // inside the skull
	UE_LOG(LogTemp, Display, TEXT("[Ash] gorge: %d bodies, %d hanged, %.0f ms"), static_cast<int32>(Lost.size()), static_cast<int32>(Nooses.size()), (FPlatformTime::Seconds() - Start) * 1000.0);
}
