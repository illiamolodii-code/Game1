#include "AshCharacter.h"

#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "AshArms.h"
#include "AshCombat.h"
#include "AshFigureMeshes.h"
#include "AshUtil.h"
#include "AshWorld.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

static TAutoConsoleVariable<int32> CVarWeapons(TEXT("ash.Weapons"), 0, TEXT("1 = sword and crossbow, 0 = spells only"));
static TAutoConsoleVariable<float> CVarFov(TEXT("ash.FOV"), 102.f, TEXT("Horizontal field of view, degrees"));
static TAutoConsoleVariable<float> CVarMouseSpeed(TEXT("ash.MouseSpeed"), 1.f, TEXT("Mouse and trackpad look speed"));

namespace
{
	// Fast shooter movement: always at full speed, high double jump, heavy gravity, dashes. cm and seconds.
	// Every number must reach at least as far as ash::move, which the ruins are generated for.
	constexpr float Run = 1150.f;
	constexpr float GravityScale = 2.25f;
	constexpr float JumpSpeed = 830.f, AirJumpSpeed = 800.f;
	constexpr float DashSpeed = 5000.f, DashLength = 0.155f, DashRecharge = 0.9f;
	static_assert(Run >= ash::move::Sprint * 100.f && JumpSpeed >= ash::move::Jump * 100.f && AirJumpSpeed >= ash::move::AirJump * 100.f);
	const FLinearColor MagicBlue(0.35f, 0.65f, 1.f);
	// Where the weapons rest in front of the camera, cm: low and to the sides, the middle of the screen stays clear
	const FVector BowRest(58.f, -27.f, -29.f), BladeRest(60.f, 35.f, -30.f);
	// The right wrist in the space of the sword, and the elbow in front of the camera: the forearm always joins the two
	const FVector ArmWrist(-3.2f, 2.7f, -7.8f), ArmElbow(24.f, 43.f, -52.f);
	// The rune that lights the way sits above the shoulder, away from the steel; a spell throws the light out in front of the hands
	const FVector LightRest(-15.f, -25.f, 45.f), LightCast(120.f, -25.f, 10.f);
	constexpr float LightIdle = 7.f;
}

AAshCharacter::AAshCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	GetCapsuleComponent()->InitCapsuleSize(38.f, 92.f);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.f, 0.f, 70.f));
	Camera->bUsePawnControlRotation = false; // rotation is set in TickView, to add roll and shake
	Camera->SetFieldOfView(100.f);

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->GravityScale = GravityScale;
	Move->JumpZVelocity = JumpSpeed;
	Move->MaxWalkSpeed = Run;
	Move->AirControl = 1.f;
	Move->MaxAcceleration = 11000.f;
	Move->BrakingDecelerationWalking = 5000.f;
	Move->BrakingDecelerationFalling = 700.f; // speed from a dash or a slide lives on in the air for a moment
	Move->BrakingDecelerationFlying = 4000.f;
	Move->GroundFriction = 9.f;
	Move->MaxStepHeight = 55.f;
	Move->SetWalkableFloorAngle(50.f);
	Move->GetNavAgentPropertiesRef().bCanCrouch = true;
	Move->SetCrouchedHalfHeight(48.f);
	Move->MaxWalkSpeedCrouched = 1500.f;
}

void AAshCharacter::BeginPlay()
{
	Super::BeginPlay();
	Checkpoint = Start = GetActorLocation();

	// First-person hands: greatsword on the right, crossbow on the left, a rune that lights the way
	auto Joint = [this](const FVector& At)
	{
		USceneComponent* J = NewObject<USceneComponent>(this);
		J->SetMobility(EComponentMobility::Movable);
		J->SetupAttachment(Camera);
		J->SetRelativeLocation(At);
		J->RegisterComponent();
		return J;
	};
	auto Paint = [this](const TCHAR* Name, const FLinearColor& Color, float Rough, float Tile)
	{
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, Name, Color);
		Mat->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
		Mat->SetVectorParameterValue(TEXT("LocalScale"), FLinearColor(1.f, 1.f, 1.f));
		Mat->SetScalarParameterValue(TEXT("Rough"), Rough);
		Mat->SetScalarParameterValue(TEXT("Tile"), Tile);
		return Mat;
	};
	UMaterialInstanceDynamic* Steel = Paint(TEXT("M_Metal"), FLinearColor(0.46f, 0.46f, 0.47f), 0.34f, 32.f);
	UMaterialInstanceDynamic* Leather = Paint(TEXT("M_Leather"), FLinearColor(0.075f, 0.045f, 0.028f), 0.65f, 14.f);
	UMaterialInstanceDynamic* Wood = Paint(TEXT("M_Wood"), FLinearColor(0.13f, 0.075f, 0.04f), 0.55f, 36.f);
	UMaterialInstanceDynamic* Cord = Paint(TEXT("M_Leather"), FLinearColor(0.36f, 0.31f, 0.23f), 0.8f, 6.f);
	UMaterialInstanceDynamic* Rune = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), MagicBlue);
	Rune->SetScalarParameterValue(TEXT("Power"), 1.8f);
	auto Colour = [&](AshFigure::EMat Mat) -> UMaterialInterface*
	{
		switch (Mat)
		{
		case AshFigure::EMat::Leather: return Leather;
		case AshFigure::EMat::Wood: return Wood;
		case AshFigure::EMat::Cord: return Cord;
		case AshFigure::EMat::Glow: return Rune;
		default: return Steel;
		}
	};
	Bow = Joint(BowRest);
	AshFigure::Attach(this, Bow, AshFigure::EPart::Crossbow, FVector::ZeroVector, FVector::OneVector, false, Colour);
	Blade = Joint(BladeRest);
	AshFigure::Attach(this, Blade, AshFigure::EPart::Sword, FVector::ZeroVector, FVector::OneVector, false, Colour);
	SwordArm = AshFigure::Attach(this, Camera, AshFigure::EPart::SwordArm, FVector::ZeroVector, FVector::OneVector, false, Colour);
	if (!HasWeapons())
	{
		for (USceneComponent* Part : {Bow.Get(), Blade.Get(), static_cast<USceneComponent*>(SwordArm.Get())}) { Part->SetVisibility(false, true); }
		Arms = NewObject<UAshArms>(this);
		Arms->SetupAttachment(Camera);
		Arms->RegisterComponent();
		Arms->Build();
	}

	HandLight = NewObject<UPointLightComponent>(this);
	HandLight->SetMobility(EComponentMobility::Movable);
	HandLight->SetupAttachment(Camera);
	HandLight->SetRelativeLocation(LightRest);
	HandLight->SetIntensityUnits(ELightUnits::Candelas);
	HandLight->SetIntensity(LightIdle);
	HandLight->SetSourceRadius(6.f); // softens its highlight on the blade
	HandLight->SetCastShadows(false); // only while a spell flares, see TickView
	HandLight->SetLightColor(MagicBlue);
	HandLight->SetAttenuationRadius(2500.f);
	HandLight->RegisterComponent();
}

