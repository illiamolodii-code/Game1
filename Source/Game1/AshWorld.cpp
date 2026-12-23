#include "AshWorld.h"

#include "AshCharacter.h"
#include "AshColossus.h"
#include "AshCombat.h"
#include "AshSynthComponent.h"
#include "AshUtil.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "MeshDescriptionBuilder.h"
#include "ProceduralMeshComponent.h"
#include "StaticMeshAttributes.h"

namespace
{
	constexpr float M = 100.f; // metres to centimetres
	const FLinearColor RuneBlue(0.25f, 0.6f, 1.f);
}

AAshWorld::AAshWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Base = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Base);

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
	Flash = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("LightningFlash"));
	Sky = CreateDefaultSubobject<USkyLightComponent>(TEXT("Sky"));
	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog"));
	Post = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Post"));
	Dome = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Dome"));
	Synth = CreateDefaultSubobject<UAshSynthComponent>(TEXT("Synth"));
	for (USceneComponent* C : TArray<USceneComponent*>{Sun, Flash, Sky, Fog, Post, Dome, Synth})
	{
		C->SetupAttachment(Base);
		C->SetMobility(EComponentMobility::Movable);
	}

	Sun->SetRelativeRotation(FRotator(-24.f, 205.f, 0.f)); // low, from behind the peaks: long shadows, backlit grass
	Sun->SetLightColor(FLinearColor(1.f, 0.83f, 0.55f));
	Sun->LightSourceAngle = 1.2f;
	Sun->SetVolumetricScatteringIntensity(1.6f);
	Flash->SetLightColor(FLinearColor(0.68f, 0.8f, 1.f));
	Flash->SetIntensity(0.f);
	Flash->SetVolumetricScatteringIntensity(2.f);
	Sky->bRealTimeCapture = true; // the sky dome lights the world and shows up in reflections

	Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Dome->SetCastShadow(false);
	Dome->bAffectDistanceFieldLighting = false; // a 20 km shell around the world would seal Lumen in
	Dome->bAffectDynamicIndirectLighting = false;
}

AAshWorld* AAshWorld::Get(const UWorld* InWorld)
{
	if (InWorld) { for (TActorIterator<AAshWorld> It(InWorld); It; ++It) { return *It; } }
	return nullptr;
}

FTransform AAshWorld::GetSpawnTransform() const
{
	const ash::V2 P = ash::Sanctuary.P;
	const FVector At(P.X * M, P.Y * M, Core.Height(P.X, P.Y) * M + 150.f);
	return FTransform(FRotator(0.f, 21.f, 0.f), At); // facing the twin peaks
}

float AAshWorld::GroundZ(const FVector& At) const
{
	return Core.Height(static_cast<float>(At.X) / M, static_cast<float>(At.Y) / M) * M;
}

void AAshWorld::Sfx(ash::ESfx Sound, float Gain) { Synth->Play(Sound, Gain); }
void AAshWorld::Say(const FString& Text, float Seconds) { Message = Text; MessageTime = Seconds; }

AAshColossus* AAshWorld::NearestColossus(const FVector& From) const
{
	AAshColossus* Best = nullptr;
	for (AAshColossus* C : Colossi)
	{
		if (IsValid(C) && !C->IsDead() && (!Best || FVector::DistSquared2D(From, C->GetActorLocation()) < FVector::DistSquared2D(From, Best->GetActorLocation()))) { Best = C; }
	}
	return Best;
}

void AAshWorld::OnColossusSlain(AAshColossus* Dead)
{
	++Slain;
	Say(Slain >= Colossi.Num() ? TEXT("ОСТАННІЙ КОЛОС УПАВ. НЕБО ВІЛЬНЕ.") : FString::Printf(TEXT("%s ПОВАЛЕНО"), *Dead->DisplayName), 9.f);
}

void AAshWorld::ResetFights()
{
	for (AAshColossus* C : Colossi) { if (IsValid(C)) { C->ResetFight(); } }
}

