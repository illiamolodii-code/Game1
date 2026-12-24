#include "AshBishop.h"

#include "Async/ParallelFor.h"
#include "AshMeshBuilder.h"
#include "AshUtil.h"
#include "AshWorld.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Core/AshBishopCore.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "UObject/Package.h"

namespace
{
	using ash::bishop::EHand;
	using ash::bishop::EPiece;
	using ash::noble::EMat;
	constexpr int32 NumPieces = static_cast<int32>(EPiece::Num), NumHands = static_cast<int32>(EHand::Num);
	constexpr int32 HandSlot = ash::bishop::Kinds * NumPieces;

	FVector ToUnreal(const ash::noble::P3& P) { return FVector(P.X, P.Y, P.Z); }
	FTransform ToUnreal(const ash::noble::FFrame& F) // a mirrored frame becomes a negative scale
	{
		return FTransform(FMatrix(ToUnreal(F.X), ToUnreal(F.Y), ToUnreal(F.Z), ToUnreal(F.O)));
	}

	/** One mesh for all bishops of a kind, kept between play sessions. */
	struct FBishopCast
	{
		TWeakObjectPtr<UStaticMesh> Mesh; // rooted; weak only so that a stale pointer can never be used
		TArray<EMat> Slots;
	};
	FBishopCast BishopCasts[HandSlot + NumHands];

	/** Sculpts all kinds at once on the worker threads, for the first bishop. */
	void Prepare()
	{
		TArray<int32> Missing;
		for (int32 I = 0; I < HandSlot + NumHands; ++I) { if (I != 2 * NumPieces + static_cast<int32>(EPiece::Still) && !BishopCasts[I].Mesh.IsValid()) { Missing.Add(I); } }
		if (Missing.IsEmpty()) { return; }
		const double Start = FPlatformTime::Seconds();
		TArray<FAshMeshBuilder> Builders;
		Builders.SetNum(Missing.Num());
		ParallelFor(Missing.Num(), [&](int32 K)
		{
			const int32 I = Missing[K];
			const ash::noble::FMesh Shape = I >= HandSlot ? ash::bishop::BuildHandOf(static_cast<EHand>(I - HandSlot)) : ash::bishop::Build(I / NumPieces, static_cast<EPiece>(I % NumPieces));
			FAshMeshBuilder& Builder = Builders[K];
			BishopCasts[I].Slots.Reset();
			for (size_t V = 0; V < Shape.P.size(); ++V)
			{
				Builder.SetNormal(Builder.Vert(ToUnreal(Shape.P[V]), FVector2D::ZeroVector, FLinearColor(Shape.Ao[V], Shape.Tone[V], 1.f, 1.f)), ToUnreal(Shape.N[V]));
			}
			for (const ash::noble::FMesh::FTri& T : Shape.T) { Builder.Tri(T.V[0], T.V[1], T.V[2], BishopCasts[I].Slots.AddUnique(T.Mat)); }
		});
		const double Sculpted = FPlatformTime::Seconds();
		int32 Tris = 0;
		for (int32 K = 0; K < Missing.Num(); ++K)
		{
			FBishopCast& C = BishopCasts[Missing[K]];
			TArray<UMaterialInterface*> Blank; // every bishop brings his own materials
			Blank.SetNumZeroed(C.Slots.Num());
			UStaticMesh* Made = Builders[K].Finish(GetTransientPackage(), Blank, false);
			Made->AddToRoot();
			C.Mesh = Made;
			Tris += Builders[K].NumTris();
		}
		UE_LOG(LogTemp, Display, TEXT("[Ash] bishop: %d meshes, %d triangles, %.0f ms (sculpting %.0f)"), Missing.Num(), Tris, (FPlatformTime::Seconds() - Start) * 1000.0, (Sculpted - Start) * 1000.0);
	}
}

AAshBishop::AAshBishop()
{
	PrimaryActorTick.bCanEverTick = true;
	Feet = CreateDefaultSubobject<USceneComponent>(TEXT("Feet"));
	SetRootComponent(Feet);
}