void AAshCharacter::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	// Take the mouse at once, without a first click in the window
	if (APlayerController* Player = Cast<APlayerController>(GetController()))
	{
		Player->SetInputMode(FInputModeGameOnly());
		Player->SetShowMouseCursor(false);
	}
	Input->BindAxis(TEXT("Forward"), this, &AAshCharacter::OnForward);
	Input->BindAxis(TEXT("Right"), this, &AAshCharacter::OnRight);
	Input->BindAxis(TEXT("Turn"), this, &AAshCharacter::OnTurn);
	Input->BindAxis(TEXT("Look"), this, &AAshCharacter::OnLook);
	Input->BindAxis(TEXT("TurnRate"), this, &AAshCharacter::OnTurnRate);
	Input->BindAxis(TEXT("LookRate"), this, &AAshCharacter::OnLookRate);
	Input->BindAction(TEXT("Jump"), IE_Pressed, this, &AAshCharacter::JumpPressed);
	Input->BindAction(TEXT("Slide"), IE_Pressed, this, &AAshCharacter::SlideOn);
	Input->BindAction(TEXT("Slide"), IE_Released, this, &AAshCharacter::SlideOff);
	Input->BindAction(TEXT("Grip"), IE_Pressed, this, &AAshCharacter::GripOn);
	Input->BindAction(TEXT("Grip"), IE_Released, this, &AAshCharacter::GripOff);
	Input->BindAction(TEXT("Shoot"), IE_Pressed, this, &AAshCharacter::ShootOn);
	Input->BindAction(TEXT("Shoot"), IE_Released, this, &AAshCharacter::ShootOff);
	Input->BindAction(TEXT("Dash"), IE_Pressed, this, &AAshCharacter::Dash);
	Input->BindAction(TEXT("Hook"), IE_Pressed, this, &AAshCharacter::HookPressed);
	Input->BindAction(TEXT("Hook"), IE_Released, this, &AAshCharacter::HookReleased);
	Input->BindAction(TEXT("Zap"), IE_Pressed, this, &AAshCharacter::Zap);
	Input->BindAction(TEXT("Fire"), IE_Pressed, this, &AAshCharacter::Fireball);
	Input->BindAction(TEXT("Centre"), IE_Pressed, this, &AAshCharacter::GoToCentre);
	Input->BindAction(TEXT("Sword"), IE_Pressed, this, &AAshCharacter::Sword);
}

void AAshCharacter::OnTurn(float V)
{
	static bool bSeen = false;
	if (V != 0.f && !bSeen) { bSeen = true; UE_LOG(LogTemp, Display, TEXT("[Ash] mouse movement arrives")); }
	AddControllerYawInput(V * CVarMouseSpeed.GetValueOnGameThread());
}
void AAshCharacter::OnLook(float V) { AddControllerPitchInput(V * CVarMouseSpeed.GetValueOnGameThread()); }
void AAshCharacter::OnTurnRate(float V) { AddControllerYawInput(V * 70.f * GetWorld()->GetDeltaSeconds()); }
void AAshCharacter::OnLookRate(float V) { AddControllerPitchInput(-V * 55.f * GetWorld()->GetDeltaSeconds()); }

AAshWorld* AAshCharacter::Ash() const { return AAshWorld::Get(GetWorld()); }

bool AAshCharacter::Trace(FHitResult& Out, const FVector& From, const FVector& To) const
{
	FCollisionQueryParams Params(FName(TEXT("Ash")), false, this);
	return GetWorld()->LineTraceSingleByChannel(Out, From, To, ECC_Visibility, Params);
}

