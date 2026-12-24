#include "AshWorld.h"

#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshDead.h"
#include "AshGorge.h"
#include "AshChurch.h"
#include "AshBishop.h"
#include "AshHell.h"
#include "AshNoble.h"
#include "AshNatureMeshes.h"
#include "AshSynthComponent.h"
#include "AshTower.h"
#include "Components/BoxComponent.h"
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
#include "ProceduralMeshComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "DynamicRHI.h"
#include "RHIStats.h"
#include "RenderTimer.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

static TAutoConsoleVariable<int32> CVarRenderLines(TEXT("ash.RenderLines"), 0, TEXT("Pixel rows on screen: fewer rows, bigger pixels. 0 = as the quality mode says."));
static TAutoConsoleVariable<int32> CVarSound(TEXT("ash.Sound"), 0, TEXT("1 = wind and sound effects, 0 = none"));
static TAutoConsoleVariable<float> CVarMusic(TEXT("ash.Music"), 0.7f, TEXT("Music volume, 0 = no music"));
static TAutoConsoleVariable<float> CVarWeather(TEXT("ash.Weather"), 1.f, TEXT("How much rain and mist: 0 = none, 1 = normal"));
static TAutoConsoleVariable<int32> CVarEnemies(TEXT("ash.Enemies"), 0, TEXT("1 = spirits in the ruins, 0 = nobody. Read when the level starts."));
static TAutoConsoleVariable<int32> CVarQuality(TEXT("ash.Quality"), 1, TEXT("0 = speed, 1 = balance, 2 = beauty"));

// What the three modes mean, as console commands. No anti-aliasing and nearest upscaling: hard square pixels.
static const struct { int32 Lines; const TCHAR* Commands; } AshModes[] = {
	{240, TEXT("sg.GlobalIlluminationQuality 1;sg.ReflectionQuality 2;sg.ShadowQuality 2")},
	{240, TEXT("sg.GlobalIlluminationQuality 2;sg.ReflectionQuality 2;sg.ShadowQuality 2")},
	{360, TEXT("sg.GlobalIlluminationQuality 3;sg.ReflectionQuality 3;sg.ShadowQuality 3")}};
static TAutoConsoleVariable<float> CVarBlur(TEXT("ash.MotionBlur"), 0.35f, TEXT("Motion blur, 0 = none, 1 = a full frame"));
static TAutoConsoleVariable<float> CVarLift(TEXT("ash.Brightness"), 0.6f, TEXT("How well the eyes see in the dark: 0 = black shadows, 1 = bright night"));
static TAutoConsoleVariable<float> CVarStorm(TEXT("ash.Storm"), -1.f, TEXT("0..1 = hold the storm at this strength, -1 = weather by itself"));
static const TCHAR* const AshPixels = TEXT("r.AntiAliasingMethod 0;r.Upscale.Quality 0;");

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
	Sun->SetLightColor(FLinearColor(0.50f, 0.70f, 1.f)); // the moon: the world lives in an eternal night
	Sun->LightSourceAngle = 1.2f;
	Sun->LightSourceSoftAngle = 5.f; // behind clouds: a soft path of light on water, not a hard dot
	Sun->SetSpecularScale(0.f); // its blue glint would sit in the red mirror image of the moon, which the water draws itself
	Sun->SetVolumetricScatteringIntensity(0.6f);
	Flash->SetLightColor(FLinearColor(1.f, 0.16f, 0.12f)); // red lightning; the spell of the hero stays blue
	Flash->SetIntensity(0.f);
	Flash->ForwardShadingPriority = 0;
	Sun->ForwardShadingPriority = 1;
	Flash->SetVolumetricScatteringIntensity(2.f);
	Sky->SetIntensity(1.9f); // lifts the shadows: the night is blue, not black
	Sky->bRealTimeCapture = true; // the sky dome lights the world and shows up in reflections

	Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Dome->SetCastShadow(false);
	Dome->bAffectDistanceFieldLighting = false; // a 20 km shell around the world would seal Lumen in
	Dome->bAffectDynamicIndirectLighting = false;
}

AAshWorld* AAshWorld::Get(const UWorld* InWorld)
{
	if (InWorld) { TActorIterator<AAshWorld> It(InWorld); if (It) { return *It; } }
	return nullptr;
}

FTransform AAshWorld::GetSpawnTransform() const
{
	const ash::V2 P = ash::StartP;
	const FVector At(P.X * M, P.Y * M, Core.Height(P.X, P.Y) * M + 150.f);
	return FTransform(FRotator(0.f, ash::StartYaw, 0.f), At); // facing the maw of hell and the twin peaks behind it
}

float AAshWorld::GroundZ(const FVector& At) const
{
	return Core.Height(static_cast<float>(At.X) / M, static_cast<float>(At.Y) / M) * M;
}

