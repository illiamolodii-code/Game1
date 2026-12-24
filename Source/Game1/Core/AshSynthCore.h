// Mixes the soundtrack (AshMusicCore.h) with wind and sound effects. Pure C++, tested in Tests/.
#pragma once

#include "AshMusicCore.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace ash
{
enum class ESfx : uint8_t { Shot, Zap, Fire, Sword, Hit, Stomp, Thunder, Jump, Hurt, Break, Count };

class FSynth
{
public:
	std::atomic<float> MusicGain{1.f};   // 0 silences the music and holds it where it is
	std::atomic<float> FxGain{1.f};      // wind and effects
	std::atomic<float> Wind{0.3f};

	void Init(float InRate) { Rate = InRate; Track.Init(InRate); }
	void Trigger(ESfx S, float Gain = 1.f)
	{
		Gains[static_cast<int>(S)].store(Gain);
		Count[static_cast<int>(S)].fetch_add(1);
	}

	void Render(float* Out, int Frames) // interleaved stereo
	{
		for (int K = 0; K < NumSfx; ++K)
		{
			const uint32_t C = Count[K].load();
			if (C != Seen[K]) { Seen[K] = C; Age[K] = 0.f; Vol[K] = Gains[K].load(); }
		}
		const float MusicT = MusicGain.load(), FxT = FxGain.load(), WindT = Wind.load();
		for (int I = 0; I < Frames; ++I)
		{
			MusicS += (MusicT - MusicS) * 4.f / Rate;
			WindS += (WindT - WindS) * 0.5f / Rate;
			float L = 0, R = 0;
			if (MusicT > 0.f || MusicS > 0.001f) { Track.Next(L, R); L *= MusicS; R *= MusicS; }
			const float S = FxT > 0.f ? (Effects() + Air()) * FxT : 0.f;
			Out[I * 2] = Soft(L + S);
			Out[I * 2 + 1] = Soft(R + S);
		}
	}

private:
	static constexpr int NumSfx = static_cast<int>(ESfx::Count);
	static constexpr float Tau = 6.2831853f;
	float Rate = 48000.f, MusicS = 0.f, WindS = 0.3f, Time = 0.f, WindLp = 0.f;
	FMusic Track;
	uint32_t Rng = 22222u;
	std::atomic<uint32_t> Count[NumSfx] = {};
	std::atomic<float> Gains[NumSfx] = {};
	uint32_t Seen[NumSfx] = {};
	float Age[NumSfx] = {99, 99, 99, 99, 99, 99, 99, 99, 99, 99}, Vol[NumSfx] = {}, Ph[NumSfx] = {}, Lp[NumSfx] = {};

	static float Soft(float X) { return std::tanh(X * 0.9f); }
	float Rand() { Rng ^= Rng << 13; Rng ^= Rng >> 17; Rng ^= Rng << 5; return static_cast<float>(Rng) / 2147483648.f - 1.f; }
	float Step(float& P, float F) { P += F / Rate; P -= std::floor(P); return P; }

	float Air() // wind
	{
		Time += 1.f / Rate;
		if (Time > 1000.f) { Time -= 1000.f; }
		WindLp += (Rand() - WindLp) * (0.012f + 0.02f * WindS);
		return WindLp * (0.25f + WindS) * (0.7f + 0.3f * std::sin(Time * 0.7f));
	}

	float Effects()
	{
		float Sum = 0;
		for (int K = 0; K < NumSfx; ++K)
		{
			const float T = Age[K];
			if (T > 6.f) { continue; }
			Age[K] += 1.f / Rate;
			float V = 0;
			const float N = Rand();
			auto Low = [&](float C) { Lp[K] += (N - Lp[K]) * C; return Lp[K]; };
			auto Tone = [&](float F) { return std::sin(Step(Ph[K], F) * Tau); };
			switch (static_cast<ESfx>(K))
			{
			case ESfx::Shot:    V = (Low(0.4f) + Tone(180.f * std::exp(-T * 9.f) + 50.f)) * std::exp(-T * 16.f) * 0.5f; break;
			case ESfx::Zap:     V = (N * (std::sin(T * 700.f) > 0.f ? 1.f : 0.15f) + Tone(900.f - 1500.f * std::min(T, 0.5f))) * std::exp(-T * 9.f) * 0.3f; break;
			case ESfx::Fire:    V = Low(0.08f) * std::exp(-T * 4.f) * 1.6f; break;
			case ESfx::Sword:   V = Low(0.25f + 0.5f * std::min(T, 1.f)) * std::sin(std::min(1.f, T * 5.f) * 3.14159f) * 0.6f; break;
			case ESfx::Hit:     V = (Tone(95.f) + 0.5f * N) * std::exp(-T * 24.f) * 0.5f; break;
			case ESfx::Stomp:   V = (Tone(62.f * std::exp(-T * 2.f) + 22.f) + Low(0.03f) * 2.f) * std::exp(-T * 2.6f) * 0.8f; break;
			case ESfx::Thunder: V = Low(0.015f + 0.25f * std::exp(-T * 9.f)) * (std::exp(-T * 0.9f) * (1.f + 0.5f * std::sin(T * 11.f))) * 2.4f; break;
			case ESfx::Jump:    V = Low(0.1f) * std::exp(-T * 18.f) * 0.5f; break;
			case ESfx::Hurt:    V = Tone(140.f - 60.f * std::min(T, 1.f)) * std::exp(-T * 8.f) * 0.5f; break;
			case ESfx::Break:   V = (Tone(1240.f) + 0.6f * std::sin(T * 5210.f) + N * std::exp(-T * 20.f)) * std::exp(-T * 3.f) * 0.3f; break;
			default: break;
			}
			Sum += V * Vol[K];
		}
		return Sum;
	}
};
} // namespace ash
