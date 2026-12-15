// Copyright Epic Games, Inc. All Rights Reserved.

#include "Audit/FluxPrimeAssetAuditCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

namespace
{
	constexpr int32 GMaxSnapshotDepth = 96;

	struct FSnapshotContext
	{
		TArray<FString> Diagnostics;
		int32 DepthLimitHits = 0;
	};

	TSharedPtr<FJsonValue> Tagged(const TCHAR* Type, const FString& Value)
	{
		const TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("t"), Type);
		Object->SetStringField(TEXT("v"), Value);
		return MakeShared<FJsonValueObject>(Object);
	}

	FString JsonValueToString(const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject> Wrapper = MakeShared<FJsonObject>();
		Wrapper->SetField(TEXT("v"), Value);
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Wrapper.ToSharedRef(), Writer);
		return Out;
	}

	FString ObjectPath(const UObject* Object)
	{
		return Object ? Object->GetPathName() : FString();
	}

	TSharedPtr<FJsonObject> SerializeFields(const UStruct* Struct, const void* Data,
		FSnapshotContext& Context, int32 Depth);

	TSharedPtr<FJsonValue> SerializeValue(const FProperty* Property, const void* ValuePtr,
		FSnapshotContext& Context, int32 Depth)
	{
		if (!Property || !ValuePtr)
		{
			return MakeShared<FJsonValueNull>();
		}
		if (Depth > GMaxSnapshotDepth)
		{
			++Context.DepthLimitHits;
			return Tagged(TEXT("depth_limit"), Property->GetName());
		}

		if (const FBoolProperty* P = CastField<FBoolProperty>(Property))
		{
			return MakeShared<FJsonValueBoolean>(P->GetPropertyValue(ValuePtr));
		}
		if (const FByteProperty* P = CastField<FByteProperty>(Property))
		{
			if (P->Enum)
			{
				const TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("t"), TEXT("enum"));
				O->SetStringField(TEXT("enum"), P->Enum->GetPathName());
				O->SetNumberField(TEXT("v"), P->GetPropertyValue(ValuePtr));
				return MakeShared<FJsonValueObject>(O);
			}
			return MakeShared<FJsonValueNumber>(P->GetPropertyValue(ValuePtr));
		}
		if (const FEnumProperty* P = CastField<FEnumProperty>(Property))
		{
			const TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("t"), TEXT("enum"));
			O->SetStringField(TEXT("enum"), P->GetEnum() ? P->GetEnum()->GetPathName() : FString());
			O->SetStringField(TEXT("v"), FString::Printf(TEXT("%lld"),
				P->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr)));
			return MakeShared<FJsonValueObject>(O);
		}
		if (const FInt8Property* P = CastField<FInt8Property>(Property))
		{
			return MakeShared<FJsonValueNumber>(P->GetPropertyValue(ValuePtr));
		}
		if (const FInt16Property* P = CastField<FInt16Property>(Property))
		{
			return MakeShared<FJsonValueNumber>(P->GetPropertyValue(ValuePtr));
		}
		if (const FIntProperty* P = CastField<FIntProperty>(Property))
		{
			return MakeShared<FJsonValueNumber>(P->GetPropertyValue(ValuePtr));
		}
		if (const FInt64Property* P = CastField<FInt64Property>(Property))
		{
			return Tagged(TEXT("int64"), FString::Printf(TEXT("%lld"), P->GetPropertyValue(ValuePtr)));
		}
		if (const FUInt16Property* P = CastField<FUInt16Property>(Property))
		{
			return MakeShared<FJsonValueNumber>(P->GetPropertyValue(ValuePtr));
		}
		if (const FUInt32Property* P = CastField<FUInt32Property>(Property))
		{
			return MakeShared<FJsonValueNumber>(static_cast<double>(P->GetPropertyValue(ValuePtr)));
		}
		if (const FUInt64Property* P = CastField<FUInt64Property>(Property))
		{
			return Tagged(TEXT("uint64"), FString::Printf(TEXT("%llu"), P->GetPropertyValue(ValuePtr)));
		}
		if (const FFloatProperty* P = CastField<FFloatProperty>(Property))
		{
			const float Value = P->GetPropertyValue(ValuePtr);
			uint32 Bits = 0;
			FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
			return Tagged(TEXT("float_bits"), FString::Printf(TEXT("%08x"), Bits));
		}
		if (const FDoubleProperty* P = CastField<FDoubleProperty>(Property))
		{
			const double Value = P->GetPropertyValue(ValuePtr);
			uint64 Bits = 0;
			FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
			return Tagged(TEXT("double_bits"), FString::Printf(TEXT("%016llx"), Bits));
		}
		if (const FStrProperty* P = CastField<FStrProperty>(Property))
		{
			return Tagged(TEXT("string"), P->GetPropertyValue(ValuePtr));
		}
		if (const FNameProperty* P = CastField<FNameProperty>(Property))
		{
			return Tagged(TEXT("name"), P->GetPropertyValue(ValuePtr).ToString());
		}
		if (const FTextProperty* P = CastField<FTextProperty>(Property))
		{
			const FText& Text = P->GetPropertyValue(ValuePtr);
			const TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("t"), TEXT("text"));
			O->SetStringField(TEXT("v"), Text.ToString());
			O->SetBoolField(TEXT("invariant"), Text.IsCultureInvariant());
			return MakeShared<FJsonValueObject>(O);
		}
		if (const FInterfaceProperty* P = CastField<FInterfaceProperty>(Property))
		{
			return Tagged(TEXT("interface"), ObjectPath(P->GetPropertyValue(ValuePtr).GetObject()));
		}
		if (const FSoftClassProperty* P = CastField<FSoftClassProperty>(Property))
		{
			return Tagged(TEXT("soft_class"), P->GetPropertyValue(ValuePtr).ToSoftObjectPath().ToString());
		}
		if (const FSoftObjectProperty* P = CastField<FSoftObjectProperty>(Property))
		{
			return Tagged(TEXT("soft_object"), P->GetPropertyValue(ValuePtr).ToSoftObjectPath().ToString());
		}
		if (const FClassProperty* P = CastField<FClassProperty>(Property))
		{
			return Tagged(TEXT("class"), ObjectPath(P->GetObjectPropertyValue(ValuePtr)));
		}
		if (const FObjectProperty* P = CastField<FObjectProperty>(Property))
		{
			return Tagged(TEXT("object"), ObjectPath(P->GetObjectPropertyValue(ValuePtr)));
		}
		if (const FArrayProperty* P = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(P, ValuePtr);
			TArray<TSharedPtr<FJsonValue>> Items;
			Items.Reserve(Helper.Num());
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				Items.Add(SerializeValue(P->Inner, Helper.GetElementPtr(Index), Context, Depth + 1));
			}
			return MakeShared<FJsonValueArray>(Items);
		}
		if (const FSetProperty* P = CastField<FSetProperty>(Property))
		{
			FScriptSetHelper Helper(P, ValuePtr);
			TArray<TPair<FString, TSharedPtr<FJsonValue>>> Entries;
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (!Helper.IsValidIndex(Index)) continue;
				const TSharedPtr<FJsonValue> Entry =
					SerializeValue(P->ElementProp, Helper.GetElementPtr(Index), Context, Depth + 1);
				Entries.Emplace(JsonValueToString(Entry), Entry);
			}
			Entries.Sort([](const TPair<FString, TSharedPtr<FJsonValue>>& A,
				const TPair<FString, TSharedPtr<FJsonValue>>& B) { return A.Key < B.Key; });
			TArray<TSharedPtr<FJsonValue>> Items;
			Items.Reserve(Entries.Num());
			for (const auto& Entry : Entries) Items.Add(Entry.Value);
			return MakeShared<FJsonValueArray>(Items);
		}
		if (const FMapProperty* P = CastField<FMapProperty>(Property))
		{
			FScriptMapHelper Helper(P, ValuePtr);
			TArray<TPair<FString, TSharedPtr<FJsonValue>>> Entries;
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (!Helper.IsValidIndex(Index)) continue;
				const TSharedPtr<FJsonValue> Key =
					SerializeValue(P->KeyProp, Helper.GetKeyPtr(Index), Context, Depth + 1);
				const TSharedPtr<FJsonValue> Value =
					SerializeValue(P->ValueProp, Helper.GetValuePtr(Index), Context, Depth + 1);
				const TSharedPtr<FJsonObject> Pair = MakeShared<FJsonObject>();
				Pair->SetField(TEXT("k"), Key);
				Pair->SetField(TEXT("v"), Value);
				const TSharedPtr<FJsonValue> PairValue = MakeShared<FJsonValueObject>(Pair);
				Entries.Emplace(JsonValueToString(Key), PairValue);
			}
			Entries.Sort([](const TPair<FString, TSharedPtr<FJsonValue>>& A,
				const TPair<FString, TSharedPtr<FJsonValue>>& B) { return A.Key < B.Key; });
			TArray<TSharedPtr<FJsonValue>> Items;
			Items.Reserve(Entries.Num());
			for (const auto& Entry : Entries) Items.Add(Entry.Value);
			return MakeShared<FJsonValueArray>(Items);
		}
		if (const FStructProperty* P = CastField<FStructProperty>(Property))
		{
			if (P->Struct == FInstancedStruct::StaticStruct())
			{
				const FInstancedStruct& Instance = *static_cast<const FInstancedStruct*>(ValuePtr);
				const TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("t"), TEXT("instanced"));
				O->SetBoolField(TEXT("valid"), Instance.IsValid());
				if (Instance.IsValid())
				{
					O->SetStringField(TEXT("struct"), Instance.GetScriptStruct()->GetPathName());
					O->SetObjectField(TEXT("fields"),
						SerializeFields(Instance.GetScriptStruct(), Instance.GetMemory(), Context, Depth + 1));
				}
				return MakeShared<FJsonValueObject>(O);
			}

			const TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("t"), TEXT("struct"));
			O->SetStringField(TEXT("struct"), P->Struct ? P->Struct->GetPathName() : FString());
			O->SetObjectField(TEXT("fields"), SerializeFields(P->Struct, ValuePtr, Context, Depth + 1));
			return MakeShared<FJsonValueObject>(O);
		}

		FString Exported;
		Property->ExportTextItem_Direct(Exported, ValuePtr, nullptr, nullptr, PPF_None);
		return Tagged(*FString::Printf(TEXT("raw:%s"), *Property->GetCPPType()), Exported);
	}

	TSharedPtr<FJsonObject> SerializeFields(const UStruct* Struct, const void* Data,
		FSnapshotContext& Context, int32 Depth)
	{
		const TSharedPtr<FJsonObject> Fields = MakeShared<FJsonObject>();
		if (!Struct || !Data) return Fields;

		for (TFieldIterator<FProperty> It(Struct,
			EFieldIterationFlags::IncludeSuper | EFieldIterationFlags::IncludeDeprecated); It; ++It)
		{
			const FProperty* Property = *It;
			for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
			{
				const FString Name = Property->ArrayDim > 1
					? FString::Printf(TEXT("%s[%d]"), *Property->GetName(), Index)
					: Property->GetName();
				Fields->SetField(Name, SerializeValue(Property,
					Property->ContainerPtrToValuePtr<void>(Data, Index), Context, Depth));
			}
		}
		return Fields;
	}

	void AddPins(const UEdGraphNode* Node, const TSharedPtr<FJsonObject>& Out)
	{
		if (!Node) return;
		TArray<UEdGraphPin*> Pins = Node->GetAllPins();
		Pins.Sort([](const UEdGraphPin& A, const UEdGraphPin& B)
		{
			return A.PinName.LexicalLess(B.PinName);
		});
		TArray<TSharedPtr<FJsonValue>> PinValues;
		for (const UEdGraphPin* Pin : Pins)
		{
			const TSharedPtr<FJsonObject> PinJson = MakeShared<FJsonObject>();
			PinJson->SetStringField(TEXT("name"), Pin->PinName.ToString());
			PinJson->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
			PinJson->SetStringField(TEXT("category"), Pin->PinType.PinCategory.ToString());
			PinJson->SetStringField(TEXT("subobject"),
				Pin->PinType.PinSubCategoryObject.Get() ? Pin->PinType.PinSubCategoryObject.Get()->GetPathName() : FString());
			PinJson->SetStringField(TEXT("default"), Pin->DefaultValue);
			PinJson->SetStringField(TEXT("default_object"), ObjectPath(Pin->DefaultObject));
			PinJson->SetStringField(TEXT("default_text"), Pin->DefaultTextValue.ToString());
			TArray<TSharedPtr<FJsonValue>> Links;
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				Links.Add(MakeShared<FJsonValueString>(
					Linked && Linked->GetOwningNode()
						? Linked->GetOwningNode()->GetPathName() + TEXT(":") + Linked->PinName.ToString()
						: FString()));
			}
			Links.Sort([](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
			{
				return A->AsString() < B->AsString();
			});
			PinJson->SetArrayField(TEXT("links"), Links);
			PinValues.Add(MakeShared<FJsonValueObject>(PinJson));
		}
		Out->SetArrayField(TEXT("pins"), PinValues);
	}

	TSharedPtr<FJsonObject> SerializeObject(UObject* Object, FSnapshotContext& Context)
	{
		const TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("path"), ObjectPath(Object));
		Out->SetStringField(TEXT("class"), Object->GetClass()->GetPathName());

		if (const UClass* Class = Cast<UClass>(Object))
		{
			Out->SetStringField(TEXT("kind"), TEXT("class"));
			Out->SetStringField(TEXT("super"), ObjectPath(Class->GetSuperClass()));
			TArray<TSharedPtr<FJsonValue>> Interfaces;
			for (const FImplementedInterface& Interface : Class->Interfaces)
			{
				Interfaces.Add(MakeShared<FJsonValueString>(ObjectPath(Interface.Class)));
			}
			Out->SetArrayField(TEXT("interfaces"), Interfaces);
			return Out;
		}
		if (const UFunction* Function = Cast<UFunction>(Object))
		{
			Out->SetStringField(TEXT("kind"), TEXT("function"));
			Out->SetStringField(TEXT("owner"), ObjectPath(Function->GetOuter()));
			return Out;
		}

		if (const UBlueprint* Blueprint = Cast<UBlueprint>(Object))
		{
			Out->SetStringField(TEXT("kind"), TEXT("blueprint"));
			Out->SetStringField(TEXT("parent"), ObjectPath(Blueprint->ParentClass));
			Out->SetStringField(TEXT("generated"), ObjectPath(Blueprint->GeneratedClass));
			Out->SetNumberField(TEXT("status"), static_cast<int32>(Blueprint->Status));
		}

		Out->SetObjectField(TEXT("properties"), SerializeFields(Object->GetClass(), Object, Context, 0));

		if (const UEdGraphNode* Node = Cast<UEdGraphNode>(Object))
		{
			Out->SetStringField(TEXT("kind"), TEXT("graph_node"));
			AddPins(Node, Out);
		}
		return Out;
	}

	TArray<FString> SplitRoots(const FString& Value)
	{
		TArray<FString> Roots;
		Value.ParseIntoArray(Roots, TEXT(","), true);
		for (FString& Root : Roots)
		{
			Root.TrimStartAndEndInline();
			Root.RemoveFromEnd(TEXT("/"));
			if (!Root.StartsWith(TEXT("/"))) Root = TEXT("/") + Root;
		}
		Roots.RemoveAll([](const FString& Root) { return Root.IsEmpty() || Root == TEXT("/"); });
		return Roots;
	}

	TArray<FString> DefaultRoots()
	{
		TArray<FString> Roots;
		TArray<FString> Mounts;
		FPackageName::QueryRootContentPaths(Mounts);
		for (FString Mount : Mounts)
		{
			Mount.RemoveFromEnd(TEXT("/"));
			if (Mount.IsEmpty()) continue;
			const FString Probe = FPackageName::LongPackageNameToFilename(Mount + TEXT("/__probe__"));
			if (FPaths::IsUnderDirectory(Probe, FPaths::ProjectDir()) &&
				!FPaths::IsUnderDirectory(Probe, FPaths::ProjectSavedDir()))
			{
				Roots.AddUnique(Mount);
			}
		}
		Roots.AddUnique(TEXT("/Game"));
		return Roots;
	}

	bool PackageMatchesRoots(const FString& Package, const TArray<FString>& Roots)
	{
		for (const FString& Root : Roots)
		{
			if (Package.Equals(Root, ESearchCase::IgnoreCase) ||
				Package.StartsWith(Root + TEXT("/"), ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	void CollectRegistryPackages(const TArray<FString>& Roots, TMap<FString, FString>& Out)
	{
		IAssetRegistry& Registry =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		Registry.SearchAllAssets(true);

		TArray<FAssetData> Assets;
		Registry.GetAllAssets(Assets, false);
		for (const FAssetData& Asset : Assets)
		{
			const FString Package = Asset.PackageName.ToString();
			if (PackageMatchesRoots(Package, Roots))
			{
				Out.Add(Package, Asset.AssetClassPath.ToString());
			}
		}
	}

	void CollectDiskPackages(const TArray<FString>& Roots, TSet<FString>& Out)
	{
		for (const FString& Root : Roots)
		{
			const FString Directory = FPaths::GetPath(
				FPackageName::LongPackageNameToFilename(Root + TEXT("/__probe__")));
			TArray<FString> Files;
			IFileManager::Get().FindFilesRecursive(Files, *Directory, TEXT("*.uasset"), true, false, false);
			IFileManager::Get().FindFilesRecursive(Files, *Directory, TEXT("*.umap"), true, false, false);
			for (const FString& File : Files)
			{
				FString Package;
				if (FPackageName::TryConvertFilenameToLongPackageName(File, Package))
				{
					Out.Add(Package);
				}
			}
		}
	}

	bool SaveJson(const FString& Directory, const FString& Name, const TSharedPtr<FJsonObject>& Object)
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Text);
		if (!FJsonSerializer::Serialize(Object.ToSharedRef(), Writer))
		{
			return false;
		}
		return FFileHelper::SaveStringToFile(Text,
			*(Directory / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	struct FRedirectSpec
	{
		FString Kind;
		FString OldName;
		FString NewName;
	};

	struct FScriptNameParts
	{
		FString Module;
		FString Type;
		FString Member;
		bool bValid = false;
	};

	FScriptNameParts SplitScriptName(const FString& Path)
	{
		FScriptNameParts Parts;
		const FString Prefix = TEXT("/Script/");
		if (!Path.StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			return Parts;
		}
		FString Rest = Path.Mid(Prefix.Len());
		int32 Dot = INDEX_NONE;
		if (!Rest.FindChar(TEXT('.'), Dot))
		{
			return Parts;
		}
		Parts.Module = Rest.Left(Dot);
		Rest = Rest.Mid(Dot + 1);
		int32 SecondDot = INDEX_NONE;
		if (Rest.FindChar(TEXT('.'), SecondDot))
		{
			Parts.Type = Rest.Left(SecondDot);
			Parts.Member = Rest.Mid(SecondDot + 1);
		}
		else
		{
			Parts.Type = Rest;
		}
		Parts.bValid = !Parts.Module.IsEmpty() && !Parts.Type.IsEmpty();
		return Parts;
	}

	bool ExtractQuoted(const FString& Line, const TCHAR* Key, FString& Out)
	{
		const int32 KeyIndex = Line.Find(Key, ESearchCase::CaseSensitive);
		if (KeyIndex == INDEX_NONE) return false;
		const int32 Open = Line.Find(TEXT("\""), ESearchCase::CaseSensitive,
			ESearchDir::FromStart, KeyIndex + FCString::Strlen(Key));
		if (Open == INDEX_NONE) return false;
		const int32 Close = Line.Find(TEXT("\""), ESearchCase::CaseSensitive,
			ESearchDir::FromStart, Open + 1);
		if (Close == INDEX_NONE) return false;
		Out = Line.Mid(Open + 1, Close - Open - 1);
		return !Out.IsEmpty();
	}

	bool ParseRedirectLine(const FString& Line, FRedirectSpec& Out)
	{
		const FString Trimmed = Line.TrimStartAndEnd();
		if (!Trimmed.StartsWith(TEXT("+")) ||
			!Trimmed.Contains(TEXT("Redirects="), ESearchCase::CaseSensitive))
		{
			return false;
		}
		const int32 Equals = Trimmed.Find(TEXT("="), ESearchCase::CaseSensitive);
		if (Equals == INDEX_NONE) return false;
		FString Key = Trimmed.Mid(1, Equals - 1);
		if (!Key.EndsWith(TEXT("Redirects"), ESearchCase::CaseSensitive)) return false;
		Key.LeftChopInline(9);
		if (Key.IsEmpty()) return false;
		if (!ExtractQuoted(Trimmed, TEXT("OldName="), Out.OldName)) return false;
		if (!ExtractQuoted(Trimmed, TEXT("NewName="), Out.NewName)) return false;
		Out.Kind = Key;
		return true;
	}

	FString FindTypeObjectKind(const FString& TypePath)
	{
		if (FindFirstObject<UClass>(*TypePath, EFindFirstObjectOptions::NativeFirst))
		{
			return TEXT("class");
		}
		if (FindFirstObject<UScriptStruct>(*TypePath, EFindFirstObjectOptions::NativeFirst))
		{
			return TEXT("struct");
		}
		return FString();
	}

	UStruct* FindTypeStruct(const FString& TypePath)
	{
		if (UClass* Class = FindFirstObject<UClass>(*TypePath, EFindFirstObjectOptions::NativeFirst))
		{
			return Class;
		}
		return FindFirstObject<UScriptStruct>(*TypePath, EFindFirstObjectOptions::NativeFirst);
	}

	int32 RunRedirectAudit(const FString& Output, const FString& ConfigPath)
	{
		FString IniText;
		if (!FFileHelper::LoadFileToString(IniText, *ConfigPath))
		{
			UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: cannot read %s"), *ConfigPath);
			return 1;
		}

		const TSet<FString> PluginModules = UFluxPrimeAssetAuditCommandlet::DiscoverPluginModules();

		TArray<FString> Lines;
		IniText.ParseIntoArrayLines(Lines, false);

		TArray<FRedirectSpec> Specs;
		TArray<FString> Malformed;
		for (const FString& Line : Lines)
		{
			if (!Line.Contains(TEXT("Redirects="), ESearchCase::CaseSensitive)) continue;
			FRedirectSpec Spec;
			if (ParseRedirectLine(Line, Spec))
			{
				Specs.Add(Spec);
			}
			else
			{
				Malformed.Add(Line.TrimStartAndEnd());
			}
		}

		TArray<TSharedPtr<FJsonValue>> Entries;
		TMap<FString, int32> StatusCounts;
		TMap<FString, int32> NewTargetCounts;
		for (const FRedirectSpec& Spec : Specs)
		{
			const FScriptNameParts NewParts = SplitScriptName(Spec.NewName);
			const FScriptNameParts OldParts = SplitScriptName(Spec.OldName);

			FString Status;
			FString Detail;
			FString OldKind;
			FString NewKind;
			bool bOldExists = false;
			bool bNewExists = false;

			if (!NewParts.bValid)
			{
				Status = TEXT("unchecked_non_script");
				Detail = TEXT("NewName is not a /Script/ name");
			}
			else if (!PluginModules.Contains(NewParts.Module))
			{
				Status = TEXT("unchecked_external");
				Detail = FString::Printf(
					TEXT("NewName resolves to external module '%s' outside fluxPrime and its enabled dependent plugins"),
					*NewParts.Module);
			}
			else
			{
				++NewTargetCounts.FindOrAdd(Spec.NewName);
				if (NewParts.Member.IsEmpty())
				{
					NewKind = FindTypeObjectKind(Spec.NewName);
					if (OldParts.bValid)
					{
						OldKind = FindTypeObjectKind(Spec.OldName);
						bOldExists = !OldKind.IsEmpty();
					}
					bNewExists = !NewKind.IsEmpty();
					if (!bNewExists)
					{
						Status = TEXT("missing_target");
						Detail = FString::Printf(
							TEXT("%s type %s does not exist"), *Spec.Kind.ToLower(), *Spec.NewName);
					}
					else if (bOldExists)
					{
						Status = TEXT("alias_collision");
						Detail = FString::Printf(
							TEXT("old %s still live as %s; redirect is ambiguous"),
							*Spec.OldName, *OldKind);
					}
					else
					{
						Status = TEXT("ok");
					}
				}
				else
				{
					UStruct* NewOwner = FindTypeStruct(
						FString::Printf(TEXT("/Script/%s.%s"), *NewParts.Module, *NewParts.Type));
					NewKind = FindTypeObjectKind(
						FString::Printf(TEXT("/Script/%s.%s"), *NewParts.Module, *NewParts.Type));
					const FProperty* NewProperty = NewOwner
						? FindFProperty<FProperty>(NewOwner, *NewParts.Member)
						: nullptr;
					bNewExists = NewProperty != nullptr;

					UStruct* OldOwner = nullptr;
					const FProperty* OldProperty = nullptr;
					if (OldParts.bValid)
					{
						OldOwner = FindTypeStruct(
							FString::Printf(TEXT("/Script/%s.%s"), *OldParts.Module, *OldParts.Type));
						OldKind = FindTypeObjectKind(
							FString::Printf(TEXT("/Script/%s.%s"), *OldParts.Module, *OldParts.Type));
						OldProperty = OldOwner && !OldParts.Member.IsEmpty()
							? FindFProperty<FProperty>(OldOwner, *OldParts.Member)
							: nullptr;
						bOldExists = OldProperty != nullptr;
					}

					if (!NewOwner)
					{
						Status = TEXT("missing_target_owner");
						Detail = FString::Printf(TEXT("owner type /Script/%s.%s does not exist"),
							*NewParts.Module, *NewParts.Type);
					}
					else if (!bNewExists)
					{
						Status = TEXT("missing_target");
						Detail = FString::Printf(TEXT("property %s does not exist on %s"),
							*NewParts.Member, *NewOwner->GetPathName());
					}
					else if (OldOwner == NewOwner && bOldExists && OldParts.Member == NewParts.Member)
					{
						Status = TEXT("self_redirect");
						Detail = TEXT("OldName and NewName resolve to the same live property");
					}
					else if (bOldExists)
					{
						Status = TEXT("alias_collision");
						Detail = FString::Printf(
							TEXT("old property %s still live on %s; redirect is ambiguous"),
							*OldParts.Member, *OldOwner->GetPathName());
					}
					else
					{
						Status = TEXT("ok");
					}
				}
			}

			++StatusCounts.FindOrAdd(Status);

			const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("kind"), Spec.Kind);
			Entry->SetStringField(TEXT("old"), Spec.OldName);
			Entry->SetStringField(TEXT("new"), Spec.NewName);
			Entry->SetBoolField(TEXT("old_exists"), bOldExists);
			Entry->SetBoolField(TEXT("new_exists"), bNewExists);
			Entry->SetStringField(TEXT("old_kind"), OldKind);
			Entry->SetStringField(TEXT("new_kind"), NewKind);
			Entry->SetStringField(TEXT("status"), Status);
			Entry->SetStringField(TEXT("detail"), Detail);
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
		}

		TArray<TSharedPtr<FJsonValue>> DuplicateTargets;
		for (const TPair<FString, int32>& Pair : NewTargetCounts)
		{
			if (Pair.Value > 1)
			{
				const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("new"), Pair.Key);
				Entry->SetNumberField(TEXT("count"), Pair.Value);
				DuplicateTargets.Add(MakeShared<FJsonValueObject>(Entry));
			}
		}

		TArray<TSharedPtr<FJsonValue>> MalformedValues;
		for (const FString& Line : Malformed) MalformedValues.Add(MakeShared<FJsonValueString>(Line));

		TArray<TSharedPtr<FJsonValue>> StatusValues;
		for (const TPair<FString, int32>& Pair : StatusCounts)
		{
			const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("status"), Pair.Key);
			Entry->SetNumberField(TEXT("count"), Pair.Value);
			StatusValues.Add(MakeShared<FJsonValueObject>(Entry));
		}

		TArray<FString> SortedPluginModules = PluginModules.Array();
		SortedPluginModules.Sort();
		TArray<TSharedPtr<FJsonValue>> PluginModuleValues;
		PluginModuleValues.Reserve(SortedPluginModules.Num());
		for (const FString& ModuleName : SortedPluginModules)
		{
			PluginModuleValues.Add(MakeShared<FJsonValueString>(ModuleName));
		}

		const TSharedPtr<FJsonObject> Report = MakeShared<FJsonObject>();
		Report->SetStringField(TEXT("mode"), TEXT("Redirects"));
		Report->SetStringField(TEXT("config"), ConfigPath);
		Report->SetArrayField(TEXT("plugin_modules"), PluginModuleValues);
		Report->SetNumberField(TEXT("redirects"), Specs.Num());
		Report->SetArrayField(TEXT("status_counts"), StatusValues);
		Report->SetArrayField(TEXT("duplicate_targets"), DuplicateTargets);
		Report->SetArrayField(TEXT("malformed_lines"), MalformedValues);
		Report->SetArrayField(TEXT("entries"), Entries);
		Report->SetBoolField(TEXT("saved_any_package"), false);

		if (!SaveJson(Output, TEXT("redirects.json"), Report))
		{
			UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: failed to write redirects.json."));
			return 1;
		}

		for (const TPair<FString, int32>& Pair : StatusCounts)
		{
			UE_LOG(LogTemp, Display, TEXT("FluxPrimeAssetAudit: redirects %s=%d"), *Pair.Key, Pair.Value);
		}
		UE_LOG(LogTemp, Display,
			TEXT("FluxPrimeAssetAudit: checked %d redirects from %s, %d duplicate targets, %d malformed lines."),
			Specs.Num(), *ConfigPath, DuplicateTargets.Num(), Malformed.Num());
		return 0;
	}

	int32 RunResave(const FString& Output, const FString& AllowlistPath,
		const FString& OnlyPackage, bool bDryRun)
	{
		if (!FPaths::FileExists(AllowlistPath))
		{
			UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: allowlist not found: %s"), *AllowlistPath);
			return 1;
		}
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *AllowlistPath))
		{
			UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: failed to read allowlist: %s"), *AllowlistPath);
			return 1;
		}

		TArray<FString> Packages;
		{
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
			TSharedPtr<FJsonObject> RootObject;
			TArray<TSharedPtr<FJsonValue>> RootArray;
			bool bParsed = false;
			if (FJsonSerializer::Deserialize(Reader, RootObject) && RootObject.IsValid())
			{
				const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
				if (RootObject->TryGetArrayField(TEXT("packages"), Values) && Values)
				{
					for (const TSharedPtr<FJsonValue>& Value : *Values)
					{
						if (!Value.IsValid()) continue;
						if (Value->Type == EJson::String)
						{
							Packages.Add(Value->AsString());
						}
						else if (Value->Type == EJson::Object)
						{
							FString Package;
							if (Value->AsObject()->TryGetStringField(TEXT("package"), Package))
							{
								Packages.Add(Package);
							}
						}
					}
					bParsed = true;
				}
			}
			if (!bParsed)
			{
				TSharedRef<TJsonReader<>> ArrayReader = TJsonReaderFactory<>::Create(Text);
				if (FJsonSerializer::Deserialize(ArrayReader, RootArray))
				{
					for (const TSharedPtr<FJsonValue>& Value : RootArray)
					{
						if (Value.IsValid() && Value->Type == EJson::String)
						{
							Packages.Add(Value->AsString());
						}
					}
				}
			}
		}
		if (Packages.Num() == 0)
		{
			UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: allowlist contains no packages: %s"), *AllowlistPath);
			return 1;
		}

		// Hard safety gate: this tool only ever resaves project content under /Game.
		// Legacy /fluxPrime sample assets and any external mount are refused by construction.
		TSet<FString> Unique;
		TArray<FString> Ordered;
		for (FString Package : Packages)
		{
			Package.TrimStartAndEndInline();
			if (Package.IsEmpty()) continue;
			if (!Package.StartsWith(TEXT("/Game/")))
			{
				UE_LOG(LogTemp, Error,
					TEXT("FluxPrimeAssetAudit: refusing non-/Game package from allowlist: %s"), *Package);
				return 1;
			}
			if (!Unique.Contains(Package))
			{
				Unique.Add(Package);
				Ordered.Add(Package);
			}
		}
		Ordered.Sort();

		if (!OnlyPackage.IsEmpty() && !Unique.Contains(OnlyPackage))
		{
			UE_LOG(LogTemp, Error,
				TEXT("FluxPrimeAssetAudit: -OnlyPackage is not in the allowlist: %s"), *OnlyPackage);
			return 1;
		}

		TArray<FString> ToSave;
		if (!OnlyPackage.IsEmpty())
		{
			ToSave.Add(OnlyPackage);
		}
		else
		{
			ToSave = Ordered;
		}

		const TSharedPtr<FJsonObject> Report = MakeShared<FJsonObject>();
		Report->SetStringField(TEXT("mode"), TEXT("Resave"));
		Report->SetStringField(TEXT("allowlist"), AllowlistPath);
		Report->SetBoolField(TEXT("dry_run"), bDryRun);
		Report->SetNumberField(TEXT("allowlist_count"), Ordered.Num());
		Report->SetNumberField(TEXT("requested_count"), ToSave.Num());

		TArray<TSharedPtr<FJsonValue>> Entries;
		TArray<TSharedPtr<FJsonValue>> Failures;
		int32 SavedCount = 0;

		for (const FString& Package : ToSave)
		{
			UPackage* Loaded = LoadPackage(nullptr, *Package, LOAD_None);
			if (!Loaded)
			{
				Failures.Add(MakeShared<FJsonValueString>(Package + TEXT(":load_failed")));
				continue;
			}
			Loaded->FullyLoad();
			if (!Loaded->IsFullyLoaded())
			{
				Failures.Add(MakeShared<FJsonValueString>(Package + TEXT(":not_fully_loaded")));
				continue;
			}

			FString Filename;
			if (!FPackageName::DoesPackageExist(Package, &Filename) || Filename.IsEmpty())
			{
				Failures.Add(MakeShared<FJsonValueString>(Package + TEXT(":no_package_filename")));
				continue;
			}

			const int64 BytesBefore = IFileManager::Get().FileSize(*Filename);

			const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("package"), Package);
			Entry->SetStringField(TEXT("filename"), Filename);
			Entry->SetNumberField(TEXT("bytes_before"), static_cast<double>(BytesBefore));

			if (!bDryRun)
			{
				FSavePackageArgs SaveArgs;
				SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
				SaveArgs.SaveFlags = SAVE_None;
				SaveArgs.bForceByteSwapping = false;
				SaveArgs.bWarnOfLongFilename = false;
				SaveArgs.bSlowTask = false;
				SaveArgs.Error = GError;

				const bool bSaved = UPackage::SavePackage(Loaded, nullptr, *Filename, SaveArgs);
				if (!bSaved)
				{
					Failures.Add(MakeShared<FJsonValueString>(Package + TEXT(":save_failed")));
					Entry->SetBoolField(TEXT("saved"), false);
					Entries.Add(MakeShared<FJsonValueObject>(Entry));
					continue;
				}
				Loaded->SetDirtyFlag(false);
				++SavedCount;

				const int64 BytesAfter = IFileManager::Get().FileSize(*Filename);
				Entry->SetNumberField(TEXT("bytes_after"), static_cast<double>(BytesAfter));
				Entry->SetBoolField(TEXT("bytes_size_changed"), BytesBefore != BytesAfter);
			}

			Entry->SetBoolField(TEXT("saved"), !bDryRun);
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
		}

		Report->SetBoolField(TEXT("saved_any_package"), SavedCount > 0);
		Report->SetNumberField(TEXT("saved_count"), SavedCount);
		Report->SetNumberField(TEXT("failure_count"), Failures.Num());
		Report->SetArrayField(TEXT("entries"), Entries);
		Report->SetArrayField(TEXT("failures"), Failures);

		if (!SaveJson(Output, TEXT("resave-report.json"), Report))
		{
			UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: failed to write resave-report.json."));
			return 1;
		}

		UE_LOG(LogTemp, Display,
			TEXT("FluxPrimeAssetAudit: resave dry_run=%d allowlist=%d requested=%d saved=%d failures=%d"),
			bDryRun ? 1 : 0, Ordered.Num(), ToSave.Num(), SavedCount, Failures.Num());
		return Failures.Num() == 0 ? 0 : 2;
	}
}