// ------------------------------------------------------------------------------------------- build
void AAshWorld::Build()
{
	if (bBuilt) { return; }
	bBuilt = true;
	const double Start = FPlatformTime::Seconds();
	Core = ash::FWorld(static_cast<uint32>(Seed));

	BuildLook();
	BuildTerrain();
	BuildBoxes();

	MakeRing(Near, 9, 14.f, 0.95f, MakeClump(16, 75.f, 125.f, 5.5f), bGrassShadows);
	MakeRing(Far, 9, 42.f, 2.7f, MakeClump(14, 170.f, 120.f, 17.f), false);
	const FVector Eye = GetSpawnTransform().GetLocation();
	UpdateRing(Near, Eye, MAX_int32);
	UpdateRing(Far, Eye, MAX_int32);

	struct FBoss { const TCHAR* Name; float Size; float Health; FLinearColor Rune; };
	const FBoss Bosses[3] = {
		{TEXT("ВАРТОВИЙ ПОПЕЛУ"), 0.8f, 160.f, FLinearColor(1.f, 0.42f, 0.1f)},
		{TEXT("ДЗВОНАР"), 1.05f, 240.f, FLinearColor(0.3f, 1.f, 0.55f)},
		{TEXT("КОРОЛЬ БЕЗ НЕБА"), 1.45f, 340.f, FLinearColor(1.f, 0.12f, 0.16f)}};
	for (int32 I = 0; I < 3; ++I)
	{
		const ash::FLandmark& L = ash::Arenas[I];
		const FVector At(L.P.X * M, L.P.Y * M, L.H * M);
		AAshColossus* C = GetWorld()->SpawnActor<AAshColossus>(At, FRotator(0.f, 180.f, 0.f));
		C->Setup(this, Bosses[I].Name, Bosses[I].Size, Bosses[I].Health, Bosses[I].Rune, L.R * M);
		Colossi.Add(C);
	}
	for (const ash::FLandmark& L : ash::Ruins)
	{
		for (int32 I = 0; I < 4; ++I)
		{
			const float A = I * 1.57f + L.P.X;
			const FVector At((L.P.X + 22.f * FMath::Cos(A)) * M, (L.P.Y + 22.f * FMath::Sin(A)) * M, (L.H + 9.f) * M);
			GetWorld()->SpawnActor<AAshWraith>(At, FRotator::ZeroRotator);
		}
	}
	Synth->Start();
	Say(TEXT("ЗНАЙДИ ТРЬОХ КОЛОСІВ. ЙДИ ЗА ВОГНЕМ НА КОМПАСІ."), 8.f);
	UE_LOG(LogTemp, Display, TEXT("[Ash] world built in %.1f s"), FPlatformTime::Seconds() - Start);
}

void AAshWorld::BuildLook()
{
	bMaterialsMissing = AshU::LoadAshMaterial(TEXT("M_Pixel")) == nullptr;

	Dome->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
	Dome->SetWorldScale3D(FVector(40000.f)); // 20 km radius
	SkyMat = AshU::MakeMaterial(this, TEXT("M_PixelSky"), FLinearColor(0.6f, 0.52f, 0.34f));
	Dome->SetMaterial(0, SkyMat);

	Fog->SetWorldLocation(FVector(0.f, 0.f, 20.f * M));
	Fog->SetFogDensity(0.013f);
	Fog->SetFogHeightFalloff(0.035f);
	Fog->SetFogMaxOpacity(0.94f);           // peaks stay readable as silhouettes
	Fog->SetFogCutoffDistance(1000000.f);   // the dome behind is already painted with haze
	Fog->SetVolumetricFog(true);
	Fog->SetVolumetricFogScatteringDistribution(0.55f);
	Fog->SetVolumetricFogExtinctionScale(1.6f);
	Fog->SetVolumetricFogDistance(12000.f);

	FPostProcessSettings& S = Post->Settings;
	Post->bUnbound = true;
	// Fixed exposure: eyes do not adapt, so lightning really burns and storms are really dark
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = AEM_Manual;
	S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	S.AutoExposureApplyPhysicalCameraExposure = false;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = Exposure;
	S.bOverride_DynamicGlobalIlluminationMethod = true;
	S.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::Lumen;
	S.bOverride_ReflectionMethod = true;
	S.ReflectionMethod = EReflectionMethod::Lumen;
	S.bOverride_LumenReflectionQuality = true;
	S.LumenReflectionQuality = 2.f;
	S.bOverride_LumenFinalGatherLightingUpdateSpeed = true;
	S.LumenFinalGatherLightingUpdateSpeed = 4.f; // bounced light has to keep up with lightning
	S.bOverride_LumenSceneLightingUpdateSpeed = true;
	S.LumenSceneLightingUpdateSpeed = 4.f;
	S.bOverride_BloomIntensity = true;
	S.BloomIntensity = 0.8f;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.55f;
	S.bOverride_MotionBlurAmount = true;
	S.MotionBlurAmount = 0.f;
	if (UMaterialInterface* PixelPost = AshU::LoadAshMaterial(TEXT("M_PixelPost")))
	{
		S.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, PixelPost));
	}

	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) { OldScreenPercentage = CVar->GetFloat(); }
}

