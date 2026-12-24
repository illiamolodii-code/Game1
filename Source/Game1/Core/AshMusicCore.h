// The soundtrack: fast dungeon synth with folk pipes, played live by code. Pure C++, tested in Tests/.
// Ukrainian Dorian mode (D E F G# A B C), kolomyika rhythm, 140 beats a minute, 64 bars, then it loops.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ash
{
class FMusic
{
public:
	static constexpr int Bars = 64, Slots = 64; // slots: eighth notes in one 8-bar tune
	static constexpr double Bpm = 140.0;
	static double Seconds() { return Bars * 4 * 60.0 / Bpm; }

	void Init(float InRate) { Rate = InRate; }

	void Next(float& OutL, float& OutR)
	{
		const int Bar = static_cast<int>(Beat / 4.0) % Bars, Part = Bar / 8, In8 = Bar % 8;
		const unsigned On = Parts[Part].On;
		const int Song = Parts[Part].Tune;
		const int* Ch = Chords[Song][In8];
		const double InBar = Beat - Bar * 4.0;
		const int Slot = In8 * 8 + static_cast<int>(InBar * 2.0);
		const int S16 = static_cast<int>(InBar * 4.0);
		if (Slot != LastSlot) { LastSlot = Slot; Notes(On, Song, Slot, Ch); }
		if (S16 != LastS16) { LastS16 = S16; Hits(On, S16, In8, Ch); }
		Beat += Bpm / 60.0 / Rate;
		if (Beat >= Bars * 4.0) { Beat -= Bars * 4.0; }
		Time += 1.f / Rate;
		if (Time > 1000.f) { Time -= 1000.f; }

		// parts fade in and out instead of switching
		for (int K = 0; K < NumParts; ++K) { Lv[K] += (((On >> K) & 1u ? 1.f : 0.f) - Lv[K]) * 9.f / Rate; }
		const float N = Rand();

		// drums
		KickT += 1.f / Rate; SnareT += 1.f / Rate; TambT += 1.f / Rate; FrameT += 1.f / Rate;
		const float KickS = std::sin(Tau * Step(KickP, 48.f + 170.f * std::exp(-KickT * 32.f))) * std::exp(-KickT * 8.f);
		SnareLp += (N - SnareLp) * 0.45f;
		const float SnareS = (SnareLp * 0.8f + 0.5f * std::sin(Tau * Step(SnareP, 185.f))) * std::exp(-SnareT * 17.f) * SnareV;
		const float TambS = (N - TambLp) * std::exp(-TambT * 42.f) * TambV;
		TambLp += (N - TambLp) * 0.55f;
		// a big frame drum: skin tone that sags, and a slap of noise
		const float FrameS = (std::sin(Tau * Step(FrameP, FrameHz * (1.f + 0.5f * std::exp(-FrameT * 30.f)))) + 0.35f * SnareLp * std::exp(-FrameT * 45.f)) * std::exp(-FrameT * 9.f) * FrameV;
		const float Duck = 1.f - 0.45f * std::exp(-KickT * 9.f) * Lv[Kick];

		// galloping bass
		BassT += 1.f / Rate;
		const float BF = Hz(static_cast<float>(BassN));
		const float BRaw = Saw(BassP, BF) + 0.6f * Saw(BassP2, BF * 1.006f);
		const float BCut = Cut(180.f + 1500.f * std::exp(-BassT * 14.f));
		BassL1 += (BRaw - BassL1) * BCut; BassL2 += (BassL1 - BassL2) * BCut;
		const float BassS = std::tanh(BassL2 * 1.8f) * std::exp(-BassT * 5.f) * Duck;

		// chiptune arpeggio
		ArpT += 1.f / Rate;
		const float AP = Step(ArpP, Hz(static_cast<float>(ArpN)));
		const float ArpS = ((AP < 0.3f ? 1.f : -1.f) + 0.4f) * std::exp(-ArpT * 13.f) * Duck;

		// castle strings: three chord notes, two saws each
		float PadL = 0.f, PadR = 0.f;
		for (int K = 0; K < 3; ++K)
		{
			const float T = Hz(static_cast<float>(Ch[K] + 12));
			if (PadHz[K] <= 0.f) { PadHz[K] = T; }
			PadHz[K] += (T - PadHz[K]) * 40.f / Rate;
			PadL += Saw(PadP[K][0], PadHz[K] * 0.9965f);
			PadR += Saw(PadP[K][1], PadHz[K] * 1.0035f);
		}
		const float PCut = Cut(1300.f + 500.f * std::sin(Time * 0.7f));
		PadLp[0] += (PadL - PadLp[0]) * PCut; PadLp[1] += (PadR - PadLp[1]) * PCut;

		// hurdy-gurdy: a D and A drone, its wheel buzzing in the kolomyika rhythm
		DroneT += 1.f / Rate;
		const float DRaw = Saw(DroneP[0], 146.83f) + 0.8f * Saw(DroneP[1], 220.3f) + 0.7f * Saw(DroneP[2], 73.5f);
		DroneLp += (DRaw - DroneLp) * Cut(900.f + 2600.f * std::exp(-DroneT * 11.f));
		const float DroneS = DroneLp * (0.55f + 0.6f * std::exp(-DroneT * 9.f));

		// jaw harp: one low note through a mouth that opens and closes
		JawT += 1.f / Rate;
		const float Mouth = JawUp ? 700.f + 1700.f * std::min(JawT * 7.f, 1.f) : 2300.f - 1600.f * std::min(JawT * 7.f, 1.f);
		const float JF = 2.f * std::sin(3.14159f * Mouth / Rate);
		JawLow += JF * JawBand;
		JawBand += JF * (Saw(JawP, 73.42f) - JawLow - 0.16f * JawBand);
		const float JawS = std::tanh(JawBand * 0.5f) * std::exp(-JawT * 7.f);

		const float F1 = Pipe(Flute, N) * Lv[Lead], F2 = Pipe(Second, N) * Lv[Duet];
		const float RS = Shawm(Reed) * Lv[Slow], HS = Shawm(Horn) * Lv[Call];

		// everything that rings in the hall
		const float Send = F1 * 0.5f + F2 * 0.5f + RS * 0.6f + HS * 0.8f + ArpS * Lv[Arp] * 0.05f + SnareS * Lv[Snare] * 0.08f + FrameS * Lv[Frame] * 0.08f;
		float HL, HR;
		Hall(Send, HL, HR);

		const float Mid = 0.44f * KickS * Lv[Kick] + 0.24f * SnareS * Lv[Snare] + 0.36f * FrameS * Lv[Frame] + 0.34f * BassS * Lv[Bass]
			+ 0.050f * DroneS * Lv[Drone] + 0.13f * JawS * Lv[Jaw] + RS + HS;
		const float PadG = 0.046f * Lv[Pad] * Duck;
		OutL = Mid + PadLp[0] * PadG + F1 * 1.0f + F2 * 0.55f + 0.050f * ArpS * Lv[Arp] + 0.07f * TambS * Lv[Tamb] + HL;
		OutR = Mid + PadLp[1] * PadG + F1 * 0.8f + F2 * 1.00f + 0.032f * ArpS * Lv[Arp] + 0.11f * TambS * Lv[Tamb] + HR;
	}

private:
	enum { Kick, Snare, Tamb, Frame, Bass, Arp, Pad, Drone, Jaw, Lead, Duet, Slow, Call, NumParts };
	static constexpr unsigned B(int K) { return 1u << K; }
	struct FPart { int Tune; unsigned On; };
	struct FVoice { float P = 0, P2 = 0, Hz = 440, To = 440, Grace = 0, A = 0, T = 9, Lp = 0; bool bOn = false; };

	static constexpr float Tau = 6.2831853f;
	static constexpr FPart Parts[8] = {
		{0, (1u << Drone) | (1u << Jaw) | (1u << Frame) | (1u << Tamb) | (1u << Lead)},
		{0, (1u << Kick) | (1u << Snare) | (1u << Bass) | (1u << Drone) | (1u << Tamb) | (1u << Pad) | (1u << Lead)},
		{1, (1u << Kick) | (1u << Snare) | (1u << Bass) | (1u << Arp) | (1u << Tamb) | (1u << Pad) | (1u << Lead)},
		{0, (1u << Kick) | (1u << Frame) | (1u << Bass) | (1u << Drone) | (1u << Jaw) | (1u << Tamb) | (1u << Call)},
		{2, (1u << Pad) | (1u << Drone) | (1u << Frame) | (1u << Slow)},
		{2, (1u << Pad) | (1u << Arp) | (1u << Kick) | (1u << Frame) | (1u << Bass) | (1u << Tamb) | (1u << Slow)},
		{0, (1u << Kick) | (1u << Snare) | (1u << Bass) | (1u << Arp) | (1u << Drone) | (1u << Tamb) | (1u << Pad) | (1u << Lead) | (1u << Duet)},
		{1, (1u << Kick) | (1u << Snare) | (1u << Bass) | (1u << Arp) | (1u << Frame) | (1u << Tamb) | (1u << Pad) | (1u << Lead) | (1u << Duet) | (1u << Call)}};
	static constexpr int Chords[3][8][3] = {
		{{50, 53, 57}, {50, 53, 57}, {52, 56, 59}, {45, 52, 57}, {50, 53, 57}, {48, 52, 55}, {52, 56, 59}, {50, 53, 57}},
		{{50, 53, 57}, {46, 53, 58}, {48, 52, 55}, {45, 52, 57}, {50, 53, 57}, {46, 53, 58}, {52, 56, 59}, {50, 53, 57}},
		{{50, 53, 57}, {50, 53, 57}, {43, 50, 58}, {50, 53, 57}, {46, 53, 58}, {48, 52, 55}, {52, 56, 59}, {45, 49, 52}}};
	// 0 holds the note, -1 is a breath
	static constexpr int Tunes[3][Slots] = {
		{74, 76, 77, 74, 81, 80, 77, 76,  77, 76, 74, 76, 74, 0, 69, 0,  76, 77, 80, 77, 76, 74, 71, 68,  69, 71, 72, 74, 76, 0, 69, 0,
		 81, 81, 80, 77, 81, 83, 84, 83,  84, 83, 81, 79, 76, 0, 79, 0,  80, 83, 80, 77, 76, 77, 80, 76,  77, 76, 74, 72, 74, 0, 74, -1},
		{86, 0, 84, 81, 86, 0, 84, 81,  82, 84, 82, 81, 77, 0, 74, 0,  84, 0, 83, 79, 84, 0, 83, 79,  81, 83, 81, 80, 76, 0, 81, 0,
		 86, 86, 84, 81, 77, 81, 84, 81,  82, 81, 77, 74, 82, 0, 77, 0,  80, 83, 86, 83, 80, 77, 76, 80,  81, 80, 77, 76, 74, 0, 0, -1},
		{69, 0, 0, 0, 68, 69, 0, 0,  74, 0, 0, 72, 69, 0, 0, -1,  70, 0, 0, 69, 67, 0, 70, 0,  69, 0, 0, 0, 65, 0, 0, -1,
		 65, 0, 70, 0, 74, 0, 0, 72,  72, 0, 0, 70, 67, 0, 0, -1,  68, 0, 71, 0, 74, 0, 71, 0,  69, 0, 0, 0, 0, 0, -1, 0}};
	// trembita: a mountain horn has only the notes of its own pipe
	static constexpr int Calls[Slots] = {
		50, 0, 0, 57, 62, 0, 0, 0,  0, 0, 0, 0, -1, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0,  57, 0, 0, 64, 69, 0, 0, -1,
		62, 0, 0, 57, 62, 0, 65, 0,  64, 0, 0, 0, -1, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0,  57, 0, 0, 57, 62, 0, 0, -1};

	float Rate = 48000.f, Time = 0;
	double Beat = 0.0;
	int LastSlot = -1, LastS16 = -1, BassN = 38, ArpN = 74;
	bool JawUp = true;
	float Lv[NumParts] = {};
	float KickT = 9, KickP = 0, SnareT = 9, SnareP = 0, SnareV = 0, SnareLp = 0, TambT = 9, TambV = 0, TambLp = 0, FrameT = 9, FrameP = 0, FrameHz = 90, FrameV = 0;
	float BassT = 9, BassP = 0, BassP2 = 0.3f, BassL1 = 0, BassL2 = 0, ArpT = 9, ArpP = 0;
	float PadHz[3] = {}, PadP[3][2] = {{0.1f, 0.6f}, {0.3f, 0.8f}, {0.5f, 0.2f}}, PadLp[2] = {};
	float DroneT = 9, DroneP[3] = {}, DroneLp = 0, JawT = 9, JawP = 0, JawLow = 0, JawBand = 0;
	FVoice Flute, Second, Reed, Horn;
	uint32_t Rng = 91771u;
	static constexpr int CombLen[4] = {2473, 2767, 3217, 3557}, EchoLen = 20571; // echo: two eighths at 48 kHz
	float Comb[4][3600] = {}, CombLp[4] = {}, Echo[EchoLen] = {};
	int CombI[4] = {}, EchoI = 0;

	static float Hz(float Midi) { return 440.f * std::exp2((Midi - 69.f) / 12.f); }
	float Cut(float F) const { return std::min(Tau * F / Rate, 0.9f); }
	float Rand() { Rng ^= Rng << 13; Rng ^= Rng >> 17; Rng ^= Rng << 5; return static_cast<float>(Rng) / 2147483648.f - 1.f; }
	float Step(float& P, float F) { P += F / Rate; P -= std::floor(P); return P; }
	float Saw(float& P, float F) // corner rounded off, so high notes do not whistle
	{
		const float D = F / Rate;
		Step(P, F);
		float V = P * 2.f - 1.f;
		if (P < D) { const float X = P / D; V -= X + X - X * X - 1.f; }
		else if (P > 1.f - D) { const float X = (P - 1.f) / D; V -= X * X + X + X + 1.f; }
		return V;
	}

	static void Play(FVoice& V, int Note)
	{
		if (Note == 0) { return; }
		V.bOn = Note > 0;
		if (!V.bOn) { return; }
		const float To = Hz(static_cast<float>(Note));
		V.Grace = To > V.To * 1.1f || To < V.To * 0.9f ? 1.f : 0.f; // leaps get a quick note from above
		V.To = To; V.T = 0; V.A *= 0.35f;
	}

	void Notes(unsigned On, int Song, int Slot, const int* Ch)
	{
		const int Note = Tunes[Song][Slot];
		if (On & B(Lead)) { Play(Flute, Note); } else { Flute.bOn = false; }
		if (On & B(Slow)) { Play(Reed, Note); } else { Reed.bOn = false; }
		if (On & B(Call)) { Play(Horn, Calls[Slot]); } else { Horn.bOn = false; }
		if (!(On & B(Duet))) { Second.bOn = false; }
		else if (Note <= 0) { Play(Second, Note); }
		else // the second pipe takes the nearest chord note below
		{
			int Best = Note - 12;
			for (int K = 0; K < 3; ++K) { for (int O = 0; O < 5; ++O) { const int C = Ch[K] + O * 12; if (C <= Note - 3 && C > Best) { Best = C; } } }
			Play(Second, Best);
		}
	}

	void Hits(unsigned On, int I, int In8, const int* Ch)
	{
		static constexpr float Skin[16] = {1, 0, 0, .5f, 0, 0, .8f, 0, .9f, 0, .45f, .45f, .8f, 0, .6f, 0};
		static constexpr int Gallop[4] = {1, 0, 1, 1}, Up[8] = {0, 1, 2, 3, 2, 1, 2, 1};
		const bool bFill = In8 == 7 && I >= 8;
		if (I % 4 == 0 || (I == 14 && In8 % 2)) { KickT = 0; }
		if (I == 4 || I == 12) { SnareT = 0; SnareV = 1; }
		else if (bFill) { SnareT = 0; SnareV = 0.35f + 0.08f * (I - 8); }
		TambT = 0; TambV = I % 4 == 2 ? 1.f : I % 2 ? 0.35f : 0.55f;
		if (bFill || Skin[I] > 0) { FrameT = 0; FrameV = bFill ? 0.9f : Skin[I]; FrameHz = bFill ? 150.f - 9.f * (I - 8) : I % 8 == 0 ? 78.f : 112.f; }
		if (Gallop[I % 4]) { BassT = 0; BassN = Ch[0] - 12 + (I == 14 ? 12 : I == 11 ? 7 : 0); }
		const int U = Up[I % 8];
		ArpT = 0; ArpN = (U == 3 ? Ch[0] + 12 : Ch[U]) + 24;
		if (I % 4 == 0 || I == 6 || I == 14 || I == 15) { DroneT = 0; }
		if (I % 4 != 1) { JawT = 0; JawUp = !JawUp; }
		(void)On;
	}

	// sopilka: nearly pure tone, a puff of air at the start, vibrato on held notes
	float Pipe(FVoice& V, float N)
	{
		V.T += 1.f / Rate;
		const float Orn = V.Grace > 0.f && V.T < 0.045f ? 1.122f : 1.f;
		V.Hz += (V.To * Orn - V.Hz) * 220.f / Rate;
		V.A += ((V.bOn ? 0.75f + 0.25f * std::exp(-V.T * 6.f) : 0.f) - V.A) * (V.bOn ? 130.f : 30.f) / Rate;
		const float Vib = 1.f + 0.007f * std::min(std::max(V.T - 0.16f, 0.f) * 5.f, 1.f) * std::sin(Tau * 5.6f * V.T);
		const float P = Step(V.P, V.Hz * Vib) * Tau;
		V.Lp += (N - V.Lp) * 0.3f;
		const float Air = V.Lp * (0.05f + 0.5f * std::exp(-V.T * 45.f));
		return (std::sin(P) + 0.28f * std::sin(P * 2.f) + 0.16f * std::sin(P * 3.f) + 0.05f * std::sin(P * 4.f) + Air) * V.A * 0.115f;
	}

	// duduk and trembita: a reed, opening as it is blown
	float Shawm(FVoice& V)
	{
		V.T += 1.f / Rate;
		V.Hz += (V.To * (V.T < 0.05f ? 0.97f : 1.f) - V.Hz) * 60.f / Rate;
		V.A += ((V.bOn ? 1.f : 0.f) - V.A) * (V.bOn ? 28.f : 10.f) / Rate;
		const float Vib = 1.f + 0.008f * std::min(std::max(V.T - 0.25f, 0.f) * 3.f, 1.f) * std::sin(Tau * 5.f * V.T);
		const float X = Saw(V.P, V.Hz * Vib) - 0.75f * Saw(V.P2, V.Hz * Vib * 2.f) * 0.5f; // hollow, mostly odd partials
		V.Lp += (X - V.Lp) * Cut(700.f + 1500.f * V.A);
		return V.Lp * V.A * 0.17f;
	}

	void Hall(float X, float& L, float& R)
	{
		const float E = Echo[EchoI];
		Echo[EchoI] = X + E * 0.32f;
		EchoI = (EchoI + 1) % EchoLen;
		float O[4];
		for (int K = 0; K < 4; ++K)
		{
			float& C = Comb[K][CombI[K]];
			O[K] = C;
			CombLp[K] += (C - CombLp[K]) * 0.4f;
			C = X + E * 0.4f + CombLp[K] * 0.8f;
			CombI[K] = (CombI[K] + 1) % CombLen[K];
		}
		L = 0.16f * (O[0] - O[2]) + 0.30f * E;
		R = 0.16f * (O[1] - O[3]) + 0.22f * E;
	}
};
} // namespace ash