UFluxPrimeAssetAuditCommandlet::UFluxPrimeAssetAuditCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

TSet<FString> UFluxPrimeAssetAuditCommandlet::CollectPluginModulesFromInfo(
	const TConstArrayView<FFluxPrimeAuditPluginInfo> Plugins,
	const FString& RootPluginName)
{
	TSet<FString> Modules;
	if (RootPluginName.IsEmpty())
	{
		return Modules;
	}

	// Fixed-point closure over plugins starting at RootPluginName so both direct and transitive
	// enabled dependents (e.g. fluxPrimeCrowds -> fluxPrime, or game addons -> fluxPrimeCrowds)
	// have their modules included without hardcoding module names.
	TSet<FString> MatchedPlugins;
	MatchedPlugins.Add(RootPluginName);

	bool bAddedPlugin = true;
	while (bAddedPlugin)
	{
		bAddedPlugin = false;
		for (const FFluxPrimeAuditPluginInfo& PluginInfo : Plugins)
		{
			if (PluginInfo.PluginName.IsEmpty() || MatchedPlugins.Contains(PluginInfo.PluginName))
			{
				continue;
			}

			for (const FString& Dependency : PluginInfo.EnabledPluginDependencies)
			{
				if (!Dependency.IsEmpty() && MatchedPlugins.Contains(Dependency))
				{
					MatchedPlugins.Add(PluginInfo.PluginName);
					bAddedPlugin = true;
					break;
				}
			}
		}
	}

	for (const FFluxPrimeAuditPluginInfo& PluginInfo : Plugins)
	{
		if (!MatchedPlugins.Contains(PluginInfo.PluginName))
		{
			continue;
		}

		for (const FString& ModuleName : PluginInfo.ModuleNames)
		{
			if (!ModuleName.IsEmpty())
			{
				Modules.Add(ModuleName);
			}
		}
	}

	return Modules;
}

