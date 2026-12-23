#include "AshGameMode.h"

#include "AshCharacter.h"
#include "AshHUD.h"
#include "AshWorld.h"
#include "Engine/World.h"

AAshGameMode::AAshGameMode()
{
	DefaultPawnClass = AAshCharacter::StaticClass();
	HUDClass = AAshHUD::StaticClass();
}

void AAshGameMode::RestartPlayer(AController* NewPlayer)
{
	// An AshWorld placed in the level by hand wins; otherwise one is spawned, so any empty map works.
	AAshWorld* Ash = AAshWorld::Get(GetWorld());
	if (!Ash) { Ash = GetWorld()->SpawnActor<AAshWorld>(); }
	Ash->Build(); // the ground has to exist before the player does
	RestartPlayerAtTransform(NewPlayer, Ash->GetSpawnTransform());
}