// Movement check without a human: -AshMove runs, jumps and dashes on flat ground, writes the numbers to the log and quits.
void AAshCharacter::TickMoveTest()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("AshMove"));
	if (!bEnabled || !GetController()) { return; }
	static int32 Step = -1;
	static float Next = 3.f, Top = 0.f;
	static double Base = 0.0;
	static FVector From;
	const float Now = GetWorld()->GetTimeSeconds();
	const FVector Here = GetActorLocation();
	if (Step < 0) { GetController()->SetControlRotation(FRotator(0.f, 50.f, 0.f)); } // along the road, past the maw of hell
	Top = FMath::Max(Top, static_cast<float>(Here.Z - Base));
	InForward = Step >= 0 && Step < 7 ? 1.f : 0.f;
	if (Step == 3 && AirJumps > 0 && GetVelocity().Z < 0.0) { JumpPressed(); }
	static bool bPicture = false;
	if (Step == 8 && !bPicture && DashTime > 0.f && DashTime < 0.08f) // what a dash looks like
	{
		bPicture = true;
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Shots/dash.png")), true, false);
	}
	if (Now < Next) { return; }
	const auto Log = [](const TCHAR* Name, double Value) { UE_LOG(LogTemp, Display, TEXT("[Ash] move %s %.2f"), Name, Value); };
	const double Went = FVector::Dist2D(Here, From) / 100.0;
	switch (Step)
	{
	case 0: Log(TEXT("run speed m/s"), GetVelocity().Size2D() / 100.0); break;
	case 1: Log(TEXT("jump height m"), Top / 100.0); break;
	case 3: Log(TEXT("triple jump height m"), Top / 100.0); Log(TEXT("triple jump length m"), Went); break;
	case 4: Log(TEXT("dash m"), Went); Dash(); Log(TEXT("second dash refused"), DashTime <= 0.f); break;
	case 7: Log(TEXT("speed 0.4 s after release"), GetVelocity().Size2D() / 100.0); Log(TEXT("dashes after rest"), Dashes); Dash(); break;
	case 8: FPlatformMisc::RequestExit(false); break;
	default: break;
	}
	++Step;
	static const float Wait[9] = {1.f, 0.75f, 0.5f, 2.2f, 0.2f, 0.2f, 2.f, 0.4f, 1.5f};
	Next = Now + Wait[FMath::Min(Step, 8)];
	From = Here; Base = Here.Z; Top = 0.f;
	if (Step == 1 || Step == 3) { JumpPressed(); }
	if (Step == 4) { Dash(); }
}

// ------------------------------------------------------------------------------------------- movement
void AAshCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	HurtFlash = FMath::Max(0.f, HurtFlash - Dt * 2.f);
	HitMark = FMath::Max(0.f, HitMark - Dt * 5.f);
	if (IsDead())
	{
		DeadTime += Dt;
		TickView(Dt);
		if (DeadTime > 2.8f) { Respawn(); }
		return;
	}
	for (float* Timer : {&GripWait, &ShootWait, &Coyote, &JumpWish, &KickLock}) { *Timer -= Dt; }
	if (DashTime <= 0.f) { Dashes = FMath::Min(static_cast<float>(MaxDashes), Dashes + Dt / DashRecharge); }
	TickSafety(Dt);
	TickMoveTest();
	TickParkourTest(Dt);
	TickBridgeTest(Dt);
	TickHook(Dt);
	SwordTime += Dt;
	Mana = FMath::Min(100.f, Mana + 11.f * Dt);
	if (State == EState::Free && !GetCharacterMovement()->IsFalling()) { Stamina = FMath::Min(MaxStamina, Stamina + 30.f * Dt); }

	switch (State)
	{
	case EState::Free: TickFree(Dt); break;
	case EState::WallRun: TickWallRun(Dt); break;
	case EState::Grip: TickGrip(Dt); break;
	case EState::Mantle: TickMantle(Dt); break;
	case EState::Hook: TickSwing(Dt); break;
	}
	if (bShoot && ShootWait <= 0.f && State != EState::Grip) { Shoot(); }
	TickView(Dt);
}

// Whoever slips through a crack in the world is put back where they last stood, instead of falling for ever
void AAshCharacter::TickSafety(float Dt)
{
	const AAshWorld* World = AAshWorld::Get(GetWorld());
	if (!World) { return; }
	SafeWait -= Dt;
	const FVector Here = GetActorLocation();
	if (World->IsLost(Here))
	{
		const FVector Back = SafeSpots[1].IsZero() ? World->GetSpawnTransform().GetLocation() : SafeSpots[1];
		UE_LOG(LogTemp, Display, TEXT("[Ash] fell out of the world at %s m, put back"), *(Here / 100.0).ToCompactString());
		TeleportTo(Back + FVector(0.0, 0.0, 20.0), GetActorRotation(), false, true);
		Leave(FVector::ZeroVector);
		SafeSpots[0] = SafeSpots[1]; // the newer spot may be the crack itself
	}
	else if (SafeWait <= 0.f && State == EState::Free && GetCharacterMovement()->IsMovingOnGround())
	{
		SafeSpots[1] = SafeSpots[0].IsZero() ? Here : SafeSpots[0];
		SafeSpots[0] = Here;
		SafeWait = 1.f;
	}
}

void AAshCharacter::TickFree(float Dt)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	const bool bAir = Move->IsFalling();
	if (DashTime > 0.f)
	{
		DashTime -= Dt;
		if (DashTime <= 0.f) { EndDash(); return; }
		// A straight burst: full speed, no gravity, no steering
		Move->MaxWalkSpeed = DashSpeed;
		Move->GravityScale = 0.f;
		Move->Velocity = bAir ? DashDir * DashSpeed : FVector(DashDir.X * DashSpeed, DashDir.Y * DashSpeed, Move->Velocity.Z);
		AddMovementInput(DashDir);
		return;
	}
	if (!bAir)
	{
		Coyote = 0.12f;
		if (JumpWish > 0.f) { JumpPressed(); return; } // pressed just before touching the ground
		if (bSlideWish) { SlideOn(); }                // held since the air
	}
	if (SlideTime > 0.f)
	{
		SlideTime -= Dt;
		if (SlideTime <= 0.f || Move->Velocity.Size2D() < 350.0) { SlideOff(); }
	}
	else
	{
		Move->MaxWalkSpeed = Run;
		const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
		const float Steer = bAir && KickLock > 0.f ? 0.12f : 1.f; // a kick off a wall must carry away from it first
		AddMovementInput(Yaw.RotateVector(FVector::ForwardVector), InForward * Steer);
		AddMovementInput(Yaw.RotateVector(FVector::RightVector), InRight * Steer);
	}
	if (bGrip && GripWait <= 0.f && Stamina > 5.f && TryGrip()) { return; }
	if (!bAir && TryVault()) { return; }
	if (bAir && InForward > 0.1f && Move->Velocity.Z < 350.0 && TryMantle()) { return; }
	if (bAir && InForward > 0.1f && Move->Velocity.Z < 250.0 && TryLedge()) { return; }
	if (bAir && InForward > 0.1f) { TryWallRun(); }
}

void AAshCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	AirJumps = MaxAirJumps;
	LastWall = FVector::ZeroVector;
	const float Fall = static_cast<float>(-GetCharacterMovement()->Velocity.Z);
	Kick = FMath::Clamp((Fall - 700.f) / 300.f, 0.f, 6.f); // ordinary hops do not shake the view
	// Long drops hurt, sliding out of the landing cancels it
	if (Fall > 4000.f && SlideTime <= 0.f) { Hurt((Fall - 4000.f) * 0.04f, FVector::ZeroVector); }
}

void AAshCharacter::JumpPressed()
{
	if (IsDead() || State == EState::Mantle) { return; }
	UCharacterMovementComponent* Move = GetCharacterMovement();
	JumpWish = 0.f;
	if (DashTime > 0.f) { EndDash(); }
	if (State == EState::WallRun)
	{
		const FVector Out = Move->Velocity.GetSafeNormal2D() * Run * 0.95 + WallNormal * 750.0 + FVector(0.0, 0.0, JumpSpeed);
		AirJumps = MaxAirJumps;
		KickLock = 0.16f;
		Leave(Out);
	}
	else if (State == EState::Hook)
	{
		const FVector V = Move->Velocity;
		HookReleased();
		Move->Velocity = FVector(V.X, V.Y, FMath::Max(V.Z, 0.0) + JumpSpeed * 0.75);
	}
	else if (State == EState::Grip)
	{
		Stamina -= 12.f;
		GripWait = 0.35f;
		const FVector N = Hold.IsValid() ? Hold->GetComponentTransform().TransformVectorNoScale(HoldNormal) : FVector::ZeroVector;
		// Forward held: leap up along the surface; otherwise push away from it
		Leave(InForward > 0.1f ? N * 90.0 + FVector(0.0, 0.0, 900.0) : N * 700.0 + FVector(0.0, 0.0, 500.0));
	}
	else if (!Move->IsFalling() || Coyote > 0.f)
	{
		SlideOff();
		Leap(JumpSpeed);
	}
	else if (WallKick()) {}
	else if (AirJumps > 0)
	{
		--AirJumps;
		Leap(AirJumpSpeed);
	}
	else { JumpWish = 0.14f; return; }
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Jump); }
}

// In the air next to a wall: push off it with the feet. Two walls close together can be climbed this way
bool AAshCharacter::WallKick()
{
	const FVector Here = GetActorLocation();
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	FHitResult Hit, Best;
	Best.Distance = 1000.f;
	for (int32 I = 0; I < 8; ++I)
	{
		const FVector Dir = Yaw.RotateVector(FRotator(0.f, 45.f * I, 0.f).Vector());
		if (Trace(Hit, Here, Here + Dir * 100.0) && FMath::Abs(Hit.ImpactNormal.Z) < 0.3 && Hit.Distance < Best.Distance && FVector::DotProduct(Hit.ImpactNormal, LastWall) < 0.7) { Best = Hit; }
	}
	if (Best.Distance > 999.f) { return false; }
	const FVector N = Best.ImpactNormal.GetSafeNormal2D();
	LastWall = N;
	KickLock = 0.2f;
	FVector V = GetCharacterMovement()->Velocity;
	V -= N * FVector::DotProduct(V, N);
	Leave(FVector(V.X, V.Y, 0.0) + N * 820.0 + FVector(0.0, 0.0, JumpSpeed));
	return true;
}

void AAshCharacter::Leap(float Speed)
{
	Coyote = 0.f;
	// In the air the held keys turn the flight at once, like a second take-off
	const FVector Wish = FRotator(0.f, GetControlRotation().Yaw, 0.f).RotateVector(FVector(InForward, InRight, 0.f)).GetSafeNormal();
	const FVector Now = GetVelocity();
	FVector Go(Now.X, Now.Y, 0.0);
	if (GetCharacterMovement()->IsFalling() && !Wish.IsNearlyZero()) { Go = Wish * FMath::Max(Go.Size(), static_cast<double>(Run)); }
	LaunchCharacter(FVector(Go.X, Go.Y, Speed), true, true);
}

void AAshCharacter::SlideOn()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	bSlideWish = State == EState::Free && Move->IsFalling();
	if (State != EState::Free || Move->IsFalling() || Move->Velocity.Size2D() < 500.0) { return; }
	SlideTime = 1.1f;
	Crouch();
	Move->GroundFriction = 0.4f;
	Move->BrakingDecelerationWalking = 300.f;
	Move->Velocity = Move->Velocity.GetSafeNormal2D() * 1900.0;
}

void AAshCharacter::SlideOff()
{
	bSlideWish = false;
	if (SlideTime <= 0.f && !bIsCrouched) { return; }
	SlideTime = 0.f;
	UnCrouch();
	GetCharacterMovement()->GroundFriction = 9.f;
	GetCharacterMovement()->BrakingDecelerationWalking = 5000.f;
}

