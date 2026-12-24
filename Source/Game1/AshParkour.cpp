// The chain with the hook, the hands that follow every move, and a test ground where the game checks each move by itself.
#include "AshCharacter.h"

#include "AshArms.h"
#include "AshUtil.h"
#include "Core/AshGorgeCore.h"
#include "AshWorld.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	constexpr double HookRange = 5500.0, HookFast = 15000.0, Reel = 1600.0, HookTop = 2700.0; // cm, cm/s
}

// ------------------------------------------------------------------------------------------- hook
bool AAshCharacter::FindHook(FHitResult& Out) const
{
	const FVector Eye = Camera->GetComponentLocation(), Far = Eye + Camera->GetForwardVector() * HookRange;
	if (Trace(Out, Eye, Far)) { return Out.GetComponent() && Out.Distance > 300.f; }
	FCollisionQueryParams Params(FName(TEXT("Hook")), false, this); // a near miss still catches
	return GetWorld()->SweepSingleByChannel(Out, Eye + Camera->GetForwardVector() * 300.0, Far, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(70.f), Params)
		&& Out.GetComponent() && !Out.bStartPenetrating;
}

void AAshCharacter::HookPressed()
{
	if (IsDead() || State == EState::Mantle || HookStep != EHook::Off) { return; }
	FHitResult Hit;
	const FVector Eye = Camera->GetComponentLocation();
	bHookHit = FindHook(Hit);
	HookOn = bHookHit ? Hit.GetComponent() : nullptr;
	HookGoal = bHookHit ? Hit.ImpactPoint : Eye + Camera->GetForwardVector() * HookRange * 0.6;
	if (bHookHit) { HookLocal = HookOn->GetComponentTransform().InverseTransformPosition(HookGoal); }
	HookTip = Arms ? Arms->Fist() : Eye;
	HookStep = EHook::Out;
	Kick = 1.5f;
	if (AAshWorld* W = Ash()) { W->Sfx(ash::ESfx::Shot); }
}

void AAshCharacter::HookReleased()
{
	if (HookStep == EHook::Off) { return; }
	if (State == EState::Hook)
	{
		AirJumps = MaxAirJumps;
		LastWall = FVector::ZeroVector;
		const FVector V = GetVelocity();
		Leave(V + FVector(0.0, 0.0, V.Z > -200.0 ? 260.0 : 0.0));
	}
	HookStep = EHook::Back;
}

void AAshCharacter::TickHook(float Dt)
{
	if (HookStep == EHook::Off)
	{
		FHitResult Hit;
		bCanHook = !IsDead() && State != EState::Mantle && FindHook(Hit);
		return;
	}
	bCanHook = false;
	const FVector Fist = Arms ? Arms->Fist() : GetActorLocation();
	if (HookStep == EHook::Back)
	{
		HookTip = FMath::VInterpConstantTo(HookTip, Fist, Dt, HookFast * 1.2);
		if (FVector::Dist(HookTip, Fist) < 60.0) { HookStep = EHook::Off; }
		return;
	}
	if (bHookHit && !HookOn.IsValid()) { HookReleased(); return; }
	if (bHookHit) { HookGoal = HookOn->GetComponentTransform().TransformPosition(HookLocal); }
	if (HookStep == EHook::Out)
	{
		HookTip = FMath::VInterpConstantTo(HookTip, HookGoal, Dt, HookFast);
		if (FVector::Dist(HookTip, HookGoal) > 5.0) { return; }
		if (!bHookHit) { HookStep = EHook::Back; return; }
		HookStep = EHook::Held;
		SlideOff();
		if (DashTime > 0.f) { EndDash(); }
		State = EState::Hook;
		RopeLong = FVector::Dist(GetActorLocation(), HookGoal);
		HookBlocked = 0.f;
		UCharacterMovementComponent* Move = GetCharacterMovement();
		const FVector V = Move->Velocity;
		Move->SetMovementMode(MOVE_Falling);
		Move->GravityScale = 1.0f;
		Move->BrakingDecelerationFalling = 0.f;
		Move->Velocity = FVector(V.X, V.Y, FMath::Max(V.Z, 320.0));
		Shake(0.12f);
	}
	HookTip = HookGoal;
}

