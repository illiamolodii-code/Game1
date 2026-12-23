#include "AshColossus.h"

#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshUtil.h"
#include "AshWorld.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	// Proportions of a giant of Size 1, centimetres. Total height is about 32 m.
	constexpr float ThighLen = 700.f, ShinLen = 760.f, TorsoLen = 1050.f;
	constexpr float WaveSpeed = 2100.f, WaveReach = 6500.f;
	constexpr int32 WaveBlocks = 56;
	constexpr float RunePower = 6.f;
}

AAshColossus::AAshColossus()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	USceneComponent* Base = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Base);
	Base->SetMobility(EComponentMobility::Movable);
}

USceneComponent* AAshColossus::Joint(USceneComponent* Parent, const FVector& At)
{
	USceneComponent* J = NewObject<USceneComponent>(this);
	J->SetMobility(EComponentMobility::Movable);
	J->SetupAttachment(Parent);
	J->SetRelativeLocation(At * Size);
	J->RegisterComponent();
	return J;
}

void AAshColossus::Block(USceneComponent* Parent, const FVector& Centre, const FVector& BoxSize)
{
	// Hidden components keep their collision, so traces, climbing and standing use exactly these boxes
	AshU::AddBox(this, Parent, Centre * Size, BoxSize * Size, nullptr, true)->SetVisibility(false);
}

UStaticMeshComponent* AAshColossus::Dress(USceneComponent* Parent, AshFigure::EPart Part, bool bMirror)
{
	return AshFigure::Attach(this, Parent, Part, FVector::ZeroVector, FVector(1.0, bMirror ? -1.0 : 1.0, 1.0) * Size, true, [this](AshFigure::EMat Mat) -> UMaterialInterface*
	{
		return Mat == AshFigure::EMat::Armour ? ArmourMat : Mat == AshFigure::EMat::Moss ? MossMat : Mat == AshFigure::EMat::Glow ? RuneMat : StoneMat;
	});
}

void AAshColossus::PaintSigil(FAshSigil& S, bool bAlive)
{
	S.Visual->SetMaterial(S.GlowSlot, bAlive ? RuneMat : DeadMat);
	S.Light->SetVisibility(bAlive);
}

void AAshColossus::Sigil(USceneComponent* Parent, const FVector& Centre, const FVector& BoxSize, float InHealth, bool bLeg)
{
	FAshSigil S;
	S.Mesh = AshU::AddBox(this, Parent, Centre * Size, BoxSize * Size, nullptr, true);
	S.Mesh->SetVisibility(false);

	// The disc covers the outer face of the box: backwards on the body, upwards on the crown
	const bool bUp = Centre.X > -100.0;
	const FVector Face = Centre + (bUp ? FVector(0.0, 0.0, BoxSize.Z * 0.5) : FVector(BoxSize.X * -0.5, 0.0, 0.0));
	const FVector Fit = bUp ? FVector(BoxSize.X * 0.5, BoxSize.Y * 0.5, BoxSize.Z) : FVector(BoxSize.Z * 0.5, BoxSize.Y * 0.5, BoxSize.X);
	int32 Slot = 0;
	S.Visual = AshFigure::Attach(this, Parent, AshFigure::EPart::SigilDisc, Face * Size, Fit * Size / 100.0, true, [this, &S, &Slot](AshFigure::EMat Mat) -> UMaterialInterface*
	{
		const bool bGlow = Mat == AshFigure::EMat::Glow;
		if (bGlow) { S.GlowSlot = Slot; }
		++Slot;
		return bGlow ? RuneMat : StoneMat;
	});
	if (!bUp) { S.Visual->SetRelativeRotation(FRotator(90.f, 0.f, 0.f)); }

	S.Light = NewObject<UPointLightComponent>(this);
	S.Light->SetMobility(EComponentMobility::Movable);
	S.Light->SetupAttachment(Parent);
	S.Light->SetRelativeLocation(Centre * Size * 1.0 + Centre.GetSafeNormal() * 220.0 * Size);
	S.Light->SetIntensityUnits(ELightUnits::Candelas);
	S.Light->SetIntensity(30.f);
	S.Light->SetLightColor(Rune);
	S.Light->SetAttenuationRadius(3500.f);
	S.Light->SetCastShadows(false); // four per giant: shadows here would cost far more than they show
	S.Light->SetMaxDrawDistance(30000.f);
	S.Light->SetMaxDistanceFadeRange(6000.f);
	S.Light->RegisterComponent();
	S.Health = S.Full = InHealth;
	S.bLeg = bLeg;
	Sigils.Add(S);
}