void AAshCharacter::Dash()
{
	if (IsDead() || State != EState::Free || DashTime > 0.f || Dashes < 1.f) { return; }
	Dashes -= 1.f;
	SlideOff();
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	FVector Dir = Yaw.RotateVector(FVector(InForward, InRight, 0.f)).GetSafeNormal();
	if (Dir.IsNearlyZero()) { Dir = Yaw.Vector(); }
	DashDir = Dir;
	DashTime = DashLength;
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Sword, 0.5f); }
}

void AAshCharacter::EndDash()
{
	DashTime = 0.f;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = Run;
	Move->GravityScale = GravityScale;
	Move->Velocity = FVector(DashDir.X * Run * 1.15, DashDir.Y * Run * 1.15, 0.0);
}

void AAshCharacter::Leave(const FVector& NewVelocity)
{
	State = EState::Free;
	DashTime = 0.f;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = Run;
	Move->GravityScale = GravityScale;
	Move->BrakingDecelerationFalling = 700.f;
	Move->SetMovementMode(MOVE_Falling);
	Move->Velocity = NewVelocity;
}

bool AAshCharacter::TryWallRun()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (KickLock > 0.f || Move->Velocity.Size2D() < 550.0 || Move->Velocity.Z > 500.0) { return false; }
	const FVector Side = FRotator(0.f, GetControlRotation().Yaw, 0.f).RotateVector(FVector::RightVector);
	for (const double S : {1.0, -1.0})
	{
		FHitResult Hit;
		if (Trace(Hit, GetActorLocation(), GetActorLocation() + Side * S * 125.0) && FMath::Abs(Hit.ImpactNormal.Z) < 0.25 && FVector::DotProduct(Hit.ImpactNormal, LastWall) < 0.7)
		{
			WallNormal = Hit.ImpactNormal;
			WallTime = 0.f;
			LastWall = WallNormal;
			State = EState::WallRun;
			Move->Velocity.Z = FMath::Max(Move->Velocity.Z, 160.0);
			return true;
		}
	}
	return false;
}

void AAshCharacter::TickWallRun(float Dt)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	WallTime += Dt;
	FHitResult Hit;
	const bool bWall = Trace(Hit, GetActorLocation(), GetActorLocation() - WallNormal * 150.0) && FMath::Abs(Hit.ImpactNormal.Z) < 0.35;
	if (!Move->IsFalling() || !bWall || InForward < 0.1f || WallTime > 2.0f)
	{
		State = EState::Free;
		Move->GravityScale = GravityScale;
		return;
	}
	WallNormal = LastWall = Hit.ImpactNormal;
	FVector Along = FVector::CrossProduct(WallNormal, FVector::UpVector);
	if (FVector::DotProduct(Along, GetActorForwardVector()) < 0.0) { Along *= -1.0; }
	Move->GravityScale = GravityScale * (0.06f + 0.3f * WallTime); // the longer, the heavier
	const double Fall = Move->Velocity.Z;
	Move->Velocity = Along * Run * 1.05 - WallNormal * 60.0;
	Move->Velocity.Z = Fall;
	if (bGrip && Stamina > 5.f) { TryGrip(); }
}

bool AAshCharacter::TryGrip()
{
	const FVector From = GetActorLocation() + FVector(0.0, 0.0, 30.0);
	FHitResult Hit;
	const FVector Look = GetControlRotation().Vector();
	const FVector Flat = FRotator(0.f, GetControlRotation().Yaw, 0.f).Vector();
	if (!Trace(Hit, From, From + Look * 150.0) && !Trace(Hit, From, From + Flat * 150.0)) { return false; }
	if (!Hit.GetComponent() || Hit.ImpactNormal.Z > 0.64) { return false; } // walkable: just stand on it
	SlideOff();
	Hold = Hit.GetComponent();
	const FTransform T = Hold->GetComponentTransform();
	HoldPoint = T.InverseTransformPosition(Hit.ImpactPoint);
	HoldNormal = T.InverseTransformVectorNoScale(Hit.ImpactNormal);
	State = EState::Grip;
	AirJumps = MaxAirJumps;
	LastWall = FVector::ZeroVector;
	GetCharacterMovement()->GravityScale = GravityScale;
	GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	GetCharacterMovement()->Velocity = FVector::ZeroVector;
	return true;
}

void AAshCharacter::TickGrip(float Dt)
{
	if (!bGrip || Stamina <= 0.f || !Hold.IsValid())
	{
		if (Stamina <= 0.f) { GripWait = 1.2f; }
		Leave(FVector::ZeroVector);
		return;
	}
	FTransform T = Hold->GetComponentTransform();
	FVector P = T.TransformPosition(HoldPoint);
	FVector N = T.TransformVectorNoScale(HoldNormal).GetSafeNormal();

	const FVector Up = FVector::VectorPlaneProject(FVector::UpVector, N).GetSafeNormal();
	const FVector Right = FVector::CrossProduct(N, Up); // screen right when facing the wall
	FVector Step = Up * InForward + Right * InRight;
	const bool bMoving = Step.SizeSquared() > 0.01;
	Stamina -= (bMoving ? 8.f : 3.5f) * Dt;
	if (bMoving) { ClimbClock += Dt * 9.f; }

	if (bMoving)
	{
		Step = Step.GetClampedToMaxSize(1.0) * 340.0 * Dt;
		FHitResult Hit;
		const FVector Q = P + Step;
		// Straight at the surface, then an obstacle in the way, then around an outer corner
		bool bFound = Trace(Hit, P + N * 45.0, Q + Step.GetSafeNormal() * 35.0 + N * 45.0) && Hit.ImpactNormal.Z < 0.64;
		if (!bFound) { bFound = Trace(Hit, Q + N * 60.0, Q - N * 70.0) && Hit.ImpactNormal.Z < 0.64; }
		if (!bFound && InForward < 0.5f) { const FVector Over = Q + Step.GetSafeNormal() * 45.0 - N * 35.0; bFound = Trace(Hit, Over, Over - Step.GetSafeNormal() * 90.0) && Hit.ImpactNormal.Z < 0.64; }
		if (bFound && Hit.GetComponent())
		{
			Hold = Hit.GetComponent();
			P = Hit.ImpactPoint;
			N = Hit.ImpactNormal;
			T = Hold->GetComponentTransform();
			HoldPoint = T.InverseTransformPosition(P);
			HoldNormal = T.InverseTransformVectorNoScale(N);
		}
		else if (InForward > 0.1f && TryMantle()) { return; }
	}
	GetCharacterMovement()->Velocity = FVector::ZeroVector;
	SetActorLocation(P + N * 48.0 - FVector(0.0, 0.0, 30.0), false, nullptr, ETeleportType::TeleportPhysics);
}