// Hanging on the chain: it winds in all the time, the rest is a pendulum the held keys can push
void AAshCharacter::TickSwing(float Dt)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	const FVector Here = GetActorLocation();
	const FVector To = HookGoal - Here;
	const double Far = To.Size();
	const FVector N = To / FMath::Max(Far, 1.0);
	FHitResult Hit;
	const bool bBlocked = Trace(Hit, Here, HookGoal) && FVector::Dist(Hit.ImpactPoint, HookGoal) > 160.0;
	HookBlocked = bBlocked ? HookBlocked + Dt : 0.f;
	if (Far < 240.0 || HookBlocked > 0.35f || HookStep != EHook::Held) { HookReleased(); return; }
	if (Move->IsMovingOnGround()) { Move->SetMovementMode(MOVE_Falling); Move->Velocity.Z = FMath::Max(Move->Velocity.Z, 250.0); }

	RopeLong = FMath::Max(220.0, FMath::Min(RopeLong - Reel * Dt, Far + 50.0));
	const FRotator Look = GetControlRotation();
	FVector V = Move->Velocity + (Look.Vector() * InForward + FRotationMatrix(Look).GetUnitAxis(EAxis::Y) * InRight) * 1700.0 * Dt;
	if (Far > RopeLong)
	{
		const double Want = FMath::Min((Far - RopeLong) * 9.0 + Reel, 2600.0), Now = FVector::DotProduct(V, N);
		if (Now < Want) { V += N * (Want - Now) * FMath::Min(1.f, Dt * 14.f); }
	}
	Move->Velocity = V.GetClampedToMaxSize(HookTop);
}

