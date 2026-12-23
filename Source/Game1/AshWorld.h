#pragma once

#include "CoreMinimal.h"
#include "Core/AshSynthCore.h"
#include "Core/AshWorldCore.h"
#include "GameFramework/Actor.h"
#include "AshWorld.generated.h"

class AAshCharacter;
class AAshColossus;
class UAshSynthComponent;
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
	float GroundZ(const FVector& At) const; // cm
	void Sfx(ash::ESfx Sound, float Gain = 1.f);
	void Say(const FString& Text, float Seconds = 5.f);
	void OnColossusSlain(AAshColossus* Dead);
	void ResetFights();
	AAshColossus* NearestColossus(const FVector& From) const;

	/** Changes trees, rocks, ruins and fine relief. The map itself is authored in AshWorldCore.h. */
	UPROPERTY(EditAnywhere, Category = "Ash|World") int32 Seed = 1337;
	/** Internal vertical resolution. Lower means bigger pixels. */
	UPROPERTY(EditAnywhere, Category = "Ash|Look", meta = (ClampMin = 120)) int32 PixelLines = 400;
	/** Overall brightness in stops. */
	UPROPERTY(EditAnywhere, Category = "Ash|Look") float Exposure = 0.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float SunLux = 5.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float StormSunLux = 0.7f;
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float LightningLux = 45.f;
	/** 0 = matte world, 1 = soaked stone and mirror puddles. Storms push it to 1. */
	UPROPERTY(EditAnywhere, Category = "Ash|Light") float BaseWetness = 0.45f;
	UPROPERTY(EditAnywhere, Category = "Ash|Performance") bool bGrassShadows = true;
	/** Scales grass density; the first thing to lower on a weak GPU. */
	UPROPERTY(EditAnywhere, Category = "Ash|Performance", meta = (ClampMin = 0, ClampMax = 1)) float GrassDensity = 1.f;

	FString Message;
	float MessageTime = 0.f;
	int32 Slain = 0;
	bool bMaterialsMissing = false;

private:
	void BuildTerrain();
	void BuildBoxes();
	void BuildLook();
	UStaticMesh* MakeClump(int32 Blades, float Radius, float Height, float Width);
	void MakeRing(FAshGrassRing& Ring, int32 InCount, float InCell, float InSpacing, UStaticMesh* InMesh, bool bShadow);
	int32 UpdateRing(FAshGrassRing& Ring, const FVector& Eye, int32 Budget);
	void TickWeather(float Dt, const AAshCharacter* Hero);
	void Strike(const FVector& Eye);

	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Flash;
	UPROPERTY() TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY() TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY() TObjectPtr<UPostProcessComponent> Post;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Dome;
	UPROPERTY() TObjectPtr<UAshSynthComponent> Synth;
	UPROPERTY() TArray<TObjectPtr<AAshColossus>> Colossi;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> WetMats;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TerrainMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GrassMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SkyMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> WaterMat;

	ash::FWorld Core;
	FAshGrassRing Near, Far;
	TArray<FAshShrine> Shrines;
	TArray<float> Thunder; // countdowns: sound travels slower than light
	float Storm = 0.f, NextStrike = 6.f, FlashAge = 99.f, Clock = 0.f, OldScreenPercentage = 0.f;
	bool bBuilt = false;
};
