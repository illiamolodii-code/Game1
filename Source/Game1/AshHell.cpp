#include "AshHell.h"

#include "AshCharacter.h"
#include "AshMeshBuilder.h"
#include "AshUtil.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "UnrealClient.h"

namespace
{
	constexpr float M = 100.f;
	const FLinearColor Ember(1.f, 0.20f, 0.06f), Blood(1.f, 0.05f, 0.03f), Rescue(0.25f, 0.6f, 1.f), Bile(0.75f, 0.62f, 0.12f), Fat(1.f, 0.55f, 0.28f), Bruise(0.55f, 0.16f, 0.85f), Pus(0.62f, 0.85f, 0.22f);

	FVector Cm(const ash::V3& P) { return FVector(P.X, P.Y, P.Z) * M; }

	/** A static mesh from core triangles. The core winds them the Unreal way, the builder wants the opposite. */
	UStaticMesh* Solid(UObject* Outer, const ash::FHellMesh& In, float Scale, UMaterialInterface* Mat)
	{
		FAshMeshBuilder B;
		for (size_t K = 0; K < In.P.size(); ++K)
		{
			const int32 V = B.Vert(FVector(In.P[K].X, In.P[K].Y, In.P[K].Z) * Scale, FVector2D::ZeroVector, FLinearColor(In.Ao[K], In.Tone[K], FMath::Max(In.Zone[K], 0.f), 1.f - In.Free[K]));
			B.SetNormal(V, FVector(In.N[K].X, In.N[K].Y, In.N[K].Z));
		}
		for (size_t K = 0; K + 2 < In.I.size(); K += 3) { B.Tri(In.I[K], In.I[K + 2], In.I[K + 1]); }
		return B.Finish(Outer, {Mat}, false);
	}

	/** The mesh grows along +X; stand it on a wall. */
	FTransform Stand(const ash::FBent& B, float Scale) { return FTransform(FRotationMatrix::MakeFromX(FVector(B.Dir.X, B.Dir.Y, B.Dir.Z)).ToQuat() * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(B.Turn)), Cm(B.P), FVector(B.Size * Scale)); }

	constexpr int32 TeethIn[] = {19, 15, 11}; // rings from the lips inwards
}

AAshHell::AAshHell() { SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root"))); }

FVector AAshHell::ShrineSpot() const
{
	ash::V3 Floor = ash::hell::ShrineP;
	Core.Hit(Floor + ash::V3{0, 0, 2.f}, {0, 0, -1}, 8.f, Floor);
	return Cm(Core.O + Floor);
}

float AAshHell::BloodZ(const FVector& Eye) const
{
	const float X = static_cast<float>(Eye.X) / M - Core.O.X, Y = static_cast<float>(Eye.Y) / M - Core.O.Y;
	const float Nave = FMath::GetMappedRangeValueClamped(FVector2f(12.f, 78.f), FVector2f(0.f, -8.f), X);
	return (Core.O.Z + FMath::GetMappedRangeValueClamped(FVector2f(-24.f, -90.f), FVector2f(Nave, 3.f), Y)) * M;
}

void AAshHell::Piece(const ash::FHellMesh& Mesh, UMaterialInterface* Mat)
{
	TArray<FVector> Verts, Normals;
	TArray<int32> Tris;
	TArray<FLinearColor> Colors;
	for (size_t K = 0; K < Mesh.P.size(); ++K)
	{
		Verts.Add(Cm(Mesh.P[K]));
		Normals.Emplace(Mesh.N[K].X, Mesh.N[K].Y, Mesh.N[K].Z);
		Colors.Emplace(Mesh.Ao[K], Mesh.Tone[K], Mesh.Zone[K] < 0.f ? ash::FHell::Zone(Mesh.P[K] - Core.O) : Mesh.Zone[K], 1.f - Mesh.Free[K]);
	}
	for (const int32_t V : Mesh.I) { Tris.Add(V); }
	UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(this);
	Part->SetupAttachment(GetRootComponent());
	Part->bUseAsyncCooking = false; // nobody may fall through a floor that is still cooking
	Part->SetCollisionProfileName(TEXT("BlockAll"));
	Part->RegisterComponent();
	Part->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), true);
	Part->SetMaterial(0, Mat);
}