bool AAshCharacter::TryMantle()
{
	const FVector Feet = GetActorLocation() - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	FVector Fwd = FRotator(0.f, GetControlRotation().Yaw, 0.f).Vector();
	if (State == EState::Grip && Hold.IsValid())
	{
		Fwd = (Hold->GetComponentTransform().TransformVectorNoScale(HoldNormal) * -1.0).GetSafeNormal2D();
	}
	FHitResult Wall, Top;
	bool bWall = false;
	for (const double Z : {150.0, 90.0, 45.0}) { bWall = bWall || (Trace(Wall, Feet + FVector(0.0, 0.0, Z), Feet + FVector(0.0, 0.0, Z) + Fwd * 105.0) && Wall.ImpactNormal.Z < 0.5); }
	if (!bWall && State != EState::Grip) { return false; }

	const FVector Reach = Feet + Fwd * 95.0 + FVector(0.0, 0.0, ash::move::Mantle * 100.0 + 40.0);
	if (!Trace(Top, Reach, Reach - FVector(0.0, 0.0, ash::move::Mantle * 100.0))) { return false; }
	FVector Edge = bWall ? Wall.ImpactPoint : Top.ImpactPoint - Fwd * 30.0;
	Edge.Z = Top.ImpactPoint.Z;
	return Haul(Top, Edge, Fwd, 0.24f, false);
}

// An edge that is just out of reach of a mantle: the hands catch it and pull the body up
bool AAshCharacter::TryLedge()
{
	const FVector Feet = GetActorLocation() - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Fwd = FRotator(0.f, GetControlRotation().Yaw, 0.f).Vector();
	FHitResult Wall, Top;
	const FVector Chest = Feet + FVector(0.0, 0.0, 185.0);
	if (!Trace(Wall, Chest, Chest + Fwd * 110.0) || Wall.ImpactNormal.Z > 0.5 || FVector::DotProduct(Wall.ImpactNormal, Fwd) > -0.4) { return false; }
	const FVector In = -Wall.ImpactNormal.GetSafeNormal2D();
	const FVector Reach = FVector(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, Feet.Z + 315.0) + In * 40.0;
	if (!Trace(Top, Reach, Reach - FVector(0.0, 0.0, 130.0))) { return false; }
	return Haul(Top, FVector(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, Top.ImpactPoint.Z), In, 0.5f, false);
}

// A low obstacle in the way of a runner: one hand on it and over, at full speed
bool AAshCharacter::TryVault()
{
	const FVector V = GetVelocity();
	const double Speed = V.Size2D();
	const FVector Dir = V.GetSafeNormal2D();
	const FVector Wish = FRotator(0.f, GetControlRotation().Yaw, 0.f).RotateVector(FVector(InForward, InRight, 0.f)).GetSafeNormal();
	if (Speed < 550.0 || FVector::DotProduct(Dir, Wish) < 0.6) { return false; }
	const FVector Feet = GetActorLocation() - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	FHitResult Wall, Top;
	const FVector Knee = Feet + FVector(0.0, 0.0, 60.0);
	if (!Trace(Wall, Knee, Knee + Dir * (60.0 + Speed * 0.075)) || Wall.ImpactNormal.Z > 0.4 || FVector::DotProduct(Wall.ImpactNormal, Dir) > -0.5) { return false; }
	const FVector Above = FVector(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, Feet.Z + 175.0) + Dir * 22.0;
	if (!Trace(Top, Above, Above - FVector(0.0, 0.0, 120.0)) || Top.ImpactPoint.Z - Feet.Z > 145.0) { return false; }
	ExitSpeed = FMath::Max(Speed, static_cast<double>(Run));
	const float Long = FMath::Clamp(static_cast<float>((FVector::Dist2D(GetActorLocation(), Wall.ImpactPoint) + 45.0) / ExitSpeed), 0.13f, 0.24f);
	return Haul(Top, FVector(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, Top.ImpactPoint.Z), Dir, Long, true);
}

/** Moves the body onto the place that was found, if there is room for it. */
bool AAshCharacter::Haul(const FHitResult& Top, const FVector& Edge, const FVector& Dir, float Long, bool bInVault)
{
	if (Top.bStartPenetrating || Top.ImpactNormal.Z < 0.64 || !Top.GetComponent()) { return false; }
	const FVector Target = Top.ImpactPoint + FVector(0.0, 0.0, 92.0 + 4.0); // full height even when sliding
	FCollisionQueryParams Params(FName(TEXT("Mantle")), false, this);
	if (GetWorld()->OverlapBlockingTestByChannel(Target + FVector(0.0, 0.0, 10.0), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(32.f, 82.f), Params)) { return false; }

	SlideOff();
	if (!bInVault) { ExitSpeed = 450.f; }
	bVault = bInVault;
	MantleLong = Long;
	MantleDir = Dir;
	Hold = Top.GetComponent();
	const FTransform T = Hold->GetComponentTransform();
	HoldPoint = T.InverseTransformPosition(Target);
	MantleFrom = T.InverseTransformPosition(GetActorLocation());
	EdgePoint = T.InverseTransformPosition(Edge);
	MantleTime = 0.f;
	State = EState::Mantle;
	GetCharacterMovement()->GravityScale = GravityScale;
	GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	return true;
}