void AAshWorld::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IConsoleVariable* CVar = bBuilt ? IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")) : nullptr) { CVar->Set(OldScreenPercentage, ECVF_SetByCode); }
	Super::EndPlay(Reason);
}

void AAshWorld::BuildTerrain()
{
	TerrainMat = AshU::MakeMaterial(this, TEXT("M_Pixel"), FLinearColor(1.f, 1.f, 1.f));
	TerrainMat->SetScalarParameterValue(TEXT("Texel"), 12.f);
	TerrainMat->SetScalarParameterValue(TEXT("Puddles"), 1.f);
	WetMats.Add(TerrainMat);

	const float ChunkSize = 240.f;
	const int32 Chunks = FMath::RoundToInt32(ash::HalfExtent * 2.f / ChunkSize);
	const float SkirtDepth = 12.f; // hides cracks between fine and coarse chunks

	for (int32 CY = 0; CY < Chunks; ++CY)
	{
		for (int32 CX = 0; CX < Chunks; ++CX)
		{
			const float X0 = -ash::HalfExtent + CX * ChunkSize, Y0 = -ash::HalfExtent + CY * ChunkSize;
			const float Mid = FMath::Sqrt(FMath::Square(X0 + ChunkSize * 0.5f) + FMath::Square(Y0 + ChunkSize * 0.5f));
			const int32 N = Mid < 1180.f ? 60 : 20; // 4 m or 12 m cells
			const float Step = ChunkSize / N;

			TArray<FVector> Grid;
			Grid.Reserve((N + 1) * (N + 1));
			for (int32 Y = 0; Y <= N; ++Y)
			{
				for (int32 X = 0; X <= N; ++X)
				{
					const float WX = X0 + X * Step, WY = Y0 + Y * Step;
					Grid.Emplace(WX * M, WY * M, Core.Height(WX, WY) * M);
				}
			}

			TArray<FVector> Verts, Normals;
			TArray<int32> Tris;
			TArray<FLinearColor> Colors;
			auto Quad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Nrm, const FLinearColor& Col)
			{
				const int32 I = Verts.Num();
				Verts.Append({A, B, C, D});
				for (int32 K = 0; K < 4; ++K) { Normals.Add(Nrm); Colors.Add(Col); }
				Tris.Append({I, I + 2, I + 1, I + 1, I + 2, I + 3});
			};
			for (int32 Y = 0; Y < N; ++Y)
			{
				for (int32 X = 0; X < N; ++X)
				{
					const FVector A = Grid[Y * (N + 1) + X], B = Grid[Y * (N + 1) + X + 1], C = Grid[(Y + 1) * (N + 1) + X], D = Grid[(Y + 1) * (N + 1) + X + 1];
					// One normal per cell: hard facets catch the light like chiselled stone
					const FVector Nrm = FVector::CrossProduct(D - A, C - B).GetSafeNormal();
					const float WX = X0 + (X + 0.5f) * Step, WY = Y0 + (Y + 0.5f) * Step;
					const float G = Core.Grass(WX, WY);
					const FLinearColor Dirt(0.15f, 0.125f, 0.085f), Field(0.27f, 0.23f, 0.085f), Rock(0.17f, 0.165f, 0.15f);
					const FLinearColor Ground = FMath::Lerp(Dirt, Field, G);
					const float Cliff = FMath::Clamp((0.8f - static_cast<float>(Nrm.Z)) * 6.f, 0.f, 1.f);
					Quad(A, B, C, D, Nrm, FMath::Lerp(Ground, Rock, Cliff));
				}
			}
			const FVector Down(0.f, 0.f, -SkirtDepth * M);
			const FLinearColor SkirtCol(0.17f, 0.15f, 0.1f);
			for (int32 K = 0; K < N; ++K)
			{
				const FVector A0 = Grid[K], A1 = Grid[K + 1];
				const FVector B0 = Grid[N * (N + 1) + K], B1 = Grid[N * (N + 1) + K + 1];
				const FVector C0 = Grid[K * (N + 1)], C1 = Grid[(K + 1) * (N + 1)];
				const FVector D0 = Grid[K * (N + 1) + N], D1 = Grid[(K + 1) * (N + 1) + N];
				Quad(A0 + Down, A1 + Down, A0, A1, FVector(0.f, 0.f, 1.f), SkirtCol);
				Quad(B0, B1, B0 + Down, B1 + Down, FVector(0.f, 0.f, 1.f), SkirtCol);
				Quad(C0 + Down, C0, C1 + Down, C1, FVector(0.f, 0.f, 1.f), SkirtCol);
				Quad(D0, D0 + Down, D1, D1 + Down, FVector(0.f, 0.f, 1.f), SkirtCol);
			}

			UProceduralMeshComponent* Chunk = NewObject<UProceduralMeshComponent>(this);
			Chunk->SetupAttachment(GetRootComponent());
			Chunk->bUseAsyncCooking = false; // the player must not fall through a chunk that is still cooking
			Chunk->SetCollisionProfileName(TEXT("BlockAll"));
			Chunk->RegisterComponent();
			Chunk->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), true);
			Chunk->SetMaterial(0, TerrainMat);
		}
	}

	// The lake: a mirror for the peaks and the lightning
	WaterMat = AshU::MakeMaterial(this, TEXT("M_PixelWater"), FLinearColor(0.012f, 0.018f, 0.016f));
	const float Size = (ash::LakeR + 14.f) * 2.f * M;
	UStaticMeshComponent* Lake = AshU::AddBox(this, GetRootComponent(), FVector(ash::LakeP.X * M, ash::LakeP.Y * M, ash::WaterZ * M - 10.f), FVector(Size, Size, 20.f), WaterMat, false);
	Lake->SetCastShadow(false);
}