void AAshBishop::Setup(int32 InKind)
{
	if (Kind != INDEX_NONE) { return; }
	Kind = FMath::Clamp(InKind, 0, ash::bishop::Kinds - 1);
	Clock = FMath::Frac(FMath::Abs(static_cast<float>(GetActorLocation().X + GetActorLocation().Y)) * 0.01f) * 40.f; // neighbours do not breathe together

	const ash::bishop::FHold Holds[2] = {ash::bishop::Hold(Kind, 1.f), ash::bishop::Hold(Kind, -1.f)};
	Prepare();

	// Vestments by kind: outer robe, linen, lining and embroidery, wood
	static const FLinearColor Cloth[ash::bishop::Kinds][4] = {
		{FLinearColor(0.205f, 0.185f, 0.140f), FLinearColor(0.110f, 0.098f, 0.080f), FLinearColor(0.070f, 0.008f, 0.011f), FLinearColor(0.045f, 0.030f, 0.024f)},
		{FLinearColor(0.066f, 0.008f, 0.011f), FLinearColor(0.190f, 0.165f, 0.120f), FLinearColor(0.045f, 0.007f, 0.010f), FLinearColor(0.040f, 0.029f, 0.026f)},
		{FLinearColor(0.052f, 0.016f, 0.070f), FLinearColor(0.190f, 0.172f, 0.135f), FLinearColor(0.065f, 0.010f, 0.030f), FLinearColor(0.045f, 0.030f, 0.024f)}};
	struct FPaint { const TCHAR* Name; FLinearColor Color; float Rough, Tile, Wet; };
	const auto PaintOf = [this](EMat Mat) -> FPaint
	{
		switch (Mat)
		{
		case ash::bishop::Robe: return {TEXT("M_Leather"), Cloth[Kind][0], 0.82f, 58.f, 0.1f};
		case ash::bishop::Linen: return {TEXT("M_Leather"), Cloth[Kind][1], 0.9f, 44.f, 0.1f};
		case ash::bishop::Band: return {TEXT("M_Leather"), Cloth[Kind][2], 0.8f, 40.f, 0.1f};
		case ash::bishop::Throne: return {TEXT("M_Bark"), Cloth[Kind][3], 0.7f, 90.f, 0.2f};
		case ash::bishop::Grime: return {TEXT("M_Bark"), FLinearColor(0.052f, 0.038f, 0.028f), 0.9f, 40.f, 0.3f};
		case ash::bishop::Thread: return {TEXT("M_Leather"), FLinearColor(0.008f, 0.006f, 0.006f), 0.9f, 30.f, 0.f};
		case EMat::Skin: return {TEXT("M_Leather"), Kind == 1 ? FLinearColor(0.31f, 0.28f, 0.20f) : FLinearColor(0.31f, 0.31f, 0.25f), 0.62f, 26.f, 0.1f};
		case EMat::Rot: return {TEXT("M_Leather"), FLinearColor(0.105f, 0.078f, 0.065f), 0.6f, 22.f, 0.25f};
		case EMat::Gold: return {TEXT("M_Rock"), FLinearColor(0.215f, 0.140f, 0.055f), 0.42f, 50.f, 0.1f};
		case EMat::Bone: return {TEXT("M_Rock"), FLinearColor(0.36f, 0.29f, 0.16f), 0.5f, 40.f, 0.1f};
		default: return {TEXT("M_Leather"), FLinearColor(0.005f, 0.004f, 0.005f), 0.95f, 30.f, 0.f};
		}
	};
	TMap<EMat, UMaterialInstanceDynamic*> Mats;
	const auto Add = [&](int32 Slot, const FTransform& At)
	{
		const FBishopCast& C = BishopCasts[Slot];
		UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this);
		Piece->SetMobility(EComponentMobility::Movable);
		Piece->SetStaticMesh(C.Mesh.Get());
		for (int32 S = 0; S < C.Slots.Num(); ++S)
		{
			UMaterialInstanceDynamic*& Made = Mats.FindOrAdd(C.Slots[S]);
			if (!Made)
			{
				const FPaint P = PaintOf(C.Slots[S]);
				Made = AshU::MakeMaterial(this, P.Name, P.Color);
				Made->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
				Made->SetVectorParameterValue(TEXT("LocalScale"), FLinearColor(1.f, 1.f, 1.f));
				Made->SetScalarParameterValue(TEXT("Rough"), P.Rough);
				Made->SetScalarParameterValue(TEXT("Tile"), P.Tile);
				Made->SetScalarParameterValue(TEXT("Wet"), P.Wet);
			}
			Piece->SetMaterial(S, Made);
		}
		Piece->SetupAttachment(Feet);
		Piece->SetRelativeTransform(At);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetCanEverAffectNavigation(false);
		Piece->RegisterComponent();
		return Piece;
	};
	Robe = Add(Kind * NumPieces + static_cast<int32>(EPiece::Body), FTransform::Identity);
	Head = Add(Kind * NumPieces + static_cast<int32>(EPiece::Head), FTransform(ToUnreal(ash::bishop::Neck(Kind))));
	if (Kind != 2) { Add(Kind * NumPieces + static_cast<int32>(EPiece::Still), FTransform::Identity); }
	for (int32 I = 0; I < 2; ++I)
	{
		HandAt[I] = ToUnreal(Holds[I].At);
		Hands[I] = Add(HandSlot + static_cast<int32>(Holds[I].Hand), HandAt[I]);
	}

	const auto Block = [this](UShapeComponent* Shape, const FVector& At)
	{
		Shape->SetupAttachment(Feet);
		Shape->SetRelativeLocation(At);
		Shape->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Shape->RegisterComponent();
		Blocks.Add(Shape);
	};
	if (Kind == 1) // the seat with him, and the high back
	{
		UBoxComponent* Seat = NewObject<UBoxComponent>(this);
		Seat->InitBoxExtent(FVector(68.f, 58.f, 92.f));
		Block(Seat, FVector(18.f, 0.f, 92.f));
		UBoxComponent* Back = NewObject<UBoxComponent>(this);
		Back->InitBoxExtent(FVector(8.f, 60.f, 135.f));
		Block(Back, FVector(-44.f, 0.f, 135.f));
	}
	else
	{
		UCapsuleComponent* Pole = NewObject<UCapsuleComponent>(this);
		const float Half = Kind == 0 ? 145.f : 165.f;
		Pole->InitCapsuleSize(Kind == 0 ? 48.f : 40.f, Half);
		Block(Pole, FVector(0.f, 0.f, Half));
	}
}