void AAshCharacter::TickMantle(float Dt)
{
	if (!Hold.IsValid()) { Leave(FVector::ZeroVector); return; }
	MantleTime += Dt / MantleLong;
	const FTransform T = Hold->GetComponentTransform();
	const FVector A = T.TransformPosition(MantleFrom), B = T.TransformPosition(HoldPoint);
	const float K = FMath::Clamp(MantleTime, 0.f, 1.f);
	FVector P = FMath::Lerp(A, B, static_cast<double>(bVault ? K : K * K));       // up first, forward last; a vault never slows down
	P.Z = FMath::Lerp(A.Z, B.Z, static_cast<double>(FMath::Sin(FMath::Min(1.f, bVault ? K * 1.5f : K) * UE_HALF_PI)));
	GetCharacterMovement()->Velocity = FVector::ZeroVector;
	SetActorLocation(P, false, nullptr, ETeleportType::TeleportPhysics);
	if (MantleTime >= 1.f)
	{
		AirJumps = MaxAirJumps;
		LastWall = FVector::ZeroVector;
		Leave((bVault ? MantleDir : (B - A).GetSafeNormal2D()) * ExitSpeed);
	}
}

// ------------------------------------------------------------------------------------------- combat
FVector AAshCharacter::Muzzle() const { return Camera->GetComponentLocation() + Camera->GetForwardVector() * 70.0 + Camera->GetRightVector() * (Arms ? 15.0 : -18.0) - Camera->GetUpVector() * 14.0; }

bool AAshCharacter::HasWeapons() { return CVarWeapons.GetValueOnGameThread() != 0; }

void AAshCharacter::ShootOn()
{
	if (HasWeapons()) { bShoot = true; }
	else { Zap(); } // empty hands: the main button casts lightning
}

void AAshCharacter::Shoot()
{
	ShootWait = 0.24f;
	Kick = 1.6f;
	LightKick = 30.f;
	FHitResult Hit;
	const FVector Eye = Camera->GetComponentLocation(), Far = Eye + Camera->GetForwardVector() * 30000.0;
	const FVector Aim = Trace(Hit, Eye, Far) ? Hit.ImpactPoint : Far;
	AAshProjectile::Launch(this, EAshShot::Quarrel, Muzzle(), (Aim - Muzzle()).GetSafeNormal() * 11000.0);
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Shot); }
}

void AAshCharacter::Zap()
{
	if (IsDead() || Mana < 24.f || State == EState::Mantle) { return; }
	Mana -= 24.f;
	CastTime = 0.32f;
	Kick = 4.f;
	LightKick = 900.f; // the hand rune flares and lights up everything near the caster
	const FVector Eye = Camera->GetComponentLocation(), Far = Eye + Camera->GetForwardVector() * 9000.0;
	FCollisionQueryParams Params(FName(TEXT("Zap")), false, this);
	FHitResult Hit;
	const bool bHit = GetWorld()->SweepSingleByChannel(Hit, Eye, Far, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(35.f), Params);
	const FVector End = bHit ? Hit.ImpactPoint : Far;
	AAshBolt::Fire(GetWorld(), Muzzle(), End, MagicBlue, 0.32f, 7.f, 2600.f, 6000.f);
	if (bHit)
	{
		AshCombat::Damage(Hit.GetActor(), 38.f, Camera->GetForwardVector() * 900.0);
		for (TActorIterator<AAshWraith> It(GetWorld()); It; ++It) // chains to spirits nearby
		{
			if (*It != Hit.GetActor() && FVector::Dist(It->GetActorLocation(), End) < 900.0)
			{
				AAshBolt::Fire(GetWorld(), End, It->GetActorLocation(), MagicBlue, 0.3f, 5.f, 1200.f, 3500.f);
				It->Hurt(24.f, FVector::ZeroVector);
			}
		}
	}
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Zap); }
}

void AAshCharacter::Fireball()
{
	if (IsDead() || Mana < 34.f || State == EState::Mantle) { return; }
	Mana -= 34.f;
	CastTime = 0.32f;
	Kick = 3.f;
	LightKick = 400.f;
	AAshProjectile::Launch(this, EAshShot::Fireball, Muzzle(), (Camera->GetForwardVector() + FVector(0.0, 0.0, 0.06)).GetSafeNormal() * 4200.0);
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Fire); }
}

void AAshCharacter::Sword()
{
	if (!HasWeapons() || IsDead() || SwordTime < 0.5f || State == EState::Mantle) { return; }
	SwordTime = 0.f;
	Kick = 2.f;
	AAshWorld* W = Ash();
	if (W) { W->Sfx(ash::ESfx::Sword); }
	const FVector Eye = Camera->GetComponentLocation(), Dir = Camera->GetForwardVector();
	for (TActorIterator<AAshWraith> It(GetWorld()); It; ++It)
	{
		const FVector To = It->GetActorLocation() - Eye;
		if (To.Size() < 330.0 && FVector::DotProduct(To.GetSafeNormal(), Dir) > 0.4) { HitMark = 1.f; It->Hurt(40.f, Dir * 1200.0); }
	}
}