void AAshWorld::BuildBoxes()
{
	constexpr int32 NumMats = static_cast<int32>(ash::EMat::Count);
	struct FLook { FLinearColor Color; float Rough; float Texel; float Brick; };
	const FLook Looks[NumMats] = {
		{FLinearColor(0.31f, 0.29f, 0.24f), 0.7f, 7.f, 60.f},     // Stone
		{FLinearColor(0.115f, 0.11f, 0.11f), 0.5f, 7.f, 85.f},    // Dark
		{FLinearColor(0.085f, 0.06f, 0.04f), 0.9f, 7.f, 0.f},     // Bark
		{FLinearColor(0.075f, 0.09f, 0.035f), 0.85f, 22.f, 0.f},  // Leaf
		{FLinearColor(0.2f, 0.195f, 0.175f), 0.75f, 9.f, 0.f}};   // Rock

	TArray<FTransform> Boxes[NumMats];
	auto Collect = [&Boxes](const std::vector<ash::FBox3>& In)
	{
		for (const ash::FBox3& B : In)
		{
			Boxes[static_cast<int32>(B.Mat)].Emplace(FRotator(0.f, B.Yaw, 0.f), FVector(B.C.X, B.C.Y, B.C.Z) * M, FVector(B.S.X, B.S.Y, B.S.Z));
		}
	};
	Collect(Core.Structures());
	Collect(Core.Nature());

	for (int32 K = 0; K < NumMats; ++K)
	{
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, TEXT("M_Pixel"), Looks[K].Color);
		Mat->SetScalarParameterValue(TEXT("Rough"), Looks[K].Rough);
		Mat->SetScalarParameterValue(TEXT("Texel"), Looks[K].Texel);
		Mat->SetScalarParameterValue(TEXT("Brick"), Looks[K].Brick);
		Mat->SetScalarParameterValue(TEXT("Puddles"), K <= 1 ? 1.f : 0.f);
		WetMats.Add(Mat);

		UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this);
		Ism->SetMobility(EComponentMobility::Movable);
		Ism->SetStaticMesh(AshU::CubeMesh());
		Ism->SetMaterial(0, Mat);
		Ism->SetupAttachment(GetRootComponent());
		if (K == static_cast<int32>(ash::EMat::Leaf)) { Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
		else { Ism->SetCollisionProfileName(TEXT("BlockAll")); }
		Ism->RegisterComponent();
		Ism->AddInstances(Boxes[K], false);
	}

	// Shrines at the end of every climb
	UMaterialInstanceDynamic* Rune = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), RuneBlue);
	auto AddShrine = [&](const FVector& Floor)
	{
		AshU::AddBox(this, GetRootComponent(), Floor + FVector(0.f, 0.f, 90.f), FVector(35.f, 35.f, 180.f), Rune, false);
		FAshShrine Shrine;
		Shrine.Location = Floor;
		Shrine.Light = NewObject<UPointLightComponent>(this);
		Shrine.Light->SetMobility(EComponentMobility::Movable);
		Shrine.Light->SetupAttachment(GetRootComponent());
		Shrine.Light->SetRelativeLocation(Floor + FVector(0.f, 0.f, 230.f));
		Shrine.Light->SetIntensityUnits(ELightUnits::Candelas);
		Shrine.Light->SetIntensity(180.f);
		Shrine.Light->SetLightColor(RuneBlue);
		Shrine.Light->SetAttenuationRadius(2600.f);
		Shrine.Light->RegisterComponent();
		Shrines.Add(Shrine);
	};
	AddShrine(FVector(ash::Citadel.P.X * M, ash::Citadel.P.Y * M, ash::FWorld::TowerTop() * M));
	for (int32 K = 0; K < 3; ++K)
	{
		const ash::FBox3 Last = Core.RuinPath(K).back();
		AddShrine(FVector(Last.C.X, Last.C.Y, Last.Top()) * M);
	}
}

