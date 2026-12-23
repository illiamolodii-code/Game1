#include "AshCharacter.h"

#include "AshColossus.h"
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

static TAutoConsoleVariable<float> CVarMouseSpeed(TEXT("ash.MouseSpeed"), 1.f, TEXT("Mouse and trackpad look speed"));

namespace
{
	constexpr float Sprint = ash::move::Sprint * 100.f;
	constexpr float Walk = 650.f;
	constexpr float GravityScale = ash::move::Gravity / 9.8f;
	const FLinearColor MagicBlue(0.35f, 0.65f, 1.f);
	// Where the weapons rest in front of the camera, cm: low and to the sides, the middle of the screen stays clear
	const FVector BowRest(58.f, -27.f, -29.f), BladeRest(60.f, 35.f, -30.f);
	// The right wrist in the space of the sword, and the elbow in front of the camera: the forearm always joins the two
	const FVector ArmWrist(-3.2f, 2.7f, -7.8f), ArmElbow(24.f, 43.f, -52.f);
	// The rune that lights the way sits above the shoulder, away from the steel; a spell throws the light out in front of the hands
	const FVector LightRest(-15.f, -25.f, 45.f), LightCast(120.f, -25.f, 10.f);
	constexpr float LightIdle = 2.5f;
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
	Move->JumpZVelocity = ash::move::Jump * 100.f;
	Move->AirControl = 0.65f;
	Move->MaxAcceleration = 6000.f;
	Move->BrakingDecelerationWalking = 3000.f;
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
	Checkpoint = GetActorLocation();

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
	Input->BindAction(TEXT("Sprint"), IE_Pressed, this, &AAshCharacter::SprintOn);
	Input->BindAction(TEXT("Sprint"), IE_Released, this, &AAshCharacter::SprintOff);
	Input->BindAction(TEXT("Slide"), IE_Pressed, this, &AAshCharacter::SlideOn);
	Input->BindAction(TEXT("Slide"), IE_Released, this, &AAshCharacter::SlideOff);
	Input->BindAction(TEXT("Grip"), IE_Pressed, this, &AAshCharacter::GripOn);
	Input->BindAction(TEXT("Grip"), IE_Released, this, &AAshCharacter::GripOff);
	Input->BindAction(TEXT("Shoot"), IE_Pressed, this, &AAshCharacter::ShootOn);
	Input->BindAction(TEXT("Shoot"), IE_Released, this, &AAshCharacter::ShootOff);
	Input->BindAction(TEXT("Dash"), IE_Pressed, this, &AAshCharacter::Dash);
	Input->BindAction(TEXT("Zap"), IE_Pressed, this, &AAshCharacter::Zap);
	Input->BindAction(TEXT("Fire"), IE_Pressed, this, &AAshCharacter::Fireball);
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

AActor* AAshCharacter::GetFooting() const
{
	if (State == EState::Grip || State == EState::Mantle) { return Hold.IsValid() ? Hold->GetOwner() : nullptr; }
	const UActorComponent* Base = Cast<UActorComponent>(GetCharacterMovement()->GetMovementBaseObject());
	return Base ? Base->GetOwner() : nullptr;
}

bool AAshCharacter::Trace(FHitResult& Out, const FVector& From, const FVector& To) const
{
	FCollisionQueryParams Params(FName(TEXT("Ash")), false, this);
	return GetWorld()->LineTraceSingleByChannel(Out, From, To, ECC_Visibility, Params);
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
	for (float* Timer : {&GripWait, &DashWait, &ShootWait}) { *Timer -= Dt; }
	SwordTime += Dt;
	Mana = FMath::Min(100.f, Mana + 11.f * Dt);
	if (State == EState::Free && !GetCharacterMovement()->IsFalling()) { Stamina = FMath::Min(MaxStamina, Stamina + 30.f * Dt); }

	switch (State)
	{
	case EState::Free: TickFree(Dt); break;
	case EState::WallRun: TickWallRun(Dt); break;
	case EState::Grip: TickGrip(Dt); break;
	case EState::Mantle: TickMantle(Dt); break;
	}
	if (bShoot && ShootWait <= 0.f && State != EState::Grip) { Shoot(); }
	TickView(Dt);
}

void AAshCharacter::TickFree(float Dt)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	const bool bAir = Move->IsFalling();
	if (SlideTime > 0.f)
	{
		SlideTime -= Dt;
		if (SlideTime <= 0.f || Move->Velocity.Size2D() < 350.0) { SlideOff(); }
	}
	else
	{
		Move->MaxWalkSpeed = bSprint && InForward > 0.f ? Sprint : Walk;
		const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
		AddMovementInput(Yaw.RotateVector(FVector::ForwardVector), InForward);
		AddMovementInput(Yaw.RotateVector(FVector::RightVector), InRight);
	}
	if (bGrip && GripWait <= 0.f && Stamina > 5.f && TryGrip()) { return; }
	if (bAir && InForward > 0.1f && Move->Velocity.Z < 350.0 && TryMantle()) { return; }
	if (bAir && InForward > 0.1f) { TryWallRun(); }
}

void AAshCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	bAirJump = true;
	bWallUsed = false;
	const float Fall = static_cast<float>(-GetCharacterMovement()->Velocity.Z);
	Kick = FMath::Clamp(Fall / 250.f, 0.f, 9.f);
	// Long drops hurt, sliding out of the landing cancels it
	if (Fall > 2600.f && SlideTime <= 0.f) { Hurt((Fall - 2600.f) * 0.04f, FVector::ZeroVector); }
}

void AAshCharacter::JumpPressed()
{
	if (IsDead() || State == EState::Mantle) { return; }
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (State == EState::WallRun)
	{
		const FVector Out = Move->Velocity.GetSafeNormal2D() * Sprint * 0.9 + WallNormal * 620.0 + FVector(0.0, 0.0, 640.0);
		bAirJump = true;
		Leave(Out);
	}
	else if (State == EState::Grip)
	{
		Stamina -= 12.f;
		GripWait = 0.35f;
		const FVector N = Hold.IsValid() ? Hold->GetComponentTransform().TransformVectorNoScale(HoldNormal) : FVector::ZeroVector;
		// Forward held: leap up along the surface; otherwise push away from it
		Leave(InForward > 0.1f ? N * 90.0 + FVector(0.0, 0.0, 900.0) : N * 700.0 + FVector(0.0, 0.0, 500.0));
	}
	else if (!Move->IsFalling())
	{
		SlideOff();
		LaunchCharacter(FVector(0.0, 0.0, ash::move::Jump * 100.0), false, true);
	}
	else if (bAirJump)
	{
		bAirJump = false;
		LaunchCharacter(FVector(0.0, 0.0, ash::move::AirJump * 100.0), false, true);
	}
	else { return; }
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Jump); }
}

void AAshCharacter::SlideOn()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (State != EState::Free || Move->IsFalling() || Move->Velocity.Size2D() < 500.0) { return; }
	SlideTime = 1.1f;
	Crouch();
	Move->GroundFriction = 0.4f;
	Move->BrakingDecelerationWalking = 300.f;
	Move->Velocity = Move->Velocity.GetSafeNormal2D() * 1450.0;
}

void AAshCharacter::SlideOff()
{
	if (SlideTime <= 0.f && !bIsCrouched) { return; }
	SlideTime = 0.f;
	UnCrouch();
	GetCharacterMovement()->GroundFriction = 9.f;
	GetCharacterMovement()->BrakingDecelerationWalking = 3000.f;
}

void AAshCharacter::Dash()
{
	if (IsDead() || State != EState::Free || DashWait > 0.f || Stamina < 18.f) { return; }
	DashWait = 0.55f;
	Stamina -= 18.f;
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	FVector Dir = Yaw.RotateVector(FVector(InForward, InRight, 0.f)).GetSafeNormal();
	if (Dir.IsNearlyZero()) { Dir = Yaw.Vector(); }
	LaunchCharacter(Dir * 2100.0 + FVector(0.0, 0.0, 170.0), true, true);
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Sword, 0.5f); }
}

