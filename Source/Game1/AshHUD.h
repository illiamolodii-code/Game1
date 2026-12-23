#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "AshHUD.generated.h"

UCLASS()
class GAME1_API AAshHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void Bar(float X, float Y, float W, float H, float Fill, const FLinearColor& Color);
	void Label(const FString& Text, float CentreX, float Y, int32 Points, const FLinearColor& Color);
};