void AAshColossus::Setup(AAshWorld* InWorld, const FString& InName, float InSize, float InHealth, const FLinearColor& InRune, float InLeash)
{
	Ash = InWorld;
	DisplayName = InName;
	Size = InSize;
	Rune = InRune;
	Leash = InLeash;
	Home = GetActorLocation();
	RuneMat = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), Rune);
	RuneMat->SetScalarParameterValue(TEXT("Power"), RunePower);
	DeadMat = AshU::MakeMaterial(this, TEXT("M_Rock"), FLinearColor(0.03f, 0.03f, 0.03f));
	StoneMat = AshU::MakeMaterial(this, TEXT("M_Rock"), FLinearColor(0.245f, 0.23f, 0.2f));
	StoneMat->SetScalarParameterValue(TEXT("Tile"), 420.f);
	StoneMat->SetScalarParameterValue(TEXT("Wet"), 0.4f);
	ArmourMat = AshU::MakeMaterial(this, TEXT("M_Metal"), FLinearColor(0.23f, 0.19f, 0.14f)); // old bronze gone dark
	ArmourMat->SetScalarParameterValue(TEXT("Tile"), 380.f);
	ArmourMat->SetScalarParameterValue(TEXT("Rough"), 0.5f);
	ArmourMat->SetScalarParameterValue(TEXT("Wet"), 0.5f);
	MossMat = AshU::MakeMaterial(this, TEXT("M_Rock"), FLinearColor(0.09f, 0.11f, 0.035f));
	MossMat->SetScalarParameterValue(TEXT("Tile"), 160.f);
	MossMat->SetScalarParameterValue(TEXT("Rough"), 0.95f);
	MossMat->SetScalarParameterValue(TEXT("Wet"), 0.15f);
	for (UMaterialInstanceDynamic* Mat : {DeadMat.Get(), StoneMat.Get(), ArmourMat.Get(), MossMat.Get()})
	{
		// Texture coordinates follow the body, so the stone does not swim while the giant walks
		Mat->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
		Mat->SetVectorParameterValue(TEXT("LocalScale"), FLinearColor(Size, Size, Size));
	}

	// Hips and torso
	Pelvis = Joint(GetRootComponent(), FVector(0.f, 0.f, ThighLen + ShinLen));
	Block(Pelvis, FVector(0.f, 0.f, 60.f), FVector(480.f, 760.f, 300.f));
	Block(Pelvis, FVector(0.f, 0.f, 190.f), FVector(620.f, 900.f, 60.f)); // belt: a ledge to rest on
	Torso = Joint(Pelvis, FVector(0.f, 0.f, 200.f));
	Block(Torso, FVector(-20.f, 0.f, 230.f), FVector(460.f, 700.f, 440.f));
	Block(Torso, FVector(0.f, 0.f, 680.f), FVector(620.f, 1000.f, 500.f));
	Block(Torso, FVector(40.f, 0.f, TorsoLen - 80.f), FVector(520.f, 760.f, 140.f));
	for (int32 I = 0; I < 4; ++I) { Block(Torso, FVector(-330.f, 0.f, 170.f + 210.f * I), FVector(150.f, 130.f, 90.f)); } // spine steps
	for (const float Y : {-1.f, 1.f}) { Block(Torso, FVector(330.f, Y * 250.f, 700.f), FVector(60.f, 380.f, 340.f)); }

	// Head: hollow-eyed crown
	Skull = Joint(Torso, FVector(90.f, 0.f, TorsoLen));
	Block(Skull, FVector(0.f, 0.f, 150.f), FVector(360.f, 340.f, 340.f));
	Block(Skull, FVector(90.f, 0.f, 40.f), FVector(260.f, 260.f, 110.f));
	for (int32 I = 0; I < 5; ++I)
	{
		const float A = (I - 2) * 0.62f;
		Block(Skull, FVector(-150.f * FMath::Cos(A), 175.f * FMath::Sin(A), 380.f + 30.f * (I % 2)), FVector(50.f, 50.f, 190.f));
	}
	Dress(Pelvis, AshFigure::EPart::Pelvis);
	Dress(Torso, AshFigure::EPart::Torso);
	Dress(Skull, AshFigure::EPart::Skull);
	EyeLight = NewObject<UPointLightComponent>(this);
	EyeLight->SetMobility(EComponentMobility::Movable);
	EyeLight->SetupAttachment(Skull);
	EyeLight->SetRelativeLocation(FVector(420.f, 0.f, 180.f) * Size);
	EyeLight->SetIntensityUnits(ELightUnits::Candelas);
	EyeLight->SetLightColor(Rune);
	EyeLight->SetAttenuationRadius(6000.f);
	EyeLight->SetMaxDrawDistance(40000.f);
	EyeLight->SetMaxDistanceFadeRange(8000.f);
	EyeLight->RegisterComponent();

	for (int32 I = 0; I < 2; ++I)
	{
		const float Y = I ? 1.f : -1.f;
		Thighs.Add(Joint(Pelvis, FVector(0.f, Y * 250.f, 0.f)));
		Block(Thighs[I], FVector(0.f, 0.f, -ThighLen * 0.5f), FVector(300.f, 300.f, ThighLen));
		Block(Thighs[I], FVector(60.f, Y * 40.f, -ThighLen * 0.45f), FVector(280.f, 300.f, 330.f));
		Knees.Add(Joint(Thighs[I], FVector(0.f, 0.f, -ThighLen)));
		Block(Knees[I], FVector(0.f, 0.f, -ShinLen * 0.5f), FVector(260.f, 260.f, ShinLen));
		Block(Knees[I], FVector(70.f, 0.f, 20.f), FVector(260.f, 320.f, 220.f));
		Block(Knees[I], FVector(70.f, 0.f, -ShinLen + 60.f), FVector(520.f, 380.f, 120.f));
		Dress(Thighs[I], AshFigure::EPart::Thigh, I == 0);
		Dress(Knees[I], AshFigure::EPart::Shin, I == 0);
		Sigil(Knees[I], FVector(-140.f, 0.f, -ShinLen * 0.45f), FVector(90.f, 150.f, 230.f), InHealth * 0.35f, true); // calf

		Shoulders.Add(Joint(Torso, FVector(0.f, Y * 640.f, 860.f)));
		Block(Shoulders[I], FVector(0.f, 0.f, 60.f), FVector(480.f, 420.f, 260.f));
		Block(Shoulders[I], FVector(0.f, 0.f, -340.f), FVector(240.f, 240.f, 640.f));
		Elbows.Add(Joint(Shoulders[I], FVector(0.f, 0.f, -650.f)));
		Block(Elbows[I], FVector(0.f, 0.f, -330.f), FVector(270.f, 270.f, 660.f));
		Block(Elbows[I], FVector(0.f, 0.f, -740.f), FVector(380.f, 340.f, 300.f));
		Dress(Shoulders[I], AshFigure::EPart::Shoulder, I == 0);
		Dress(Elbows[I], AshFigure::EPart::Forearm, I == 0);
	}
	Sigil(Torso, FVector(-340.f, 210.f, 640.f), FVector(100.f, 210.f, 210.f), InHealth * 0.5f, false); // back
	Sigil(Skull, FVector(0.f, 0.f, 345.f), FVector(170.f, 170.f, 70.f), InHealth * 0.5f, false);        // crown

	WaveMesh = NewObject<UInstancedStaticMeshComponent>(this);
	WaveMesh->SetMobility(EComponentMobility::Movable);
	WaveMesh->SetUsingAbsoluteLocation(true);
	WaveMesh->SetUsingAbsoluteRotation(true);
	WaveMesh->SetupAttachment(GetRootComponent());
	WaveMesh->SetStaticMesh(AshFigure::Mesh(AshFigure::EPart::Shard));
	WaveMesh->SetMaterial(0, RuneMat);
	WaveMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WaveMesh->RegisterComponent();
	ResetFight();
	Pose(10.f);
}

