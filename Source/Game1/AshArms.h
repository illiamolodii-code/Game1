#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "AshArms.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** Where one hand wants to be. Camera space, cm, given for the RIGHT hand; the left one is mirrored. */
struct FAshHand
{
	FVector At = FVector(44.0, 22.0, -25.0);
	FRotator Rot = FRotator(18.f, -12.f, 32.f);
	float Curl = 0.55f;                        // 0 open .. 1 fist
	bool bPlaced = false;                      // the hand rests on something: Place is used instead, in world space
	FTransform Place = FTransform::Identity;   // X = along the fingers, Z = back of the hand
};

/** The hero's arms in black plate, seen in first person, and the chain with the hook. Shapes: Core/AshArmsCore.h. */
UCLASS()
class GAME1_API UAshArms : public USceneComponent
{
	GENERATED_BODY()

public:
	void Build();
	/** Hands: 0 = right, 1 = left. */
	void Pose(float Dt, const FAshHand (&Hands)[2], float Speed);
	/** Chain from the left fist to the tip; Slack bends it. */
	void Chain(bool bShow, const FVector& Tip, float Slack);
	FVector Fist() const;

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Arms[2];
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Hook;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Links;
	FVector At[2] = {FVector(40.0, 24.0, -70.0), FVector(40.0, -24.0, -70.0)};
	FQuat Turn[2] = {FQuat::Identity, FQuat::Identity};
	float Curl[2] = {0.5f, 0.5f};
	int32 Shown[2] = {-1, -1};
};
