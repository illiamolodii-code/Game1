#pragma once

#include "CoreMinimal.h"

class AActor;
class UMaterialInterface;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** Sculpted shapes for the hero's weapons, the colossi and the wraiths. Built once from code, shared by every actor. */
namespace AshFigure
{
	enum class EPart : uint8
	{
		Sword, Crossbow,                                     // view-model; the crossbow comes with the whole left arm, the sword with the hand only
		SwordArm,                                            // right forearm: wrist at the origin, elbow along +X
		Pelvis, Torso, Skull, Thigh, Shin, Shoulder, Forearm, // giant of Size 1; limbs are the +Y side, mirror with scale Y = -1
		SigilDisc,                                           // rune disc in a 200x200 cm square, faces +Z, 100 cm deep below its face
		Wraith,
		Quarrel, Orb, Shard, Arc,                            // projectiles and magic; Orb, Shard and Arc fill a 100 cm cube
		Num
	};

	enum class EMat : uint8 { Stone, Armour, Moss, Glow, Steel, Leather, Wood, Cord, Bone, Cloth, Num };

	UStaticMesh* Mesh(EPart Part);

	/** Adds the shape without collision. Paint is asked once for every kind of surface the shape really has. */
	UStaticMeshComponent* Attach(AActor* InOwner, USceneComponent* Parent, EPart Part, const FVector& At, const FVector& Scale, bool bShadow,
		TFunctionRef<UMaterialInterface*(EMat)> Paint);
}