void AAshWorld::Sfx(ash::ESfx Sound, float Gain) { if (CVarSound.GetValueOnGameThread() != 0) { Synth->Play(Sound, Gain); } }
void AAshWorld::Say(const FString& Text, float Seconds) { Message = Text; MessageTime = Seconds; }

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
	BuildBorder();
	Hell = GetWorld()->SpawnActor<AAshHell>();
	Hell->Build(Seed);
	Dead = GetWorld()->SpawnActor<AAshDead>();
	Dead->Build(Core, Seed);
	GetWorld()->SpawnActor<AAshGorge>()->Build(Core, WaterMat, Dead, WetMats);
	Tower = GetWorld()->SpawnActor<AAshTower>();
	Tower->Build();
	AddShrine(Hell->ShrineSpot()); // the way back to life begins at the foot of the shaft

	GrassMat = AshU::MakeMaterial(this, TEXT("M_PixelGrass"), FLinearColor(0.35f, 0.3f, 0.1f));
	MakeRing(Near, 9, 10.f, 0.6f, AshMesh::GrassClump(this, GrassMat, 12, 46.f, 160.f, 4.6f, 0), bGrassShadows);
	MakeRing(Far, 9, 42.f, 2.1f, AshMesh::GrassClump(this, GrassMat, 14, 150.f, 152.f, 13.f, 1), false);
	const FVector Eye = GetSpawnTransform().GetLocation();
	UpdateRing(Near, Eye, MAX_int32);
	UpdateRing(Far, Eye, MAX_int32);

	for (const ash::FLandmark& L : ash::Ruins)
	{
		for (int32 I = 0; I < (CVarEnemies.GetValueOnGameThread() != 0 ? 4 : 0); ++I)
		{
			const float A = I * 1.57f + L.P.X;
			const FVector At((L.P.X + 22.f * FMath::Cos(A)) * M, (L.P.Y + 22.f * FMath::Sin(A)) * M, (L.H + 9.f) * M);
			GetWorld()->SpawnActor<AAshWraith>(At, FRotator::ZeroRotator);
		}
	}
	const FVector Noble(ash::NobleP.X * M, ash::NobleP.Y * M, 0.f);
	GetWorld()->SpawnActor<AAshNoble>(Noble + FVector(0.0, 0.0, GroundZ(Noble)), FRotator(0.f, ash::NobleYaw, 0.f));
	GetWorld()->SpawnActor<AAshChurch>()->Build(Core, Seed, Dead);
	if (FParse::Param(FCommandLine::Get(), TEXT("AshBishop"))) { AAshBishop::Show(*this); } // only for their pictures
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
	S.LumenReflectionQuality = 1.f;
	S.bOverride_LumenFinalGatherLightingUpdateSpeed = true;
	S.LumenFinalGatherLightingUpdateSpeed = 2.f; // bounced light has to keep up with lightning
	S.bOverride_LumenSceneLightingUpdateSpeed = true;
	S.LumenSceneLightingUpdateSpeed = 1.f;
	S.bOverride_BloomIntensity = true;
	S.BloomIntensity = 0.8f;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.35f;
	S.bOverride_MotionBlurAmount = true;
	S.MotionBlurAmount = CVarBlur.GetValueOnGameThread(); // drawn before the pixel screen, so the blur is made of pixels too
	S.bOverride_MotionBlurMax = true;
	S.MotionBlurMax = 3.f; // % of the screen: a dash streaks, the picture stays readable
	S.bOverride_MotionBlurTargetFPS = true;
	S.MotionBlurTargetFPS = 60;
	if (UMaterialInterface* PixelPost = AshU::LoadAshMaterial(TEXT("M_PixelPost")))
	{
		PostMat = UMaterialInstanceDynamic::Create(PixelPost, this);
		S.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, PostMat));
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
	TerrainMat = AshU::MakeMaterial(this, TEXT("M_Ground"), FLinearColor(1.f, 1.f, 1.f));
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

			// One shared vertex per grid point with the true slope of the height field: smooth hills, no seams between chunks
			TArray<FVector> Verts, Normals;
			TArray<int32> Tris;
			TArray<FLinearColor> Colors;
			const auto Point = [&](int32 X, int32 Y, float Drop)
			{
				const float WX = X0 + X * Step, WY = Y0 + Y * Step;
				const ash::V3 Slope = Core.Normal(WX, WY);
				const FLinearColor Dirt(0.15f, 0.125f, 0.085f), Field(0.27f, 0.23f, 0.085f), Rock(0.17f, 0.165f, 0.15f);
				const float Cliff = FMath::Clamp((0.8f - Slope.Z) * 6.f, 0.f, 1.f);
				Verts.Emplace(WX * M, WY * M, (Core.Height(WX, WY) - Drop) * M);
				Normals.Emplace(Slope.X, Slope.Y, Slope.Z);
				Colors.Add(FMath::Lerp(FMath::Lerp(Dirt, Field, Core.Grass(WX, WY)), Rock, Cliff));
				return Verts.Num() - 1;
			};
			for (int32 Y = 0; Y <= N; ++Y) { for (int32 X = 0; X <= N; ++X) { Point(X, Y, 0.f); } }
			for (int32 Y = 0; Y < N; ++Y)
			{
				for (int32 X = 0; X < N; ++X)
				{
					if (FMath::Sqrt(FMath::Square(X0 + (X + 0.5f) * Step - ash::Maw.P.X) + FMath::Square(Y0 + (Y + 0.5f) * Step - ash::Maw.P.Y)) < ash::hell::HoleR) { continue; } // the maw of hell
					const int32 A = Y * (N + 1) + X, B = A + 1, C = A + N + 1, D = C + 1;
					Tris.Append({A, C, B, B, C, D});
				}
			}
			const auto Skirt = [&](int32 XA, int32 YA, int32 XB, int32 YB)
			{
				const int32 A = YA * (N + 1) + XA, B = YB * (N + 1) + XB;
				const int32 C = Point(XA, YA, SkirtDepth), D = Point(XB, YB, SkirtDepth);
				Tris.Append({A, B, C, B, D, C});
			};
			for (int32 K = 0; K < N; ++K)
			{
				Skirt(K, 0, K + 1, 0);
				Skirt(K + 1, N, K, N);
				Skirt(0, K + 1, 0, K);
				Skirt(N, K, N, K + 1);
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
	WaterMat = AshU::MakeMaterial(this, TEXT("M_PixelWater"), FLinearColor(0.62f, 0.006f, 0.010f));
	const float Size = (ash::LakeR + 14.f) * 2.f * M;
	UStaticMeshComponent* Lake = AshU::AddBox(this, GetRootComponent(), FVector(ash::LakeP.X * M, ash::LakeP.Y * M, ash::WaterZ * M - 10.f), FVector(Size, Size, 20.f), WaterMat, false);
	Lake->SetCastShadow(false);
}

