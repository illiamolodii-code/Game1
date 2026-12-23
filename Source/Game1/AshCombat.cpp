#include "AshCombat.h"

#include "AshCharacter.h"
#include "AshColossus.h"
#include "AshUtil.h"
#include "AshWorld.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	UPointLightComponent* AddLight(AActor* InOwner, USceneComponent* Parent, const FLinearColor& Color, float Candelas, float LightRadius, bool bShadow)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(InOwner);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetupAttachment(Parent);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetLightColor(Color);
		Light->SetAttenuationRadius(LightRadius);
		Light->SetCastShadows(bShadow);
		Light->SetVolumetricScatteringIntensity(2.f);
		Light->RegisterComponent();
		return Light;
	}
}

void AshCombat::Damage(AActor* Target, UPrimitiveComponent* Part, float Amount, bool bBlade, const FVector& Push)
{
	if (AAshColossus* Colossus = Cast<AAshColossus>(Target)) { Colossus->HitPart(Part, Amount, bBlade); }
	else if (AAshWraith* Wraith = Cast<AAshWraith>(Target)) { Wraith->Hurt(Amount, Push); }
}

// ------------------------------------------------------------------------------------------- bolt
AAshBolt::AAshBolt()
{
	PrimaryActorTick.bCanEverTick = true;
	Chain = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Chain"));
	SetRootComponent(Chain);
	Chain->SetMobility(EComponentMobility::Movable);
	Chain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Chain->SetCastShadow(false);
}

void AAshBolt::Fire(UWorld* InWorld, const FVector& From, const FVector& To, const FLinearColor& Color, float Life, float Width, float Candelas, float LightRadius)
{
	AAshBolt* Bolt = InWorld->SpawnActor<AAshBolt>(From, FRotator::ZeroRotator);
	if (!Bolt) { return; }
	Bolt->LifeTime = Life;
	Bolt->Power = Candelas;
	UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(Bolt, TEXT("M_PixelGlow"), Color);
	Mat->SetScalarParameterValue(TEXT("Power"), 60.f);
	Bolt->Chain->SetStaticMesh(AshU::CubeMesh());
	Bolt->Chain->SetMaterial(0, Mat);

	const FVector Span = To - From;
	const double Len = Span.Size();
	const int32 Steps = FMath::Clamp(static_cast<int32>(Len / (Width * 9.0)), 6, 60);
	TArray<FTransform> Links;
	FVector Prev = FVector::ZeroVector;
	auto Link = [&Links](const FVector& A, const FVector& B, float W)
	{
		const FVector D = B - A;
		Links.Emplace(D.Rotation(), (A + B) * 0.5, FVector(D.Size() + W, W, W) / 100.0);
	};
	for (int32 I = 1; I <= Steps; ++I)
	{
		const double T = static_cast<double>(I) / Steps;
		const FVector Next = Span * T + FMath::VRand() * (Len * 0.045 * FMath::Sin(T * UE_PI));
		Link(Prev, Next, Width);
		if (FMath::FRand() < 0.22f) // side branch
		{
			const FVector Tip = Next + (Span.GetSafeNormal() + FMath::VRand() * 0.8) * (Len * 0.1);
			Link(Next, Tip, Width * 0.45f);
		}
		Prev = Next;
	}
	Bolt->Chain->AddInstances(Links, false);

	for (const float T : {0.06f, 0.97f})
	{
		UPointLightComponent* Light = AddLight(Bolt, Bolt->Chain, Color, Candelas, LightRadius, T > 0.5f);
		Light->SetRelativeLocation(Span * T + FVector(0.0, 0.0, Width));
		Bolt->Lights.Add(Light);
	}
}

void AAshBolt::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	if (Age >= LifeTime) { Destroy(); return; }
	const float F = FMath::Square(1.f - Age / LifeTime) * FMath::FRandRange(0.45f, 1.f);
	Chain->SetVisibility(F > 0.12f);
	for (UPointLightComponent* Light : Lights) { Light->SetIntensity(Power * F); }
}

// ------------------------------------------------------------------------------------------- projectile
AAshProjectile::AAshProjectile()
{
	Body = CreateDefaultSubobject<USphereComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->InitSphereRadius(12.f);
	Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Body->OnComponentHit.AddDynamic(this, &AAshProjectile::OnHit);
	Flight = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Flight"));
	Flight->bRotationFollowsVelocity = true;
	Flight->ProjectileGravityScale = 0.f;
	InitialLifeSpan = 6.f;
}