// ------------------------------------------------------------------------------------------- hands
void AAshCharacter::TickArms(float Dt, float Sway)
{
	if (!Arms) { return; }
	// Hands that hold on to something would smear while the head moves past them
	Camera->PostProcessSettings.bOverride_MotionBlurAmount = State == EState::Mantle || State == EState::Grip || HookStep != EHook::Off;
	Camera->PostProcessSettings.MotionBlurAmount = 0.f;
	const float Time = GetWorld()->GetTimeSeconds();
	const bool bGround = GetCharacterMovement()->IsMovingOnGround();
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	const FVector Fwd = Yaw.Vector(), Side = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	FAshHand Hands[2];
	float Speed = 15.f;
	const auto Put = [](FAshHand& H, const FVector& Where, const FVector& Fingers, const FVector& Back, float Curl)
	{
		H.bPlaced = true;
		H.Place = FTransform(FRotationMatrix::MakeFromXZ(Fingers, Back).ToQuat(), Where);
		H.Curl = Curl;
	};
	for (int32 I = 0; I < 2; ++I)
	{
		FAshHand& H = Hands[I];
		const float S = I ? -1.f : 1.f;
		const float Swing = FMath::Sin(Bob) * S; // the arms take turns, like the legs
		H.At += FVector(9.f * Swing * Sway, -5.f * Sway * FMath::Abs(Swing), 5.f * Swing * Sway + 0.5f * FMath::Sin(Time * 1.7f + I) - Kick * 0.8f);
		H.Rot.Pitch += 13.f * Swing * Sway;
		H.Curl = FMath::Lerp(0.55f, 0.85f, Sway);
		if (IsDead()) { H.At = FVector(30.0, 30.0, -62.0); H.Curl = 0.3f; }
		else if (State == EState::Free && DashTime > 0.f) { H = {FVector(27.0, 33.0, -25.0), FRotator(-6.f, 24.f, 40.f), 1.f}; Speed = 30.f; }
		else if (State == EState::Free && !bGround) // balancing in the air
		{
			const float Up = FMath::Clamp(static_cast<float>(-GetVelocity().Z) / 1400.f, -0.6f, 1.f);
			H = {FVector(41.0, 28.0 + 3.0 * Up, -23.0 + 7.0 * Up), FRotator(24.f + 10.f * Up, 8.f, 20.f), 0.25f};
		}
	}
	FAshHand &R = Hands[0], &L = Hands[1];
	if (SlideTime > 0.f)
	{
		L = {FVector(36.0, 31.0, -33.0), FRotator(-14.f, 14.f, 6.f), 0.1f}; // skims over the ground
		R = {FVector(43.0, 27.0, -15.0), FRotator(42.f, -14.f, 30.f), 0.8f};
	}
	const float Reach = FMath::Sin(ClimbClock);
	switch (State)
	{
	case EState::WallRun:
	{
		const bool bLeft = FVector::DotProduct(WallNormal, Side) > 0.0;
		const FVector Along = GetVelocity().GetSafeNormal2D();
		FHitResult Hit;
		const FVector From = Camera->GetComponentLocation() + Along * 74.0 - FVector(0.0, 0.0, 14.0 + 5.0 * FMath::Sin(Time * 14.f));
		if (Trace(Hit, From, From - WallNormal * 150.0)) { Put(Hands[bLeft], Hit.ImpactPoint + WallNormal * 3.0, Along * 0.5 + FVector::UpVector, WallNormal, 0.1f); }
		Hands[!bLeft] = {FVector(40.0, 32.0, -16.0), FRotator(20.f, 16.f, 25.f), 0.35f};
		break;
	}
	case EState::Grip:
		if (Hold.IsValid())
		{
			const FTransform T = Hold->GetComponentTransform();
			const FVector N = T.TransformVectorNoScale(HoldNormal).GetSafeNormal(), P = T.TransformPosition(HoldPoint);
			const FVector Up = FVector::VectorPlaneProject(FVector::UpVector, N).GetSafeNormal(), Right = FVector::CrossProduct(N, Up);
			for (int32 I = 0; I < 2; ++I)
			{
				const float S = I ? -1.f : 1.f;
				FHitResult Hit;
				const FVector Near = P + Right * S * 21.0 + Up * (34.0 + 15.0 * Reach * S);
				const bool bHit = Trace(Hit, Near + N * 40.0, Near - N * 40.0);
				Put(Hands[I], (bHit ? Hit.ImpactPoint : Near) + N * 3.5, Up - Right * S * 0.15, N, 0.4f);
			}
		}
		break;
	case EState::Mantle:
		if (Hold.IsValid())
		{
			const FVector Edge = Hold->GetComponentTransform().TransformPosition(EdgePoint);
			const FVector In = MantleDir, Right = FVector::CrossProduct(FVector::UpVector, In);
			const float K = FMath::Clamp(MantleTime, 0.f, 1.f);
			if (bVault) { if (K < 1.f) { Put(L, Edge - Right * 20.0 + In * 2.0 + FVector(0.0, 0.0, 3.5), In + Right * 0.3, FVector::UpVector, 0.15f); } }
			else { for (int32 I = 0; I < 2; ++I) { const double S = I ? -1.0 : 1.0; Put(Hands[I], Edge + Right * S * 21.0 - In * 3.0 + FVector(0.0, 0.0, 3.5), In - Right * S * 0.2, FVector::UpVector, 0.4f); } }
		}
		break;
	default: break;
	}
	if (HookStep != EHook::Off) // the left fist follows the chain
	{
		const FVector Dir = Camera->GetComponentTransform().InverseTransformVectorNoScale((HookTip - Camera->GetComponentLocation()).GetSafeNormal());
		const FRotator Aim = FVector(FMath::Max(Dir.X, 0.25), Dir.Y, Dir.Z).Rotation();
		L.bPlaced = false;
		L.At = FVector(47.0, 19.0 - Dir.Y * 14.0, -17.0 + 16.0 * FMath::Clamp(Dir.Z, -0.5, 1.0));
		L.Rot = FRotator(Aim.Pitch, -Aim.Yaw, 60.f);
		L.Curl = 1.f;
		Speed = 28.f;
	}
	if (CastTime > 0.f) // open palm towards the target
	{
		CastTime -= Dt;
		R = {FVector(53.0, 15.0, -17.0), FRotator(52.f, -6.f, -8.f), 0.f};
		Speed = 30.f;
	}
	FHitResult Wall; // hands draw back instead of sinking into a wall
	const FVector Eye = Camera->GetComponentLocation();
	if (Trace(Wall, Eye, Eye + Camera->GetForwardVector() * 90.0)) { for (FAshHand& H : Hands) { H.At.X -= (90.0 - Wall.Distance) * 0.6; H.At.Z -= (90.0 - Wall.Distance) * 0.15; } }
	Arms->Pose(Dt, Hands, Speed);
	Arms->Chain(HookStep != EHook::Off, HookTip, HookStep == EHook::Held ? 0.f : FVector::Dist(HookTip, Eye) * 0.04f);
}

