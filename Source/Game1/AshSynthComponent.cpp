#include "AshSynthComponent.h"

UAshSynthComponent::UAshSynthComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer), Synth(MakeUnique<ash::FSynth>())
{
	bAllowSpatialization = false;
}

bool UAshSynthComponent::Init(int32& SampleRate)
{
	NumChannels = 2;
	Synth->Init(static_cast<float>(SampleRate));
	return true;
}

int32 UAshSynthComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	Synth->Render(OutAudio, NumSamples / 2);
	return NumSamples;
}
