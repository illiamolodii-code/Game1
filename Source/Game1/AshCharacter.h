#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AshCharacter.generated.h"

class AAshWorld;
class UCameraComponent;
class UPointLightComponent;
class UStaticMeshComponent;

/** First-person warrior: always running, triple jump, one dash that recharges, slide, wall run, ledge grab and free climbing on anything. */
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
	float HurtFlash = 0.f, DeadTime = 0.f, HitMark = 0.f;

private:
	enum class EState : uint8 { Free, WallRun, Grip, Mantle };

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
	bool bGrip = false, bShoot = false, bWallUsed = false;
};