TSet<FString> UFluxPrimeAssetAuditCommandlet::DiscoverPluginModules(const FString& RootPluginName)
{
	if (RootPluginName.IsEmpty())
	{
		return TSet<FString>();
	}

	IPluginManager& PluginManager = IPluginManager::Get();
	const TArray<TSharedRef<IPlugin>> EnabledPlugins = PluginManager.GetEnabledPlugins();

	TArray<FFluxPrimeAuditPluginInfo> PluginInfos;
	PluginInfos.Reserve(EnabledPlugins.Num());

	auto AppendPlugin = [&PluginInfos](const IPlugin& Plugin)
	{
		const FPluginDescriptor& Descriptor = Plugin.GetDescriptor();
		FFluxPrimeAuditPluginInfo Info;
		Info.PluginName = Plugin.GetName();
		Info.ModuleNames.Reserve(Descriptor.Modules.Num());
		for (const FModuleDescriptor& ModuleDesc : Descriptor.Modules)
		{
			if (!ModuleDesc.Name.IsNone())
			{
				Info.ModuleNames.Add(ModuleDesc.Name.ToString());
			}
		}
		Info.EnabledPluginDependencies.Reserve(Descriptor.Plugins.Num());
		for (const FPluginReferenceDescriptor& PluginRef : Descriptor.Plugins)
		{
			if (PluginRef.bEnabled && !PluginRef.Name.IsEmpty())
			{
				Info.EnabledPluginDependencies.Add(PluginRef.Name);
			}
		}
		PluginInfos.Add(MoveTemp(Info));
	};

	bool bSawRootPlugin = false;
	for (const TSharedRef<IPlugin>& Plugin : EnabledPlugins)
	{
		if (Plugin->GetName().Equals(RootPluginName, ESearchCase::IgnoreCase))
		{
			bSawRootPlugin = true;
		}
		AppendPlugin(*Plugin);
	}

	if (!bSawRootPlugin)
	{
		if (const TSharedPtr<IPlugin> RootPlugin = PluginManager.FindPlugin(RootPluginName))
		{
			if (RootPlugin->IsEnabled())
			{
				AppendPlugin(*RootPlugin);
			}
		}
	}

	return CollectPluginModulesFromInfo(PluginInfos, RootPluginName);
}