void AAshWorld::BuildBorder()
{
	UMaterialInstanceDynamic* Brick = AshU::MakeMaterial(this, TEXT("M_Pixel"), FLinearColor(0.36f, 0.125f, 0.085f));
	Brick->SetScalarParameterValue(TEXT("Rough"), 0.75f);
	Brick->SetScalarParameterValue(TEXT("Tile"), 260.f);
	Brick->SetScalarParameterValue(TEXT("Puddles"), 0.f);
	Brick->SetScalarParameterValue(TEXT("Brick"), 90.f);
	Brick->SetScalarParameterValue(TEXT("Mortar"), 3.5f);
	WetMats.Add(Brick);

	std::vector<ash::FBox3> Solid, Teeth;
	Core.Border(Solid, Teeth);
	struct FPiece { TArray<FVector> Verts, Normals; TArray<int32> Tris; TArray<FLinearColor> Colors; };
	TMap<FIntPoint, FPiece> Pieces[2]; // cut into squares, so that only the part in sight is drawn
	for (int32 Kind = 0; Kind < 2; ++Kind)
	{
		for (const ash::FBox3& B : Kind == 0 ? Solid : Teeth)
		{
			FPiece& To = Pieces[Kind].FindOrAdd(FIntPoint(FMath::FloorToInt32(B.C.X / 450.f), FMath::FloorToInt32(B.C.Y / 450.f)));
			const FVector C(B.C.X * M, B.C.Y * M, B.C.Z * M), H(B.S.X * M * 0.5f, B.S.Y * M * 0.5f, B.S.Z * M * 0.5f);
			for (int32 F = 0; F < 6; ++F)
			{
				const int32 Ax = F / 2, U = (Ax + 1) % 3, V = (Ax + 2) % 3;
				const double Way = F % 2 ? -1.0 : 1.0;
				if (Ax == 2 && Way < 0.0) { continue; } // nobody sees the underside
				FVector N = FVector::ZeroVector;
				N[Ax] = Way;
				const int32 First = To.Verts.Num();
				for (int32 K = 0; K < 4; ++K)
				{
					FVector P = C;
					P[Ax] += Way * H[Ax];
					P[U] += (K == 1 || K == 2 ? 1.0 : -1.0) * H[U];
					P[V] += (K >= 2 ? 1.0 : -1.0) * H[V];
					To.Verts.Add(P); To.Normals.Add(N); To.Colors.Add(FLinearColor::White * (Kind == 0 ? 1.f : 0.85f));
				}
				if (Way > 0.0) { To.Tris.Append({First, First + 2, First + 1, First, First + 3, First + 2}); }
				else { To.Tris.Append({First, First + 1, First + 2, First, First + 2, First + 3}); }
			}
		}
		for (const TPair<FIntPoint, FPiece>& Pair : Pieces[Kind])
		{
			UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(this);
			Part->SetupAttachment(GetRootComponent());
			Part->bUseAsyncCooking = false;
			Part->bAffectDynamicIndirectLighting = false;
			Part->bAffectDistanceFieldLighting = false;
			if (Kind == 0) { Part->SetCollisionProfileName(TEXT("BlockAll")); } else { Part->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
			Part->RegisterComponent();
			Part->CreateMeshSection_LinearColor(0, Pair.Value.Verts, Pair.Value.Tris, Pair.Value.Normals, TArray<FVector2D>(), Pair.Value.Colors, TArray<FProcMeshTangent>(), Kind == 0);
			Part->SetMaterial(0, Brick);
		}
	}

	// The bricks can be climbed and jumped, so an invisible wall goes on from them up to the sky and down below the ground.
	// Only the player bumps into it: nothing can be held on to, spells fly through.
	constexpr double Deep = 60.0, Low = -400.0, High = 4000.0;
	const double Inner = ash::WallHalf - ash::WallThick * 0.5 + 0.3, Mid = Inner + Deep * 0.5;
	for (int32 Side = 0; Side < 4; ++Side)
	{
		UBoxComponent* Block = NewObject<UBoxComponent>(this);
		Block->SetupAttachment(GetRootComponent());
		const double Way = Side % 2 ? -1.0 : 1.0, Long = ash::HalfExtent + Deep;
		Block->SetBoxExtent((Side < 2 ? FVector(Deep * 0.5, Long, (High - Low) * 0.5) : FVector(Long, Deep * 0.5, (High - Low) * 0.5)) * M);
		Block->SetRelativeLocation(FVector(Side < 2 ? Mid * Way : 0.0, Side < 2 ? 0.0 : Mid * Way, (High + Low) * 0.5) * M);
		Block->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Block->SetCollisionObjectType(ECC_WorldStatic);
		Block->SetCollisionResponseToAllChannels(ECR_Ignore);
		Block->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Block->SetCanEverAffectNavigation(false);
		Block->RegisterComponent();
	}
}

bool AAshWorld::IsLost(const FVector& At) const
{
	const double X = At.X / M, Y = At.Y / M, Z = At.Z / M;
	if (FMath::Max(FMath::Abs(X), FMath::Abs(Y)) > ash::WallHalf + 1.0) { return true; }
	const double HX = X - ash::Maw.P.X, HY = Y - ash::Maw.P.Y;
	const bool bHell = HX > -45.0 && HX < 215.0 && HY > -150.0 && HY < 75.0;
	return Z < (bHell ? ash::hell::Deep - 30.0 : Core.Height(static_cast<float>(X), static_cast<float>(Y)) - 25.0);
}

// Wall check without a human: -AshWall pushes the shape of the player outwards along the whole edge at several heights,
// then drops the player under the ground and behind the wall. Numbers go to the log.
void AAshWorld::TickWallTest(AAshCharacter* Hero)
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("AshWall"));
	if (!bEnabled || Clock < 4.f) { return; }
	static int32 Stage = 0;
	static float Next = 0.f;
	if (Clock < Next) { return; }
	if (Stage == 0)
	{
		int32 Tries = 0, Leaks = 0, Bricks = 0;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			for (float A = -1765.f; A <= 1765.f; A += 5.f)
			{
				for (const float Up : {2.f, 12.f, 24.f, 60.f, 900.f})
				{
					const float Way = Side % 2 ? -1.f : 1.f;
					const auto P = [&](float D) { return Side < 2 ? FVector2D(D * Way, A) : FVector2D(A, D * Way); };
					const FVector2D From = P(1766.f), To = P(1840.f);
					const double Z = (Core.Height(From.X, From.Y) + Up) * M;
					FHitResult Hit;
					FCollisionQueryParams Params(FName(TEXT("Ash")), false, Hero);
					++Tries;
					const bool bHit = GetWorld()->SweepSingleByChannel(Hit, FVector(From.X * M, From.Y * M, Z), FVector(To.X * M, To.Y * M, Z), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(38.f, 92.f), Params);
					Leaks += bHit ? 0 : 1;
					Bricks += bHit && Cast<UProceduralMeshComponent>(Hit.GetComponent()) ? 1 : 0;
				}
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[Ash] wall: %d pushes, %d leaks, %d stopped by brick or ground"), Tries, Leaks, Bricks);
	}
	else { UE_LOG(LogTemp, Display, TEXT("[Ash] wall: rescue %d, player at %s m, %s"), Stage, *(Hero->GetActorLocation() / M).ToCompactString(), IsLost(Hero->GetActorLocation()) ? TEXT("LOST") : TEXT("safe")); }
	static const FVector Traps[] = {FVector(300.0, 100.0, -80.0), FVector(-1795.0, 0.0, 300.0), FVector(-450.0, -480.0, -190.0)};
	if (Stage >= static_cast<int32>(UE_ARRAY_COUNT(Traps))) { FPlatformMisc::RequestExit(false); Next = 1e9f; return; }
	Hero->SetActorLocation(Traps[Stage] * M, false, nullptr, ETeleportType::TeleportPhysics);
	++Stage;
	Next = Clock + 2.5f;
}