AAshCharacter* AAshColossus::Hero() const { return Cast<AAshCharacter>(UGameplayStatics::GetPlayerPawn(this, 0)); }
bool AAshColossus::HeroAboard() const { const AAshCharacter* H = Hero(); return H && H->GetFooting() == this; }

float AAshColossus::GetVitality() const
{
	float Left = 0.f, Full = 0.f;
	for (const FAshSigil& S : Sigils) { if (!S.bLeg) { Left += S.Health; Full += S.Full; } }
	return Full > 0.f ? Left / Full : 0.f;
}

void AAshColossus::ResetFight()
{
	if (State == EState::Dying) { return; }
	for (FAshSigil& S : Sigils)
	{
		S.Health = S.Full;
		PaintSigil(S, true);
	}
	Waves.Reset();
	SetActorLocation(Home);
	Enter(EState::Dormant);
}

void AAshColossus::Enter(EState Next)
{
	State = Next;
	StateTime = 0.f;
	bStruck = false;
	Fired = 0;
}

// ------------------------------------------------------------------------------------------- damage
void AAshColossus::HitPart(UPrimitiveComponent* Part, float Amount, bool bBlade)
{
	if (IsDead()) { return; }
	if (State == EState::Dormant) { Enter(EState::Walk); }
	for (FAshSigil& S : Sigils)
	{
		if (S.Mesh == Part && S.Health > 0.f && (S.bLeg || bBlade || !AAshCharacter::HasWeapons())) { Damage(S, Amount); return; }
	}
	Ash->Sfx(ash::ESfx::Hit, 0.35f);
}

