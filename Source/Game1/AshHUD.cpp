#include "AshHUD.h"

#include "AshCharacter.h"
#include "AshColossus.h"
#include "AshWorld.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Styling/CoreStyle.h"

static TAutoConsoleVariable<int32> CVarHud(TEXT("ash.HUD"), 0, TEXT("0 = clean screen with one aiming dot, 1 = bars, compass and messages"));

void AAshHUD::Bar(float X, float Y, float W, float H, float Fill, const FLinearColor& Color)
{
	const float U = H / 4.f; // chunky frame, one "pixel" wide
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.75f), X - U, Y - U, W + 2.f * U, H + 2.f * U);
	DrawRect(Color, X, Y, FMath::FloorToFloat(W * FMath::Clamp(Fill, 0.f, 1.f) / U) * U, H);
}

void AAshHUD::Label(const FString& Text, float CentreX, float Y, int32 Points, const FLinearColor& Color)
{
	FCanvasTextItem Item(FVector2D(CentreX, Y), FText::FromString(Text), FCoreStyle::GetDefaultFontStyle("Bold", Points), Color);
	Item.bCentreX = true;
	Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.9f));
	Canvas->DrawItem(Item);
}

void AAshHUD::DrawHUD()
{
	Super::DrawHUD();
	const AAshCharacter* Hero = Cast<AAshCharacter>(GetOwningPawn());
	const AAshWorld* Ash = AAshWorld::Get(GetWorld());
	if (!Canvas || !Hero || !Ash) { return; }
	const float W = Canvas->ClipX, H = Canvas->ClipY, S = H / 1080.f, CX = W * 0.5f;
	const FLinearColor Bone(0.85f, 0.78f, 0.6f);
	auto Pt = [S](float P) { return FMath::Max(7, FMath::RoundToInt32(P * S)); };

	const float Dot = 4.f * S;
	const FLinearColor Aim = Hero->HitMark > 0.f ? FLinearColor(1.f, 0.35f, 0.1f) : Bone;
	DrawRect(Aim, CX - Dot * 0.5f, H * 0.5f - Dot * 0.5f, Dot, Dot);

	if (CVarHud.GetValueOnGameThread() != 0)
	{
		Bar(48.f * S, H - 104.f * S, 320.f * S, 16.f * S, Hero->Health / 100.f, FLinearColor(0.55f, 0.03f, 0.02f));
		Bar(48.f * S, H - 76.f * S, 320.f * S * Hero->MaxStamina / 100.f * 0.7f, 10.f * S, Hero->Stamina / Hero->MaxStamina, FLinearColor(0.75f, 0.58f, 0.2f));
		Bar(48.f * S, H - 54.f * S, 224.f * S, 10.f * S, Hero->Mana / 100.f, FLinearColor(0.12f, 0.35f, 0.9f));

		for (int32 I = 0; I < AAshCharacter::MaxDashes; ++I) // one block per dash, dim while it recharges
		{
			const float Fill = FMath::Clamp(Hero->Dashes - I, 0.f, 1.f);
			Bar((48.f + 58.f * I) * S, H - 132.f * S, 48.f * S, 10.f * S, Fill, Fill >= 1.f ? FLinearColor(0.45f, 0.8f, 0.95f) : FLinearColor(0.12f, 0.22f, 0.28f));
		}

		const float Open = (8.f + 10.f * Hero->HitMark) * S;
		DrawRect(Aim, CX - Open - Dot, H * 0.5f - Dot * 0.5f, Dot, Dot);
		DrawRect(Aim, CX + Open, H * 0.5f - Dot * 0.5f, Dot, Dot);

		if (const AAshColossus* Prey = Ash->NearestColossus(Hero->GetActorLocation()))
		{
			if (Prey->IsFighting())
			{
				Label(Prey->DisplayName, CX, 46.f * S, Pt(20.f), Bone);
				Bar(CX - 380.f * S, 88.f * S, 760.f * S, 14.f * S, Prey->GetVitality(), Prey->IsKneeling() ? FLinearColor(0.95f, 0.65f, 0.15f) : FLinearColor(0.6f, 0.04f, 0.03f));
			}
			else // compass flame towards the nearest living colossus
			{
				const FVector To = Prey->GetActorLocation() - Hero->GetActorLocation();
				const float Angle = static_cast<float>(FRotator::NormalizeAxis(To.Rotation().Yaw - Hero->GetControlRotation().Yaw));
				const float Half = 300.f * S, X = CX + FMath::Clamp(Angle / 90.f, -1.f, 1.f) * Half;
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), CX - Half, 60.f * S, Half * 2.f, 3.f * S);
				DrawRect(FLinearColor(1.f, 0.45f, 0.1f), X - 5.f * S, 48.f * S, 10.f * S, 26.f * S);
				Label(FString::Printf(TEXT("%d м"), FMath::RoundToInt32(static_cast<float>(To.Size2D()) / 100.f)), X, 82.f * S, Pt(12.f), Bone);
			}
		}
		if (Ash->MessageTime > 0.f)
		{
			Label(Ash->Message, CX, H * 0.24f, Pt(26.f), Bone.CopyWithNewOpacity(FMath::Min(1.f, Ash->MessageTime)));
		}
	}
	else if (Hero->Health < 40.f) // no health bar: the world turns red instead
	{
		DrawRect(FLinearColor(0.35f, 0.f, 0.f, 0.22f * (1.f - Hero->Health / 40.f)), 0.f, 0.f, W, H);
	}
	if (Ash->bMaterialsMissing)
	{
		Label(TEXT("Немає матеріалів /Game/Ash: перевірте Output Log і перезапустіть редактор (див. README)"), CX, H - 40.f * S, Pt(14.f), FLinearColor(1.f, 0.3f, 0.2f));
	}
	if (Hero->HurtFlash > 0.f) { DrawRect(FLinearColor(0.5f, 0.f, 0.f, 0.35f * Hero->HurtFlash), 0.f, 0.f, W, H); }
	if (Hero->IsDead()) { DrawRect(FLinearColor(0.f, 0.f, 0.f, FMath::Clamp(Hero->DeadTime / 2.2f, 0.f, 0.95f)), 0.f, 0.f, W, H); }
}