void AAshBishop::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Kind == INDEX_NONE) { return; }
	Clock += DeltaSeconds;
	if (Robe->WasRecentlyRendered(0.5f) || Head->WasRecentlyRendered(0.5f))
	{
		const float Breath = FMath::Sin(Clock * 0.7f), Sway = FMath::Sin(Clock * 0.31f + 1.f);
		const bool bAir = Kind == 2;
		const FVector Lift(0.0, 0.0, bAir ? 10.f * FMath::Sin(Clock * 0.55f) : 0.f);
		const FQuat Lean(bAir ? FRotator(1.6f * Sway, 2.5f * FMath::Sin(Clock * 0.19f), 1.2f * Breath) : FRotator(0.25f * Sway, 0.f, Kind == 0 ? 0.35f * Breath : 0.f));
		const auto Pose = [&](UStaticMeshComponent* Piece, const FTransform& Rest, const FRotator& Turn)
		{
			Piece->SetRelativeTransform(FTransform(Lean * FQuat(Turn) * Rest.GetRotation(), Lift + Lean.RotateVector(Rest.GetLocation()), Rest.GetScale3D()));
		};
		Pose(Robe, FTransform::Identity, FRotator::ZeroRotator);
		// The head nods lower and lower, then comes up with a jerk
		const float Nod = FMath::Fmod(Clock, 17.f), Drop = Nod < 15.8f ? -4.f * FMath::Square(Nod / 15.8f) : -4.f * FMath::Exp(-(Nod - 15.8f) * 9.f);
		Pose(Head, FTransform(ToUnreal(ash::bishop::Neck(Kind))), FRotator(Drop, 2.f * Sway, 1.f * Breath));
		const float Twitch = FMath::Fmod(Clock, 11.f) < 0.4f ? FMath::Sin(Clock * 31.f) : 0.f;
		for (int32 I = 0; I < 2; ++I)
		{
			const float Hand = Kind == 0 && I == 0 ? 0.f : 1.2f * FMath::Sin(Clock * 0.6f + I * 2.f) + 1.6f * Twitch * I; // the one on the crozier holds still
			Pose(Hands[I], HandAt[I], FRotator(Hand, 0.f, 0.f));
		}
	}
	if (bShoots) { TickShots(); }
}

