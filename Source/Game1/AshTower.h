#pragma once

#include "CoreMinimal.h"
#include "Core/AshTowerCore.h"
#include "GameFramework/Actor.h"
#include "AshTower.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

/** The giant dark tower on the horizon and the many-coloured lightning that circles it for ever. */
UCLASS()
class GAME1_API AAshTower : public AActor
{
	GENERATED_BODY()

public:
	AAshTower();
	void Build();
	/** Colour of the light the bolts throw, for the sky behind. */
	const FLinearColor& GetSpark() const { return Spark; }
	void Update(float Dt, float Storm, float Flash, bool bUnderground);

private:
	struct FStrike { FVector From, To; float Age = 0.f, Life = 0.f, Wait = 0.f; int32 Hue = 0, Seed = 0; };

	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Stone;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Bolts; // one per colour

	TArray<FTransform> Links[ash::tower::Hues];
	FStrike Strikes[4];
	FLinearColor Spark = FLinearColor::Black;
	float Clock = 0.f;
	int32 Step = -1;
};