bool AAshColossus::TrySword(const FVector& Eye, float Amount)
{
	if (IsDead()) { return false; }
	for (FAshSigil& S : Sigils)
	{
		FVector Closest;
		if (S.Health > 0.f && S.Mesh->GetClosestPointOnCollision(Eye, Closest) >= 0.f && FVector::Dist(Closest, Eye) < 340.0) { Damage(S, Amount); return true; }
	}
	return false;
}

void AAshColossus::Damage(FAshSigil& S, float Amount)
{
	S.Health = FMath::Max(0.f, S.Health - Amount);
	Ash->Sfx(ash::ESfx::Hit);
	if (AAshCharacter* H = Hero()) { H->HitMark = 1.f; }
	const FVector At = S.Light->GetComponentLocation();
	if (S.Health > 0.f) { return; }

	PaintSigil(S, false);
	Ash->Sfx(ash::ESfx::Break);
	AAshBolt::Fire(GetWorld(), At, At + FVector(0.0, 0.0, 2500.0), Rune, 0.7f, 40.f, 25000.f, 15000.f);

	if (GetVitality() <= 0.f)
	{
		Enter(EState::Dying);
		Waves.Reset();
		Ash->OnColossusSlain(this);
		return;
	}
	bool bLegsBroken = true;
	for (const FAshSigil& Other : Sigils) { bLegsBroken &= !Other.bLeg || Other.Health <= 0.f; }
	if (S.bLeg && bLegsBroken)
	{
		Enter(EState::Kneel);
		Ash->Say(TEXT("ВІН НА КОЛІНАХ. ЛІЗЬ! [E]"), 4.f);
	}
}

