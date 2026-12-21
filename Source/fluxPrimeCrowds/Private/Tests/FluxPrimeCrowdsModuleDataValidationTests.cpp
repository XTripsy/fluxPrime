#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "NativeGameplayTags.h"
#include "Modules/FluxPrimeCrowdsDataModule.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsModuleValidation, "FluxPrime.Tests.CrowdsModuleValidation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsModuleRotation, "FluxPrime.Tests.CrowdsModuleValidation.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsModuleId, "FluxPrime.Tests.CrowdsModuleValidation.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsModuleClip, "FluxPrime.Tests.CrowdsModuleValidation.Clip");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsModuleSerial, "FluxPrime.Tests.CrowdsModuleValidation.Serial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsModuleCycle, "FluxPrime.Tests.CrowdsModuleValidation.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CrowdsModulePending, "FluxPrime.Tests.CrowdsModuleValidation.Pending");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsModuleDataValidationTest, "FluxPrime.High.CrowdsModuleDataValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsModuleDataValidationTest::RunTest(const FString& Parameters)
{
	FFluxPrimeCrowdsDataModule dataModule;
	UFluxPrimeDataStoreConfiguration* registry = NewObject<UFluxPrimeDataStoreConfiguration>();
	auto* registryProperty = FindFProperty<FObjectProperty>(FFluxPrimeBaseDataModule::StaticStruct(), TEXT("DataStoreIdentity"));
	if (!TestNotNull(TEXT("Registry property"), registryProperty)) return false;
	registryProperty->SetObjectPropertyValue_InContainer(&dataModule, registry);
	auto configure = [&](FFluxPrimeDataConfig& field, UScriptStruct* type)
	{
		field.EntityDataTag = TAG_CrowdsModuleValidation;
		field.ExpectedStructType = type;
	};
	configure(dataModule.DataTagConfig.EntityDataLocationConfig, TBaseStructure<FVector>::Get());
	configure(dataModule.DataTagConfig.EntityDataRotationConfig, TBaseStructure<FRotator>::Get());
	configure(dataModule.DataTagConfig.EntityDataIdConfig, FFluxPrimeWrapperInt16::StaticStruct());
	configure(dataModule.DataTagConfig.EntityDataSizeConfig, FFluxPrimeWrapperInt16::StaticStruct());
	TArray<FFluxPrimeArchetypeDataStore> stores;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> components{NewObject<UInstancedStaticMeshComponent>()};
	TArray<FFluxPrimeArchetypeEntityCatalog> catalog;
	catalog.SetNum(1);
	catalog[0].EntityIdentity = NewObject<UFluxPrimeCrowdsIdentity>();
	catalog[0].TotalEntityOnPool = 2;
	FFluxPrimeCrowdsDataModuleContext context;
	context.dataStores = &stores;
	context.crowdsComponents = &components;
	context.entityCatalog = &catalog;
	context.hasAuthority = true;
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	dataModule.Initialized(context);
	TestFalse(TEXT("Missing registry entries invalidate data module"), dataModule.IsAllDataValid);
	TestEqual(TEXT("Invalid initialization adds no mesh instances"), components[0]->GetInstanceCount(), 0);
	dataModule.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_CrowdsModuleRotation;
	dataModule.DataTagConfig.EntityDataIdConfig.EntityDataTag = TAG_CrowdsModuleId;
	dataModule.DataTagConfig.EntityDataSizeConfig.EntityDataTag = TAG_CrowdsModuleId;
	for (const FFluxPrimeDataConfig* field : {&dataModule.DataTagConfig.EntityDataLocationConfig,
		&dataModule.DataTagConfig.EntityDataRotationConfig, &dataModule.DataTagConfig.EntityDataIdConfig})
	{
		FFluxPrimeDataConfigEditor entry;
		entry.DataTag = field->EntityDataTag;
		entry.StructType = field->ExpectedStructType;
		entry.AvailableOnLocalClient = true;
		registry->DataConfigEditors.Add(entry);
	}
	dataModule.Initialized(context);
	TestTrue(TEXT("Data module recovers after fixing configuration"), dataModule.IsAllDataValid);
	TestEqual(TEXT("Pool instances created"), components[0]->GetInstanceCount(), 2);
	TestEqual(TEXT("Crowd pool allocates eight floats per instance"), components[0]->NumCustomDataFloats, 8);
	TestEqual(TEXT("Two instances have 16 custom floats"), components[0]->PerInstanceSMCustomData.Num(), 16);
	for (int32 Row = 0; Row < 2; ++Row)
	{
		const int32 Offset = Row * components[0]->NumCustomDataFloats;
		TestEqual(TEXT("Inactive slot has the no-reaction sentinel"), components[0]->PerInstanceSMCustomData[Offset + 6], -100.0f);
		TestEqual(TEXT("Inactive slot has zero reaction angle"), components[0]->PerInstanceSMCustomData[Offset + 7], 0.0f);
	}
	dataModule.Initialized(context);
	TestEqual(TEXT("Reinitialization replaces instead of appending instances"), components[0]->GetInstanceCount(), 2);
	TestEqual(TEXT("Cached arrays do not accumulate"), dataModule.EntityDataLocationID.Num(), 1);
	auto* original = stores[0].GetRawBufferData(dataModule.EntityDataLocationID[0]);
	reinterpret_cast<FVector*>(original)[0] = FVector(123, 456, 789);
	dataModule.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = FFluxPrimeWrapperInt8::StaticStruct();
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	dataModule.Initialized(context);
	TestFalse(TEXT("Invalid reinitialization fails"), dataModule.IsAllDataValid);
	TestTrue(TEXT("Failed reinitialization keeps live buffers"), stores[0].GetRawBufferData(0) == original);
	TestTrue(TEXT("Failed reinitialization preserves contents"), reinterpret_cast<FVector*>(original)[0].Equals(FVector(123, 456, 789)));
	TestEqual(TEXT("Failed reinitialization preserves instances"), components[0]->GetInstanceCount(), 2);
	dataModule.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();

	auto* animation = NewObject<UFluxPrimeAnimationData>();
	CastChecked<UFluxPrimeCrowdsIdentity>(catalog[0].EntityIdentity)->AnimationData = animation;
	animation->DataAnimations.AddDefaulted_GetRef().Variants.SetNum(2);
	AddExpectedError(TEXT("requires playback bindings"), EAutomationExpectedErrorFlags::Contains, 1);
	dataModule.Initialized(context);
	TestFalse(TEXT("Multi-clip pool cannot use legacy fallback"), dataModule.IsAllDataValid);

	auto& playback = dataModule.DataTagConfig.PlaybackRows.AddDefaulted_GetRef();
	playback.ActiveClipIndex.EntityDataTag = TAG_CrowdsModuleClip;
	AddExpectedError(TEXT("complete, distinct playback bindings"), EAutomationExpectedErrorFlags::Contains, 1);
	dataModule.Initialized(context);
	TestFalse(TEXT("Partial bindings fail"), dataModule.IsAllDataValid);
	playback.RestartSerial.EntityDataTag = TAG_CrowdsModuleSerial;
	playback.Cycle.EntityDataTag = TAG_CrowdsModuleCycle;
	playback.PendingSample.EntityDataTag = TAG_CrowdsModulePending;
	const int32 clipEntryIndex = registry->DataConfigEditors.Num();
	for (const auto* field : {&playback.ActiveClipIndex, &playback.RestartSerial, &playback.Cycle, &playback.PendingSample})
	{
		auto& entry = registry->DataConfigEditors.AddDefaulted_GetRef();
		entry.DataTag = field->EntityDataTag;
		entry.StructType = field->ExpectedStructType;
		entry.AvailableOnLocalClient = true;
	}
	auto& clipEntry = registry->DataConfigEditors[clipEntryIndex];
	clipEntry.StructType = FFluxPrimeWrapperUint32::StaticStruct();
	AddExpectedError(TEXT("cannot bind tag"), EAutomationExpectedErrorFlags::Contains, 1);
	dataModule.Initialized(context);
	TestFalse(TEXT("Same-width unsigned clip storage is rejected"), dataModule.IsAllDataValid);
	playback.ActiveClipIndex.ExpectedStructType = clipEntry.StructType;
	AddExpectedError(TEXT("complete, distinct playback bindings"), EAutomationExpectedErrorFlags::Contains, 1);
	dataModule.Initialized(context);
	TestFalse(TEXT("Matching but incorrect schema and consumer types are rejected"), dataModule.IsAllDataValid);
	playback.ActiveClipIndex.ExpectedStructType = clipEntry.StructType = FFluxPrimeWrapperInt32::StaticStruct();

	registry->DataConfigEditors.Last().AvailableOnLocalClient = false;
	AddExpectedError(TEXT("missing from the client schema"), EAutomationExpectedErrorFlags::Contains, 2);
	for (bool authority : {true, false})
	{
		context.hasAuthority = authority;
		dataModule.Initialized(context);
		TestFalse(TEXT("Client omission invalidates the shared schema"), dataModule.IsAllDataValid);
		TestTrue(TEXT("Bad playback schema preserves the live pool"), stores[0].GetRawBufferData(0) == original);
		TestEqual(TEXT("Bad playback schema preserves instances"), components[0]->GetInstanceCount(), 2);
	}
	registry->DataConfigEditors.Last().AvailableOnLocalClient = true;
	for (bool authority : {true, false})
	{
		context.hasAuthority = authority;
		dataModule.Initialized(context);
		if (!TestTrue(TEXT("Complete playback pool initializes"), dataModule.IsAllDataValid)) return false;
		auto& store = stores[0];
		TestEqual(TEXT("Pool is still inactive"), store.GetActiveEntityCount(), 0);
		FFluxPrimeAnimationRowIDs ids;
		if (!TestTrue(TEXT("Animation resolves the same columns"), playback.Resolve(store, 0, ids))) return false;
		auto* clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(store.GetRawBufferData(ids.ActiveClipIndex));
		auto* serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(store.GetRawBufferData(ids.RestartSerial));
		auto* cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(store.GetRawBufferData(ids.Cycle));
		auto* pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(store.GetRawBufferData(ids.PendingSample));
		for (int32 row = 0; row < catalog[0].TotalEntityOnPool; ++row)
		{
			TestEqual(TEXT("Every active clip starts invalid"), clips[row].ValueInt32, INDEX_NONE);
			TestEqual(TEXT("Restart serial cleared"), serials[row].ValueUint32, 0u);
			TestEqual(TEXT("Cycle cleared"), cycles[row].ValueUint32, 0u);
			TestEqual(TEXT("No pending clip"), pending[row].ClipIndex, INDEX_NONE);
			TestEqual(TEXT("No pending restart"), pending[row].RestartSerial, 0u);
			TestEqual(TEXT("No pending time"), pending[row].LocalStartSeconds, 0.f);
		}
	}
	animation->DataAnimations[0].Variants.SetNum(1);
	dataModule.DataTagConfig.PlaybackRows.Reset();
	AddExpectedError(TEXT("requires exactly one playback binding set"), EAutomationExpectedErrorFlags::Contains, 1);
	dataModule.Initialized(context);
	TestFalse(TEXT("Unbound playback storage cannot silently start on clip zero"), dataModule.IsAllDataValid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeAnimationRowBindingTest, "FluxPrime.High.AnimationRowBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeAnimationRowBindingTest::RunTest(const FString& Parameters)
{
	FFluxPrimeAnimationRowConfig Config;
	Config.ActiveClipIndex.EntityDataTag = TAG_CrowdsModuleClip;
	Config.RestartSerial.EntityDataTag = TAG_CrowdsModuleSerial;
	Config.Cycle.EntityDataTag = TAG_CrowdsModuleCycle;
	Config.PendingSample.EntityDataTag = TAG_CrowdsModulePending;
	FFluxPrimeArchetypeDataStore Store;
	Store.SetTotalEntityCount(3);
	FFluxPrimeAnimationRowIDs IDs;
	AddExpectedError(TEXT("cannot bind tag"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Missing clip column fails"), Config.Resolve(Store, 0, IDs));
	for (const auto* Field : {&Config.ActiveClipIndex, &Config.RestartSerial, &Config.Cycle, &Config.PendingSample})
	{
		const auto Type = Field->ExpectedStructType;
		Store.AddBuffer(Field->EntityDataTag, Type, Type->GetStructureSize(), Field == &Config.PendingSample ? 2 : 3);
	}
	AddExpectedError(TEXT("has 2 rows, expected pool size 3"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Short pending buffer fails even without live rows"), Config.Resolve(Store, 0, IDs));
	TestEqual(TEXT("No partial IDs published"), IDs.ActiveClipIndex, INDEX_NONE);
	Store.SetActiveEntityCount(4);
	AddExpectedError(TEXT("invalid row counts"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Active rows cannot exceed the pool"), Config.Resolve(Store, 0, IDs));
	Config.Cycle.EntityDataTag = Config.RestartSerial.EntityDataTag;
	TestFalse(TEXT("Cycle cannot overwrite the restart serial"), Config.IsValid());
	return true;
}
#endif
