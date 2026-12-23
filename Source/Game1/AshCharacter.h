#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AshCharacter.generated.h"

class AAshWorld;
class UCameraComponent;
class UPointLightComponent;
class UStaticMeshComponent;

/** First-person warrior: sprint, slide, double jump, dash, wall run, ledge grab and free climbing on anything, colossi included. */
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
	void Shake(float Amount) { ShakeAmount = FMath::Max(ShakeAmount, Amount); }
	bool IsDead() const { return Health <= 0.f; }
	/** The actor under the hands or feet. */
	AActor* GetFooting() const;

	float Health = 100.f, Stamina = 100.f, Mana = 100.f, MaxStamina = 100.f;
	float HurtFlash = 0.f, DeadTime = 0.f, HitMark = 0.f;

private:
	enum class EState : uint8 { Free, WallRun, Grip, Mantle };

	void OnForward(float V) { InForward = V; }
	void OnRight(float V) { InRight = V; }
	void OnTurn(float V) { AddControllerYawInput(V * 0.35f); }
	void OnLook(float V) { AddControllerPitchInput(V * 0.35f); }
	void OnTurnRate(float V) { AddControllerYawInput(V * 70.f * GetWorld()->GetDeltaSeconds()); }
	void OnLookRate(float V) { AddControllerPitchInput(-V * 55.f * GetWorld()->GetDeltaSeconds()); }
	void JumpPressed();
	void SprintOn() { bSprint = true; }
	void SprintOff() { bSprint = false; }
	void SlideOn();
	void SlideOff();
	void GripOn() { bGrip = true; }
	void GripOff() { bGrip = false; }
	void ShootOn() { bShoot = true; }
	void ShootOff() { bShoot = false; }
	void Dash();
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

	// Grip and mantle targets live in the space of the thing being held, so they follow a moving colossus
	TWeakObjectPtr<UPrimitiveComponent> Hold;
	FVector HoldPoint = FVector::ZeroVector, HoldNormal = FVector::ZeroVector;
	FVector WallNormal = FVector::ZeroVector, MantleFrom = FVector::ZeroVector, Checkpoint = FVector::ZeroVector;
	EState State = EState::Free;
	float InForward = 0.f, InRight = 0.f;
	float WallTime = 0.f, MantleTime = 0.f, GripWait = 0.f, SlideTime = 0.f, DashWait = 0.f;
	float ShootWait = 0.f, SwordTime = 9.f, Kick = 0.f, Roll = 0.f, Bob = 0.f, ShakeAmount = 0.f, LightKick = 0.f;
	bool bSprint = false, bGrip = false, bShoot = false, bAirJump = true, bWallUsed = false;
};