// ------------------------------------------------------------------------------------------- pictures
void AAshBishop::Show(const AAshWorld& World)
{
	const FTransform Start = World.GetSpawnTransform();
	const FRotator Way(0.f, Start.Rotator().Yaw - 38.f, 0.f);
	for (int32 K = 0; K < ash::bishop::Kinds; ++K)
	{
		FVector At = Start.GetLocation() + Way.RotateVector(FVector(720.0, (K - 1) * 300.0, 0.0));
		At.Z = World.GroundZ(At);
		AAshBishop* Bishop = World.GetWorld()->SpawnActor<AAshBishop>(At, FRotator(0.f, Way.Yaw + 180.f, 0.f));
		Bishop->Setup(K);
		Bishop->bShoots = K == 1;
		Bishop->Tags.Add(*FString::Printf(TEXT("Show%d"), K));
		UPointLightComponent* Candle = NewObject<UPointLightComponent>(Bishop);
		Candle->SetMobility(EComponentMobility::Movable);
		Candle->SetupAttachment(Bishop->GetRootComponent());
		Candle->SetRelativeLocation(FVector(185.0, -95.0, 165.0));
		Candle->SetIntensityUnits(ELightUnits::Candelas);
		Candle->SetIntensity(28.f);
		Candle->SetLightColor(FLinearColor(1.f, 0.60f, 0.28f));
		Candle->SetAttenuationRadius(700.f);
		Candle->RegisterComponent();
	}
}

void AAshBishop::TickShots()
{
	ACharacter* Hero = UGameplayStatics::GetPlayerCharacter(this, 0);
	if (!Hero || !Hero->GetController()) { return; }
	static const struct { int32 Who; FVector Eye, Look; float Fov; } Views[] = {
		{1, {640, 0, 170}, {0, 0, 150}, 80.f}, {0, {410, -110, 170}, {5, 0, 145}, 76.f}, {1, {460, -170, 200}, {10, 0, 165}, 78.f}, {2, {430, -90, 120}, {0, 0, 185}, 84.f},
		{0, {128, -30, 214}, {28, 0, 218}, 62.f}, {1, {130, -34, 188}, {22, 0, 192}, 62.f}, {2, {135, -30, 244}, {20, 0, 262}, 62.f}, {1, {1200, 0, 165}, {0, 0, 150}, 102.f}};
	constexpr int32 Count = UE_ARRAY_COUNT(Views);
	constexpr float Warmup = 9.f, Step = 1.6f;
	static int32 Taken = 0;
	static const float Begin = Clock;
	const float T = Clock - Begin - Warmup;
	const int32 View = FMath::Clamp(FMath::FloorToInt32(T / Step), 0, Count - 1);
	const AActor* Who = nullptr;
	for (TActorIterator<AAshBishop> It(GetWorld()); It; ++It) { if (It->Kind == Views[View].Who && It->ActorHasTag(*FString::Printf(TEXT("Show%d"), It->Kind))) { Who = *It; } }
	if (!Who) { return; }
	FVector Eye = Who->GetActorTransform().TransformPosition(Views[View].Eye);
	const FVector Look = Who->GetActorTransform().TransformPosition(Views[View].Look);
	if (const AAshWorld* World = AAshWorld::Get(GetWorld())) { Eye.Z = FMath::Max(Eye.Z, World->GroundZ(Eye) + 100.0); }
	Hero->GetCharacterMovement()->DisableMovement();
	Hero->GetCharacterMovement()->StopMovementImmediately();
	Hero->SetActorLocation(Eye - FVector(0.0, 0.0, 70.0), false, nullptr, ETeleportType::TeleportPhysics); // the camera sits 70 cm above
	Hero->GetController()->SetControlRotation((Look - Eye).Rotation());
	if (IConsoleVariable* Fov = IConsoleManager::Get().FindConsoleVariable(TEXT("ash.FOV"))) { Fov->Set(Views[View].Fov); }
	if (T > 0.f && Taken <= View && T - View * Step > Step - 0.4f)
	{
		Taken = View + 1;
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Shots/bishop%d.png"), View)), true, false);
		UE_LOG(LogTemp, Display, TEXT("[Ash] bishop shot %d"), View);
	}
	if (T > Count * Step + 0.6f) { FPlatformMisc::RequestExit(false); }
}
