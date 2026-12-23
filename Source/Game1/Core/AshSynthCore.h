// Procedural soundtrack and sound effects. Pure C++, tested in Tests/.
// Dungeon synth (organ, flute) always plays; hard synthwave (kick, gated bass, arp) fades in with Intensity.
#pragma once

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
	std::atomic<float> Intensity{0.f};   // 0 exploration, 1 colossus fight
	std::atomic<float> Wind{0.3f};

	void Init(float InRate) { Rate = InRate; }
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
		const float Target = Intensity.load(), WindT = Wind.load();
		for (int I = 0; I < Frames; ++I)
		{
			Heat += (Target - Heat) * 0.6f / Rate;
			WindS += (WindT - WindS) * 0.5f / Rate;
			float L = 0, R = 0;
			Music(L, R);
			const float S = Effects();
			Out[I * 2] = Soft(L + S);
			Out[I * 2 + 1] = Soft(R + S);
		}
	}

private:
	static constexpr int NumSfx = static_cast<int>(ESfx::Count);
	static constexpr float Tau = 6.2831853f;
	float Rate = 48000.f, Heat = 0.f, WindS = 0.3f;
	double Beat = 0.0;
	float Pad[4] = {}, PadHz[4] = {146.8f, 174.6f, 220.f, 73.4f}, FluteP = 0, FluteHz = 440, FluteA = 0;
	float BassP = 0, BassLp = 0, BassLp2 = 0, ArpP = 0, KickP = 0, WindLp = 0, PadLp = 0;
	float Echo[2][48000] = {};
	int EchoI = 0;
	uint32_t Rng = 22222u;
	std::atomic<uint32_t> Count[NumSfx] = {};
	std::atomic<float> Gains[NumSfx] = {};
	uint32_t Seen[NumSfx] = {};
	float Age[NumSfx] = {99, 99, 99, 99, 99, 99, 99, 99, 99, 99}, Vol[NumSfx] = {}, Ph[NumSfx] = {}, Lp[NumSfx] = {};

	static float Soft(float X) { return std::tanh(X * 0.9f); }
	static float Hz(float Midi) { return 440.f * std::pow(2.f, (Midi - 69.f) / 12.f); }
	float Rand() { Rng ^= Rng << 13; Rng ^= Rng >> 17; Rng ^= Rng << 5; return static_cast<float>(Rng) / 2147483648.f - 1.f; }
	float Step(float& P, float F) { P += F / Rate; P -= std::floor(P); return P; }

	void Music(float& L, float& R)
	{
		static const int Chords[4][3] = {{50, 53, 57}, {46, 50, 53}, {43, 46, 50}, {45, 49, 52}}; // Dm Bb Gm A
		static const int Tune[16] = {74, 0, 77, 76, 74, 0, 70, 0, 72, 70, 69, 0, 67, 69, 73, 0};
		static const int Arp[8] = {0, 1, 2, 1, 0, 2, 1, 2};
		Beat += 108.0 / 60.0 / Rate;
		if (Beat >= 64.0) { Beat -= 64.0; }
		const int Bar = static_cast<int>(Beat / 8.0) % 4;
		const float B1 = static_cast<float>(Beat - std::floor(Beat));
		const double Q = Beat * 4.0;
		const float S16 = static_cast<float>(Q - std::floor(Q));
		const int I16 = static_cast<int>(Q);

		// organ
		float O = 0;
		for (int K = 0; K < 4; ++K)
		{
			const float T = Hz(static_cast<float>(K < 3 ? Chords[Bar][K] : Chords[Bar][0] - 12));
			PadHz[K] += (T - PadHz[K]) * 12.f / Rate;
			const float P = Step(Pad[K], PadHz[K]) * Tau;
			O += std::sin(P) + 0.45f * std::sin(P * 2.f) + 0.25f * std::sin(P * 3.f) + 0.14f * std::sin(P * 5.f);
		}
		PadLp += (O - PadLp) * 0.18f;
		const float Organ = PadLp * 0.045f;

		// flute, one note every two beats
		const int Note = Tune[static_cast<int>(Beat / 2.0) % 16];
		if (Note) { FluteHz += (Hz(static_cast<float>(Note)) - FluteHz) * 30.f / Rate; }
		FluteA += ((Note ? 1.f : 0.f) - FluteA) * 5.f / Rate;
		const float FP = Step(FluteP, FluteHz * (1.f + 0.004f * std::sin(static_cast<float>(Beat) * 18.f)));
		const float Flute = (std::sin(FP * Tau) + 0.2f * std::sin(FP * 2.f * Tau) + 0.03f * Rand()) * FluteA * 0.06f * (1.f - 0.4f * Heat);

		// synthwave
		const float KickE = std::exp(-B1 * 7.f);
		const float Kick = std::sin(Step(KickP, 46.f + 150.f * std::exp(-B1 * 28.f)) * Tau) * KickE;
		const float Duck = 1.f - 0.75f * std::exp(-B1 * 6.f) * Heat;
		const float BP = Step(BassP, Hz(static_cast<float>(Chords[Bar][0] - 12 + ((I16 % 8) == 6 ? 12 : 0))));
		const float Cut = 0.02f + 0.16f * std::exp(-S16 * 5.f) * (0.5f + 0.5f * Heat);
		BassLp += ((BP * 2.f - 1.f) + (BP < 0.4f ? 0.6f : -0.6f) - BassLp) * Cut;
		BassLp2 += (BassLp - BassLp2) * Cut * 1.6f;
		const float Bass = std::tanh(BassLp2 * 2.6f) * std::exp(-S16 * 1.6f) * Duck;
		const float B2 = static_cast<float>(std::fmod(Beat + 1.0, 2.0));
		const float Snare = Rand() * std::exp(-B2 * 9.f) * 0.22f;
		const float Hat = Rand() * std::exp(-static_cast<float>(std::fmod(Beat + 0.5, 1.0)) * 34.f) * 0.09f;
		const float AP = Step(ArpP, Hz(static_cast<float>(Chords[Bar][Arp[I16 % 8]] + 24)));
		const float ArpS = (AP < 0.35f ? 1.f : -1.f) * std::exp(-S16 * 3.5f) * 0.055f * Duck;
		const float Drive = Heat * (0.5f * Kick + 0.36f * Bass + Snare + Hat + ArpS);

		WindLp += (Rand() - WindLp) * (0.012f + 0.02f * WindS);
		const float Air = WindLp * (0.25f + WindS) * (0.7f + 0.3f * std::sin(static_cast<float>(Beat) * 0.39f));

		// long stereo echo stands in for a cathedral
		const int N = static_cast<int>(std::min(47999.f, Rate * 0.41f));
		const float EL = Echo[0][EchoI], ER = Echo[1][EchoI];
		Echo[0][EchoI] = Flute + Organ * 0.5f + Heat * ArpS + ER * 0.52f;
		Echo[1][EchoI] = Organ * 0.5f + EL * 0.52f;
		EchoI = (EchoI + 1) % N;

		const float Dry = Organ * Duck + Flute + Drive + Air;
		L += Dry + EL * 0.6f;
		R += Dry + ER * 0.6f;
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
