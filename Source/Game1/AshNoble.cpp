#include "AshNoble.h"

#include "AshMeshBuilder.h"
#include "AshUtil.h"
#include "AshWorld.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Core/AshNobleCore.h"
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
	using ash::noble::EMat;
	using ash::noble::EPart;
	constexpr int32 NumParts = static_cast<int32>(EPart::Num);
	constexpr float HalfHeight = 135.f;

	FVector ToUnreal(const ash::noble::P3& P) { return FVector(P.X, P.Y, P.Z); }

	/** One mesh for all noblemen, kept between play sessions. */
	struct FCast
	{
		TWeakObjectPtr<UStaticMesh> Mesh; // rooted; weak only so that a stale pointer can never be used
		TArray<EMat> Slots;
	};

	const FCast& Cast(EPart Part)
	{
		static FCast Casts[NumParts];
		FCast& C = Casts[static_cast<int32>(Part)];
		if (C.Mesh.IsValid()) { return C; }

		const ash::noble::FMesh Shape = ash::noble::Build(Part);
		FAshMeshBuilder Builder;
		C.Slots.Reset();
		for (size_t I = 0; I < Shape.P.size(); ++I)
		{
			Builder.SetNormal(Builder.Vert(ToUnreal(Shape.P[I]), FVector2D::ZeroVector, FLinearColor(Shape.Ao[I], Shape.Tone[I], 1.f, 1.f)), ToUnreal(Shape.N[I]));
		}
		for (const ash::noble::FMesh::FTri& T : Shape.T) { Builder.Tri(T.V[0], T.V[1], T.V[2], C.Slots.AddUnique(T.Mat)); }
		TArray<UMaterialInterface*> Blank; // every nobleman brings his own materials
		Blank.SetNumZeroed(C.Slots.Num());
		UStaticMesh* Made = Builder.Finish(GetTransientPackage(), Blank, false);
		Made->AddToRoot();
		C.Mesh = Made;
		UE_LOG(LogTemp, Display, TEXT("[Ash] noble part %d: %d triangles, %d slots"), static_cast<int32>(Part), Builder.NumTris(), C.Slots.Num());
		return C;
	}
}

AAshNoble::AAshNoble()
{
	PrimaryActorTick.bCanEverTick = true;
	Feet = CreateDefaultSubobject<USceneComponent>(TEXT("Feet"));
	SetRootComponent(Feet);
	Body = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body"));
	Body->SetupAttachment(Feet);
	Body->SetRelativeLocation(FVector(0.f, 0.f, HalfHeight));
	Body->InitCapsuleSize(48.f, HalfHeight);
	Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Candle = CreateDefaultSubobject<UPointLightComponent>(TEXT("Candle"));
	Candle->SetupAttachment(Feet);
	Candle->SetIntensityUnits(ELightUnits::Candelas);
	Candle->SetIntensity(0.f);
	Candle->SetLightColor(FLinearColor(1.f, 0.60f, 0.28f));
	Candle->SetAttenuationRadius(900.f);
	Candle->SetSourceRadius(4.f);
	Candle->SetMaxDrawDistance(6000.f);
	Candle->SetMaxDistanceFadeRange(1500.f);
}