UMaterialInstanceDynamic* AAshHell::Tissue(float Zone, const FLinearColor& Glow)
{
	UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, TEXT("M_Flesh"), FLinearColor(1.f, 1.f, 1.f));
	Mat->SetScalarParameterValue(TEXT("Zone"), Zone);
	Mat->SetVectorParameterValue(TEXT("Ambient"), Glow);
	Mat->SetVectorParameterValue(TEXT("HeartAt"), FLinearColor(Cm(Core.O + ash::hell::HeartP)));
	Living.Add(Mat);
	return Mat;
}

UInstancedStaticMeshComponent* AAshHell::Crowd(UStaticMesh* Mesh, const TArray<FTransform>& At, float SeenTo)
{
	UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this);
	Ism->SetMobility(EComponentMobility::Movable);
	Ism->SetStaticMesh(Mesh);
	Ism->SetupAttachment(GetRootComponent());
	Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ism->SetCastShadow(false);
	Ism->SetCullDistances(static_cast<int32>(SeenTo * 0.8f * M), static_cast<int32>(SeenTo * M));
	Ism->bAffectDynamicIndirectLighting = false;
	Ism->bAffectDistanceFieldLighting = false;
	Ism->RegisterComponent();
	Ism->AddInstances(At, false);
	return Ism;
}

FLinearColor AAshHell::AirColor(const FVector& Eye) const
{
	const float Z = ash::FHell::Zone(ash::V3{static_cast<float>(Eye.X) / M, static_cast<float>(Eye.Y) / M, static_cast<float>(Eye.Z) / M} - Core.O);
	const FLinearColor Raw(0.050f, 0.007f, 0.005f), Sallow(0.038f, 0.021f, 0.007f), Rotten(0.017f, 0.009f, 0.026f);
	return Z < 0.5f ? FMath::Lerp(Raw, Sallow, Z * 2.f) : FMath::Lerp(Sallow, Rotten, Z * 2.f - 1.f);
}

UPointLightComponent* AAshHell::Lamp(const FVector& Local, const FLinearColor& Color, float Candelas, float Radius, bool bShadow)
{
	UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(GetRootComponent());
	Light->SetRelativeLocation(Cm(Core.O) + Local * M);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(Candelas);
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(Radius * M);
	Light->SetSourceRadius(40.f);
	Light->SetCastShadows(bShadow);
	Light->SetVolumetricScatteringIntensity(0.35f); // more would hide what the light is there for
	Light->RegisterComponent();
	Lamps.Add(Light);
	return Light;
}