void AAshWorld::BuildBoxes()
{
	constexpr int32 NumMats = static_cast<int32>(ash::EMat::Count);
	const auto Paint = [this](const TCHAR* Name, const FLinearColor& Color, float Rough, float Tile, float Puddles)
	{
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, Name, Color);
		Mat->SetScalarParameterValue(TEXT("Rough"), Rough);
		Mat->SetScalarParameterValue(TEXT("Tile"), Tile);
		Mat->SetScalarParameterValue(TEXT("Puddles"), Puddles);
		WetMats.Add(Mat);
		return Mat;
	};
	const auto Place = [this](UStaticMesh* Mesh, const TArray<FTransform>& At, bool bCollide) -> UInstancedStaticMeshComponent*
	{
		if (At.IsEmpty()) { return nullptr; }
		UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this);
		Ism->SetMobility(EComponentMobility::Movable);
		Ism->SetStaticMesh(Mesh);
		Ism->SetupAttachment(GetRootComponent());
		if (bCollide) { Ism->SetCollisionProfileName(TEXT("BlockAll")); }
		else { Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
		return Ism;
	};

	// Ruins: every box of the layout becomes masonry, a slab or a pillar built at its true size
	UMaterialInterface* Masonry[NumMats] = {
		Paint(TEXT("M_Stone"), FLinearColor(0.31f, 0.29f, 0.24f), 0.7f, 260.f, 1.f),
		Paint(TEXT("M_Stone"), FLinearColor(0.15f, 0.145f, 0.14f), 0.55f, 260.f, 1.f)};
	struct FPile { UStaticMesh* Mesh = nullptr; TArray<FTransform> At; };
	TMap<uint64, FPile> Piles[NumMats];
	int32 Index = 0;
	for (const ash::FBox3& B : Core.Structures())
	{
		const int32 K = static_cast<int32>(B.Mat);
		const AshMesh::FStonePick Pick = AshMesh::PickStone(FVector(B.S.X, B.S.Y, B.S.Z), B.Mat == ash::EMat::Dark, Index++);
		FPile& Pile = Piles[K].FindOrAdd(Pick.Key());
		if (!Pile.Mesh) { Pile.Mesh = AshMesh::Stone(this, Masonry[K], Pick); }
		Pile.At.Emplace(FRotator(0.f, B.Yaw, 0.f), FVector(B.C.X, B.C.Y, B.C.Z) * M, Pick.Scale);
	}
	for (const TMap<uint64, FPile>& Kind : Piles)
	{
		for (const TPair<uint64, FPile>& Pair : Kind)
		{
			if (UInstancedStaticMeshComponent* Ism = Place(Pair.Value.Mesh, Pair.Value.At, true))
			{
				Ism->RegisterComponent();
				Ism->AddInstances(Pair.Value.At, false);
			}
		}
	}

	// Forest and boulders, split into chunks so that distant trees can switch to a cheap model.
	// Small scattered things stay out of the Lumen scene: capturing them cost half of the frame.
	constexpr int32 Kinds = 3;
	constexpr float Chunk = 150.f, NearTrees = 110.f, FarTrees = 2600.f;
	UMaterialInterface* Bark = Paint(TEXT("M_Bark"), FLinearColor(0.16f, 0.125f, 0.095f), 0.9f, 120.f, 0.f);
	UMaterialInterface* Leaf = Paint(TEXT("M_Leaf"), FLinearColor(0.10f, 0.125f, 0.05f), 0.85f, 100.f, 0.f);
	UMaterialInterface* Boulder = Paint(TEXT("M_Rock"), FLinearColor(0.23f, 0.225f, 0.2f), 0.75f, 300.f, 0.f);
	// Every kind of tree has its own bark and leaves
	constexpr int32 Woods = ash::NumWoods;
	UMaterialInterface* Barks[Woods] = {Bark, Paint(TEXT("M_Bark"), FLinearColor(0.21f, 0.125f, 0.085f), 0.9f, 120.f, 0.f), Paint(TEXT("M_Bark"), FLinearColor(0.12f, 0.10f, 0.09f), 0.9f, 140.f, 0.f),
		Paint(TEXT("M_Bark"), FLinearColor(0.23f, 0.21f, 0.20f), 0.85f, 120.f, 0.f), Paint(TEXT("M_Bark"), FLinearColor(0.15f, 0.14f, 0.11f), 0.9f, 120.f, 0.f)};
	UMaterialInterface* Leaves[Woods] = {Leaf, Paint(TEXT("M_Leaf"), FLinearColor(0.075f, 0.115f, 0.075f), 0.85f, 100.f, 0.f), Paint(TEXT("M_Leaf"), FLinearColor(0.20f, 0.075f, 0.040f), 0.85f, 100.f, 0.f),
		Leaf, Paint(TEXT("M_Leaf"), FLinearColor(0.135f, 0.15f, 0.085f), 0.85f, 100.f, 0.f)};
	const float TrunkWide[Woods] = {0.035f, 0.033f, 0.075f, 0.055f, 0.075f}; // of the height
	UStaticMesh *TreeNear[Woods][Kinds], *TreeFar[Woods][Kinds], *Rocks[Kinds];
	for (int32 V = 0; V < Kinds; ++V)
	{
		for (int32 W = 0; W < Woods; ++W)
		{
			TreeNear[W][V] = W == ash::Fir ? AshMesh::Conifer(this, Bark, Leaf, V) : AshMesh::Tree(this, Barks[W], Leaves[W], W, V, false);
			TreeFar[W][V] = W == ash::Fir ? AshMesh::ConiferFar(this, Bark, Leaf, V) : AshMesh::Tree(this, Barks[W], Leaves[W], W, V, true);
		}
		Rocks[V] = AshMesh::Rock(this, Boulder, V);
	}
	struct FCell { TArray<FTransform> Trees[ash::NumWoods][Kinds], Stones, Trunks; };
	TMap<FIntPoint, FCell> Cells;
	for (const ash::FProp& P : Core.Nature())
	{
		FCell& Cell = Cells.FindOrAdd(FIntPoint(FMath::FloorToInt32(P.P.X / Chunk), FMath::FloorToInt32(P.P.Y / Chunk)));
		const FVector At(P.P.X * M, P.P.Y * M, P.P.Z * M);
		const FRotator Turn(0.f, P.Yaw, 0.f);
		if (P.bTree)
		{
			Cell.Trees[P.Wood][static_cast<int32>(P.Yaw * 7.f) % Kinds].Emplace(Turn, At - FVector(0.f, 0.f, 15.f), FVector(P.Size)); // the model is 100 units tall
			Cell.Trunks.Emplace(Turn, At + FVector(0.f, 0.f, P.Size * 35.f), FVector(FMath::Max(0.3f, TrunkWide[P.Wood] * P.Size), FMath::Max(0.3f, TrunkWide[P.Wood] * P.Size), P.Size * 0.7f));
		}
		else { Cell.Stones.Emplace(Turn, At + FVector(0.f, 0.f, P.Size * 20.f), FVector(1.3f, 1.f, 0.9f) * P.Size); }
	}
	for (const TPair<FIntPoint, FCell>& Pair : Cells)
	{
		const int32 V = static_cast<int32>(GetTypeHash(Pair.Key) % Kinds);
		const auto Scatter = [&](UStaticMesh* Mesh, const TArray<FTransform>& At, float From, float To, bool bCollide, bool bShadow)
		{
			UInstancedStaticMeshComponent* Ism = Place(Mesh, At, bCollide);
			if (!Ism) { return; }
			Ism->bAffectDynamicIndirectLighting = false;
			Ism->bAffectDistanceFieldLighting = false;
			Ism->SetCastShadow(bShadow);
			Ism->MinDrawDistance = From * M;
			Ism->LDMaxDrawDistance = To * M;
			Ism->RegisterComponent();
			Ism->AddInstances(At, false);
		};
		for (int32 W = 0; W < Woods; ++W)
		{
			for (int32 T = 0; T < Kinds; ++T)
			{
				Scatter(TreeNear[W][T], Pair.Value.Trees[W][T], 0.f, NearTrees, false, true);
				Scatter(TreeFar[W][T], Pair.Value.Trees[W][T], NearTrees, FarTrees, false, false);
			}
		}
		Scatter(Rocks[V], Pair.Value.Stones, 0.f, 900.f, true, true);
		// Trunks collide through plain hidden boxes, the crown lets the player through
		if (UInstancedStaticMeshComponent* Trunk = Place(AshU::CubeMesh(), Pair.Value.Trunks, true))
		{
			Trunk->SetVisibility(false);
			Trunk->SetCastShadow(false);
			Trunk->bAffectDynamicIndirectLighting = false;
			Trunk->bAffectDistanceFieldLighting = false;
			Trunk->RegisterComponent();
			Trunk->AddInstances(Pair.Value.Trunks, false);
		}
	}

	// Shrines at the end of every climb
	AddShrine(FVector(ash::Citadel.P.X * M, ash::Citadel.P.Y * M, ash::FWorld::TowerTop() * M));
	for (int32 K = 0; K < 3; ++K)
	{
		const ash::FBox3 Last = Core.RuinPath(K).back();
		AddShrine(FVector(Last.C.X, Last.C.Y, Last.Top()) * M);
	}
}

