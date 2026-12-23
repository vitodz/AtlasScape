// AtlasScape - minimal GLB reader
#include "AtlasGlb.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	uint32 ReadU32(const uint8* P) { uint32 V; FMemory::Memcpy(&V, P, 4); return V; }  // glb is little-endian like all UE targets

	struct FView { int64 Offset = 0; int64 Length = 0; };

	bool GetView(const TSharedPtr<FJsonObject>& Root, int32 ViewIndex, int64 BinSize, FView& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Views;
		if (!Root->TryGetArrayField(TEXT("bufferViews"), Views) || !Views->IsValidIndex(ViewIndex)) { return false; }
		const TSharedPtr<FJsonObject> V = (*Views)[ViewIndex]->AsObject();
		Out.Offset = static_cast<int64>(V->GetNumberField(TEXT("byteOffset")));
		Out.Length = static_cast<int64>(V->GetNumberField(TEXT("byteLength")));
		return Out.Offset >= 0 && Out.Length >= 0 && Out.Offset + Out.Length <= BinSize;
	}

	// Returns a pointer to the accessor data and its element count/type.
	const uint8* GetAccessor(const TSharedPtr<FJsonObject>& Root, int32 Index, const uint8* Bin, int64 BinSize,
		int32& OutCount, int32& OutComponentType, FString& OutType)
	{
		const TArray<TSharedPtr<FJsonValue>>* Accessors;
		if (!Root->TryGetArrayField(TEXT("accessors"), Accessors) || !Accessors->IsValidIndex(Index)) { return nullptr; }
		const TSharedPtr<FJsonObject> Acc = (*Accessors)[Index]->AsObject();
		OutCount = static_cast<int32>(Acc->GetNumberField(TEXT("count")));
		OutComponentType = static_cast<int32>(Acc->GetNumberField(TEXT("componentType")));
		OutType = Acc->GetStringField(TEXT("type"));
		double AccOffset = 0;
		Acc->TryGetNumberField(TEXT("byteOffset"), AccOffset);
		FView View;
		if (!GetView(Root, static_cast<int32>(Acc->GetNumberField(TEXT("bufferView"))), BinSize, View)) { return nullptr; }
		return Bin + View.Offset + static_cast<int64>(AccOffset);
	}
}