// ------------------------------------------------------------------------------------------- behaviour
void AAshColossus::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Ash || !Pelvis) { return; }
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	StateTime += Dt;
	Rest -= Dt;
	AAshCharacter* H = Hero();
	const FVector Here = GetActorLocation();
	const FVector To = H ? FVector(H->GetActorLocation() - Here) : FVector(1.0, 0.0, 0.0);
	const float Range = static_cast<float>(To.Size2D());
	const bool bAboard = HeroAboard();
	AboardTime = bAboard ? AboardTime + Dt : 0.f;

	auto Turn = [&](float Rate)
	{
		const FRotator Want(0.f, To.Rotation().Yaw, 0.f);
		SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), Want, Dt, Rate));
	};

	switch (State)
	{
	case EState::Dormant:
		if (H && !H->IsDead() && Range < Leash * 0.75f)
		{
			Enter(EState::Walk);
			Rest = 3.f;
			Ash->Say(DisplayName, 5.f);
			Ash->Sfx(ash::ESfx::Stomp, 1.f);
			H->Shake(1.f);
		}
		break;

	case EState::Walk:
	{
		const bool bGoHome = FVector::Dist2D(Here, Home) > Leash * 0.8 || Range > Leash * 1.8f;
		if (Range > Leash * 2.6f) { ResetFight(); break; }
		if (!bAboard) { Turn(26.f); }
		if (bAboard || (Range > 1100.f * Size && !bGoHome) || bGoHome)
		{
			// Aboard: it paces around the arena, which keeps the climb moving
			const FVector Dir = bGoHome ? (Home - Here).GetSafeNormal2D() : bAboard ? GetActorForwardVector() : To.GetSafeNormal2D();
			if (bAboard || bGoHome) { SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, Dir.Rotation().Yaw, 0.f), Dt, 26.f)); }
			const float Pace = 430.f * Size;
			SetActorLocation(Here + Dir * Pace * Dt);
			const float Old = Gait;
			Gait += Dt * 2.f / FMath::Sqrt(Size);
			if (FMath::FloorToInt32(Old / UE_PI) != FMath::FloorToInt32(Gait / UE_PI)) // a foot lands
			{
				const float Near = FMath::Clamp(1.f - Range / 9000.f, 0.f, 1.f);
				Ash->Sfx(ash::ESfx::Stomp, 0.2f + 0.5f * Near);
				if (H) { H->Shake(0.35f * Near); }
			}
		}
		if (bAboard && AboardTime > 3.5f) { Enter(EState::Shake); }
		else if (!bAboard && Rest <= 0.f && H && !H->IsDead())
		{
			const float Roll = FMath::FRand();
			Side = FVector::DotProduct(To, GetActorRightVector()) > 0.0 ? 1 : 0;
			Enter(Range > 3200.f * Size ? EState::Hex : Roll < 0.5f ? EState::Stomp : EState::Slam);
		}
		break;
	}
	case EState::Stomp: // wind-up 1.3 s, then a ring that has to be jumped over
		if (StateTime < 1.f) { Turn(14.f); }
		if (StateTime > 1.3f && !bStruck) { bStruck = true; Wave(Knees[Side]->GetComponentLocation()); }
		if (StateTime > 2.4f) { Rest = 1.6f; Enter(EState::Walk); }
		break;

	case EState::Slam: // the arm stays down for a moment: a second way up
		if (StateTime < 1.1f) { Turn(30.f); }
		if (StateTime > 1.45f && !bStruck)
		{
			bStruck = true;
			const FVector Fist = Elbows[Side]->GetComponentTransform().TransformPosition(FVector(0.f, 0.f, -800.f) * Size);
			Wave(Fist);
			if (H && FVector::Dist2D(H->GetActorLocation(), Fist) < 520.0 * Size && !bAboard) { H->Hurt(38.f, To.GetSafeNormal2D() * 1300.0 + FVector(0.0, 0.0, 600.0)); }
		}
		if (StateTime > 4.2f) { Rest = 1.2f; Enter(EState::Walk); }
		break;

	case EState::Hex: // three aimed orbs that light up the ground on their way
		Turn(20.f);
		if (H && StateTime > 0.9f + 0.55f * Fired && Fired < 3)
		{
			++Fired;
			const FVector From = EyeLight->GetComponentLocation();
			const FVector Aim = H->GetActorLocation() + H->GetVelocity() * 0.35;
			AAshProjectile::Launch(this, EAshShot::Hex, From, (Aim - From).GetSafeNormal() * 3600.0);
			Ash->Sfx(ash::ESfx::Zap, 0.7f);
		}
		if (StateTime > 3.2f) { Rest = 1.8f; Enter(EState::Walk); }
		break;

	case EState::Kneel:
		if (StateTime > 15.f)
		{
			for (FAshSigil& S : Sigils)
			{
				if (S.bLeg) { S.Health = S.Full * 0.6f; PaintSigil(S, true); }
			}
			Rest = 1.5f;
			Enter(EState::Walk);
		}
		break;

	case EState::Shake:
		if (H && bAboard) { H->Shake(0.3f); }
		if (StateTime > 2.6f) { AboardTime = -3.f; Rest = 1.f; Enter(EState::Walk); }
		break;

	case EState::Dying:
		if (StateTime > 14.f) { SetActorTickEnabled(false); } // the corpse stays as a landmark
		break;
	}

	Pose(Dt);
	TickWaves(Dt);

	const float Pulse = 0.75f + 0.25f * FMath::Sin(GetWorld()->GetTimeSeconds() * 2.4f);
	const float Awake = State == EState::Dormant ? 0.15f : State == EState::Dying ? FMath::Max(0.f, 1.f - StateTime * 0.4f) : State == EState::Hex ? 3.f : 1.f;
	EyeLight->SetIntensity(220.f * Awake * Pulse);
	RuneMat->SetScalarParameterValue(TEXT("Power"), RunePower * Awake * Pulse);
}