void AAshWorld::AddShrine(const FVector& Floor)
{
	AshU::AddBox(this, GetRootComponent(), Floor + FVector(0.f, 0.f, 90.f), FVector(35.f, 35.f, 180.f), AshU::MakeMaterial(this, TEXT("M_PixelGlow"), RuneBlue), false);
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
}

// ------------------------------------------------------------------------------------------- grass
void AAshWorld::MakeRing(FAshGrassRing& Ring, int32 InCount, float InCell, float InSpacing, UStaticMesh* InMesh, bool bShadow)
{
	Ring.Count = InCount;
	Ring.Cell = InCell;
	Ring.Spacing = InSpacing;
	Ring.bShadow = bShadow;
	Ring.Where.Init(FIntPoint(MAX_int32, MAX_int32), InCount * InCount);
	for (int32 I = 0; I < InCount * InCount; ++I)
	{
		UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this);
		Ism->SetMobility(EComponentMobility::Movable);
		Ism->SetStaticMesh(InMesh);
		Ism->SetMaterial(0, GrassMat);
		Ism->SetupAttachment(GetRootComponent());
		Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ism->SetCastShadow(false);
		Ism->WorldPositionOffsetDisableDistance = 7000; // wind is not visible further away
		Ism->bAffectDistanceFieldLighting = false;
		Ism->bAffectDynamicIndirectLighting = false;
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
			const bool bShadow = Ring.bShadow && FMath::Abs(X - EX) <= 1 && FMath::Abs(Y - EY) <= 1;
			if (Ring.Comps[Slot]->CastShadow != bShadow) { Ring.Comps[Slot]->SetCastShadow(bShadow); }
			if (Ring.Where[Slot] == FIntPoint(X, Y)) { continue; }
			if (--Budget < 0) { continue; }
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
	return FMath::Max(Budget, 0);
}