void AAshProjectile::Launch(AActor* Shooter, EAshShot InKind, const FVector& From, const FVector& Velocity)
{
	const FTransform At(Velocity.Rotation(), From);
	AAshProjectile* Shot = Shooter->GetWorld()->SpawnActorDeferred<AAshProjectile>(AAshProjectile::StaticClass(), At, Shooter, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Shot) { return; }
	Shot->Kind = InKind;
	Shot->Flight->InitialSpeed = Shot->Flight->MaxSpeed = static_cast<float>(Velocity.Size());
	Shot->Flight->Velocity = FVector::ForwardVector; // local space, scaled by InitialSpeed
	Shot->Flight->ProjectileGravityScale = InKind == EAshShot::Fireball ? 0.35f : 0.f;
	Shot->Body->IgnoreActorWhenMoving(Shooter, true);

	FLinearColor Color(1.f, 0.75f, 0.35f);
	FVector Size(70.f, 5.f, 5.f);
	float Candelas = 40.f, LightRadius = 1200.f;
	if (InKind == EAshShot::Fireball) { Color = FLinearColor(1.f, 0.38f, 0.07f); Size = FVector(38.f); Candelas = 700.f; LightRadius = 4500.f; }
	if (InKind == EAshShot::Hex) { Color = FLinearColor(0.75f, 0.15f, 1.f); Size = FVector(90.f); Candelas = 900.f; LightRadius = 5000.f; }
	UMaterialInstanceDynamic* Mat = AshU::MakeMaterial(Shot, TEXT("M_PixelGlow"), Color);
	Mat->SetScalarParameterValue(TEXT("Power"), 25.f);
	AshU::AddBox(Shot, Shot->Body, FVector::ZeroVector, Size, Mat, false)->SetCastShadow(false);
	Shot->Glow = AddLight(Shot, Shot->Body, Color, Candelas, LightRadius, InKind != EAshShot::Quarrel);
	Shot->FinishSpawning(At);
}

void AAshProjectile::OnHit(UPrimitiveComponent* HitComp, AActor* Other, UPrimitiveComponent* OtherComp, FVector Impulse, const FHitResult& Hit)
{
	if (bSpent || Other == GetOwner()) { return; }
	bSpent = true;
	const FVector At = Hit.ImpactPoint;
	AAshWorld* Ash = AAshWorld::Get(GetWorld());
	const FVector Push = GetVelocity().GetSafeNormal() * 500.0;

	if (Kind == EAshShot::Quarrel)
	{
		AshCombat::Damage(Other, OtherComp, 11.f, false, Push);
	}
	else
	{
		const bool bHostile = Kind == EAshShot::Hex;
		AAshBolt::Fire(GetWorld(), At + FVector(0.0, 0.0, 20.0), At + Hit.ImpactNormal * 320.0,
			bHostile ? FLinearColor(0.75f, 0.15f, 1.f) : FLinearColor(1.f, 0.4f, 0.08f), 0.45f, 26.f, 6000.f, 6000.f);
		if (bHostile)
		{
			AAshCharacter* Hero = Cast<AAshCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
			if (Hero && FVector::Dist(Hero->GetActorLocation(), At) < 420.0) { Hero->Hurt(20.f, (Hero->GetActorLocation() - At).GetSafeNormal() * 700.0); }
		}
		else
		{
			AshCombat::Damage(Other, OtherComp, 45.f, false, Push);
			for (TActorIterator<AAshWraith> It(GetWorld()); It; ++It)
			{
				if (*It != Other && FVector::Dist(It->GetActorLocation(), At) < 600.0) { It->Hurt(35.f, (It->GetActorLocation() - At).GetSafeNormal() * 900.0); }
			}
		}
		if (Ash) { Ash->Sfx(ash::ESfx::Fire); }
	}
	Destroy();
}

// ------------------------------------------------------------------------------------------- wraith
AAshWraith::AAshWraith()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<USphereComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->InitSphereRadius(65.f);
	Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
}

