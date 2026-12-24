#pragma once

#include "CoreMinimal.h"
#include "Core/AshHellCore.h"
#include "GameFramework/Actor.h"
#include "AshHell.generated.h"

class AAshCharacter;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;

/** The caves of flesh and bone under the world. The shape comes from ash::FHell, this puts it on screen. */
UCLASS()
class GAME1_API AAshHell : public AActor
{
	GENERATED_BODY()

public:
	AAshHell();
	void Build(int32 InSeed);
	/** Called by the world every frame, before the weather. */
	void Update(float Dt, AAshCharacter* Hero);

	/** 0 = under the sky, 1 = deep in hell. Moonlight, sky and rain fade by it. */
	float GetDepth() const { return Depth; }
	float GetBeat() const { return Beat; }
	/** Colour of the air: every hall has its own. */
	FLinearColor AirColor(const FVector& Eye) const;
	/** Height of the blood near the player, cm: the red mist lies on it. */
	float BloodZ(const FVector& Eye) const;
	FVector ShrineSpot() const;

private:
	void Piece(const ash::FHellMesh& Mesh, UMaterialInterface* Mat);
	UMaterialInstanceDynamic* Tissue(float Zone, const FLinearColor& Glow);
	UInstancedStaticMeshComponent* Crowd(UStaticMesh* Mesh, const TArray<FTransform>& At, float SeenTo);
	UPointLightComponent* Lamp(const FVector& Local, const FLinearColor& Color, float Candelas, float Radius, bool bShadow);
	void MoveMouths(const FVector& Eye);
	void TickShots(float Dt, AAshCharacter* Hero);

	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Living; // everything that feels the heart beat
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> HeartFlesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Mouths;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Teeth;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Heart;
	UPROPERTY() TObjectPtr<UPointLightComponent> HeartLight;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Lamps; // only lit while somebody is below

	ash::FHell Core;
	TArray<FTransform> MouthAt, MouthNow, TeethNow;
	float Depth = 0.f, Beat = 0.f, Clock = 0.f;
	bool bLit = true;
};
