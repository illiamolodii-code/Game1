#pragma once

#include "CoreMinimal.h"
#include "Core/AshWorldCore.h"

class UStaticMesh;
class UMaterialInterface;

/**
 * Natural-looking static meshes generated at run time. Every shape is deterministic: same arguments, same mesh.
 * Vertex colours reach the shader exactly as described here (the sRGB step of the mesh build is undone):
 *   stone and rock: R = baked occlusion, G = random tone 0.6..1 per stone, B = 1; white means "nothing baked".
 *   conifer leaves: R = occlusion (dark near the trunk), G = random tone per branch, B = sway weight 0 trunk .. 1 tip.
 *   grass, fern, bush: R = 0 root .. 1 tip, G = random tone per blade.
 * Stone and rock UVs are box projected, 1 UV = 1 m (StoneBlock, Rock: 1 UV = the whole cube).
 */
namespace AshMesh
{
	/** Boulder filling a 100 cm cube centred on the origin. Scale it to the box size. Box collision. */
	UStaticMesh* Rock(UObject* Outer, UMaterialInterface* Mat, int32 Variant);

	/** Trunk collision radius for a conifer of height 100 (the mesh itself has no collision). */
	inline constexpr float ConiferTrunkRadius = 1.7f;
	/** Whole tree, z = 0 ground .. 100 top; scale uniformly by height in metres. Slot 0 bark, slot 1 needles (masked, two-sided). */
	UStaticMesh* Conifer(UObject* Outer, UMaterialInterface* BarkMat, UMaterialInterface* LeafMat, int32 Variant);
	/** The same tree (same Variant, same silhouette) for the distance. */
	UStaticMesh* ConiferFar(UObject* Outer, UMaterialInterface* BarkMat, UMaterialInterface* LeafMat, int32 Variant);

	/** Broad and bare trees, by ash::EWood (all but Fir); same scale and slots as Conifer. bFar: the cheap one for the distance. */
	UStaticMesh* Tree(UObject* Outer, UMaterialInterface* BarkMat, UMaterialInterface* LeafMat, int32 Wood, int32 Variant, bool bFar);

	/** One weathered hewn block, exactly a 100 cm cube. For boxes whose sides differ by less than about 2 times. */
	UStaticMesh* StoneBlock(UObject* Outer, UMaterialInterface* Mat, int32 Variant);

	enum class EStone : uint8
	{
		Block,    // one hewn block
		Slab,     // flat deck or beam made of paving slabs
		Column,   // round drums under a square capital
		Broken,   // round drums without a capital
		Masonry,  // coursed blocks: walls, piers, towers
		Monolith  // rough standing stone
	};

	/**
	 * What to build for one structure box. The mesh is made at its true size, so joints and chips never stretch;
	 * boxes of nearly the same size share one mesh. Place it at the box centre with the box yaw and Scale (about 0.85..1.2).
	 */
	struct FStonePick
	{
		EStone Kind = EStone::Block;
		FIntVector Steps = FIntVector::ZeroValue; // rounded size on a logarithmic scale
		int32 Variant = 0;
		FVector Scale = FVector::OneVector;       // for the instance; not part of the identity

		uint64 Key() const
		{
			return static_cast<uint64>(Kind) | static_cast<uint64>(Variant & 0xff) << 8
				| static_cast<uint64>(Steps.X & 0xfff) << 16 | static_cast<uint64>(Steps.Y & 0xfff) << 28 | static_cast<uint64>(Steps.Z & 0xfff) << 40;
		}
	};
	/** Chooses by proportions. SizeM = full box size in metres, Hash = any number that differs per box,
	 * bCarries = this pillar holds a deck, so it gets a capital (in Structures() those are the EMat::Dark ones). */
	FStonePick PickStone(const FVector& SizeM, bool bCarries, int32 Hash);
	/** Origin at the box centre, walkable top exactly at the box top. Box collision equal to the full box. */
	UStaticMesh* Stone(UObject* Outer, UMaterialInterface* Mat, const FStonePick& Pick);

	/** Centimetres. Base at z = -25 so the clump can sit on a slope. 5 triangles per blade. No collision. */
	UStaticMesh* GrassClump(UObject* Outer, UMaterialInterface* Mat, int32 Blades, float Radius, float Height, float Width, int32 Variant);
	/** Dry bracken rosette, true size in cm: about 35 high, 65 radius, base at z = -8. Use with the grass material. */
	UStaticMesh* Fern(UObject* Outer, UMaterialInterface* Mat, int32 Variant);
	/** Leafless thorny bush, true size in cm: about 75 high, base at z = -8. */
	UStaticMesh* DeadBush(UObject* Outer, UMaterialInterface* Mat, int32 Variant);
	/** A handful of stones up to 25 cm in a 70 cm radius, partly sunk below z = 0. No collision. */
	UStaticMesh* Pebbles(UObject* Outer, UMaterialInterface* Mat, int32 Variant);
}