// ------------------------------------------------------------------------------------------- grass
UStaticMesh* AAshWorld::MakeClump(int32 Blades, float Radius, float Height, float Width)
{
	if (!GrassMat) { GrassMat = AshU::MakeMaterial(this, TEXT("M_PixelGrass"), FLinearColor(0.35f, 0.3f, 0.1f)); }

	FMeshDescription Desc;
	FStaticMeshAttributes Attributes(Desc);
	Attributes.Register();
	FMeshDescriptionBuilder Builder;
	Builder.SetMeshDescription(&Desc);
	Builder.EnablePolyGroups();
	Builder.SetNumUVLayers(1);
	const FPolygonGroupID Group = Builder.AppendPolygonGroup();

	FRandomStream Rng(Blades * 31);
	for (int32 B = 0; B < Blades; ++B)
	{
		const float A = Rng.FRandRange(0.f, 2.f * UE_PI), R = Radius * FMath::Sqrt(Rng.FRand()), Face = Rng.FRandRange(0.f, UE_PI);
		const FVector Foot(R * FMath::Cos(A), R * FMath::Sin(A), -25.f);
		const FVector Side(FMath::Cos(Face), FMath::Sin(Face), 0.f);
		const FVector Lean(Rng.FRandRange(-32.f, 32.f), Rng.FRandRange(-32.f, 32.f), 0.f);
		const float H = Height * Rng.FRandRange(0.55f, 1.1f), Tone = Rng.FRand();
		const FVector Nrm = (FVector::CrossProduct(Side, FVector::UpVector) * 0.5f + FVector::UpVector).GetSafeNormal();

		// Three stepped rectangles per blade: pixel edges instead of a smooth taper
		for (int32 S = 0; S < 3; ++S)
		{
			const float T0 = S / 3.f, T1 = (S + 1) / 3.f, W = Width * (1.f - 0.3f * S) * 0.5f;
			FVertexInstanceID Ids[4];
			for (int32 K = 0; K < 4; ++K)
			{
				const float T = K < 2 ? T0 : T1;
				const FVector P = Foot + Lean * T * T + FVector(0.f, 0.f, H * T) + Side * ((K & 1) ? W : -W);
				Ids[K] = Builder.AppendInstance(Builder.AppendVertex(P));
				Builder.SetInstanceNormal(Ids[K], Nrm);
				Builder.SetInstanceUV(Ids[K], FVector2D(K & 1, T), 0);
				Builder.SetInstanceColor(Ids[K], FVector4f(T, Tone, 0.f, 1.f));
			}
			Builder.AppendTriangle(Ids[0], Ids[2], Ids[1], Group);
			Builder.AppendTriangle(Ids[1], Ids[2], Ids[3], Group);
		}
	}

	UStaticMesh* Clump = NewObject<UStaticMesh>(this);
	Clump->GetStaticMaterials().Add(FStaticMaterial(GrassMat));
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bFastBuild = true;
	Clump->BuildFromMeshDescriptions({&Desc}, Params);
	return Clump;
}