void AAshNoble::BeginPlay()
{
	Super::BeginPlay();
	const double Start = FPlatformTime::Seconds();

	struct FPaint { const TCHAR* Name; FLinearColor Color; float Rough, Tile, Wet; };
	const auto PaintOf = [](EMat Mat) -> FPaint
	{
		switch (Mat)
		{
		case EMat::Skin: return {TEXT("M_Leather"), FLinearColor(0.31f, 0.31f, 0.25f), 0.62f, 26.f, 0.1f};
		case EMat::Rot: return {TEXT("M_Leather"), FLinearColor(0.092f, 0.072f, 0.070f), 0.6f, 22.f, 0.25f};
		case EMat::Dark: return {TEXT("M_Leather"), FLinearColor(0.006f, 0.005f, 0.006f), 0.9f, 30.f, 0.f};
		case EMat::Coat: return {TEXT("M_Leather"), FLinearColor(0.062f, 0.053f, 0.052f), 0.78f, 60.f, 0.2f};
		case EMat::Zhupan: return {TEXT("M_Leather"), FLinearColor(0.052f, 0.040f, 0.040f), 0.85f, 38.f, 0.1f};
		case EMat::Crimson: return {TEXT("M_Leather"), FLinearColor(0.125f, 0.015f, 0.018f), 0.85f, 48.f, 0.1f};
		case EMat::Boot: return {TEXT("M_Leather"), FLinearColor(0.035f, 0.027f, 0.022f), 0.5f, 34.f, 0.4f};
		case EMat::Gold: return {TEXT("M_Rock"), FLinearColor(0.36f, 0.235f, 0.085f), 0.42f, 50.f, 0.1f};
		case EMat::Fur: return {TEXT("M_Bark"), FLinearColor(0.080f, 0.088f, 0.105f), 0.95f, 34.f, 0.1f};
		case EMat::Hair: return {TEXT("M_Bark"), FLinearColor(0.013f, 0.012f, 0.014f), 0.6f, 20.f, 0.2f};
		case EMat::Bone: return {TEXT("M_Rock"), FLinearColor(0.30f, 0.24f, 0.13f), 0.5f, 40.f, 0.1f};
		case EMat::Wax: return {TEXT("M_Leather"), FLinearColor(0.62f, 0.54f, 0.38f), 0.5f, 40.f, 0.f};
		case EMat::Eye: return {TEXT("M_PixelGlow"), FLinearColor(0.35f, 0.62f, 1.f), 0.f, 0.f, 0.f};
		default: return {TEXT("M_PixelGlow"), FLinearColor(1.f, 0.55f, 0.16f), 0.f, 0.f, 0.f}; // flame
		}
	};
	UMaterialInstanceDynamic* Mats[static_cast<int32>(EMat::Num)] = {};
	const auto Material = [&](EMat Mat)
	{
		UMaterialInstanceDynamic*& Made = Mats[static_cast<int32>(Mat)];
		if (!Made)
		{
			const FPaint P = PaintOf(Mat);
			Made = AshU::MakeMaterial(this, P.Name, P.Color);
			if (Mat == EMat::Eye || Mat == EMat::Flame) { Made->SetScalarParameterValue(TEXT("Power"), Mat == EMat::Eye ? 0.7f : 9.f); }
			else
			{
				Made->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
				Made->SetVectorParameterValue(TEXT("LocalScale"), FLinearColor(1.f, 1.f, 1.f));
				Made->SetScalarParameterValue(TEXT("Rough"), P.Rough);
				Made->SetScalarParameterValue(TEXT("Tile"), P.Tile);
				Made->SetScalarParameterValue(TEXT("Wet"), P.Wet);
			}
		}
		return Made;
	};

	// The candles stand on their own piece of ground, a step in front of him and to his left
	FVector Stand(158.0, -62.0, 0.0);
	const FVector There = GetActorTransform().TransformPosition(Stand);
	if (const AAshWorld* World = AAshWorld::Get(GetWorld())) { Stand.Z = World->GroundZ(There) - GetActorLocation().Z; }

	for (int32 I = 0; I < NumParts; ++I)
	{
		const EPart Part = static_cast<EPart>(I);
		const FCast& C = Cast(Part);
		UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this);
		Piece->SetMobility(EComponentMobility::Movable);
		Piece->SetStaticMesh(C.Mesh.Get());
		for (int32 S = 0; S < C.Slots.Num(); ++S) { Piece->SetMaterial(S, Material(C.Slots[S])); }
		Piece->SetupAttachment(Feet);
		Piece->SetRelativeLocation(Part == EPart::Stand ? Stand : ToUnreal(ash::noble::Pivot(Part)));
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetCanEverAffectNavigation(false);
		Piece->SetCastShadow(Part != EPart::Stand); // the lamp must not sit in the shadow of its own stand
		Piece->RegisterComponent();
		Parts.Add(Piece);
	}
	Candle->SetRelativeLocation(Stand + FVector(0.0, 0.0, 176.0));
	UE_LOG(LogTemp, Display, TEXT("[Ash] noble made in %.0f ms"), (FPlatformTime::Seconds() - Start) * 1000.0);
}

