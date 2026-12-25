// AtlasScape - radio coverage layers
#include "AtlasCoverage.h"

#include "AtlasRadioSession.h"
#include "Async/ParallelFor.h"
#include "Dom/JsonObject.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

const FAtlasCoverageEntry* FAtlasCoverageLayer::EntryFor(uint8 Code) const
{
	if (Code == 0) { return nullptr; }
	if (bSectors) { return Entries.IsValidIndex(Code - 1) ? &Entries[Code - 1] : nullptr; }
	const double Value = Offset + Code * Scale;
	return Entries.FindByPredicate([Value](const FAtlasCoverageEntry& E) { return Value >= E.Min; });
}

FString FAtlasCoverageLayer::Describe(uint8 Code) const
{
	const bool bDifference = Id == TEXT("difference");
	if (bDifference) { return Code ? FString::Printf(TEXT("%+.1f %s"), Offset + Code * Scale, *Unit) : FString(TEXT("less than 1 dB")); }
	const FAtlasCoverageEntry* Entry = EntryFor(Code);
	if (!Entry) { return TEXT("No service"); }
	if (Id == TEXT("handover") && Code == 255) { return TEXT("No other cell"); }
	if (Id == TEXT("overlap")) { return Code < 6 ? FString::Printf(TEXT("%d within 6 dB"), Code) : FString(TEXT("6 or more within 6 dB")); }
	return bSectors ? Entry->Label : FString::Printf(TEXT("%.1f %s"), Offset + Code * Scale, *Unit);
}

TArray<const FAtlasCoverageEntry*> FAtlasCoverageLayer::LegendEntries() const
{
	TArray<const FAtlasCoverageEntry*> Out;
	bool Present[256] = {};
	for (uint8 Code : Codes) { Present[Code] = true; }
	for (int32 i = 0; i < Entries.Num(); ++i)
	{
		if (!bSectors || (i < 255 && Present[i + 1])) { Out.Add(&Entries[i]); }
	}
	return Out;
}

bool FAtlasCoverage::ParseIndex(const FString& Json)
{
	*this = FAtlasCoverage();
	TSharedPtr<FJsonObject> J;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), J) || !J.IsValid()) { return false; }
	const TSharedPtr<FJsonObject>* Grid;
	const TArray<TSharedPtr<FJsonValue>>* LayerArray;
	if (!J->TryGetObjectField(TEXT("grid"), Grid) || !J->TryGetArrayField(TEXT("layers"), LayerArray)) { return false; }
	MinE = (*Grid)->GetNumberField(TEXT("min_e"));
	MinN = (*Grid)->GetNumberField(TEXT("min_n"));
	ResM = (*Grid)->GetNumberField(TEXT("res_m"));
	Cols = static_cast<int32>((*Grid)->GetNumberField(TEXT("cols")));
	Rows = static_cast<int32>((*Grid)->GetNumberField(TEXT("rows")));
	if (ResM <= 0 || Cols <= 0 || Rows <= 0) { return false; }

	for (const TSharedPtr<FJsonValue>& V : *LayerArray)
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		if (!O.IsValid()) { continue; }
		FAtlasCoverageLayer L;
		L.Id = O->GetStringField(TEXT("id"));
		L.Label = O->GetStringField(TEXT("label"));
		L.File = O->GetStringField(TEXT("file"));
		O->TryGetStringField(TEXT("unit"), L.Unit);
		O->TryGetNumberField(TEXT("offset"), L.Offset);
		O->TryGetNumberField(TEXT("scale"), L.Scale);
		const TArray<TSharedPtr<FJsonValue>>* Items;
		L.bSectors = O->TryGetArrayField(TEXT("sectors"), Items);
		if (!L.bSectors && !O->TryGetArrayField(TEXT("legend"), Items)) { continue; }
		for (const TSharedPtr<FJsonValue>& I : *Items)
		{
			const TSharedPtr<FJsonObject> E = I->AsObject();
			FAtlasCoverageEntry Entry;
			E->TryGetNumberField(TEXT("min"), Entry.Min);
			E->TryGetStringField(L.bSectors ? TEXT("name") : TEXT("label"), Entry.Label);
			const TArray<TSharedPtr<FJsonValue>>* Rgb;
			if (E->TryGetArrayField(TEXT("color"), Rgb) && Rgb->Num() >= 3)
			{
				Entry.Color = FColor(static_cast<uint8>((*Rgb)[0]->AsNumber()), static_cast<uint8>((*Rgb)[1]->AsNumber()),
					static_cast<uint8>((*Rgb)[2]->AsNumber()));
			}
			L.Entries.Add(Entry);
		}
		Layers.Add(MoveTemp(L));
	}
	return Layers.Num() > 0;
}