// ------------------------------------------------------------------------------------------- weather
void AAshWorld::Strike(const FVector& Eye, float Bearing)
{
	const float A = Bearing >= 0.f ? Bearing : FMath::FRandRange(0.f, 2.f * UE_PI), D = Bearing >= 0.f ? 30000.f : FMath::FRandRange(9000.f, 55000.f);
	FVector Hit = Eye + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 0.f);
	Hit.Z = GroundZ(Hit);
	const FVector From = Hit + FVector(FMath::FRandRange(-9000.f, 9000.f), FMath::FRandRange(-9000.f, 9000.f), 60000.f);
	// Local light at the strike point, plus one directional flash for the whole landscape
	AAshBolt::Fire(GetWorld(), From, Hit, FLinearColor(1.f, 0.09f, 0.06f), 0.55f, 160.f, 220000.f, 60000.f);
	const FVector Dir = (Eye - (Hit + FVector(0.f, 0.f, D * 0.6f + 6000.f))).GetSafeNormal();
	Flash->SetWorldRotation(Dir.Rotation());
	FlashAge = 0.f;
	Thunder.Add(D / 34000.f);
}

void AAshWorld::TickWeather(float Dt, const AAshCharacter* Hero)
{
	const FVector Eye = Hero->GetActorLocation();
	// Weather fronts roll over by themselves
	const float Front = FMath::Clamp(FMath::Sin(Clock * 0.021f - 0.9f) * 1.6f, 0.f, 1.f);
	const float Held = CVarStorm.GetValueOnGameThread();
	Storm = Held >= 0.f ? FMath::Min(Held, 1.f) : FMath::FInterpConstantTo(Storm, Front, Dt, 0.05f);

	const float Below = Hell->GetDepth(), Open = 1.f - Below; // moon, rain and lightning do not reach hell
	NextStrike -= Dt * Storm * Open;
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

	F *= Open;
	Flash->SetIntensity(F * LightningLux);
	Sun->SetIntensity(FMath::Lerp(SunLux, StormSunLux, Storm) * Open);
	Sky->SetIntensity(FMath::Lerp(2.4f, 0.12f, Below));
	Sky->SetLightColor(FMath::Lerp(FLinearColor::White, FLinearColor(1.f, 0.25f, 0.18f), Below));
	Post->Settings.MotionBlurAmount = CVarBlur.GetValueOnGameThread();
	SkyMat->SetScalarParameterValue(TEXT("Storm"), Storm);
	SkyMat->SetScalarParameterValue(TEXT("Flash"), F);
	Tower->Update(Dt, Storm, F, Below > 0.9f);
	const FVector ToTower = (FVector(ash::tower::P.X, ash::tower::P.Y, 2600.0 * ash::tower::Scale) * M - Eye).GetSafeNormal();
	SkyMat->SetVectorParameterValue(TEXT("Tower"), FLinearColor(ToTower));
	SkyMat->SetVectorParameterValue(TEXT("Spark"), Tower->GetSpark());
	const FVector HellEye = Hero ? Hero->GetActorLocation() : FVector::ZeroVector;
	const FLinearColor Haze = FMath::Lerp(FLinearColor(0.030f, 0.052f, 0.100f), FLinearColor(0.022f, 0.037f, 0.072f), Storm);
	Fog->SetFogInscatteringColor(FMath::Lerp(Haze + FLinearColor(0.17f, 0.020f, 0.022f) * F, Hell->AirColor(HellEye), Below));
	Fog->SetFogDensity(FMath::Lerp(FMath::Lerp(0.013f, 0.015f, Storm), 0.045f, Below));

	// It always rains a little, storms bring a downpour
	const float Rain = CVarWeather.GetValueOnGameThread() * FMath::Lerp(0.4f, 0.7f, Storm) * Open;
	for (UMaterialInstanceDynamic* Mat : {TerrainMat.Get(), WaterMat.Get()})
	{
		Mat->SetScalarParameterValue(TEXT("Moon"), 1.f - 0.75f * Storm);
		Mat->SetScalarParameterValue(TEXT("Flash"), F);
		Mat->SetScalarParameterValue(TEXT("Rain"), Rain);
	}
	if (PostMat)
	{
		// Rain as the player meets it: wind and falling speed minus the speed of the run
		RainDrift = FMath::VInterpTo(RainDrift, Hero->GetVelocity(), Dt, 6.f);
		// Only part of the speed counts: at full dash speed the axis of the rain would tip into view, as a round hole in the sky
		const FVector Lean = RainDrift.GetClampedToMaxSize2D(700.0);
		const FVector Past = Below > 0.5f ? FVector(35.0, -20.0, 170.0) - Lean * 0.4 // in hell the same streaks are embers that rise
			: FVector(330.0, 190.0, 0.0) * (0.6 + Storm) - FVector(0.0, 0.0, 2300.0) - FVector(Lean.X, Lean.Y, FMath::Clamp(RainDrift.Z, -400.0, 400.0));
		RainDrop = FMath::Fmod(RainDrop + static_cast<float>(Past.Size()) * Dt, 300.f * 2048.f);
		const float Gorge = Below > 0.f ? 0.f : AAshGorge::Inside(Core, Eye); // its mist lies on the river, far below the bridge
		const float Floor = Below > 0.f ? Hell->BloodZ(Eye) : Gorge > 0.02f ? GroundZ(Eye) : FMath::Max(GroundZ(Eye), ash::WaterZ * M);
		GorgeMist = FMath::FInterpTo(GorgeMist, Gorge, Dt, 1.5f);
		MistFloor = MistFloor == 0.f || FMath::Abs(Floor - MistFloor) > 6500.f ? Floor : FMath::FInterpTo(MistFloor, Floor, Dt, 1.5f);
		PostMat->SetVectorParameterValue(TEXT("Fall"), FLinearColor(-Past.GetSafeNormal()));
		PostMat->SetScalarParameterValue(TEXT("Drop"), RainDrop);
		PostMat->SetScalarParameterValue(TEXT("Rain"), Below > 0.5f ? 0.16f * Below : Rain);
		PostMat->SetScalarParameterValue(TEXT("Hell"), Below);
		PostMat->SetVectorParameterValue(TEXT("HellHaze"), Hell->AirColor(HellEye) * 5.5f);
		PostMat->SetScalarParameterValue(TEXT("Mist"), CVarWeather.GetValueOnGameThread() * FMath::Lerp(1.f, 1.15f, Storm) * (1.f + 0.9f * GorgeMist));
		PostMat->SetScalarParameterValue(TEXT("Lift"), CVarLift.GetValueOnGameThread() * FMath::Lerp(1.f, 1.4f, Storm));
		PostMat->SetScalarParameterValue(TEXT("Floor"), MistFloor);
		PostMat->SetScalarParameterValue(TEXT("Flash"), F);
	}
	const float Wet = FMath::Lerp(BaseWetness, 1.f, Storm);
	for (UMaterialInstanceDynamic* Mat : WetMats) { Mat->SetScalarParameterValue(TEXT("Wet"), Wet); }
	GrassMat->SetScalarParameterValue(TEXT("Wet"), Wet);
	GrassMat->SetScalarParameterValue(TEXT("Wind"), 0.85f + 0.9f * Storm);
	Rush = FMath::Max(FMath::FInterpTo(Rush, 0.f, Dt, 2.5f), FMath::Clamp((static_cast<float>(Hero->GetVelocity().Size2D()) - 1500.f) / 1500.f, 0.f, 1.f));
	GrassMat->SetScalarParameterValue(TEXT("Rush"), Rush);
	GrassMat->SetVectorParameterValue(TEXT("Player"), FLinearColor(Eye));
	WaterMat->SetScalarParameterValue(TEXT("Wind"), 0.3f + 0.7f * Storm);

	for (int32 I = Thunder.Num() - 1; I >= 0; --I)
	{
		Thunder[I] -= Dt;
		if (Thunder[I] <= 0.f) { Sfx(ash::ESfx::Thunder, 0.9f); Thunder.RemoveAt(I); }
	}
	const float Music = FMath::Clamp(CVarMusic.GetValueOnGameThread(), 0.f, 1.5f), Effects = CVarSound.GetValueOnGameThread() != 0 ? 1.f : 0.f;
	Synth->SetMix(Music, Effects, 0.2f + 0.8f * Storm);
	if (Music + Effects > 0.f && !Synth->IsPlaying()) { Synth->Start(); UE_LOG(LogTemp, Display, TEXT("[Ash] music started, volume %.2f"), Music); }
}

void AAshWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bBuilt) { return; }
	Clock += DeltaSeconds;
	MessageTime -= DeltaSeconds;

	AAshCharacter* Hero = Cast<AAshCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Hero) { return; }
	Hell->Update(DeltaSeconds, Hero);
	Dead->Update(DeltaSeconds, Hero->GetActorLocation(), Hell->GetDepth() > 0.5f);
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

	TickShots(DeltaSeconds, Hero);
	TickWallTest(Hero);
	TickBench(DeltaSeconds);

	const int32 Mode = FMath::Clamp(CVarQuality.GetValueOnGameThread(), 0, 2);
	if (Mode != ActiveMode && GEngine)
	{
		ActiveMode = Mode;
		TArray<FString> List;
		(FString(AshPixels) + AshModes[Mode].Commands).ParseIntoArray(List, TEXT(";"));
		for (const FString& Command : List) { GEngine->Exec(GetWorld(), *Command); }
	}

	// Render few lines and scale them up by a whole number, so that every pixel is an equal square
	FVector2D View(0.0, 0.0);
	if (GEngine && GEngine->GameViewport) { GEngine->GameViewport->GetViewportSize(View); }
	if (View.Y > 1.0)
	{
		static IConsoleVariable* const CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
		if (CVar)
		{
			const int32 Lines = CVarRenderLines.GetValueOnGameThread() > 0 ? CVarRenderLines.GetValueOnGameThread() : AshModes[Mode].Lines;
			const float Want = FMath::Clamp(100.f / FMath::Max(1, FMath::RoundToInt32(View.Y / Lines)), 8.f, 100.f);
			if (!FMath::IsNearlyEqual(CVar->GetFloat(), Want, 0.05f)) { CVar->Set(Want, ECVF_SetByCode); }
		}
	}
}

