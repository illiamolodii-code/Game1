#pragma once

#include "CoreMinimal.h"
#include "Core/AshSynthCore.h"
#include "Core/AshWorldCore.h"
#include "GameFramework/Actor.h"
#include "AshWorld.generated.h"

class AAshCharacter;
class AAshDead;
class AAshHell;
class UAshSynthComponent;
class AAshTower;
class UDirectionalLightComponent;
class UExponentialHeightFogComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UPostProcessComponent;
class USkyLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** A ring of grass cells that wraps around the player. */
struct FAshGrassRing
{
	int32 Count = 0;        // cells per side
	float Cell = 0.f;       // metres
	float Spacing = 0.f;    // metres between clumps
	bool bShadow = false;   // only the cells around the player cast shadows: the whole ring cost a third of the frame
	TArray<UInstancedStaticMeshComponent*> Comps; // kept alive by the owning actor
	TArray<FIntPoint> Where;
};

struct FAshShrine
{
	FVector Location = FVector::ZeroVector;
	UPointLightComponent* Light = nullptr;
	bool bTaken = false;
};

/** Builds the whole world from ash::FWorld and runs light, weather, grass and music. */
UCLASS()
class GAME1_API AAshWorld : public AActor
{
	GENERATED_BODY()

public:
	AAshWorld();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	static AAshWorld* Get(const UWorld* InWorld);

	void Build();
	FTransform GetSpawnTransform() const;
	/** True where nobody should ever be: under the ground, under hell or behind the wall around the world. */
	bool IsLost(const FVector& At) const;
	float GroundZ(const FVector& At) const; // cm
	void Sfx(ash::ESfx Sound, float Gain = 1.f);
	void Say(const FString& Text, float Seconds = 5.f);

	/** Changes trees, rocks, ruins and fine relief. The map itself is authored in AshWorldCore.h. */
	UPROPERTY(EditAnywhere, Category = "Ash|World") int32 Seed = 1337;
	/** Overall brightness in stops. */
	UPROPERTY(EditAnywhere, Category = "Ash|Look") float Exposure = 0.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float SunLux = 2.6f;
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float StormSunLux = 2.0f;
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float LightningLux = 18.f;
	/** 0 = matte world, 1 = soaked stone and mirror puddles. Storms push it to 1. */
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float BaseWetness = 0.45f;
	UPROPERTY(EditAnywhere, Category = "Ash|Performance") bool bGrassShadows = true;
	/** Scales grass density; the first thing to lower on a weak GPU. */
	UPROPERTY(EditAnywhere, Category = "Ash|Performance", meta = (ClampMin = 0, ClampMax = 1)) float GrassDensity = 1.f;

	FString Message;
	float MessageTime = 0.f;
	bool bMaterialsMissing = false;

private:
	void BuildTerrain();
	void BuildBoxes();
	void BuildBorder();
	void TickWallTest(AAshCharacter* Hero);
	void BuildLook();
	void AddShrine(const FVector& Floor);
	void MakeRing(FAshGrassRing& Ring, int32 InCount, float InCell, float InSpacing, UStaticMesh* InMesh, bool bShadow);
	int32 UpdateRing(FAshGrassRing& Ring, const FVector& Eye, int32 Budget);
	void TickWeather(float Dt, const AAshCharacter* Hero);
	void Strike(const FVector& Eye, float Bearing = -1.f);
	void TickShots(float Dt, AAshCharacter* Hero);
	void TickBench(float Dt);

	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Flash;
	UPROPERTY() TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY() TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY() TObjectPtr<UPostProcessComponent> Post;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Dome;
	UPROPERTY() TObjectPtr<UAshSynthComponent> Synth;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> WetMats;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TerrainMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GrassMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SkyMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> WaterMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PostMat; // palette, rain and ground mist

	UPROPERTY() TObjectPtr<AAshHell> Hell;
	UPROPERTY() TObjectPtr<AAshDead> Dead;
	UPROPERTY() TObjectPtr<AAshTower> Tower;

	ash::FWorld Core;
	FAshGrassRing Near, Far;
	TArray<FAshShrine> Shrines;
	TArray<float> Thunder; // countdowns: sound travels slower than light
	float Rush = 0.f;
	FVector RainDrift = FVector::ZeroVector; // smoothed speed of the player
	float RainDrop = 0.f, MistFloor = 0.f, GorgeMist = 0.f;
	float Storm = 0.f, NextStrike = 6.f, FlashAge = 99.f, Clock = 0.f, OldScreenPercentage = 0.f;
	bool bBuilt = false;
	int32 ActiveMode = -1;
	int32 ShotIndex = 0, ShotFrames = 0;
	float ShotTime = 0.f;
};