bool FAtlasCoverage::SetCodes(int32 LayerIndex, const TArray<uint8>& Png)
{
	if (!Layers.IsValidIndex(LayerIndex)) { return false; }
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	const TSharedPtr<IImageWrapper> W = Module.CreateImageWrapper(EImageFormat::PNG);
	TArray<uint8> Raw;
	if (!W.IsValid() || !W->SetCompressed(Png.GetData(), Png.Num()) || W->GetWidth() != Cols || W->GetHeight() != Rows
		|| !W->GetRaw(ERGBFormat::Gray, 8, Raw) || Raw.Num() != Cols * Rows) { return false; }
	Layers[LayerIndex].Codes = MoveTemp(Raw);
	return true;
}

bool FAtlasCoverage::SetResult(const FAtlasRadioResult& R, double OriginE, double OriginN)
{
	if (!FMath::IsNearlyEqual(R.ResM, ResM, 0.01)) { return false; }
	// First cell of the pack in the result.
	const double Dc = (OriginE + MinE - R.MinE) / ResM, Dr = (R.MaxN - (OriginN + MinN + Rows * ResM)) / ResM;
	const int32 C0 = FMath::RoundToInt32(Dc), R0 = FMath::RoundToInt32(Dr);
	if (FMath::Abs(Dc - C0) > 0.01 || FMath::Abs(Dr - R0) > 0.01 || C0 < 0 || R0 < 0 || C0 + Cols > R.Cols || R0 + Rows > R.Rows) { return false; }
	for (FAtlasCoverageLayer& L : Layers)
	{
		const TArray<float>* Values = L.Id == TEXT("rsrp") ? &R.Rsrp : L.Id == TEXT("sinr") ? &R.Sinr
			: L.Id == TEXT("handover") ? &R.Handover : L.Id == TEXT("overlap") ? &R.Overlap : nullptr;
		if (!Values && !L.bSectors) { continue; }
		TArray<uint8> Codes;
		Codes.SetNumUninitialized(Cols * Rows);
		TArray<uint8> SectorCode;   // index in the calculation -> code of the layer
		for (const FString& Name : R.Sectors)
		{
			SectorCode.Add(static_cast<uint8>(L.Entries.IndexOfByPredicate([&Name](const FAtlasCoverageEntry& E) { return E.Label == Name; }) + 1));
		}
		for (int32 r = 0; r < Rows; ++r)
		{
			for (int32 c = 0; c < Cols; ++c)
			{
				const int32 From = (R0 + r) * R.Cols + C0 + c;
				uint8& To = Codes[r * Cols + c];
				if (!Values) { To = SectorCode.IsValidIndex(R.Server[From]) ? SectorCode[R.Server[From]] : 0; continue; }
				const float V = (*Values)[From];
				To = V == FAtlasRadioResult::NoData ? 0
					: static_cast<uint8>(FMath::Clamp(FMath::RoundHalfToEven((V - L.Offset) / L.Scale), 1.0, 255.0));
			}
		}
		L.Codes = MoveTemp(Codes);
	}
	return true;
}

FAtlasCoverageLayer FAtlasCoverage::Difference(const FAtlasCoverageLayer& Before, const FAtlasCoverageLayer& After)
{
	FAtlasCoverageLayer D;
	D.Id = TEXT("difference");
	D.Label = FString::Printf(TEXT("Difference %s (after - before)"), After.Id == TEXT("sinr") ? TEXT("SINR") : TEXT("RSRP"));
	D.Unit = TEXT("dB");
	D.Offset = -64.0;
	D.Scale = 0.5;
	D.Entries = {
		{10.0, FColor(0, 110, 40), TEXT(">= +10 dB")}, {3.0, FColor(60, 190, 80), TEXT("+3 .. +10 dB")}, {1.0, FColor(170, 230, 160), TEXT("+1 .. +3 dB")},
		{-3.0, FColor(255, 200, 150), TEXT("-3 .. -1 dB")}, {-10.0, FColor(240, 100, 50), TEXT("-10 .. -3 dB")}, {-1000.0, FColor(170, 0, 20), TEXT("< -10 dB")}};
	if (Before.Codes.Num() != After.Codes.Num()) { return D; }
	D.Codes.SetNumZeroed(After.Codes.Num());
	// No service counts as the lowest level of the calculation, so gained and lost areas show too.
	const double Floor = After.Id == TEXT("sinr") ? -30.0 : -140.0;
	auto Value = [Floor](const FAtlasCoverageLayer& L, uint8 Code) { return Code ? L.Offset + Code * L.Scale : Floor; };
	for (int32 i = 0; i < D.Codes.Num(); ++i)
	{
		const double Delta = Value(After, After.Codes[i]) - Value(Before, Before.Codes[i]);
		if (FMath::Abs(Delta) >= 1.0) { D.Codes[i] = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32((Delta - D.Offset) / D.Scale), 1, 255)); }
	}
	return D;
}

