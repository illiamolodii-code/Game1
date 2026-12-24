#include "AshArms.h"

#include "AshMeshBuilder.h"
#include "AshUtil.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Core/AshArmsCore.h"
#include "UObject/Package.h"

namespace
{
	constexpr int32 MaxLinks = 150;

	void Add(FAshMeshBuilder& B, const ash::FHellMesh& M, int32 Slot)
	{
		const int32 First = B.NumVerts();
		const auto To = [](const ash::V3& P) { return FVector(P.X, P.Y, P.Z); };
		for (size_t K = 0; K < M.P.size(); ++K) { B.SetNormal(B.Vert(To(M.P[K]), FVector2D::ZeroVector, FLinearColor(M.Ao[K], M.Tone[K], 1.f, 1.f)), To(M.N[K])); }
		for (size_t K = 0; K + 2 < M.I.size(); K += 3)
		{
			const int32 X = M.I[K], Y = M.I[K + 1], Z = M.I[K + 2];
			const bool bOut = FVector::DotProduct(FVector::CrossProduct(To(M.P[Y]) - To(M.P[X]), To(M.P[Z]) - To(M.P[X])), To(M.N[X]) + To(M.N[Y]) + To(M.N[Z])) > 0.0;
			B.Tri(First + X, First + (bOut ? Y : Z), First + (bOut ? Z : Y), Slot);
		}
	}
	UStaticMesh* Keep(FAshMeshBuilder& B, int32 Slots)
	{
		TArray<UMaterialInterface*> Blank;
		Blank.SetNumZeroed(Slots);
		UStaticMesh* Made = B.Finish(GetTransientPackage(), Blank, false);
		Made->AddToRoot(); // no reference to any world, so it is safe to keep between play sessions
		return Made;
	}
	UStaticMesh* ArmMesh(bool bLeft, int32 Step)
	{
		static TWeakObjectPtr<UStaticMesh> Made[2][ash::arms::NumCurls];
		TWeakObjectPtr<UStaticMesh>& M = Made[bLeft][Step];
		if (!M.IsValid())
		{
			const ash::arms::FArm Shape = ash::arms::Arm(Step / float(ash::arms::NumCurls - 1), bLeft);
			FAshMeshBuilder B;
			for (int32 K = 0; K < ash::arms::NumPaints; ++K) { Add(B, Shape.Mesh[K], K); }
			M = Keep(B, ash::arms::NumPaints);
		}
		return M.Get();
	}
	UStaticMesh* SmallMesh(bool bHook)
	{
		static TWeakObjectPtr<UStaticMesh> Made[2];
		if (!Made[bHook].IsValid()) { FAshMeshBuilder B; Add(B, bHook ? ash::arms::Hook() : ash::arms::Link(), 0); Made[bHook] = Keep(B, 1); }
		return Made[bHook].Get();
	}
}

void UAshArms::Build()
{
	const auto Paint = [this](const TCHAR* Name, const FLinearColor& Color, float Rough, float Tile)
	{
		UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(this, Name, Color);
		Mat->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
		Mat->SetVectorParameterValue(TEXT("LocalScale"), FLinearColor(1.f, 1.f, 1.f));
		Mat->SetScalarParameterValue(TEXT("Rough"), Rough);
		Mat->SetScalarParameterValue(TEXT("Tile"), Tile);
		return Mat;
	};
	UMaterialInstanceDynamic* Paints[ash::arms::NumPaints] = {
		Paint(TEXT("M_Metal"), FLinearColor(0.017f, 0.018f, 0.023f), 0.40f, 26.f),
		Paint(TEXT("M_Metal"), FLinearColor(0.30f, 0.31f, 0.36f), 0.38f, 26.f),
		Paint(TEXT("M_Leather"), FLinearColor(0.012f, 0.011f, 0.013f), 0.75f, 14.f)};
	const auto Ready = [](UPrimitiveComponent* C)
	{
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCastShadow(false);
		C->bAffectDynamicIndirectLighting = false;
		C->bAffectDistanceFieldLighting = false;
		C->SetLightingChannels(true, true, false); // the second channel: a light of their own
		C->RegisterComponent();
	};
	for (int32 H = 0; H < 2; ++H)
	{
		for (int32 K = 0; K < ash::arms::NumCurls; ++K) { ArmMesh(H == 1, K); } // all shapes now, so that no hand stutters later
		Arms[H] = NewObject<UStaticMeshComponent>(this);
		Arms[H]->SetupAttachment(this);
		Arms[H]->SetStaticMesh(ArmMesh(H == 1, 0));
		for (int32 K = 0; K < ash::arms::NumPaints; ++K) { Arms[H]->SetMaterial(K, Paints[K]); }
		Ready(Arms[H]);
	}
	UMaterialInstanceDynamic* Iron = Paint(TEXT("M_Metal"), FLinearColor(0.80f, 0.82f, 0.90f), 0.5f, 26.f);
	Hook = NewObject<UStaticMeshComponent>(this);
	Hook->SetupAttachment(this);
	Hook->SetUsingAbsoluteLocation(true); Hook->SetUsingAbsoluteRotation(true); Hook->SetUsingAbsoluteScale(true);
	Hook->SetStaticMesh(SmallMesh(true));
	Hook->SetMaterial(0, Iron);
	Hook->SetVisibility(false);
	Ready(Hook);
	Links = NewObject<UInstancedStaticMeshComponent>(this);
	Links->SetupAttachment(this);
	Links->SetUsingAbsoluteLocation(true); Links->SetUsingAbsoluteRotation(true); Links->SetUsingAbsoluteScale(true);
	Links->SetStaticMesh(SmallMesh(false));
	Links->SetMaterial(0, Iron);
	Links->SetVisibility(false);
	Ready(Links);
	TArray<FTransform> None;
	None.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), MaxLinks);
	Links->AddInstances(None, false);

	// Black steel is lost in the night: two cold lights that touch nothing but the arms and the chain draw their edges
	const FVector Where[2] = {FVector(75.0, -45.0, 40.0), FVector(20.0, 60.0, 35.0)};
	for (int32 I = 0; I < 2; ++I)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this);
		L->SetMobility(EComponentMobility::Movable);
		L->SetupAttachment(this);
		L->SetRelativeLocation(Where[I]);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(I ? 4.f : 4.5f);
		L->SetLightColor(I ? FLinearColor(1.f, 0.45f, 0.40f) : FLinearColor(0.60f, 0.75f, 1.f)); // sky from the left, moon from the right
		L->SetAttenuationRadius(I ? 260.f : 1500.f);
		L->SetSourceRadius(9.f);
		L->SetCastShadows(false);
		L->SetAffectGlobalIllumination(false);
		L->SetLightingChannels(false, true, false);
		L->RegisterComponent();
	}
}