void AAshCharacter::Leave(const FVector& NewVelocity)
{
	State = EState::Free;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->GravityScale = GravityScale;
	Move->SetMovementMode(MOVE_Falling);
	Move->Velocity = NewVelocity;
}

bool AAshCharacter::TryWallRun()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (bWallUsed || Move->Velocity.Size2D() < 550.0 || Move->Velocity.Z > 500.0) { return false; }
	const FVector Side = FRotator(0.f, GetControlRotation().Yaw, 0.f).RotateVector(FVector::RightVector);
	for (const double S : {1.0, -1.0})
	{
		FHitResult Hit;
		if (Trace(Hit, GetActorLocation(), GetActorLocation() + Side * S * 95.0) && FMath::Abs(Hit.ImpactNormal.Z) < 0.25)
		{
			WallNormal = Hit.ImpactNormal;
			WallTime = 0.f;
			bWallUsed = true;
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
	const bool bWall = Trace(Hit, GetActorLocation(), GetActorLocation() - WallNormal * 130.0) && FMath::Abs(Hit.ImpactNormal.Z) < 0.35;
	if (!Move->IsFalling() || !bWall || InForward < 0.1f || WallTime > 1.7f)
	{
		State = EState::Free;
		Move->GravityScale = GravityScale;
		return;
	}
	WallNormal = Hit.ImpactNormal;
	FVector Along = FVector::CrossProduct(WallNormal, FVector::UpVector);
	if (FVector::DotProduct(Along, GetActorForwardVector()) < 0.0) { Along *= -1.0; }
	Move->GravityScale = GravityScale * (0.06f + 0.3f * WallTime); // the longer, the heavier
	const double Fall = Move->Velocity.Z;
	Move->Velocity = Along * Sprint * 1.05 - WallNormal * 60.0;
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
	bAirJump = true;
	bWallUsed = false;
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
	const AAshColossus* Colossus = Cast<AAshColossus>(Hold->GetOwner());
	const float Struggle = Colossus && Colossus->IsShaking() ? 3.5f : 1.f;
	Stamina -= (bMoving ? 8.f : 3.5f) * Struggle * Dt;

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
	const FVector Here = GetActorLocation();
	const float HalfHeight = 92.f; // full height even when sliding
	const FVector Feet = Here - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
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
	if (!Trace(Top, Reach, Reach - FVector(0.0, 0.0, ash::move::Mantle * 100.0)) || Top.ImpactNormal.Z < 0.64 || !Top.GetComponent()) { return false; }
	const FVector Target = Top.ImpactPoint + FVector(0.0, 0.0, HalfHeight + 4.0);
	FCollisionQueryParams Params(FName(TEXT("Mantle")), false, this);
	if (GetWorld()->OverlapBlockingTestByChannel(Target + FVector(0.0, 0.0, 10.0), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(32.f, 82.f), Params)) { return false; }

	SlideOff();
	Hold = Top.GetComponent();
	const FTransform T = Hold->GetComponentTransform();
	HoldPoint = T.InverseTransformPosition(Target);
	MantleFrom = T.InverseTransformPosition(Here);
	MantleTime = 0.f;
	State = EState::Mantle;
	GetCharacterMovement()->GravityScale = GravityScale;
	GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	return true;
}

void AAshCharacter::TickMantle(float Dt)
{
	if (!Hold.IsValid()) { Leave(FVector::ZeroVector); return; }
	MantleTime += Dt / 0.24f;
	const FTransform T = Hold->GetComponentTransform();
	const FVector A = T.TransformPosition(MantleFrom), B = T.TransformPosition(HoldPoint);
	const float K = FMath::Clamp(MantleTime, 0.f, 1.f);
	FVector P = FMath::Lerp(A, B, static_cast<double>(K * K));       // up first, forward last
	P.Z = FMath::Lerp(A.Z, B.Z, static_cast<double>(FMath::Sin(K * UE_HALF_PI)));
	GetCharacterMovement()->Velocity = FVector::ZeroVector;
	SetActorLocation(P, false, nullptr, ETeleportType::TeleportPhysics);
	if (MantleTime >= 1.f)
	{
		bAirJump = true;
		bWallUsed = false;
		Leave((B - A).GetSafeNormal2D() * 450.0);
	}
}

// ------------------------------------------------------------------------------------------- combat
FVector AAshCharacter::Muzzle() const { return Camera->GetComponentLocation() + Camera->GetForwardVector() * 70.0 - Camera->GetRightVector() * 18.0 - Camera->GetUpVector() * 14.0; }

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
		AshCombat::Damage(Hit.GetActor(), Hit.GetComponent(), 38.f, false, Camera->GetForwardVector() * 900.0);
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
	Kick = 3.f;
	LightKick = 400.f;
	AAshProjectile::Launch(this, EAshShot::Fireball, Muzzle(), (Camera->GetForwardVector() + FVector(0.0, 0.0, 0.06)).GetSafeNormal() * 4200.0);
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Fire); }
}

