#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AshChurch.generated.h"

namespace ash { struct FWorld; }
class AAshDead;
class UPointLightComponent;

/** The ruined gothic churches: masonry, glass, candles, bishops. Shapes and places come from Core/AshChurchCore.h. */
UCLASS()
class GAME1_API AAshChurch : public AActor
{
	GENERATED_BODY()

public:
	AAshChurch();
	void Build(const ash::FWorld& World, int32 Seed, AAshDead* Dead);
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Lights;
	TArray<float> Power; // candelas of each light
	float Clock = 0.f;
};