void UAshArms::Pose(float Dt, const FAshHand (&Hands)[2], float Speed)
{
	const FTransform Eye = GetComponentTransform();
	const float K = 1.f - FMath::Exp(-Dt * Speed);
	for (int32 H = 0; H < 2; ++H)
	{
		const FAshHand& Want = Hands[H];
		FVector P = Want.At;
		FQuat Q = Want.Rot.Quaternion();
		if (Want.bPlaced)
		{
			P = Eye.InverseTransformPosition(Want.Place.GetLocation());
			Q = Eye.InverseTransformRotation(Want.Place.GetRotation());
			P = P.GetClampedToMaxSize(108.0); // an arm is only so long
		}
		else if (H == 1) { P.Y = -P.Y; Q = FRotator(Want.Rot.Pitch, -Want.Rot.Yaw, -Want.Rot.Roll).Quaternion(); }
		const float Quick = Want.bPlaced ? 1.f - FMath::Exp(-Dt * 26.f) : K;
		At[H] = FMath::Lerp(At[H], P, static_cast<double>(Quick));
		Turn[H] = FQuat::Slerp(Turn[H], Q, Quick);
		Curl[H] = FMath::Lerp(Curl[H], Want.Curl, Quick);
		Arms[H]->SetRelativeLocationAndRotation(At[H], Turn[H]);
		const int32 Step = FMath::Clamp(FMath::RoundToInt32(Curl[H] * (ash::arms::NumCurls - 1)), 0, ash::arms::NumCurls - 1);
		if (Step != Shown[H]) { Shown[H] = Step; Arms[H]->SetStaticMesh(ArmMesh(H == 1, Step)); }
	}
}

FVector UAshArms::Fist() const { return Arms[1] ? Arms[1]->GetComponentTransform().TransformPosition(FVector(9.0, 0.0, -3.0)) : GetComponentLocation(); }

void UAshArms::Chain(bool bShow, const FVector& Tip, float Slack)
{
	if (!Links) { return; }
	if (Links->IsVisible() != bShow) { Links->SetVisibility(bShow); Hook->SetVisibility(bShow); }
	if (!bShow) { return; }
	const FVector From = Fist(), Way = Tip - From;
	const double Long = Way.Size();
	const int32 Num = FMath::Clamp(FMath::CeilToInt32(Long / 13.0), 1, MaxLinks);
	const double Each = Long / Num;
	const auto On = [&](double T) { return From + Way * T - FVector(0.0, 0.0, Slack * 4.0 * T * (1.0 - T)); };
	TArray<FTransform> Now;
	Now.Reserve(MaxLinks);
	for (int32 I = 0; I < MaxLinks; ++I)
	{
		if (I >= Num) { Now.Emplace(FQuat::Identity, Tip, FVector::ZeroVector); continue; }
		const FVector A = On(double(I) / Num), B = On(double(I + 1) / Num);
		const double Thick = 0.13 * FMath::Max(1.0, FVector::Dist(A, From) / 900.0); // never thinner than a pixel
		Now.Emplace(FRotationMatrix::MakeFromX(B - A).ToQuat() * FQuat(FVector::ForwardVector, I % 2 ? UE_HALF_PI : 0.0), (A + B) * 0.5, FVector(Each / 100.0 * 1.06, Thick, Thick));
	}
	Links->BatchUpdateInstancesTransforms(0, Now, true, true, true);
	Hook->SetWorldLocationAndRotation(Tip, FRotationMatrix::MakeFromX(Way).ToQuat());
	Hook->SetWorldScale3D(FVector(FMath::Max(1.0, Long / 1100.0)));
}