void AAshColossus::Pose(float Dt)
{
	FPose P;
	float Speed = 4.f;
	const float T = StateTime;
	auto Kneel = [&P]
	{
		P.Thigh[0] = 68.f; P.Knee[0] = -128.f; P.Thigh[1] = 62.f; P.Knee[1] = -126.f;
		P.Lean = -24.f; P.Head = -20.f;
		P.Shoulder[0] = P.Shoulder[1] = 34.f; P.Elbow[0] = P.Elbow[1] = 18.f;
	};
	switch (State)
	{
	case EState::Dormant: Kneel(); break;
	case EState::Kneel: Kneel(); P.Twist = 4.f * FMath::Sin(T * 1.3f); break;
	case EState::Dying: Kneel(); P.Lean = -58.f; P.Head = -45.f; Speed = 1.2f; break;
	case EState::Walk:
	case EState::Hex:
		if (State == EState::Walk)
		{
			for (int32 I = 0; I < 2; ++I)
			{
				const float S = FMath::Sin(Gait + (I ? UE_PI : 0.f)), C = FMath::Cos(Gait + (I ? UE_PI : 0.f));
				P.Thigh[I] = 22.f * S;
				P.Knee[I] = -10.f - 26.f * FMath::Max(0.f, C); // bends while the leg swings forward
				P.Shoulder[I] = -18.f * S;
				P.Elbow[I] = 16.f;
			}
			P.Twist = 5.f * FMath::Sin(Gait);
			P.Lean = -4.f;
		}
		else { P.Shoulder[0] = P.Shoulder[1] = 75.f; P.Elbow[0] = P.Elbow[1] = 40.f; P.Lean = 8.f; P.Head = -14.f; }
		break;
	case EState::Stomp:
		if (T < 1.2f) { P.Thigh[Side] = 74.f; P.Knee[Side] = -70.f; P.Lean = 9.f; }
		else { P.Lean = -8.f; Speed = 18.f; }
		break;
	case EState::Slam:
		if (T < 1.2f) { P.Shoulder[Side] = 172.f; P.Elbow[Side] = 12.f; P.Lean = 13.f; }
		else { P.Shoulder[Side] = 67.f; P.Lean = -52.f; P.Thigh[0] = P.Thigh[1] = 60.f; P.Knee[0] = P.Knee[1] = -115.f; Speed = T < 3.6f ? 14.f : 3.f; }
		break;
	case EState::Shake:
		P.Twist = 17.f * FMath::Sin(T * 5.5f);
		P.Lean = 7.f * FMath::Sin(T * 7.3f);
		P.Shoulder[0] = P.Shoulder[1] = 45.f;
		Speed = 9.f;
		break;
	}

	const float K = 1.f - FMath::Exp(-Speed * Dt);
	auto Ease = [K](float& From, float Goal) { From += (Goal - From) * K; };
	for (int32 I = 0; I < 2; ++I)
	{
		Ease(Now.Thigh[I], P.Thigh[I]); Ease(Now.Knee[I], P.Knee[I]);
		Ease(Now.Shoulder[I], P.Shoulder[I]); Ease(Now.Elbow[I], P.Elbow[I]);
	}
	Ease(Now.Lean, P.Lean); Ease(Now.Twist, P.Twist); Ease(Now.Head, P.Head);

	// Hip height comes from the longest leg, so at least one foot is always planted
	float Reach = 0.f;
	for (int32 I = 0; I < 2; ++I)
	{
		Thighs[I]->SetRelativeRotation(FRotator(Now.Thigh[I], 0.f, 0.f));
		Knees[I]->SetRelativeRotation(FRotator(Now.Knee[I], 0.f, 0.f));
		Shoulders[I]->SetRelativeRotation(FRotator(Now.Shoulder[I], 0.f, 0.f));
		Elbows[I]->SetRelativeRotation(FRotator(Now.Elbow[I], 0.f, 0.f));
		Reach = FMath::Max(Reach, ThighLen * FMath::Cos(FMath::DegreesToRadians(Now.Thigh[I])) + ShinLen * FMath::Cos(FMath::DegreesToRadians(Now.Thigh[I] + Now.Knee[I])));
	}
	Torso->SetRelativeRotation(FRotator(Now.Lean, Now.Twist, 0.f));
	Skull->SetRelativeRotation(FRotator(Now.Head, 0.f, 0.f));
	Hip = Reach;
	Pelvis->SetRelativeLocation(FVector(0.f, 0.f, Hip * Size));

	FVector At = GetActorLocation();
	At.Z = FMath::Lerp(At.Z, static_cast<double>(Ash->GroundZ(At)), static_cast<double>(FMath::Min(1.f, 6.f * Dt)));
	SetActorLocation(At);
}