int32 UFluxPrimeAssetAuditCommandlet::AuditRedirectsFile(const FString& OutputDirectory, const FString& ConfigPath)
{
	return RunRedirectAudit(OutputDirectory, ConfigPath);
}

int32 UFluxPrimeAssetAuditCommandlet::Main(const FString& Params)
{
	FString Mode;
	FString Output;
	FString RootsValue;
	FString ConfigValue;
	FString AllowlistValue;
	FString OnlyPackage;
	FParse::Value(FCommandLine::Get(), TEXT("Mode="), Mode);
	FParse::Value(FCommandLine::Get(), TEXT("Output="), Output);
	// bShouldStopOnSeparator=false: comma-delimited roots must survive parsing.
	FParse::Value(FCommandLine::Get(), TEXT("Roots="), RootsValue, /*bShouldStopOnSeparator=*/false);
	FParse::Value(FCommandLine::Get(), TEXT("Config="), ConfigValue);
	FParse::Value(FCommandLine::Get(), TEXT("Allowlist="), AllowlistValue);
	FParse::Value(FCommandLine::Get(), TEXT("OnlyPackage="), OnlyPackage);
	const bool bDryRun = FParse::Param(FCommandLine::Get(), TEXT("DryRun"));

	if (Mode.IsEmpty()) Mode = TEXT("Inventory");
	if (Output.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: -Output=<absolute directory> is required."));
		return 1;
	}
	Output = FPaths::ConvertRelativePathToFull(Output);
	if (FPaths::IsUnderDirectory(Output, FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir())))
	{
		UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: refusing to write inside project Content."));
		return 1;
	}
	IFileManager::Get().MakeDirectory(*Output, true);

	if (Mode.Equals(TEXT("Resave"), ESearchCase::IgnoreCase))
	{
		if (AllowlistValue.IsEmpty())
		{
			UE_LOG(LogTemp, Error,
				TEXT("FluxPrimeAssetAudit: -Allowlist=<json path> is required for Resave."));
			return 1;
		}
		return RunResave(Output, FPaths::ConvertRelativePathToFull(AllowlistValue), OnlyPackage, bDryRun);
	}

	if (Mode.Equals(TEXT("Redirects"), ESearchCase::IgnoreCase))
	{
		FString ConfigPath = ConfigValue;
		if (ConfigPath.IsEmpty())
		{
			if (TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("fluxPrime")))
			{
				ConfigPath = FPaths::Combine(Plugin->GetBaseDir(),
					TEXT("Config/DefaultfluxPrime.ini"));
			}
		}
		if (ConfigPath.IsEmpty())
		{
			UE_LOG(LogTemp, Error,
				TEXT("FluxPrimeAssetAudit: fluxPrime plugin config not found; pass -Config=<path>."));
			return 1;
		}
		return AuditRedirectsFile(Output, FPaths::ConvertRelativePathToFull(ConfigPath));
	}

	const TArray<FString> Roots = RootsValue.IsEmpty() ? DefaultRoots() : SplitRoots(RootsValue);
	if (Roots.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: no roots resolved."));
		return 1;
	}

	TMap<FString, FString> RegistryPackages;
	CollectRegistryPackages(Roots, RegistryPackages);
	TSet<FString> DiskPackages;
	CollectDiskPackages(Roots, DiskPackages);

	const TSharedPtr<FJsonObject> Inventory = MakeShared<FJsonObject>();
	Inventory->SetStringField(TEXT("mode"), TEXT("Inventory"));
	TArray<TSharedPtr<FJsonValue>> RootValues;
	for (const FString& Root : Roots) RootValues.Add(MakeShared<FJsonValueString>(Root));
	Inventory->SetArrayField(TEXT("roots"), RootValues);

	TArray<FString> All;
	for (const TPair<FString, FString>& Pair : RegistryPackages) All.Add(Pair.Key);
	for (const FString& Package : DiskPackages) All.AddUnique(Package);
	All.Sort();

	TArray<TSharedPtr<FJsonValue>> PackageValues;
	int32 MissingFromRegistry = 0;
	int32 MissingFromDisk = 0;
	for (const FString& Package : All)
	{
		const bool bInRegistry = RegistryPackages.Contains(Package);
		const bool bOnDisk = DiskPackages.Contains(Package);
		if (!bInRegistry) ++MissingFromRegistry;
		if (!bOnDisk) ++MissingFromDisk;

		const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("package"), Package);
		Entry->SetBoolField(TEXT("registry"), bInRegistry);
		Entry->SetBoolField(TEXT("disk"), bOnDisk);
		if (const FString* Class = RegistryPackages.Find(Package))
		{
			Entry->SetStringField(TEXT("class"), *Class);
		}
		PackageValues.Add(MakeShared<FJsonValueObject>(Entry));
	}
	Inventory->SetArrayField(TEXT("packages"), PackageValues);
	Inventory->SetNumberField(TEXT("count"), All.Num());
	Inventory->SetNumberField(TEXT("missing_from_registry"), MissingFromRegistry);
	Inventory->SetNumberField(TEXT("missing_from_disk"), MissingFromDisk);
	Inventory->SetBoolField(TEXT("saved_any_package"), false);

	if (!SaveJson(Output, TEXT("all-packages.json"), Inventory))
	{
		UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: failed to write all-packages.json."));
		return 1;
	}

	if (Mode.Equals(TEXT("Snapshot"), ESearchCase::IgnoreCase))
	{
		const FString SnapshotDirectory = Output / TEXT("snapshot");
		IFileManager::Get().MakeDirectory(*SnapshotDirectory, true);

		const TSharedPtr<FJsonObject> Manifest = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Entries;
		TArray<TSharedPtr<FJsonValue>> Failures;
		int32 SavedCount = 0;

		for (const FString& Package : All)
		{
			UPackage* Loaded = LoadPackage(nullptr, *Package, LOAD_None);
			if (!Loaded)
			{
				Failures.Add(MakeShared<FJsonValueString>(Package + TEXT(":load_failed")));
				continue;
			}
			Loaded->FullyLoad();
			if (!Loaded->IsFullyLoaded())
			{
				Failures.Add(MakeShared<FJsonValueString>(Package + TEXT(":not_fully_loaded")));
			}

			FSnapshotContext Context;
			TArray<UObject*> Objects;
			GetObjectsWithPackage(Loaded, Objects, true);
			Objects.Sort([](const UObject& A, const UObject& B)
			{
				return A.GetPathName() < B.GetPathName();
			});

			TArray<TSharedPtr<FJsonValue>> ObjectValues;
			for (UObject* Object : Objects)
			{
				if (!Object || Object->IsA<UPackage>()) continue;
				ObjectValues.Add(MakeShared<FJsonValueObject>(SerializeObject(Object, Context)));
			}

			const TSharedPtr<FJsonObject> PackageJson = MakeShared<FJsonObject>();
			PackageJson->SetStringField(TEXT("package"), Package);
			PackageJson->SetBoolField(TEXT("fully_loaded"), Loaded->IsFullyLoaded());
			PackageJson->SetBoolField(TEXT("dirty"), Loaded->IsDirty());
			PackageJson->SetArrayField(TEXT("objects"), ObjectValues);
			PackageJson->SetNumberField(TEXT("depth_limit_hits"), Context.DepthLimitHits);
			PackageJson->SetStringField(TEXT("transient_policy"), TEXT("included"));

			FString SafeName = Package;
			SafeName.RemoveFromStart(TEXT("/"));
			SafeName.ReplaceInline(TEXT("/"), TEXT("__"));
			SafeName.ReplaceInline(TEXT("."), TEXT("_"));
			const FString Filename = SafeName + TEXT(".json");
			if (!SaveJson(SnapshotDirectory, Filename, PackageJson))
			{
				Failures.Add(MakeShared<FJsonValueString>(Package + TEXT(":write_failed")));
				continue;
			}
			++SavedCount;

			const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("package"), Package);
			Entry->SetStringField(TEXT("file"), Filename);
			Entry->SetNumberField(TEXT("objects"), ObjectValues.Num());
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
		}

		Manifest->SetStringField(TEXT("mode"), TEXT("Snapshot"));
		Manifest->SetArrayField(TEXT("roots"), RootValues);
		Manifest->SetNumberField(TEXT("packages"), All.Num());
		Manifest->SetNumberField(TEXT("snapshotted"), SavedCount);
		Manifest->SetArrayField(TEXT("entries"), Entries);
		Manifest->SetArrayField(TEXT("failures"), Failures);
		Manifest->SetBoolField(TEXT("saved_any_package"), false);
		if (!SaveJson(Output, TEXT("snapshot-manifest.json"), Manifest))
		{
			UE_LOG(LogTemp, Error, TEXT("FluxPrimeAssetAudit: failed to write snapshot manifest."));
			return 1;
		}

		UE_LOG(LogTemp, Display, TEXT("FluxPrimeAssetAudit: snapshotted %d/%d packages, %d failures."),
			SavedCount, All.Num(), Failures.Num());
		return Failures.Num() == 0 ? 0 : 2;
	}

	UE_LOG(LogTemp, Display, TEXT("FluxPrimeAssetAudit: inventoried %d packages."), All.Num());
	return 0;
}
