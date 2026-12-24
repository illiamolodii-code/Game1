#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AshCharacter.generated.h"

class AAshWorld;
class UAshArms;
class UCameraComponent;
class UPointLightComponent;
class UStaticMeshComponent;

/** First-person warrior: always running, triple jump, one dash that recharges, slide, vault, wall run, wall jump,
    ledge grab, a chain with a hook, and free climbing on anything. The hook, the hands and the test ground are in AshParkour.cpp. */
UCLASS()
class GAME1_API AAshCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AAshCharacter();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void Landed(const FHitResult& Hit) override;

	void Hurt(float Damage, const FVector& Push);
	void Bless(const FVector& Checkpoint);
	/** Out of hell: back to the place where the game began. */
	void Rise();
	/** One key: to the middle of the map, on the surface, from anywhere. */
	void GoToCentre();
	void Shake(float Amount) { ShakeAmount = FMath::Max(ShakeAmount, Amount); }
	/** Sword and crossbow, off for now (ash.Weapons 1 before the level starts brings them back). */
	static bool HasWeapons();
	bool IsDead() const { return Health <= 0.f; }

	static constexpr int32 MaxAirJumps = 2; // a triple jump in all
	static constexpr int32 MaxDashes = 1;
	/** Full dashes plus the part of the next one that has recharged. */
	float Dashes = MaxDashes;
	float Health = 100.f, Stamina = 100.f, Mana = 100.f, MaxStamina = 100.f;
	bool bCanHook = false; // something in reach of the hook is under the aiming dot
	float HurtFlash = 0.f, DeadTime = 0.f, HitMark = 0.f;

private:
	enum class EState : uint8 { Free, WallRun, Grip, Mantle, Hook };
	enum class EHook : uint8 { Off, Out, Held, Back };

	void OnForward(float V) { InForward = V; }
	void OnRight(float V) { InRight = V; }
	void OnTurn(float V);
	void OnLook(float V);
	void OnTurnRate(float V);
	void OnLookRate(float V);
	void JumpPressed();
	void SlideOn();
	void SlideOff();
	void GripOn() { bGrip = true; }
	void GripOff() { bGrip = false; }
	void ShootOn();
	void ShootOff() { bShoot = false; }
	void Dash();
	void EndDash();
	void Leap(float Speed);
	void TickMoveTest();
	void Shoot();
	void Zap();
	void Fireball();
	void Sword();

	bool Trace(FHitResult& Out, const FVector& From, const FVector& To) const;
	void TickFree(float Dt);
	void TickWallRun(float Dt);
	void TickGrip(float Dt);
	void TickMantle(float Dt);
	bool TryWallRun();
	bool TryGrip();
	bool TryMantle();
	bool TryLedge();
	bool TryVault();
	bool Haul(const FHitResult& Top, const FVector& Edge, const FVector& Dir, float Long, bool bInVault);
	bool WallKick();
	bool FindHook(FHitResult& Out) const;
	void HookPressed();
	void HookReleased();
	void TickHook(float Dt);
	void TickSwing(float Dt);
	void TickArms(float Dt, float Sway);
	void TickParkourTest(float Dt);
	void TickBridgeTest(float Dt);
	void Leave(const FVector& NewVelocity);
	void TickView(float Dt);
	void Respawn();
	FVector Muzzle() const;
	AAshWorld* Ash() const;

	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UPointLightComponent> HandLight;
	UPROPERTY() TObjectPtr<USceneComponent> Bow;
	UPROPERTY() TObjectPtr<USceneComponent> Blade;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> SwordArm;
	UPROPERTY() TObjectPtr<UAshArms> Arms; // empty while the weapons are in use, they bring their own hands

	EHook HookStep = EHook::Off;
	TWeakObjectPtr<UPrimitiveComponent> HookOn;
	FVector HookLocal = FVector::ZeroVector, HookGoal = FVector::ZeroVector, HookTip = FVector::ZeroVector;
	double RopeLong = 0.0;
	float HookBlocked = 0.f;
	bool bHookHit = false, bVault = false, bSlideWish = false;
	FVector LastWall = FVector::ZeroVector; // the wall used last, zero after landing: never the same one twice in a row
	FVector EdgePoint = FVector::ZeroVector, MantleDir = FVector::ForwardVector;
	float MantleLong = 0.24f, ExitSpeed = 450.f, KickLock = 0.f, CastTime = 0.f, ClimbClock = 0.f;

	// Grip and mantle targets live in the space of the thing being held, so they follow anything that moves
	TWeakObjectPtr<UPrimitiveComponent> Hold;
	FVector HoldPoint = FVector::ZeroVector, HoldNormal = FVector::ZeroVector;
	FVector WallNormal = FVector::ZeroVector, MantleFrom = FVector::ZeroVector, Checkpoint = FVector::ZeroVector, Start = FVector::ZeroVector;
	EState State = EState::Free;
	float InForward = 0.f, InRight = 0.f;
	float WallTime = 0.f, MantleTime = 0.f, GripWait = 0.f, SlideTime = 0.f, DashTime = 0.f;
	float Coyote = 0.f, JumpWish = 0.f;
	FVector DashDir = FVector::ZeroVector;
	float ShootWait = 0.f, SwordTime = 9.f, Kick = 0.f, Roll = 0.f, Bob = 0.f, ShakeAmount = 0.f, LightKick = 0.f;
	int32 AirJumps = MaxAirJumps;
	FVector SafeSpots[2] = {FVector::ZeroVector, FVector::ZeroVector}; // where the player stood lately, the older one last
	float SafeWait = 0.f;
	void TickSafety(float Dt);
	bool bGrip = false, bShoot = false;
};