// ------------------------------------------------------------------------------------------- shockwaves
void AAshColossus::Wave(const FVector& At)
{
	FAshShockwave W;
	W.Centre = FVector(At.X, At.Y, Ash->GroundZ(At));
	Waves.Add(W);
	Ash->Sfx(ash::ESfx::Stomp, 1.f);
	AAshBolt::Fire(GetWorld(), W.Centre + FVector(0.0, 0.0, 30.0), W.Centre + FVector(0.0, 0.0, 500.0), Rune, 0.5f, 30.f, 15000.f, 9000.f);
	if (AAshCharacter* H = Hero()) { H->Shake(1.f); }
}

void AAshColossus::TickWaves(float Dt)
{
	AAshCharacter* H = Hero();
	TArray<FTransform> Blocks;
	for (int32 I = Waves.Num() - 1; I >= 0; --I)
	{
		FAshShockwave& W = Waves[I];
		W.Radius += WaveSpeed * Dt;
		if (W.Radius > WaveReach) { Waves.RemoveAt(I); continue; }
		if (H && !W.bHitHero && FMath::Abs(FVector::Dist2D(H->GetActorLocation(), W.Centre) - W.Radius) < 130.0)
		{
			W.bHitHero = true;
			const double Feet = H->GetActorLocation().Z - 92.0;
			const FVector Away = (H->GetActorLocation() - W.Centre).GetSafeNormal2D();
			if (Feet < Ash->GroundZ(H->GetActorLocation()) + 70.0) { H->Hurt(22.f, Away * 800.0 + FVector(0.0, 0.0, 450.0)); }
		}
		const float Fade = 1.f - W.Radius / WaveReach;
		for (int32 K = 0; K < WaveBlocks; ++K)
		{
			const float A = K * 2.f * UE_PI / WaveBlocks;
			FVector P = W.Centre + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * W.Radius;
			P.Z = Ash->GroundZ(P);
			Blocks.Emplace(FRotator(0.f, FMath::RadiansToDegrees(A), 0.f), P, FVector(0.35f, 0.03f * W.Radius / 100.f * 2.f + 0.3f, 0.25f + 1.1f * Fade));
		}
	}
	if (Blocks.Num() > 0 || WaveMesh->GetInstanceCount() > 0)
	{
		WaveMesh->ClearInstances();
		if (Blocks.Num() > 0) { WaveMesh->AddInstances(Blocks, false); }
	}
}