// ------------------------------------------------------------------------------------------- test ground
// -AshParkour builds a small course in the sky, does every move there with the same keys a player has,
// writes [Ash] parkour ... ok / FAILED to the log, keeps a picture of every move (Saved/Shots/pk_*.png) and quits.
void AAshCharacter::TickParkourTest(float Dt)
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("AshParkour"));
	if (!bEnabled || !GetController()) { return; }
	static const FVector O(0.0, 0.0, 40000.0);
	static int32 Step = -1, Shots = 0, Jumps = 0;
	static float Clock = 0.f, Best = 0.f, WallLong = 0.f;
	static bool bDone = false, bSeen = false;
	static const TCHAR* Names[] = {TEXT("wall run"), TEXT("wall jump shaft"), TEXT("vault"), TEXT("slide under a beam"), TEXT("ledge grab"), TEXT("hook over a gap"), TEXT("spell"), TEXT("climb")};
	constexpr int32 Num = UE_ARRAY_COUNT(Names);
	const FVector Lane = O + FVector(0.0, 6000.0 * FMath::Max(Step, 0), 0.0), P = GetActorLocation() - Lane;
	const auto Shoot = [&](const TCHAR* What) { FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Shots") / FString::Printf(TEXT("pk_%s.png"), What)), true, false); ++Shots; };
	const auto Begin = [&](int32 I)
	{
		Step = I; Clock = 0.f; Best = 0.f; WallLong = 0.f; bDone = bSeen = false; Shots = Jumps = 0;
		InForward = 0.f;
		HookReleased(); HookStep = EHook::Off; GripOff(); SlideOff(); CastTime = 0.f;
		TeleportTo(O + FVector(0.0, 6000.0 * I, 100.0), FRotator::ZeroRotator, false, true);
		GetController()->SetControlRotation(FRotator::ZeroRotator);
		Leave(FVector::ZeroVector);
	};
	if (Step < 0)
	{
		if (GetWorld()->GetTimeSeconds() < 3.f) { return; }
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, TEXT("M_Stone"), FLinearColor(0.16f, 0.16f, 0.18f));
		AActor* Course = GetWorld()->SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Course);
		Course->SetRootComponent(Root); Root->RegisterComponent();
		const auto Box = [&](int32 Row, double X0, double X1, double Y0, double Y1, double Z0, double Z1) // metres
		{
			AshU::AddBox(Course, Root, O + FVector(0.0, 6000.0 * Row, 0.0) + FVector(X0 + X1, Y0 + Y1, Z0 + Z1) * 50.0, FVector(X1 - X0, Y1 - Y0, Z1 - Z0) * 100.0, Mat, true);
		};
		for (int32 I = 0; I < Num; ++I) { Box(I, -4, I == 5 ? 6 : 12, -4, 4, -1, 0); }
		Box(0, 10, 60, 1.0, 2.0, -6, 8);
		Box(1, 2, 12, 1.7, 3.0, 0, 16); Box(1, 2, 12, -3.0, -1.7, 0, 16);
		Box(2, 12, 40, -4, 4, -1, 0); Box(2, 9, 10, -4, 4, 0, 1.15);
		Box(3, 12, 40, -4, 4, -1, 0); Box(3, 9, 15, -4, 4, 1.15, 3);
		Box(4, 6, 12, -4, 4, 0, 4.1);
		Box(5, 24, 27, -2, 2, 14, 17); Box(5, 40, 110, -8, 8, -1, 0);
		Box(6, 14, 15, -4, 4, 0, 6);
		Box(7, 3, 8, -4, 4, 0, 9);
		Begin(0);
		return;
	}
	Clock += Dt;
	const FVector V = GetVelocity();
	const bool bGround = GetCharacterMovement()->IsMovingOnGround();
	float Value = 0.f;
	if (Clock < 0.5f) { return; } // land first
	switch (Step)
	{
	case 0:
		InForward = 1.f;
		if (P.X > 950.0 && Jumps == 0) { ++Jumps; JumpPressed(); }
		if (State == EState::WallRun) { bSeen = true; WallLong += Dt; if (WallLong > 0.5f && !Shots) { Shoot(TEXT("wallrun")); } if (WallLong > 1.0f && Jumps == 1) { ++Jumps; JumpPressed(); Best = GetVelocity().Y; } }
		bDone = bSeen && Jumps == 2 && Best < -500.f; Value = WallLong;
		break;
	case 1: // no forward key: only kicks from wall to wall
		if (Jumps == 0) { TeleportTo(Lane + FVector(700.0, 0.0, 95.0), FRotator::ZeroRotator, false, true); GetController()->SetControlRotation(FRotator(0.f, 90.f, 0.f)); ++Jumps; JumpPressed(); AirJumps = 0; LaunchCharacter(FVector(0.0, 500.0, 800.0), true, true); }
		else if (V.Z < 350.0) { const FVector Was = V; JumpPressed(); JumpWish = 0.f; if (GetVelocity().Z > Was.Z + 200.0 || GetCharacterMovement()->Velocity.Z > Was.Z + 200.0) { ++Jumps; } AirJumps = 0; }
		if (Jumps == 3 && !Shots) { Shoot(TEXT("walljump")); }
		Best = FMath::Max(Best, static_cast<float>(P.Z / 100.0)); bDone = Best > 8.f; Value = Best;
		break;
	case 2:
		InForward = 1.f;
		if (State == EState::Mantle && bVault) { if (!bSeen) { Best = Clock; } bSeen = true; if (MantleTime > 0.1f && !Shots) { Shoot(TEXT("vault")); } }
		if (bSeen && P.X > 1300.0) { Value = V.Size2D() / 100.f; bDone = Value > 10.f; }
		break;
	case 3:
		InForward = 1.f;
		if (P.X > 550.0 && !bSeen) { bSeen = true; SlideOn(); }
		if (P.X > 750.0 && !Shots) { Shoot(TEXT("slide")); }
		if (P.X > 1700.0 && !bIsCrouched) { Value = V.Size2D() / 100.f; bDone = true; }
		break;
	case 4:
		InForward = 1.f;
		if (P.X > 420.0 && Jumps == 0) { ++Jumps; JumpPressed(); AirJumps = 0; }
		if (State == EState::Mantle) { bSeen = true; if (MantleTime > 0.3f && !Shots) { Shoot(TEXT("ledge")); } }
		Value = P.Z / 100.f; bDone = bSeen && bGround && P.Z > 480.0;
		break;
	case 5:
		if (Jumps == 0) { ++Jumps; GetController()->SetControlRotation((Lane + FVector(2550.0, 0.0, 1410.0) - Camera->GetComponentLocation()).Rotation()); break; }
		if (Jumps == 1 && Clock > 0.8f) { ++Jumps; HookPressed(); }
		if (Jumps >= 2) { InForward = 1.f; }
		if (State == EState::Hook) { bSeen = true; WallLong = FMath::Max(WallLong, static_cast<float>(P.Z / 100.0)); Best = FMath::Max(Best, static_cast<float>(V.Size() / 100.0)); if (P.X > 700.0 && !Shots) { Shoot(TEXT("hook")); } if (P.X > 1200.0 && Shots == 1) { GetController()->SetControlRotation(FRotator(18.f, 0.f, 0.f)); Shoot(TEXT("chain")); } if (P.X > 1750.0) { HookReleased(); } }
		if (Jumps == 2 && Shots == 2 && HookStep == EHook::Off && V.Z < -300.0) { ++Jumps; JumpPressed(); } // a player would use the jump here too
		Value = WallLong; bDone = bSeen && bGround && P.X > 3950.0;
		break;
	case 6:
		if (Jumps == 0) { ++Jumps; Zap(); bSeen = true; }
		if (CastTime < 0.17f && !Shots) { Shoot(TEXT("spell")); }
		if (Clock > 1.6f && Shots == 1) { Shoot(TEXT("rest")); }
		bDone = Clock > 2.f; Value = 1.f;
		break;
	case 7:
		InForward = 1.f;
		if (Clock > 0.6f) { GripOn(); }
		if (State == EState::Grip && P.Z > 300.0 && !Shots) { bSeen = true; Shoot(TEXT("climb")); }
		Value = P.Z / 100.f; bDone = bSeen && P.Z > 960.0;
		break;
	default: break;
	}
	if (bDone || Clock > 7.f)
	{
		UE_LOG(LogTemp, Display, TEXT("[Ash] parkour %s: %s, %.2f, %.1f s, at %s"), Names[Step], bDone ? TEXT("ok") : TEXT("FAILED"), Value, Clock, *(P / 100.0).ToCompactString());
		if (Step + 1 < Num) { Begin(Step + 1); }
		else { FPlatformMisc::RequestExit(false); }
	}
}