void AAshHell::Build(int32 InSeed)
{
	using namespace ash;
	Core = FHell(static_cast<uint32>(InSeed));
	const FLinearColor Glow(0.40f, 0.27f, 0.24f);
	UMaterialInstanceDynamic* Flesh = Tissue(0.f, Glow);
	Flesh->SetScalarParameterValue(TEXT("Breathe"), 9.f);
	Flesh->SetScalarParameterValue(TEXT("Throb"), 26.f); // the beat runs through the walls, away from the heart
	UMaterialInstanceDynamic* Bone = AshU::MakeMaterial(this, TEXT("M_Bone"), FLinearColor(0.46f, 0.35f, 0.22f));

	Core.Walls([this, Flesh](const FHellMesh& Mesh) { Piece(Mesh, Flesh); });
	for (const FHellMesh& Mesh : Core.Bones()) { Piece(Mesh, Bone); }
	UMaterialInstanceDynamic* Sinew = Tissue(0.f, Glow);
	Sinew->SetScalarParameterValue(TEXT("Throb"), 5.f);
	Piece(Core.Sinews(), Sinew);
	FHellMesh Gums, Molars;
	Core.Grins(Gums, Molars);
	Piece(Gums, Sinew);
	UMaterialInstanceDynamic* Enamel = AshU::MakeMaterial(this, TEXT("M_Tooth"), FLinearColor(0.80f, 0.66f, 0.43f));
	Piece(Molars, Enamel);

	// The gate: a skull as high as a house, the only way out of the nave leads through its mouth
	const V3 To = Unit({hell::Nave.C.X - hell::SkullP.X, hell::Nave.C.Y - hell::SkullP.Y, 0});
	const auto Turn = [&](V3 P) { return V3{P.X * To.X - P.Y * To.Y, P.X * To.Y + P.Y * To.X, P.Z}; };
	const auto All = [](V3) { return true; };
	FHellMesh Gate;
	Net(&FHell::Skull, V3{-11, -9, -1.5f}, 46, 40, 46, 0.45f, false, 3u, Gate, All);
	for (V3& P : Gate.P) { P = Turn(P) + hell::SkullP + Core.O; }
	for (V3& N : Gate.N) { N = Turn(N); }
	Piece(Gate, Bone);

	FHellMesh Heart3;
	Net(&FHell::Heart, V3{-5, -5.5f, -7}, 31, 34, 41, 0.33f, false, 5u, Heart3, All);
	HeartFlesh = Tissue(0.f, Glow);
	Heart = NewObject<UStaticMeshComponent>(this);
	Heart->SetMobility(EComponentMobility::Movable);
	Heart->SetStaticMesh(Solid(this, Heart3, M, HeartFlesh));
	Heart->SetupAttachment(GetRootComponent());
	Heart->SetRelativeLocation(Cm(Core.O + hell::HeartP));
	Heart->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Heart->RegisterComponent();

	FHellMesh Head;
	Net(&FHell::Skull, V3{-11, -9, -1.5f}, 19, 16, 19, 1.1f, false, 3u, Head, All);
	TArray<FTransform> Skulls;
	for (const FBent& H : Core.Heaps())
	{
		FRotator Way = FVector(H.Dir.X, H.Dir.Y, H.Dir.Z).Rotation();
		Way.Roll = H.Turn;
		Skulls.Emplace(Way, Cm(H.P), FVector(H.Size));
	}
	Crowd(Solid(this, Head, 1.5f, Bone), Skulls, 60.f);

	// What grows on the walls. All of it moves in the material, only the mouths are moved from here
	const auto Grow = [&](FHell::EGrowth Kind, const FHellMesh& Mesh, UMaterialInstanceDynamic* Mat, float SeenTo)
	{
		TArray<FTransform> At;
		for (const FBent& B : Core.Grown(Kind)) { At.Add(Stand(B, 1.f)); }
		return Crowd(Solid(this, Mesh, M, Mat), At, SeenTo);
	};
	UMaterialInstanceDynamic* Villi = Tissue(0.22f, FLinearColor(0.55f, 0.36f, 0.30f));
	Villi->SetScalarParameterValue(TEXT("Sway"), 34.f);
	Villi->SetScalarParameterValue(TEXT("Reach"), 60.f); // they feel the player and stretch towards them
	Grow(FHell::EGrowth::Tendril, FHell::Tendril(), Villi, 65.f);
	UMaterialInstanceDynamic* Skin = Tissue(0.62f, FLinearColor(0.42f, 0.33f, 0.32f));
	Skin->SetScalarParameterValue(TEXT("Sway"), 15.f);
	Skin->SetScalarParameterValue(TEXT("Reach"), 38.f);
	Grow(FHell::EGrowth::Arm, FHell::Arm(), Skin, 60.f);
	UMaterialInstanceDynamic* Mask = Tissue(0.60f, FLinearColor(0.60f, 0.46f, 0.42f));
	Mask->SetScalarParameterValue(TEXT("Breathe"), 6.f);
	FHellMesh Scream;
	Net(&FHell::Face, V3{-0.42f, -1.33f, -1.75f}, 20, 38, 46, 0.07f, false, 6u, Scream, All);
	{
		TArray<FTransform> At;
		for (FBent B : Core.Grown(FHell::EGrowth::Face)) { B.Turn = (B.Turn - 180.f) * 0.2f; At.Add(Stand(B, 1.f)); } // more or less upright
		Crowd(Solid(this, Scream, M, Mask), At, 90.f);
	}
	UMaterialInstanceDynamic* Boil = Tissue(0.48f, FLinearColor(1.5f, 1.25f, 0.45f)); // swollen with light
	Boil->SetScalarParameterValue(TEXT("Breathe"), 5.f);
	Boil->SetScalarParameterValue(TEXT("Throb"), 9.f);
	FHellMesh Drop;
	Net([](V3 P) { return Len({P.X * 1.15f, P.Y, P.Z}) - 1.f + 0.07f * Noise3(P * 2.2f, 3); }, V3{-1.3f, -1.3f, -1.3f}, 11, 11, 11, 0.24f, false, 8u, Drop, All);
	Grow(FHell::EGrowth::Blister, Drop, Boil, 70.f);

	for (const FBent& B : Core.Grown(FHell::EGrowth::Mouth)) { MouthAt.Add(Stand(B, 1.f)); }
	MouthNow = MouthAt;
	UMaterialInstanceDynamic* LipSkin = Tissue(0.f, FLinearColor(0.5f, 0.28f, 0.26f));
	LipSkin->SetScalarParameterValue(TEXT("Breathe"), 3.f);
	Mouths = Crowd(Solid(this, FHell::Lips(), M, LipSkin), MouthAt, 90.f);
	TeethNow.Init(FTransform::Identity, MouthAt.Num() * (TeethIn[0] + TeethIn[1] + TeethIn[2]));
	Teeth = Crowd(Solid(this, FHell::Tooth(), M, Enamel), TeethNow, 90.f);

	// Bile in the stomach, blood under the heart
	UMaterialInstanceDynamic* Pool = AshU::MakeMaterial(this, TEXT("M_PixelWater"), FLinearColor(0.62f, 0.006f, 0.010f));
	Pool->SetScalarParameterValue(TEXT("Moon"), 0.f);
	Pool->SetScalarParameterValue(TEXT("Wind"), 0.15f);
	const FVector Foot = Cm(Core.O);
	UMaterialInstanceDynamic* Acid = AshU::MakeMaterial(this, TEXT("M_PixelWater"), FLinearColor(0.42f, 0.30f, 0.020f));
	Acid->SetScalarParameterValue(TEXT("Moon"), 0.f);
	Acid->SetScalarParameterValue(TEXT("Wind"), 0.5f);
	const auto Lake = [&](const hell::FRoom& R, float Z, UMaterialInterface* Mat)
	{
		AshU::AddBox(this, GetRootComponent(), Foot + FVector(R.C.X, R.C.Y, Z - 0.1f) * M, FVector(R.R.X, R.R.Y, 0.1f) * 2.f * M, Mat, false)->SetCastShadow(false);
	};
	Lake(hell::Hall, hell::HallBlood, Acid);
	Lake(hell::Nave, hell::NaveBlood, Pool);

	// The way out: a cold blue pillar in all this red
	UMaterialInstanceDynamic* Beam = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), Rescue);
	Beam->SetScalarParameterValue(TEXT("Power"), 3.f);
	AshU::AddBox(this, GetRootComponent(), Foot + (FVector(hell::ExitP.X, hell::ExitP.Y, hell::ExitP.Z + 12.f)) * M, FVector(90.f, 90.f, 2600.f), Beam, false)->SetCastShadow(false);
	Lamp(FVector(hell::ExitP.X - 1.5f, hell::ExitP.Y + 2.f, hell::ExitP.Z + 3.f), Rescue, 420.f, 34.f, true);

	UMaterialInstanceDynamic* Coal = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), FLinearColor(1.f, 0.16f, 0.02f));
	Coal->SetScalarParameterValue(TEXT("Power"), 5.f);
	for (const float Side : {-1.f, 1.f}) // the skull looks
	{
		const V3 P = Turn({3.9f, Side * 2.45f, 9.7f}) + hell::SkullP;
		UStaticMeshComponent* Glint = AshU::AddBox(this, GetRootComponent(), Foot + Cm(P), FVector(110.f), Coal, false);
		Glint->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Glint->SetCastShadow(false);
	}
	{
		const V3 P = Turn({10.f, 0, 9.f}) + hell::SkullP;
		Lamp(FVector(P.X, P.Y, P.Z), Ember, 130.f, 34.f, false);
	}
	Lamp(FVector(3.f, -3.f, 11.f), Bile, 380.f, 45.f, true);
	Lamp(FVector(-13.f, 8.f, 2.f), Pus, 120.f, 20.f, false);
	Lamp(FVector(8.f, 13.f, 3.f), Fat, 110.f, 18.f, false);
	Lamp(FVector(30.f, 2.f, 3.f), Fat, 60.f, 20.f, true);
	Lamp(FVector(56.f, 5.f, 0.f), Blood, 100.f, 24.f, false);
	HeartLight = Lamp(FVector(hell::HeartP.X, hell::HeartP.Y, hell::HeartP.Z - 7.f), Blood, 1800.f, 75.f, true);
	Lamp(FVector(92.f, 26.f, -5.f), Ember, 420.f, 40.f, false);
	Lamp(FVector(155.f, 26.f, -5.f), Ember, 420.f, 40.f, false);
	Lamp(FVector(143.f, -50.f, 1.f), Blood, 90.f, 20.f, false);
	Lamp(FVector(152.f, -74.f, 5.f), Bruise, 200.f, 24.f, true);
	Lamp(FVector(152.f, -106.f, 9.f), Bruise, 420.f, 34.f, false);
	Lamp(FVector(176.f, -92.f, 5.f), Pus, 150.f, 22.f, false);
	UPointLightComponent* Beacon = Lamp(FVector(0.f, 0.f, Maw.H - hell::Deep - 5.f), Ember, 900.f, 45.f, false);
	Lamps.Remove(Beacon); // the maw glows into the night, seen from the start

}

