#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "AshGameMode.generated.h"

UCLASS()
class GAME1_API AAshGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AAshGameMode();
	virtual void RestartPlayer(AController* NewPlayer) override;
};
