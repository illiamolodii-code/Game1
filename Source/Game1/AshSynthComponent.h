#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "Core/AshSynthCore.h"
#include "AshSynthComponent.generated.h"

UCLASS()
class GAME1_API UAshSynthComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UAshSynthComponent(const FObjectInitializer& ObjectInitializer);

	void Play(ash::ESfx Sfx, float Gain = 1.f) { Synth->Trigger(Sfx, Gain); }
	void SetMix(float Music, float Effects, float Wind) { Synth->MusicGain = Music; Synth->FxGain = Effects; Synth->Wind = Wind; }

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	TUniquePtr<ash::FSynth> Synth;
};