void AAshHell::Update(float Dt, AAshCharacter* Hero)
{
	using namespace ash;
	Clock += Dt;
	const FVector Eye = Hero->GetActorLocation(), Foot = Cm(Core.O);
	const FVector Q = (Eye - Foot) / M;
	Depth = Q.X > -40.0 && Q.X < 215.0 && Q.Y > -140.0 && Q.Y < 70.0 ? FMath::SmoothStep(0.f, 1.f, static_cast<float>(-(Eye.Z / M) - 20.f) / 40.f) : 0.f;

	// Two thumps and a rest, faster when the player comes near
	const float Phase = FMath::Frac(Clock * 0.95f);
	Beat = FMath::Exp(-FMath::Square((Phase - 0.10f) / 0.06f)) + 0.65f * FMath::Exp(-FMath::Square((Phase - 0.34f) / 0.07f));

	const bool bWant = Depth > 0.f;
	if (bWant != bLit)
	{
		bLit = bWant;
		for (UPointLightComponent* Light : Lamps) { Light->SetVisibility(bLit); }
	}
	TickShots(Dt, Hero);
	if (!bLit) { return; }

	Heart->SetRelativeScale3D(FVector(1.f + 0.07f * Beat, 1.f + 0.09f * Beat, 1.f + 0.04f * Beat));
	HeartLight->SetIntensity(900.f + 2300.f * Beat);
	HeartFlesh->SetVectorParameterValue(TEXT("Ambient"), FLinearColor(1.1f, 0.5f, 0.4f) * (0.6f + 1.5f * Beat));
	for (UMaterialInstanceDynamic* Mat : Living) { Mat->SetScalarParameterValue(TEXT("Phase"), Phase); }
	MoveMouths(Eye);

	if (FVector::Dist2D(Eye, Foot + Cm(hell::ExitP)) < 170.0 && Depth > 0.9f) { Hero->Rise(); }
}

