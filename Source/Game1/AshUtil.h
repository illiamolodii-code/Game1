#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace AshU
{
	// Materials are created by Content/Python/ash_materials.py on the first editor start.
	inline UMaterialInterface* LoadAshMaterial(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/Ash/%s.%s"), Name, Name);
		return LoadObject<UMaterialInterface>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	inline UMaterialInstanceDynamic* MakeMaterial(UObject* Outer, const TCHAR* Name, const FLinearColor& Color)
	{
		UMaterialInterface* Base = LoadAshMaterial(Name);
		if (!Base)
		{
			Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Outer);
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		return Mid;
	}

	inline UStaticMesh* CubeMesh() { return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")); } // 100 cm

	inline UStaticMeshComponent* AddBox(AActor* InOwner, USceneComponent* Parent, const FVector& Centre, const FVector& SizeCm,
		UMaterialInterface* Material, bool bCollide)
	{
		UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(InOwner);
		Box->SetMobility(EComponentMobility::Movable);
		Box->SetStaticMesh(CubeMesh());
		Box->SetMaterial(0, Material);
		Box->SetupAttachment(Parent);
		Box->SetRelativeLocation(Centre);
		Box->SetRelativeScale3D(SizeCm / 100.0);
		if (bCollide) { Box->SetCollisionProfileName(TEXT("BlockAllDynamic")); }
		else { Box->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
		Box->RegisterComponent();
		return Box;
	}
}
