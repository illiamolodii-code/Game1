#pragma once

#include "CoreMinimal.h"
#include "Core/AshGorgeCore.h"
#include "GameFramework/Actor.h"
#include "AshGorge.generated.h"

class AAshDead;
class UMaterialInterface;

/** The gorge under the broken bridge. Shapes: Core/AshGorgeCore.h. */
UCLASS()
class GAME1_API AAshGorge : public AActor
{
	GENERATED_BODY()

public:
	AAshGorge();
	void Build(const ash::FWorld& World, UMaterialInterface* Blood, AAshDead* Dead, TArray<TObjectPtr<UMaterialInstanceDynamic>>& WetMats);
	/** 0 outside .. 1 above or inside the gorge, for the mist. */
	static float Inside(const ash::FWorld& World, const FVector& Eye);

private:
	void Piece(ash::FHellMesh Mesh, UMaterialInterface* Mat, bool bCollide, bool bShadow);
};