// Every mouth chews at its own pace and gapes when the player comes close.
void AAshHell::MoveMouths(const FVector& Eye)
{
	int32 T = 0;
	for (int32 I = 0; I < MouthAt.Num(); ++I)
	{
		const FTransform& At = MouthAt[I];
		const float Near = 1.f - FMath::SmoothStep(600.f, 1500.f, static_cast<float>(FVector::Dist(Eye, At.GetLocation())));
		const float Slow = 0.5f + 0.5f * FMath::Sin(Clock * (0.7f + 0.13f * (I % 5)) + I * 2.3f);
		const float Open = FMath::Clamp(FMath::Lerp(0.15f + 0.55f * Slow * Slow, 0.85f + 0.15f * FMath::Sin(Clock * 11.f + I), Near), 0.f, 1.f);
		const float Wide = FMath::Lerp(0.80f, 1.12f, Open);
		MouthNow[I].SetScale3D(At.GetScale3D() * FVector(FMath::Lerp(1.35f, 1.f, Open), Wide, Wide));
		for (int32 Ring = 0; Ring < 3; ++Ring)
		{
			const float R = (0.90f - 0.17f * Ring) * Wide, X = 0.02f - 0.26f * Ring;
			for (int32 K = 0; K < TeethIn[Ring]; ++K, ++T)
			{
				const float A = (K + 0.5f * Ring) * 2.f * UE_PI / TeethIn[Ring] + Clock * 0.10f * (Ring == 1 ? -1.f : 1.f); // the rings grind against each other
				const FVector Out(0.f, FMath::Cos(A), FMath::Sin(A));
				const float Fold = FMath::Lerp(0.15f, 1.15f, Open) + 0.08f * FMath::Sin(K * 7.f); // 0 = points at the middle, more = out of the mouth
				const FVector Dir = Out * -FMath::Cos(Fold) + FVector::XAxisVector * FMath::Sin(Fold);
				const FTransform Local(FRotationMatrix::MakeFromXZ(Dir, FVector::XAxisVector * -1.f).ToQuat(), (Out * R + FVector(X, 0.f, 0.f)) * M, FVector(0.52f - 0.05f * Ring + 0.10f * FMath::Sin(K * 4.7f)));
				TeethNow[T] = Local * At;
			}
		}
	}
	Mouths->BatchUpdateInstancesTransforms(0, MouthNow, false, true, true);
	Teeth->BatchUpdateInstancesTransforms(0, TeethNow, false, true, true);
}

