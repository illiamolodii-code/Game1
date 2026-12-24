#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AshBishop.generated.h"

class AAshWorld;
class UPointLightComponent;
class UShapeComponent;
class UStaticMeshComponent;

/**
 * A dead bishop for the ruined churches. Decoration only: he stirs a little and blocks the way, nothing else.
 * Spawn him with his feet (or the foot of his throne) on the floor, looking along +X, and call Setup(Kind) right after SpawnActor:
 * 0 leans on a crozier, 1 sits on a throne, 2 hangs in the air and blesses. His shape is in Core/AshBishopCore.h.
 * Look check without a human: run the game with -AshBishop, it saves Saved/Shots/bishop0..7.png and quits.
 */
UCLASS()
class GAME1_API AAshBishop : public AActor
{
	GENERATED_BODY()

public:
	AAshBishop();
	void Setup(int32 InKind);
	virtual void Tick(float DeltaSeconds) override;

	/** All three near the start with a candle each, for the pictures of -AshBishop. */
	static void Show(const AAshWorld& World);

private:
	void TickShots();

	UPROPERTY() TObjectPtr<USceneComponent> Feet;
	UPROPERTY() TArray<TObjectPtr<UShapeComponent>> Blocks;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Robe;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Head;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Hands[2]; // right, left
	FTransform HandAt[2];
	int32 Kind = INDEX_NONE;
	float Clock = 0.f;
	bool bShoots = false;
};
