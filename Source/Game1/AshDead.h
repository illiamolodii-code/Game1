#pragma once

#include "CoreMinimal.h"
#include "Core/AshDeadCore.h"
#include "GameFramework/Actor.h"
#include "AshDead.generated.h"

class UInstancedStaticMeshComponent;

/** The dead all over the map, their heaps, and the vultures that circle above the heaps. */
UCLASS()
class GAME1_API AAshDead : public AActor
{
	GENERATED_BODY()

public:
	AAshDead();
	void Build(const ash::FWorld& World, int32 InSeed);
	void Update(float Dt, const FVector& Eye, bool bUnderground);

private:
	struct FBird { FVector Centre; float R, Z, Turn, Speed, Size; };
	void Gather(const FVector& Eye);
	UInstancedStaticMeshComponent* Crowd(UStaticMesh* Mesh, bool bShadow);

	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Close; // one per pose, full detail
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Wide;  // the same poses, cheap
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Birds;

	const ash::FWorld* Core = nullptr;
	TArray<FTransform> HeapAt[ash::dead::NumPoses];
	TArray<FBird> Flock;
	FVector Last = FVector(1e9);
	float Clock = 0.f;
};
