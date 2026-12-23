#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AshCombat.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;

/** Lightning: a jagged chain of glowing links with real shadow-casting lights along it. */
UCLASS()
class GAME1_API AAshBolt : public AActor
{
	GENERATED_BODY()

public:
	AAshBolt();
	virtual void Tick(float DeltaSeconds) override;
	static void Fire(UWorld* InWorld, const FVector& From, const FVector& To, const FLinearColor& Color, float Life, float Width, float Candelas, float LightRadius);

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Chain;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Lights;
	float Age = 0.f, LifeTime = 0.3f, Power = 0.f;
};

UENUM()
enum class EAshShot : uint8 { Quarrel, Fireball, Hex };

UCLASS()
class GAME1_API AAshProjectile : public AActor
{
	GENERATED_BODY()

public:
	AAshProjectile();
	static void Launch(AActor* Shooter, EAshShot InKind, const FVector& From, const FVector& Velocity);

private:
	UFUNCTION() void OnHit(UPrimitiveComponent* HitComp, AActor* Other, UPrimitiveComponent* OtherComp, FVector Impulse, const FHitResult& Hit);

	UPROPERTY() TObjectPtr<USphereComponent> Body;
	UPROPERTY() TObjectPtr<UProjectileMovementComponent> Flight;
	UPROPERTY() TObjectPtr<UPointLightComponent> Glow;
	EAshShot Kind = EAshShot::Quarrel;
	bool bSpent = false;
};

/** Small restless spirit that guards the ruins. */
UCLASS()
class GAME1_API AAshWraith : public AActor
{
	GENERATED_BODY()

public:
	AAshWraith();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	void Hurt(float Damage, const FVector& Push);

private:
	UPROPERTY() TObjectPtr<USphereComponent> Body;
	UPROPERTY() TObjectPtr<UPointLightComponent> Glow;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Figure;
	FVector Home = FVector::ZeroVector, Speed = FVector::ZeroVector;
	float Health = 30.f, Bite = 0.f, Clock = 0.f;
};

namespace AshCombat
{
	/** Routes damage to whatever was hit. bBlade: the sword is the only thing that breaks upper sigils. */
	void Damage(AActor* Target, UPrimitiveComponent* Part, float Amount, bool bBlade, const FVector& Push);
}
