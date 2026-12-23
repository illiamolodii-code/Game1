#pragma once

#include "CoreMinimal.h"
#include "AshFigureMeshes.h"
#include "GameFramework/Actor.h"
#include "AshColossus.generated.h"

class AAshCharacter;
class AAshWorld;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UPrimitiveComponent;
class UStaticMeshComponent;

/** A sigil is a weak point: a carved, glowing rune disc set into the body. */
struct FAshSigil
{
	UStaticMeshComponent* Mesh = nullptr; // hidden box that takes the hits; kept alive by the owning actor
	UStaticMeshComponent* Visual = nullptr;
	int32 GlowSlot = 0;
	UPointLightComponent* Light = nullptr;
	float Health = 0.f, Full = 0.f;
	bool bLeg = false;
};

struct FAshShockwave
{
	FVector Centre = FVector::ZeroVector;
	float Radius = 0.f;
	bool bHitHero = false;
};

/**
 * Colossus: hidden boxes for collision, sculpted stone from AshFigure for the eye. The fight is one rule in three steps:
 *  1. Break both leg sigils from the ground (any weapon). The giant kneels.
 *  2. Climb it. Any surface can be gripped; it keeps moving and tries to shake you off.
 *  3. Break the back and crown sigils with the sword.
 */
UCLASS()
class GAME1_API AAshColossus : public AActor
{
	GENERATED_BODY()

public:
	AAshColossus();
	virtual void Tick(float DeltaSeconds) override;

	void Setup(AAshWorld* InWorld, const FString& InName, float InSize, float InHealth, const FLinearColor& InRune, float InLeash);
	void HitPart(UPrimitiveComponent* Part, float Amount, bool bBlade);
	bool TrySword(const FVector& Eye, float Amount);
	void ResetFight();

	bool IsDead() const { return State == EState::Dying; }
	bool IsFighting() const { return State != EState::Dormant && State != EState::Dying; }
	bool IsShaking() const { return State == EState::Shake; }
	bool IsKneeling() const { return State == EState::Kneel; }
	/** 1 = untouched, 0 = dead. Counts the sigils that kill it. */
	float GetVitality() const;

	FString DisplayName;

private:
	enum class EState : uint8 { Dormant, Walk, Stomp, Slam, Hex, Kneel, Shake, Dying };

	struct FPose
	{
		float Thigh[2] = {0.f, 0.f}, Knee[2] = {0.f, 0.f}, Shoulder[2] = {0.f, 0.f}, Elbow[2] = {0.f, 0.f};
		float Lean = 0.f, Twist = 0.f, Head = 0.f;
	};

	USceneComponent* Joint(USceneComponent* Parent, const FVector& At);
	/** Invisible box to stand on, climb and hit. */
	void Block(USceneComponent* Parent, const FVector& Centre, const FVector& Size);
	UStaticMeshComponent* Dress(USceneComponent* Parent, AshFigure::EPart Part, bool bMirror = false);
	void PaintSigil(FAshSigil& S, bool bAlive);
	void Sigil(USceneComponent* Parent, const FVector& Centre, const FVector& Size, float InHealth, bool bLeg);
	void Damage(FAshSigil& S, float Amount);
	void Enter(EState Next);
	void Pose(float Dt);
	void Wave(const FVector& At);
	void TickWaves(float Dt);
	bool HeroAboard() const;
	AAshCharacter* Hero() const;

	UPROPERTY() TObjectPtr<AAshWorld> Ash;
	UPROPERTY() TObjectPtr<USceneComponent> Pelvis;
	UPROPERTY() TObjectPtr<USceneComponent> Torso;
	UPROPERTY() TObjectPtr<USceneComponent> Skull;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> Thighs;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> Knees;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> Shoulders;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> Elbows;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> WaveMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RuneMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DeadMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StoneMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ArmourMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MossMat;
	UPROPERTY() TObjectPtr<UPointLightComponent> EyeLight;

	TArray<FAshSigil> Sigils;
	TArray<FAshShockwave> Waves;
	FPose Now;
	FVector Home = FVector::ZeroVector;
	FLinearColor Rune = FLinearColor::White;
	EState State = EState::Dormant;
	float Size = 1.f, Leash = 9000.f;
	float StateTime = 0.f, Gait = 0.f, Rest = 0.f, AboardTime = 0.f, Hip = 0.f;
	int32 Side = 0, Fired = 0;
	bool bStruck = false;
};