void AAshCharacter::Hurt(float Damage, const FVector& Push)
{
	if (IsDead()) { return; }
	Health = FMath::Max(0.f, Health - Damage);
	HurtFlash = 1.f;
	Shake(0.6f);
	AAshWorld* W = Ash();
	if (W) { W->Sfx(ash::ESfx::Hurt); }
	if (DashTime > 0.f) { EndDash(); }
	if (State != EState::Grip && !Push.IsNearlyZero()) { LaunchCharacter(Push, true, true); }
	if (IsDead())
	{
		DeadTime = 0.f;
		Leave(FVector::ZeroVector);
		HookStep = EHook::Off;
		GetCharacterMovement()->DisableMovement();
		if (W) { W->Say(TEXT("ТЕМРЯВА ЗАБРАЛА ТЕБЕ"), 2.8f); }
	}
}

void AAshCharacter::Bless(const FVector& At)
{
	Checkpoint = At + FVector(0.0, 130.0, 120.0);
	MaxStamina += 20.f;
	Stamina = MaxStamina;
	Health = 100.f;
}

void AAshCharacter::Rise()
{
	Checkpoint = Start;
	Respawn();
}

void AAshCharacter::GoToCentre()
{
	const AAshWorld* World = AAshWorld::Get(GetWorld());
	if (!World) { return; }
	const FTransform Home = World->GetSpawnTransform();
	Checkpoint = Home.GetLocation();
	if (AController* Who = GetController()) { Who->SetControlRotation(Home.Rotator()); }
	Respawn();
}

void AAshCharacter::Respawn()
{
	Health = 100.f;
	Stamina = MaxStamina;
	Mana = 100.f;
	bShoot = false;
	HookStep = EHook::Off;
	SlideOff();
	TeleportTo(Checkpoint, GetActorRotation(), false, true);
	Leave(FVector::ZeroVector);
}

// ------------------------------------------------------------------------------------------- view
void AAshCharacter::TickView(float Dt)
{
	const float Time = GetWorld()->GetTimeSeconds();
	float WantRoll = 0.f;
	if (State == EState::WallRun) { WantRoll = FVector::DotProduct(WallNormal, GetActorRightVector()) > 0.0 ? 13.f : -13.f; }
	else if (SlideTime > 0.f) { WantRoll = -5.f; }
	else if (State == EState::Mantle) { WantRoll = bVault ? 7.f : 0.f; }
	else { WantRoll = InRight * (DashTime > 0.f ? 5.f : 1.8f); }
	if (IsDead()) { WantRoll = 55.f; }
	Roll = FMath::FInterpTo(Roll, WantRoll, Dt, 8.f);
	Kick = FMath::FInterpTo(Kick, 0.f, Dt, 9.f);
	ShakeAmount = FMath::FInterpTo(ShakeAmount, 0.f, Dt, 3.f);

	FRotator View = GetControlRotation();
	View.Pitch += Kick * 0.6f + ShakeAmount * 3.f * FMath::Sin(Time * 47.f);
	View.Yaw += ShakeAmount * 2.f * FMath::Sin(Time * 39.f);
	View.Roll = Roll + ShakeAmount * 3.f * FMath::Sin(Time * 31.f);
	Camera->SetWorldRotation(View);

	const float Speed = static_cast<float>(GetVelocity().Size2D());
	const bool bGround = GetCharacterMovement()->IsMovingOnGround();
	if (bGround && SlideTime <= 0.f) { Bob += Speed * Dt * 0.0105f; }
	const float Sway = bGround ? FMath::Min(Speed / Run, 1.f) : 0.f;
	Camera->SetRelativeLocation(FVector(0.f, 0.f, (IsDead() ? -40.f : 70.f) + FMath::Sin(Bob * 2.f) * 3.f * Sway));
	Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, CVarFov.GetValueOnGameThread() + (DashTime > 0.f ? 16.f : 6.f * FMath::Clamp((Speed - Run) / 500.f, 0.f, 1.f)), Dt, DashTime > 0.f ? 22.f : 8.f));

	const FVector Swing(0.f, FMath::Sin(Bob) * 1.6f * Sway, FMath::Abs(FMath::Cos(Bob)) * -1.8f * Sway);
	const float Hang = State == EState::Grip ? -14.f : 0.f;
	Bow->SetRelativeLocation(BowRest + FVector(-Kick * 2.f, 0.f, Hang * 2.f) + Swing);
	Bow->SetRelativeRotation(FRotator(2.f + Kick * 2.f, 6.f, 0.f));
	const float Cut = FMath::Clamp(SwordTime / 0.34f, 0.f, 1.f); // 0 raised .. 1 back to rest
	const float Arc = FMath::Sin(Cut * UE_PI);
	Blade->SetRelativeLocation(BladeRest + FVector(8.f * Arc, -33.f * Arc, 14.f * Arc) + Swing);
	Blade->SetRelativeRotation(FRotator(-34.f - 58.f * Arc, -6.f + 6.f * Arc, 8.f - 42.f * Arc));
	const FVector Hand = Blade->GetRelativeTransform().TransformPosition(ArmWrist);
	SwordArm->SetRelativeLocationAndRotation(Hand, (ArmElbow - Hand).Rotation());
	TickArms(Dt, Sway);

	LightKick = FMath::FInterpTo(LightKick, 0.f, Dt, 7.f);
	const float Flare = FMath::Clamp((LightKick - 30.f) / 60.f, 0.f, 1.f);
	HandLight->SetRelativeLocation(FMath::Lerp(LightRest, LightCast, static_cast<double>(Flare)));
	HandLight->SetCastShadows(LightKick > 40.f); // the flash throws shadows, the steady glow is too weak to need them
	HandLight->SetIntensity(LightIdle * (1.f + 0.2f * FMath::Sin(Time * 9.f)) + LightKick);
}
