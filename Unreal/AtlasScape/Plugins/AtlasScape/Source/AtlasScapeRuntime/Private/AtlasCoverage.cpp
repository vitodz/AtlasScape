// AtlasScape - radio coverage layers
#include "AtlasCoverage.h"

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
	const FAtlasCoverageEntry* Entry = EntryFor(Code);
	if (!Entry) { return TEXT("Pas de service"); }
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

const FAtlasCoverageLayer* FAtlasCoverage::Find(const FString& Id) const
{
	return Id.IsEmpty() ? nullptr : Layers.FindByPredicate([&Id](const FAtlasCoverageLayer& L) { return L.Id == Id && L.Codes.Num() > 0; });
}

bool FAtlasCoverage::CodeAt(const FAtlasCoverageLayer& Layer, double E, double N, uint8& OutCode) const
{
	const int32 C = FMath::FloorToInt32((E - MinE) / ResM);
	const int32 R = FMath::FloorToInt32((MinN + Rows * ResM - N) / ResM);
	if (C < 0 || R < 0 || C >= Cols || R >= Rows || Layer.Codes.Num() != Cols * Rows) { return false; }
	OutCode = Layer.Codes[R * Cols + C];
	return true;
}

void FAtlasCoverage::Blend(const FAtlasCoverageLayer& Layer, TArray<FColor>& Pixels, int32 Width, int32 Height,
	double ImageMinE, double ImageMinN, double SizeM, float Opacity) const
{
	const FAtlasCoverageEntry* Lut[256];
	for (int32 i = 0; i < 256; ++i) { Lut[i] = Layer.EntryFor(static_cast<uint8>(i)); }
	const int32 A = FMath::RoundToInt32(FMath::Clamp(Opacity, 0.f, 1.f) * 256.f);
	auto Mix = [A](uint8 From, uint8 To) { return static_cast<uint8>((From * (256 - A) + To * A) >> 8); };
	for (int32 y = 0; y < Height; ++y)
	{
		const double N = ImageMinN + SizeM * (1.0 - (y + 0.5) / Height);
		for (int32 x = 0; x < Width; ++x)
		{
			uint8 Code = 0;
			if (!CodeAt(Layer, ImageMinE + SizeM * (x + 0.5) / Width, N, Code) || !Lut[Code]) { continue; }
			FColor& P = Pixels[y * Width + x];
			const FColor& To = Lut[Code]->Color;
			P = FColor(Mix(P.R, To.R), Mix(P.G, To.G), Mix(P.B, To.B), P.A);
		}
	}
}