/** -AshBridge: crosses the broken bridge by itself, piece after piece: jumps, runs along the wall, hooks the cage. */
void AAshCharacter::TickBridgeTest(float Dt)
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("AshBridge"));
	if (!bEnabled || !GetController() || !Ash()) { return; }
	static const ash::FWorld W(static_cast<uint32>(Ash()->Seed));
	static const std::vector<ash::FBox3> Decks = W.BridgeDecks();
	static float Clock = 0.f, Total = 0.f, Wall = 0.f;
	static int32 On = -1, Shots = 0, Pulled = 0;
	static bool bWasHook = false;
	const double Turn = FMath::DegreesToRadians(Decks[0].Yaw);
	const FVector D(FMath::Cos(Turn), FMath::Sin(Turn), 0.0), N(D.Y, -D.X, 0.0), O = FVector(Decks[0].C.X, Decks[0].C.Y, 0.0) * 100.0;
	const auto Mid = [&](int32 I) { return FVector::DotProduct(FVector(Decks[I].C.X, Decks[I].C.Y, 0.0) * 100.0 - O, D); };
	const auto Shoot = [&](const TCHAR* What) { FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Shots") / FString::Printf(TEXT("br_%s.png"), What)), true, false); ++Shots; };
	Clock += Dt;
	if (On < 0)
	{
		if (GetWorld()->GetTimeSeconds() < 4.f) { return; }
		On = 0; Clock = 0.f;
		TeleportTo(O - D * 600.0 + FVector(0.0, 0.0, Decks[0].Top() * 100.0 + 110.0), D.Rotation(), false, true);
		GetController()->SetControlRotation(D.Rotation());
		return;
	}
	if (Clock < 5.f && On == 0 && Total == 0.f) { if (Clock > 4.f && !Shots) { Shoot(TEXT("start")); } return; } // let the picture settle
	Total += Dt;
	const FVector P = GetActorLocation() - O, V = GetVelocity();
	const double S = FVector::DotProduct(P, D), Side = FVector::DotProduct(P, N);
	const bool bGround = GetCharacterMovement()->IsMovingOnGround();
	const int32 Last = static_cast<int32>(Decks.size()) - 1;
	if (bGround)
	{
		for (int32 I = On + 1; I <= Last; ++I)
		{
			if (FMath::Abs(S - Mid(I)) < Decks[I].S.X * 50.0 + 40.0 && FMath::Abs(P.Z - Decks[I].Top() * 100.0 - 95.0) < 60.0)
			{
				On = I;
				UE_LOG(LogTemp, Display, TEXT("[Ash] bridge piece %d of %d reached after %.1f s, wall run %.2f s, hook %d"), I, Last, Total, Wall, Pulled);
			}
		}
	}
	const double Edge = Mid(On) + Decks[On].S.X * 50.0 - S; // to the end of the piece
	const bool bToWall = On == ash::WallGap - 1, bToHook = On == ash::HookGap - 1;
	const double Want = bToWall ? ash::BridgeWallX * 100.0 + 80.0 + 45.0 : 0.0;
	const FVector Look = D * 700.0 + N * (Want - Side);
	InForward = 1.f;
	if (bToHook && bGround && Edge < 260.0)
	{
		const FVector Eye = Camera->GetComponentLocation();
		const ash::V3 C = ash::gorge::Out({ash::gorge::CageAt.X, ash::gorge::CageAt.Y, ash::gorge::DeckZ + ash::gorge::CageUp});
		GetController()->SetControlRotation((FVector(C.X, C.Y, C.Z) * 100.0 - Eye).Rotation());
		InForward = 0.f;
		if (HookStep == EHook::Off && V.Size2D() < 100.0) { if (bCanHook) { HookPressed(); } }
		if (State != EState::Hook) { if (Total > 40.f) { UE_LOG(LogTemp, Display, TEXT("[Ash] bridge crossing FAILED: the cage is out of reach")); FPlatformMisc::RequestExit(false); } return; }
	}
	if (State == EState::Hook)
	{
		if (!bWasHook) { ++Pulled; bWasHook = true; }
		if (Shots == 2 && !bGround) { Shoot(TEXT("hook")); }
		if (S > Mid(On + 1) - Decks[On + 1].S.X * 50.0 - 1050.0) { HookReleased(); }
		return;
	}
	bWasHook = false;
	GetController()->SetControlRotation(Look.Rotation());
	if (State == EState::WallRun)
	{
		Wall += Dt;
		if (Wall > 0.35f && Shots == 1) { Shoot(TEXT("wall")); }
		if (S > Mid(On + 1) - Decks[On + 1].S.X * 50.0 + 60.0) { InForward = 0.f; } // let go above the stone
	}
	else if (!bGround && On < Last && S > Mid(On + 1) - Decks[On + 1].S.X * 50.0) { InForward = S > Mid(On + 1) ? -1.f : 0.f; } // over the next piece: come down on it
	else if (bGround && On < Last && Edge < 130.0) { JumpPressed(); }
	else if (!bGround && V.Z < -350.0 && On < Last && S < Mid(On + 1) - Decks[On + 1].S.X * 50.0 + 60.0) { JumpPressed(); }
	const bool bOver = On == Last && S > Mid(Last), bFell = P.Z < 500.0;
	if (bOver || bFell || Total > 40.f)
	{
		static bool bSaid = false;
		if (!bSaid) { bSaid = true; UE_LOG(LogTemp, Display, TEXT("[Ash] bridge crossing %s: piece %d of %d, %.1f s, along %.1f m, side %.1f m, height %.1f m"), bOver ? TEXT("ok") : TEXT("FAILED"), On, Last, Total, S / 100.0, Side / 100.0, P.Z / 100.0); }
		if (Total > 0.f) { FPlatformMisc::RequestExit(false); }
	}
}