void AAshWorld::MakeRing(FAshGrassRing& Ring, int32 InCount, float InCell, float InSpacing, UStaticMesh* InMesh, bool bShadow)
{
	Ring.Count = InCount;
	Ring.Cell = InCell;
	Ring.Spacing = InSpacing;
	Ring.Where.Init(FIntPoint(MAX_int32, MAX_int32), InCount * InCount);
	for (int32 I = 0; I < InCount * InCount; ++I)
	{
		UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this);
		Ism->SetMobility(EComponentMobility::Movable);
		Ism->SetStaticMesh(InMesh);
		Ism->SetMaterial(0, GrassMat);
		Ism->SetupAttachment(GetRootComponent());
		Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ism->SetCastShadow(bShadow);
		Ism->bAffectDistanceFieldLighting = false;
		Ism->RegisterComponent();
		Ring.Comps.Add(Ism);
	}
}

int32 AAshWorld::UpdateRing(FAshGrassRing& Ring, const FVector& Eye, int32 Budget)
{
	const int32 Half = Ring.Count / 2;
	const int32 EX = FMath::FloorToInt32(static_cast<float>(Eye.X) / (Ring.Cell * M)), EY = FMath::FloorToInt32(static_cast<float>(Eye.Y) / (Ring.Cell * M));
	for (int32 Y = EY - Half; Y <= EY + Half; ++Y)
	{
		for (int32 X = EX - Half; X <= EX + Half; ++X)
		{
			// Every cell owns a fixed slot, so walking only rebuilds the cells that enter the ring
			const int32 Slot = ((Y % Ring.Count + Ring.Count) % Ring.Count) * Ring.Count + (X % Ring.Count + Ring.Count) % Ring.Count;
			if (Ring.Where[Slot] == FIntPoint(X, Y)) { continue; }
			if (Budget-- <= 0) { return 0; }
			Ring.Where[Slot] = FIntPoint(X, Y);

			TArray<FTransform> Clumps;
			const int32 N = FMath::Max(1, FMath::RoundToInt32(Ring.Cell / Ring.Spacing));
			const uint32 GrassSeed = static_cast<uint32>(Seed) + 77u;
			for (int32 J = 0; J < N; ++J)
			{
				for (int32 I = 0; I < N; ++I)
				{
					const int32 GX = X * N + I, GY = Y * N + J;
					const float PX = (GX + ash::Hash01(GX, GY, GrassSeed)) * Ring.Cell / N, PY = (GY + ash::Hash01(GX, GY, GrassSeed + 1u)) * Ring.Cell / N;
					const float G = Core.Grass(PX, PY);
					if (ash::Hash01(GX, GY, GrassSeed + 2u) > G * GrassDensity) { continue; }
					const float Size = (0.55f + 0.6f * ash::Hash01(GX, GY, GrassSeed + 3u)) * (0.45f + 0.55f * G);
					Clumps.Emplace(FRotator(0.f, 360.f * ash::Hash01(GX, GY, GrassSeed + 4u), 0.f), FVector(PX, PY, Core.Height(PX, PY)) * M, FVector(1.f, 1.f, Size));
				}
			}
			Ring.Comps[Slot]->ClearInstances();
			Ring.Comps[Slot]->AddInstances(Clumps, false);
		}
	}
	return Budget;
}

// ------------------------------------------------------------------------------------------- weather
void AAshWorld::Strike(const FVector& Eye)
{
	const float A = FMath::FRandRange(0.f, 2.f * UE_PI), D = FMath::FRandRange(9000.f, 55000.f);
	FVector Hit = Eye + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 0.f);
	Hit.Z = GroundZ(Hit);
	const FVector From = Hit + FVector(FMath::FRandRange(-9000.f, 9000.f), FMath::FRandRange(-9000.f, 9000.f), 60000.f);
	// Local light at the strike point, plus one directional flash for the whole landscape
	AAshBolt::Fire(GetWorld(), From, Hit, FLinearColor(0.68f, 0.8f, 1.f), 0.55f, 160.f, 900000.f, 60000.f);
	const FVector Dir = (Eye - (Hit + FVector(0.f, 0.f, D * 0.6f + 6000.f))).GetSafeNormal();
	Flash->SetWorldRotation(Dir.Rotation());
	FlashAge = 0.f;
	Thunder.Add(D / 34000.f);
}