bool AtlasLoadGlb(const TArray<uint8>& Bytes, FAtlasMeshData& Out, FString& OutError)
{
	if (Bytes.Num() < 20 || ReadU32(Bytes.GetData()) != 0x46546C67u) { OutError = TEXT("not a glb file"); return false; }
	const uint32 JsonLen = ReadU32(Bytes.GetData() + 12);
	if (ReadU32(Bytes.GetData() + 16) != 0x4E4F534Au || 20 + static_cast<int64>(JsonLen) > Bytes.Num())
	{
		OutError = TEXT("bad JSON chunk"); return false;
	}
	const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Bytes.GetData() + 20), JsonLen);
	const FString JsonText(Conv.Length(), Conv.Get());
	const uint8* Bin = nullptr;
	int64 BinSize = 0;
	const int64 BinHeader = 20 + static_cast<int64>(JsonLen);
	if (BinHeader + 8 <= Bytes.Num() && ReadU32(Bytes.GetData() + BinHeader + 4) == 0x004E4942u)
	{
		BinSize = ReadU32(Bytes.GetData() + BinHeader);
		Bin = Bytes.GetData() + BinHeader + 8;
		if (BinHeader + 8 + BinSize > Bytes.Num()) { OutError = TEXT("truncated BIN chunk"); return false; }
	}
	if (!Bin) { OutError = TEXT("no BIN chunk"); return false; }

	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Root) || !Root.IsValid())
	{
		OutError = TEXT("invalid glTF JSON"); return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Meshes;
	if (!Root->TryGetArrayField(TEXT("meshes"), Meshes) || Meshes->Num() == 0) { OutError = TEXT("no mesh"); return false; }
	const TSharedPtr<FJsonObject> Prim = (*Meshes)[0]->AsObject()->GetArrayField(TEXT("primitives"))[0]->AsObject();
	const TSharedPtr<FJsonObject> Attr = Prim->GetObjectField(TEXT("attributes"));

	int32 Count = 0, Comp = 0;
	FString Type;
	// POSITION (glTF: X east, Y up, Z south; metres) -> Unreal (X east, Y south, Z up; cm)
	const uint8* Pos = GetAccessor(Root, static_cast<int32>(Attr->GetNumberField(TEXT("POSITION"))), Bin, BinSize, Count, Comp, Type);
	if (!Pos || Comp != 5126 || Type != TEXT("VEC3")) { OutError = TEXT("POSITION must be float VEC3"); return false; }
	const float* PF = reinterpret_cast<const float*>(Pos);
	Out.Positions.SetNumUninitialized(Count);
	Out.HeightsM.SetNumUninitialized(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		Out.Positions[i] = FVector(PF[3 * i] * 100.0, PF[3 * i + 2] * 100.0, PF[3 * i + 1] * 100.0);
		Out.HeightsM[i] = PF[3 * i + 1];
	}
	const int32 VertexCount = Count;

	double NormalIndex = -1;
	if (Attr->TryGetNumberField(TEXT("NORMAL"), NormalIndex))
	{
		const uint8* Nrm = GetAccessor(Root, static_cast<int32>(NormalIndex), Bin, BinSize, Count, Comp, Type);
		if (Nrm && Comp == 5126 && Count == VertexCount)
		{
			const float* NF = reinterpret_cast<const float*>(Nrm);
			Out.Normals.SetNumUninitialized(Count);
			for (int32 i = 0; i < Count; ++i) { Out.Normals[i] = FVector(NF[3 * i], NF[3 * i + 2], NF[3 * i + 1]); }
		}
	}
	double UvIndex = -1;
	if (Attr->TryGetNumberField(TEXT("TEXCOORD_0"), UvIndex))
	{
		const uint8* Uv = GetAccessor(Root, static_cast<int32>(UvIndex), Bin, BinSize, Count, Comp, Type);
		if (Uv && Comp == 5126 && Count == VertexCount)
		{
			const float* UF = reinterpret_cast<const float*>(Uv);
			Out.UVs.SetNumUninitialized(Count);
			for (int32 i = 0; i < Count; ++i) { Out.UVs[i] = FVector2D(UF[2 * i], UF[2 * i + 1]); }
		}
	}
	const uint8* Idx = GetAccessor(Root, static_cast<int32>(Prim->GetNumberField(TEXT("indices"))), Bin, BinSize, Count, Comp, Type);
	if (!Idx) { OutError = TEXT("no indices"); return false; }
	Out.Indices.SetNumUninitialized(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		uint32 V = 0;
		if (Comp == 5125) { FMemory::Memcpy(&V, Idx + 4 * i, 4); }
		else if (Comp == 5123) { uint16 S; FMemory::Memcpy(&S, Idx + 2 * i, 2); V = S; }
		else { OutError = TEXT("unsupported index type"); return false; }
		if (V >= static_cast<uint32>(VertexCount)) { OutError = TEXT("index out of range"); return false; }
		Out.Indices[i] = static_cast<int32>(V);
	}

	// Material: embedded image or base colour factor.
	const TArray<TSharedPtr<FJsonValue>>* Images;
	if (Root->TryGetArrayField(TEXT("images"), Images) && Images->Num() > 0)
	{
		FView View;
		if (GetView(Root, static_cast<int32>((*Images)[0]->AsObject()->GetNumberField(TEXT("bufferView"))), BinSize, View))
		{
			Out.ImagePng.Append(Bin + View.Offset, static_cast<int32>(View.Length));
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Materials;
	if (Root->TryGetArrayField(TEXT("materials"), Materials) && Materials->Num() > 0)
	{
		const TSharedPtr<FJsonObject>* Pbr;
		const TArray<TSharedPtr<FJsonValue>>* Factor;
		if ((*Materials)[0]->AsObject()->TryGetObjectField(TEXT("pbrMetallicRoughness"), Pbr)
			&& (*Pbr)->TryGetArrayField(TEXT("baseColorFactor"), Factor) && Factor->Num() == 4)
		{
			Out.BaseColor = FLinearColor((*Factor)[0]->AsNumber(), (*Factor)[1]->AsNumber(), (*Factor)[2]->AsNumber(), (*Factor)[3]->AsNumber());
		}
	}
	return true;
}