double FAtlasCoverage::AreaAbove(const FAtlasCoverageLayer& Layer, double Value) const
{
	int64 Count = 0;
	for (const uint8 Code : Layer.Codes) { if (Code && Layer.Offset + Code * Layer.Scale >= Value) { ++Count; } }
	return Count * ResM * ResM / 1.0e6;
}

const FAtlasCoverageLayer* FAtlasCoverage::Find(const FString& Id) const
{
	return Id.IsEmpty() ? nullptr : Layers.FindByPredicate([&Id](const FAtlasCoverageLayer& L) { return L.Id == Id && L.Codes.Num() > 0; });
}

TArray<uint8> FAtlasCoverage::Footprint(const TArray<FString>& Cells) const
{
	const FAtlasCoverageLayer* Best = Find(TEXT("best_server"));
	if (!Best || Best->Codes.Num() != Cols * Rows) { return {}; }
	bool Pick[256] = {};
	for (int32 i = 0; i < FMath::Min(Best->Entries.Num(), 255); ++i) { Pick[i + 1] = Cells.Contains(Best->Entries[i].Label); }
	TArray<uint8> Out;
	Out.SetNumUninitialized(Cols * Rows);
	bool bAny = false;
	for (int32 i = 0; i < Out.Num(); ++i) { Out[i] = Pick[Best->Codes[i]] ? 255 : 0; bAny |= Out[i] != 0; }
	if (!bAny) { return {}; }
	// Smooth border, and single points do not each get their own: mean of 5 cells along the rows, then the columns.
	auto Blur = [&Out](int32 Lines, int32 Length, int32 Step, int32 Jump)
	{
		const TArray<uint8> From = Out;
		for (int32 k = 0; k < Lines; ++k)
		{
			for (int32 i = 0; i < Length; ++i)
			{
				int32 Sum = 0;
				for (int32 d = -2; d <= 2; ++d) { Sum += From[k * Jump + FMath::Clamp(i + d, 0, Length - 1) * Step]; }
				Out[k * Jump + i * Step] = static_cast<uint8>((Sum + 2) / 5);
			}
		}
	};
	Blur(Rows, Cols, 1, Cols);
	Blur(Cols, Rows, Cols, 1);
	return Out;
}

bool FAtlasCoverage::CodeAt(const FAtlasCoverageLayer& Layer, double E, double N, uint8& OutCode) const
{
	const int32 C = FMath::FloorToInt32((E - MinE) / ResM);
	const int32 R = FMath::FloorToInt32((MinN + Rows * ResM - N) / ResM);
	if (C < 0 || R < 0 || C >= Cols || R >= Rows || Layer.Codes.Num() != Cols * Rows) { return false; }
	OutCode = Layer.Codes[R * Cols + C];
	return true;
}

namespace
{
	// Cubic B-spline weights of the 4 cells around a position (T = 0..1 between the two middle ones).
	void SplineWeights(float T, float (&W)[4])
	{
		const float U = 1.f - T;
		W[0] = U * U * U / 6.f;
		W[1] = (3.f * T * T * T - 6.f * T * T + 4.f) / 6.f;
		W[2] = (3.f * U * U * U - 6.f * U * U + 4.f) / 6.f;
		W[3] = T * T * T / 6.f;
	}
}