// Look check without a human: run the game with -AshShots, it saves views to Saved/Shots and quits.
void AAshWorld::TickShots(float Dt, AAshCharacter* Hero)
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("AshShots"));
	if (!bEnabled || !Hero->GetController()) { return; }

	// Four calm views around the spawn point, the first two again in a storm, then meadow, forest, empty arena, wraith,
	// the lake and a lightning strike over it
	constexpr int32 Count = 12;
	constexpr float Warmup = 12.f, Step = 4.f;
	const float T = Clock - Warmup;
	const int32 View = FMath::Clamp(FMath::FloorToInt32(T / Step), 0, Count - 1);
	static float StartYaw = Hero->GetControlRotation().Yaw;
	Hero->GetController()->SetControlRotation(FRotator(View == 1 ? -18.f : 0.f, StartYaw + (View % 4) * 90.f, 0.f));
	Storm = View == 4 || View == 5 || View == 11 ? 1.f : FMath::Min(Storm, 0.25f);
	static int32 Stage = 0;
	if (View >= 6)
	{
		const ash::FLandmark& Arena = ash::Arenas[0];
		const ash::FLandmark& Ruin = ash::Ruins[0];
		FVector2D At(-60.0, -200.0), Look(400.0, 0.0);
		if (View == 7)
		{
			static const FVector2D Wood = [this] {
				FVector2D Best(300.0, 0.0);
				float Most = -1.f;
				for (const ash::FProp& P : Core.Nature())
				{
					const float W = ash::Fbm(P.P.X / 170.f, P.P.Y / 170.f, static_cast<uint32>(Seed) + 4u, 3);
					if (P.bTree && W > Most && FMath::Abs(P.P.X) < 700.f && FMath::Abs(P.P.Y) < 700.f) { Most = W; Best = FVector2D(P.P.X + 4.0, P.P.Y + 4.0); }
				}
				return Best;
			}();
			At = Wood;
		}
		if (View == 8) { At = FVector2D(Arena.P.X - 48.0, Arena.P.Y); Look = FVector2D(Arena.P.X, Arena.P.Y); }
		if (View == 9) { Look = FVector2D(Ruin.P.X + 22.0 * FMath::Cos(Ruin.P.X), Ruin.P.Y + 22.0 * FMath::Sin(Ruin.P.X)); At = Look + FVector2D(9.0, 0.0); }
		if (View >= 10)
		{
			const FVector2D Lake(ash::LakeP.X, ash::LakeP.Y), Across = (FVector2D(ash::Peaks[0].P.X, ash::Peaks[0].P.Y) - Lake).GetSafeNormal();
			At = Lake - Across * (ash::LakeR - 2.0);
			Look = Lake;
			static bool bStruck = false;
			if (View == 11 && !bStruck && T - View * Step > Step - 1.2f)
			{
				bStruck = true;
				Strike(Hero->GetActorLocation(), static_cast<float>(FMath::Atan2(Across.Y, Across.X)) + 0.12f);
			}
		}
		if (Stage != View)
		{
			Stage = View;
			Hero->SetActorLocation(FVector(At.X * M, At.Y * M, Core.Height(At.X, At.Y) * M + 130.0), false, nullptr, ETeleportType::TeleportPhysics);
		}
		const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Look.Y - At.Y, Look.X - At.X));
		Hero->GetController()->SetControlRotation(FRotator(View == 8 || View == 9 ? 12.0 : -3.0, Yaw, 0.0));
	}
	if (T < 0.f) { return; }

	++ShotFrames;
	ShotTime += Dt;
	if (ShotIndex <= View && T - View * Step > Step - 1.f)
	{
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Shots/view%d.png"), View));
		FScreenshotRequest::RequestScreenshot(Path, true, false);
		UE_LOG(LogTemp, Display, TEXT("[Ash] shot %d, %.1f fps on average"), View, ShotFrames / FMath::Max(ShotTime, 0.001f));
		ShotIndex = View + 1;
		ShotFrames = 0;
		ShotTime = 0.f;
	}
	if (T > Count * Step + 1.f) { FPlatformMisc::RequestExit(false); }
}

// Cost of every effect in one run: -AshBench=<file>. Each line is "name|command;command", timed for a few seconds.
void AAshWorld::TickBench(float Dt)
{
	static TArray<FString> Lines;
	static bool bEnabled = [] {
		FString File;
		return FParse::Value(FCommandLine::Get(), TEXT("AshBench="), File) && FFileHelper::LoadFileToStringArray(Lines, *File);
	}();
	if (!bEnabled) { return; }

	constexpr float Warmup = 8.f, Settle = 1.5f, Measure = 2.5f;
	static int32 Line = -1, Frames = 0;
	static float Time = 0.f;
	static double Gpu = 0.0, Game = 0.0, Draw = 0.0;
	if (Clock < Warmup) { return; }
	const auto Begin = [this](int32 Index)
	{
		Line = Index; Time = 0.f; Frames = 0; Gpu = Game = Draw = 0.0;
		if (!Lines.IsValidIndex(Line)) { FPlatformMisc::RequestExit(false); bEnabled = false; return; }
		FString Name, Commands;
		if (!Lines[Line].Split(TEXT("|"), &Name, &Commands)) { return; }
		TArray<FString> List;
		Commands.ParseIntoArray(List, TEXT(";"));
		for (const FString& Command : List)
		{
			// "picture" saves what the lines before it have set up
			if (Command == TEXT("picture")) { FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Shots/bench%d.png"), Line)), false, false); }
			else { GEngine->Exec(GetWorld(), *Command); }
		}
	};
	if (Line < 0)
	{
		// -AshMeadow measures the heaviest place, tall grass to the horizon, instead of the spawn point
		AAshCharacter* Hero = Cast<AAshCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
		if (Hero && FParse::Param(FCommandLine::Get(), TEXT("AshMeadow")))
		{
			Hero->SetActorLocation(FVector(-60.0 * M, -200.0 * M, Core.Height(-60.f, -200.f) * M + 130.0), false, nullptr, ETeleportType::TeleportPhysics);
			if (Hero->GetController()) { Hero->GetController()->SetControlRotation(FRotator(-3.0, 23.5, 0.0)); }
		}
		// -AshBenchAt=x,y,yaw,pitch measures any place, metres
		FString Spot;
		TArray<FString> At;
		if (Hero && FParse::Value(FCommandLine::Get(), TEXT("AshBenchAt="), Spot, false) && Spot.ParseIntoArray(At, TEXT(",")) == 4)
		{
			const float X = FCString::Atof(*At[0]), Y = FCString::Atof(*At[1]);
			Hero->SetActorLocation(FVector(X * M, Y * M, Core.Height(X, Y) * M + 170.0), false, nullptr, ETeleportType::TeleportPhysics);
			if (Hero->GetController()) { Hero->GetController()->SetControlRotation(FRotator(FCString::Atof(*At[3]), FCString::Atof(*At[2]), 0.0)); }
		}
		Begin(0);
		return;
	}
	Time += Dt;
	if (Time < Settle) { return; }
	++Frames;
	Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
	Draw += FPlatformTime::ToMilliseconds(GRenderThreadTime);
	if (Time < Settle + Measure) { return; }
	UE_LOG(LogTemp, Display, TEXT("[Ash] bench %-28s %6.1f fps  gpu %5.1f  game %4.1f  draw %4.1f ms"), *Lines[Line].Left(Lines[Line].Find(TEXT("|"))),
		Frames / (Time - Settle), Gpu / Frames, Game / Frames, Draw / Frames);
	Begin(Line + 1);
}
