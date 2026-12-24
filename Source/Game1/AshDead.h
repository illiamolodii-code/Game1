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
	/** More bodies for places that have their own, e.g. churches. Call before the first Update. */
	void Add(int32 Kind, const FTransform& At) { HeapAt[Kind].Add(At); }
	void AddPerch(const FVector& At, float Yaw);
	/** More vultures that circle above a place. */
	void AddFlock(const FVector& Centre, int32 Num);
	void Update(float Dt, const FVector& Eye, bool bUnderground);

private:
	struct FBird { FVector Centre; float R, Z, Turn, Speed, Size; };
	void Gather(const FVector& Eye);
	UInstancedStaticMeshComponent* Crowd(UStaticMesh* Mesh, bool bShadow);

	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Close; // one per pose, full detail
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Wide;  // the same poses, cheap
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Birds;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Sitting;

	const ash::FWorld* Core = nullptr;
	TArray<FTransform> HeapAt[ash::dead::NumPoses];
	TArray<FBird> Flock;
	FVector Last = FVector(1e9);
	float Clock = 0.f;
};