// Look check without a human: -AshHell saves Saved/Shots/hell0..9.png and quits.
// -AshTour=x,y,yaw,pitch;x,y,yaw,pitch;... does the same for any places under the sky (metres, eye height): tour0..N.png.
void AAshHell::TickShots(float Dt, AAshCharacter* Hero)
{
	struct FView { FVector At; float Pitch, Yaw; };
	static const bool bHell = FParse::Param(FCommandLine::Get(), TEXT("AshHell"));
	static const TArray<FView> Tour = [this]
	{
		TArray<FView> Out;
		FString Text;
		if (!FParse::Value(FCommandLine::Get(), TEXT("AshTour="), Text, false)) { return Out; }
		TArray<FString> Stops, N;
		Text.TrimQuotes().ParseIntoArray(Stops, TEXT(";"));
		const ash::FWorld World(Core.Seed);
		for (const FString& Stop : Stops)
		{
			if (Stop.ParseIntoArray(N, TEXT(",")) < 4) { continue; }
			const float X = FCString::Atof(*N[0]), Y = FCString::Atof(*N[1]);
			Out.Add(FView{FVector(X - Core.O.X, Y - Core.O.Y, World.Height(X, Y) + 3.f - Core.O.Z), FCString::Atof(*N[3]), FCString::Atof(*N[2])});
		}
		return Out;
	}();
	if ((!bHell && Tour.IsEmpty()) || !Hero->GetController()) { return; }
	static TArray<FView> Views = !Tour.IsEmpty() ? Tour : TArray<FView>{
		{FVector(-34, -13, 137), -4, 21}, {FVector(-13.5, -4, 139), -22, 17}, {FVector(-14, -9, 2), 12, 32}, {FVector(16, 0.5, 1.5), 2, 6}, {FVector(48, 3.6, -2), 5, 184},
		{FVector(84, 8, -6), 9, 3}, {FVector(118, 22, -6), 8, -72}, {FVector(128, -9, -6), 18, -70}, {FVector(148, -62, 0), 4, -72}, {FVector(156, -88, 5), 6, -58}, {FVector(96, 8, -6), 22, 8}};
	constexpr float Warmup = 4.f, Step = 2.f;
	static int32 Portraits = 0; // the last views hang in the air before something on a wall
	if (bHell && !Portraits)
	{
		const auto Portrait = [&](const ash::FBent& B, float Away)
		{
			const FVector P = (Cm(B.P) - Cm(Core.O)) / M, D(B.Dir.X, B.Dir.Y, B.Dir.Z), Side = FVector::CrossProduct(D, FVector::UpVector).GetSafeNormal();
			const FVector From = P + (D + Side * 0.35).GetSafeNormal() * Away;
			const FRotator Look = (P - From).Rotation();
			Views.Add(FView{From - FVector(0.0, 0.0, 0.65), static_cast<float>(Look.Pitch), static_cast<float>(Look.Yaw)});
			++Portraits;
		};
		using namespace ash;
		const std::vector<FBent> Mouth = Core.Grown(FHell::EGrowth::Mouth), Faces = Core.Grown(FHell::EGrowth::Face), Boils = Core.Grown(FHell::EGrowth::Blister);
		Portrait(Mouth[0], Mouth[0].Size * 3.2f); Portrait(Mouth[7], Mouth[7].Size * 3.2f);
		Portrait(Faces[1], Faces[1].Size * 4.f); Portrait(Boils[3], 4.f);
		for (const FVector4f& G : {FVector4f(0.f, 0.f, 4.f, 1.25f), FVector4f(122.f, 10.f, -2.f, 2.0f)})
		{
			const std::vector<FBent> L = Core.Trace({G.X, G.Y, G.Z}, G.W - 0.05f, G.W + 0.05f, 0.08f, 0.f, 3);
			if (!L.empty()) { FBent B = L[0]; B.P = B.P + Core.O; Portrait(B, 7.f); }
		}
	}
	static int32 Shown = -1, Saved = -1, Frames = 0;
	static float Time = 0.f;
	const float T = Clock - Warmup;
	const int32 View = FMath::FloorToInt32(T / Step);
	if (T < 0.f) { return; }
	if (View >= Views.Num())
	{
		static bool bUp = false;
		if (!bUp && bHell) // the way out by one key: R
		{
			bUp = true;
			Hero->GoToCentre();
			UE_LOG(LogTemp, Display, TEXT("[Ash] centre key: stands at %s m"), *(Hero->GetActorLocation() / M).ToCompactString());
			return;
		}
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (Shown != View)
	{
		Shown = View; Frames = 0; Time = 0.f;
		Hero->SetActorLocation(Cm(Core.O) + Views[View].At * M, false, nullptr, ETeleportType::TeleportPhysics);
		Hero->GetCharacterMovement()->GravityScale = View >= Views.Num() - Portraits ? 0.f : 2.f;
		Hero->GetCharacterMovement()->StopMovementImmediately();
	}
	Hero->GetController()->SetControlRotation(FRotator(Views[View].Pitch, Views[View].Yaw, 0.f));
	if (T - View * Step > 0.6f) { ++Frames; Time += Dt; }
	if (Saved < View && T - View * Step > Step - 0.4f)
	{
		Saved = View;
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Shots/%s%d.png"), bHell ? TEXT("hell") : TEXT("tour"), View)), true, false);
		UE_LOG(LogTemp, Display, TEXT("[Ash] hell view %d, %.1f fps, stands at %s"), View, Frames / FMath::Max(Time, 0.001f), *((Hero->GetActorLocation() - Cm(Core.O)) / M).ToCompactString());
	}
}
