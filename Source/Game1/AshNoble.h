#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AshNoble.generated.h"

class UCapsuleComponent;
class UPointLightComponent;
class UStaticMeshComponent;

/**
 * The undead nobleman, a boss to be. For now he only stands there: no reactions, no damage, no words.
 * His shape is in Core/AshNobleCore.h. Spawn him with his feet on the ground; he looks along +X.
 * Look check without a human: run the game with -AshNoble, it saves Saved/Shots/noble0..6.png and quits.
 */
UCLASS()
class GAME1_API AAshNoble : public AActor
{
	GENERATED_BODY()

public:
	AAshNoble();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void TickShots(float Dt);

	UPROPERTY() TObjectPtr<UCapsuleComponent> Body;
	UPROPERTY() TObjectPtr<USceneComponent> Feet;              // everything that sways
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts; // by ash::noble::EPart
	UPROPERTY() TObjectPtr<UPointLightComponent> Candle;
	float Clock = 0.f;
};