void AAshNoble::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	if (Parts.Num() == NumParts)
	{
		// Hardly alive: a slow breath, a slower sway; now and then the fingers twitch
		const float Breath = FMath::Sin(Clock * 0.9f), Sway = FMath::Sin(Clock * 0.37f);
		const auto Twitch = [this](float Every, float Shift) { const float T = FMath::Fmod(Clock + Shift, Every); return T < 0.5f ? FMath::Sin(T * 2.f * UE_PI) * FMath::Sin(T * 27.f) : 0.f; };
		const FQuat Lean(FRotator(0.25f * Sway, 0.f, 0.45f * FMath::Sin(Clock * 0.29f + 1.f)));
		const auto Pose = [&](EPart Part, const FRotator& Turn, float Lift)
		{
			const FVector At = ToUnreal(ash::noble::Pivot(Part)) + FVector(0.0, 0.0, Lift);
			Parts[static_cast<int32>(Part)]->SetRelativeLocationAndRotation(Lean.RotateVector(At), Lean * FQuat(Turn));
		};
		Pose(EPart::Body, FRotator::ZeroRotator, 0.f);
		Parts[static_cast<int32>(EPart::Body)]->SetRelativeScale3D(FVector(1.0 + 0.006 * Breath, 1.0 + 0.004 * Breath, 1.0));
		Pose(EPart::Head, FRotator(0.8f * Breath, 0.f, 1.4f * FMath::Sin(Clock * 0.23f)), 0.25f * Breath);
		Pose(EPart::HandR, FRotator(1.2f * Sway + 3.f * Twitch(9.f, 2.f), 0.f, 0.f), 0.f);
		Pose(EPart::HandL, FRotator(1.5f * Breath + 3.5f * Twitch(13.f, 7.f), 0.f, 1.f * Sway), 0.f);
	}
	const float Flicker = 0.88f + 0.08f * FMath::Sin(Clock * 11.f) * FMath::Sin(Clock * 4.3f) + 0.05f * FMath::Sin(Clock * 23.f);
	Candle->SetIntensity(25.f * Flicker);
	TickShots(DeltaSeconds);
}

void AAshNoble::TickShots(float Dt)
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("AshNoble"));
	if (!bEnabled) { return; }
	ACharacter* Hero = UGameplayStatics::GetPlayerCharacter(this, 0);
	if (!Hero || !Hero->GetController()) { return; }

	// Eye and target measured from his feet, field of view. The last one is what the player sees at the start.
	static const struct { FVector Eye, Look; float Fov; } Views[] = {
		{{400, -40, 150}, {8, 0, 138}, 72.f}, {{300, 270, 165}, {8, 0, 138}, 72.f}, {{-400, 190, 185}, {-5, 0, 138}, 72.f},
		{{126, -32, 254}, {38, 0, 249}, 62.f}, {{150, -75, 185}, {58, -4, 155}, 66.f}, {{1200, 0, 165}, {0, 0, 150}, 102.f}, {{0, 0, 0}, {0, 0, 0}, 102.f}};
	constexpr int32 Count = UE_ARRAY_COUNT(Views);
	constexpr float Warmup = 10.f, Step = 2.5f;
	static int32 Taken = 0;
	static const FTransform Home = Hero->GetActorTransform();
	static const FRotator HomeView = Hero->GetControlRotation();
	const float T = Clock - Warmup;
	const int32 View = FMath::Clamp(FMath::FloorToInt32(T / Step), 0, Count - 1);
	FVector Eye = GetActorTransform().TransformPosition(Views[View].Eye);
	const FVector Look = GetActorTransform().TransformPosition(Views[View].Look);
	FRotator Turn = (Look - Eye).Rotation();
	if (View == 5) { if (const AAshWorld* World = AAshWorld::Get(GetWorld())) { Eye.Z = World->GroundZ(Eye) + 165.0; Turn = (Look - Eye).Rotation(); } }
	if (View == 6) { Eye = Home.GetLocation() + FVector(0.0, 0.0, 70.0); Turn = HomeView; }
	Hero->GetCharacterMovement()->DisableMovement();
	Hero->GetCharacterMovement()->StopMovementImmediately();
	Hero->SetActorLocation(Eye - FVector(0.0, 0.0, 70.0), false, nullptr, ETeleportType::TeleportPhysics); // the camera sits 70 cm above
	Hero->GetController()->SetControlRotation(Turn);
	if (IConsoleVariable* Fov = IConsoleManager::Get().FindConsoleVariable(TEXT("ash.FOV"))) { Fov->Set(Views[View].Fov); }
	if (T > 0.f && Taken <= View && T - View * Step > Step - 0.6f)
	{
		Taken = View + 1;
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Shots/noble%d.png"), View)), true, false);
		UE_LOG(LogTemp, Display, TEXT("[Ash] noble shot %d, %.1f ms a frame"), View, Dt * 1000.f);
	}
	if (T > Count * Step + 0.6f) { FPlatformMisc::RequestExit(false); }
}