void AAshWorld::TickWeather(float Dt, const AAshCharacter* Hero)
{
	const FVector Eye = Hero->GetActorLocation();
	bool bFight = false;
	for (const AAshColossus* C : Colossi) { bFight |= IsValid(C) && C->IsFighting(); }

	// Weather fronts roll over by themselves; a waking colossus always drags a storm in
	const float Front = FMath::Clamp(FMath::Sin(Clock * 0.021f - 0.9f) * 1.6f, 0.f, 1.f);
	const float Goal = bFight ? 1.f : Slain >= 3 ? 0.f : Front;
	Storm = FMath::FInterpConstantTo(Storm, Goal, Dt, bFight ? 0.22f : 0.05f);

	NextStrike -= Dt * Storm;
	if (NextStrike <= 0.f)
	{
		NextStrike = FMath::FRandRange(1.6f, 7.f);
		Strike(Eye);
	}
	FlashAge += Dt;
	// Several return strokes: bright, dark, brighter, long tail
	float F = 0.f;
	const float Strokes[4] = {0.f, 0.09f, 0.17f, 0.31f}, Power[4] = {0.7f, 0.45f, 1.f, 0.5f};
	for (int32 I = 0; I < 4; ++I) { if (FlashAge >= Strokes[I]) { F = FMath::Max(F, Power[I] * FMath::Exp(-(FlashAge - Strokes[I]) * (I == 3 ? 5.f : 22.f))); } }
	if (F < 0.004f) { F = 0.f; }

	Flash->SetIntensity(F * LightningLux);
	Sun->SetIntensity(FMath::Lerp(SunLux, StormSunLux, Storm));
	SkyMat->SetScalarParameterValue(TEXT("Storm"), Storm);
	SkyMat->SetScalarParameterValue(TEXT("Flash"), F);
	const FLinearColor Haze = FMath::Lerp(FLinearColor(0.34f, 0.3f, 0.19f), FLinearColor(0.035f, 0.037f, 0.036f), Storm);
	Fog->SetFogInscatteringColor(Haze + FLinearColor(0.35f, 0.42f, 0.6f) * F);
	Fog->SetFogDensity(FMath::Lerp(0.013f, 0.028f, Storm));

	const float Wet = FMath::Lerp(BaseWetness, 1.f, Storm);
	for (UMaterialInstanceDynamic* Mat : WetMats) { Mat->SetScalarParameterValue(TEXT("Wet"), Wet); }
	GrassMat->SetScalarParameterValue(TEXT("Wet"), Wet);
	GrassMat->SetScalarParameterValue(TEXT("Wind"), 0.7f + 1.3f * Storm);
	GrassMat->SetVectorParameterValue(TEXT("Player"), FLinearColor(Eye));
	WaterMat->SetScalarParameterValue(TEXT("Wind"), 0.3f + 0.7f * Storm);

	for (int32 I = Thunder.Num() - 1; I >= 0; --I)
	{
		Thunder[I] -= Dt;
		if (Thunder[I] <= 0.f) { Sfx(ash::ESfx::Thunder, 0.9f); Thunder.RemoveAt(I); }
	}
	Synth->SetMood(bFight ? 1.f : 0.f, 0.2f + 0.8f * Storm);
}

void AAshWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bBuilt) { return; }
	Clock += DeltaSeconds;
	MessageTime -= DeltaSeconds;

	AAshCharacter* Hero = Cast<AAshCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Hero) { return; }
	TickWeather(DeltaSeconds, Hero);

	const FVector Eye = Hero->GetActorLocation();
	UpdateRing(Near, Eye, 2);
	UpdateRing(Far, Eye, 1);

	for (FAshShrine& Shrine : Shrines)
	{
		if (!Shrine.bTaken && FVector::Dist(Shrine.Location, Eye) < 320.f)
		{
			Shrine.bTaken = true;
			Shrine.Light->SetIntensity(30.f);
			Hero->Bless(Shrine.Location);
			Say(TEXT("ВІВТАР: ВИТРИВАЛІСТЬ +20"), 5.f);
			Sfx(ash::ESfx::Break);
		}
	}

	// Square pixels: render few lines, scale up without filtering
	FVector2D View(0.0, 0.0);
	if (GEngine && GEngine->GameViewport) { GEngine->GameViewport->GetViewportSize(View); }
	if (View.Y > 1.0)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
		{
			const float Want = FMath::Clamp(100.f * PixelLines / static_cast<float>(View.Y), 10.f, 100.f);
			if (!FMath::IsNearlyEqual(CVar->GetFloat(), Want, 0.05f)) { CVar->Set(Want, ECVF_SetByCode); }
		}
	}
}