void AAshWraith::BeginPlay()
{
	Super::BeginPlay();
	Home = GetActorLocation();
	Clock = FMath::FRandRange(0.f, 6.f);
	const FLinearColor Red(1.f, 0.1f, 0.05f);
	UMaterialInstanceDynamic* Bone = AshU::MakeMaterial(this, TEXT("M_Pixel"), FLinearColor(0.45f, 0.42f, 0.34f));
	Bone->SetScalarParameterValue(TEXT("UseLocal"), 1.f);
	Bone->SetScalarParameterValue(TEXT("Texel"), 6.f);
	UMaterialInstanceDynamic* Cloth = AshU::MakeMaterial(this, TEXT("M_Pixel"), FLinearColor(0.02f, 0.02f, 0.025f));
	UMaterialInstanceDynamic* Eyes = AshU::MakeMaterial(this, TEXT("M_PixelGlow"), Red);
	Eyes->SetScalarParameterValue(TEXT("Power"), 30.f);
	AshU::AddBox(this, Body, FVector(0.f, 0.f, 10.f), FVector(62.f, 56.f, 60.f), Bone, false);
	AshU::AddBox(this, Body, FVector(12.f, 0.f, -34.f), FVector(40.f, 40.f, 22.f), Bone, false);
	for (const float Y : {-15.f, 15.f}) { AshU::AddBox(this, Body, FVector(31.f, Y, 14.f), FVector(6.f, 15.f, 13.f), Eyes, false); }
	for (int32 I = 0; I < 5; ++I) { AshU::AddBox(this, Body, FVector(-45.f - 26.f * I, 0.f, -8.f * I), FVector(34.f, 70.f - 12.f * I, 60.f - 10.f * I), Cloth, false); }
	Glow = AddLight(this, Body, Red, 120.f, 1800.f, true);
	Glow->SetRelativeLocation(FVector(70.f, 0.f, 10.f));
}

void AAshWraith::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	Bite -= DeltaSeconds;
	AAshCharacter* Hero = Cast<AAshCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Hero) { return; }

	const FVector Here = GetActorLocation();
	const double Range = FVector::Dist(Here, Hero->GetActorLocation());
	const bool bHunt = Range < 4500.0 && FVector::Dist(Home, Hero->GetActorLocation()) < 8000.0 && !Hero->IsDead();
	const FVector Goal = bHunt ? Hero->GetActorLocation() + FVector(0.0, 0.0, 40.0) : Home;
	FVector Want = (Goal - Here).GetClampedToMaxSize(bHunt ? 850.0 : 250.0);
	Want += FVector(FMath::Sin(Clock * 2.3f), FMath::Cos(Clock * 1.7f), FMath::Sin(Clock * 3.1f)) * 220.0;
	Speed = FMath::VInterpTo(Speed, Want, DeltaSeconds, 1.8f);

	FHitResult Hit;
	AddActorWorldOffset(Speed * DeltaSeconds, true, &Hit);
	if (Hit.bBlockingHit) { Speed = FVector::VectorPlaneProject(Speed, Hit.ImpactNormal) + Hit.ImpactNormal * 200.0; }
	const FVector Face = bHunt ? Hero->GetActorLocation() - Here : Speed;
	SetActorRotation(FMath::RInterpTo(GetActorRotation(), Face.Rotation(), DeltaSeconds, 5.f));

	if (bHunt && Range < 170.0 && Bite <= 0.f)
	{
		Bite = 1.1f;
		const FVector Push = (Hero->GetActorLocation() - Here).GetSafeNormal();
		Hero->Hurt(9.f, Push * 500.0);
		Speed = Push * -1100.0;
	}
}

void AAshWraith::Hurt(float Damage, const FVector& Push)
{
	if (Health <= 0.f) { return; }
	Health -= Damage;
	Speed += Push;
	AAshWorld* Ash = AAshWorld::Get(GetWorld());
	if (Ash) { Ash->Sfx(ash::ESfx::Hit); }
	if (Health <= 0.f)
	{
		AAshBolt::Fire(GetWorld(), GetActorLocation(), GetActorLocation() + FVector(0.0, 0.0, 400.0), FLinearColor(1.f, 0.15f, 0.08f), 0.5f, 12.f, 2500.f, 3500.f);
		if (Ash) { Ash->Sfx(ash::ESfx::Break, 0.6f); }
		Destroy();
	}
}