void AAshCharacter::Sword()
{
	if (IsDead() || SwordTime < 0.5f || State == EState::Mantle) { return; }
	SwordTime = 0.f;
	Kick = 2.f;
	AAshWorld* W = Ash();
	if (W) { W->Sfx(ash::ESfx::Sword); }
	const FVector Eye = Camera->GetComponentLocation(), Dir = Camera->GetForwardVector();
	for (TActorIterator<AAshColossus> It(GetWorld()); It; ++It)
	{
		if (It->TrySword(Eye, 60.f)) { HitMark = 1.f; LightKick = 500.f; return; }
	}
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
	if (State != EState::Grip && !Push.IsNearlyZero()) { LaunchCharacter(Push, true, true); }
	if (IsDead())
	{
		DeadTime = 0.f;
		Leave(FVector::ZeroVector);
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

void AAshCharacter::Respawn()
{
	Health = 100.f;
	Stamina = MaxStamina;
	Mana = 100.f;
	bShoot = false;
	SlideOff();
	TeleportTo(Checkpoint, GetActorRotation(), false, true);
	Leave(FVector::ZeroVector);
	if (AAshWorld* W = Ash()) { W->ResetFights(); }
}

// ------------------------------------------------------------------------------------------- view
void AAshCharacter::TickView(float Dt)
{
	const float Time = GetWorld()->GetTimeSeconds();
	float WantRoll = 0.f;
	if (State == EState::WallRun) { WantRoll = FVector::DotProduct(WallNormal, GetActorRightVector()) > 0.0 ? 13.f : -13.f; }
	else if (SlideTime > 0.f) { WantRoll = -5.f; }
	else { WantRoll = InRight * 1.4f; }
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
	const float Sway = bGround ? FMath::Min(Speed / Sprint, 1.f) : 0.f;
	Camera->SetRelativeLocation(FVector(0.f, 0.f, (IsDead() ? -40.f : 70.f) + FMath::Sin(Bob * 2.f) * 3.f * Sway));
	Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, 98.f + 12.f * FMath::Clamp((Speed - Walk) / 900.f, 0.f, 1.f), Dt, 6.f));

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

	LightKick = FMath::FInterpTo(LightKick, 0.f, Dt, 7.f);
	const float Flare = FMath::Clamp((LightKick - 30.f) / 60.f, 0.f, 1.f);
	HandLight->SetRelativeLocation(FMath::Lerp(LightRest, LightCast, static_cast<double>(Flare)));
	HandLight->SetCastShadows(LightKick > 40.f); // the flash throws shadows, the steady glow is too weak to need them
	HandLight->SetIntensity(LightIdle * (1.f + 0.2f * FMath::Sin(Time * 9.f)) + LightKick);
}