// The grid is coarser than the ground image: values are interpolated between the cells so that
// the cells do not show as squares. Only the picture is smoothed: CodeAt() keeps the computed values.
void FAtlasCoverage::Blend(const FAtlasCoverageLayer& Layer, TArray<FColor>& Pixels, int32 Width, int32 Height,
	double ImageMinE, double ImageMinN, double SizeM, float Opacity) const
{
	if (Layer.Codes.Num() != Cols * Rows || Cols <= 0 || Rows <= 0) { return; }
	Opacity = FMath::Clamp(Opacity, 0.f, 1.f);

	// Colour of each code. Value layers: a gradient that reaches the legend colour in the middle of each class.
	FLinearColor Lut[256];
	for (int32 Code = 0; Code < 256; ++Code)
	{
		Lut[Code] = FLinearColor::Black;
		const FAtlasCoverageEntry* Entry = Layer.EntryFor(static_cast<uint8>(Code));
		if (!Entry) { continue; }
		auto Rgb = [](const FColor& C) { return FLinearColor(C.R, C.G, C.B); };
		Lut[Code] = Rgb(Entry->Color);
		const int32 Num = Layer.Entries.Num();
		if (Layer.bSectors || Num < 3) { continue; }
		// Middle of a class; the first and last ones are open: use the width of their neighbour.
		auto Middle = [&Layer, Num](int32 i)
		{
			const TArray<FAtlasCoverageEntry>& L = Layer.Entries;
			if (i == 0) { return L[0].Min + (L[0].Min - L[1].Min) * 0.5; }
			if (i == Num - 1) { return L[i - 1].Min - (L[i - 2].Min - L[i - 1].Min) * 0.5; }
			return (L[i - 1].Min + L[i].Min) * 0.5;
		};
		const double Value = Layer.Offset + Code * Layer.Scale;
		const int32 Class = static_cast<int32>(Entry - Layer.Entries.GetData());
		const int32 Other = Value >= Middle(Class) ? Class - 1 : Class + 1;
		if (!Layer.Entries.IsValidIndex(Other)) { continue; }
		const double T = FMath::Clamp((Value - Middle(Class)) / (Middle(Other) - Middle(Class)), 0.0, 1.0);
		Lut[Code] = FMath::Lerp(Rgb(Entry->Color), Rgb(Layer.Entries[Other].Color), static_cast<float>(T));
	}

	const double TopN = MinN + Rows * ResM;
	ParallelFor(Height, [&](int32 y)
	{
		const double Fy = (TopN - (ImageMinN + SizeM * (1.0 - (y + 0.5) / Height))) / ResM - 0.5;
		if (Fy < -0.5 || Fy >= Rows - 0.5) { return; }
		const int32 R1 = FMath::FloorToInt32(Fy);
		float Wy[4], Wx[4];
		SplineWeights(static_cast<float>(Fy - R1), Wy);
		const uint8* Line[4];
		for (int32 k = 0; k < 4; ++k) { Line[k] = &Layer.Codes[FMath::Clamp(R1 - 1 + k, 0, Rows - 1) * Cols]; }
		for (int32 x = 0; x < Width; ++x)
		{
			const double Fx = (ImageMinE + SizeM * (x + 0.5) / Width - MinE) / ResM - 0.5;
			if (Fx < -0.5 || Fx >= Cols - 0.5) { continue; }
			const int32 C1 = FMath::FloorToInt32(Fx);
			SplineWeights(static_cast<float>(Fx - C1), Wx);
			int32 C[4];
			for (int32 k = 0; k < 4; ++k) { C[k] = FMath::Clamp(C1 - 1 + k, 0, Cols - 1); }

			FLinearColor To;
			float Alpha = 0.f;
			if (Layer.bSectors)
			{
				// Names cannot be averaged: the heaviest one wins, with a soft border.
				uint8 Ids[16];
				float Weights[16];
				int32 Num = 0;
				for (int32 j = 0; j < 4; ++j)
				{
					for (int32 i = 0; i < 4; ++i)
					{
						const uint8 Id = Line[j][C[i]];
						int32 At = 0;
						while (At < Num && Ids[At] != Id) { ++At; }
						if (At == Num) { Ids[Num] = Id; Weights[Num++] = 0.f; }
						Weights[At] += Wy[j] * Wx[i];
					}
				}
				int32 A = 0, B = -1;
				for (int32 i = 1; i < Num; ++i)
				{
					if (Weights[i] > Weights[A]) { B = A; A = i; }
					else if (B < 0 || Weights[i] > Weights[B]) { B = i; }
				}
				const float Mix = B < 0 ? 0.f : 0.5f * (1.f - FMath::SmoothStep(0.f, 0.12f, Weights[A] - Weights[B]));
				const float Aa = Ids[A] ? 1.f - Mix : 0.f, Ab = (B >= 0 && Ids[B]) ? Mix : 0.f;
				Alpha = Aa + Ab;
				if (Alpha <= 0.f) { continue; }
				To = (Lut[Ids[A]] * Aa + (B >= 0 ? Lut[Ids[B]] : FLinearColor::Black) * Ab) * (1.f / Alpha);
			}
			else
			{
				float Sum = 0.f, Served = 0.f;
				for (int32 j = 0; j < 4; ++j)
				{
					for (int32 i = 0; i < 4; ++i)
					{
						const uint8 Code = Line[j][C[i]];
						if (Code == 0) { continue; }
						const float W = Wy[j] * Wx[i];
						Served += W;
						Sum += W * Code;
					}
				}
				Alpha = FMath::SmoothStep(0.35f, 0.65f, Served);
				if (Alpha <= 0.f) { continue; }
				const float Code = FMath::Clamp(Sum / Served, 1.f, 255.f);
				const int32 Low = FMath::Min(FMath::FloorToInt32(Code), 254);
				To = FMath::Lerp(Lut[Low], Lut[Low + 1], Code - Low);
			}
			Alpha *= Opacity;
			FColor& P = Pixels[y * Width + x];
			auto Over = [Alpha](uint8 From, float Color) { return static_cast<uint8>(FMath::Clamp(FMath::Lerp(static_cast<float>(From), Color, Alpha) + 0.5f, 0.f, 255.f)); };
			P = FColor(Over(P.R, To.R), Over(P.G, To.G), Over(P.B, To.B), P.A);
		}
	});
}
