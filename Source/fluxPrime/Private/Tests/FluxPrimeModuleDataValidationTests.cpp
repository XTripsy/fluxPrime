#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ModuleValidation, "FluxPrime.Tests.ModuleValidation");

namespace
{
struct FModuleValidationFixture : FFluxPrimeBaseModule
{
	using FFluxPrimeBaseModule::TryInitializedData;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeModuleDataValidationTest, "FluxPrime.High.ModuleDataValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeModuleDataValidationTest::RunTest(const FString& Parameters)
{
	FFluxPrimeArchetypeDataStore store;
	store.AddBuffer(TAG_ModuleValidation, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 1);
	FFluxPrimeDataConfig config;
	config.EntityDataTag = TAG_ModuleValidation;
	config.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
	FModuleValidationFixture module;
	int16 id = INDEX_NONE;
	module.TryInitializedData(store, config, id);
	TestTrue(TEXT("Valid type resolves"), module.IsAllDataValid && id == 0);
	config.ExpectedStructType = FFluxPrimeWrapperInt8::StaticStruct();
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	module.TryInitializedData(store, config, id);
	TestFalse(TEXT("Wrong type invalidates module"), module.IsAllDataValid);
	TestEqual(TEXT("Failure clears cached index"), id, static_cast<int16>(INDEX_NONE));
	module.IsAllDataValid = true;
	config.ExpectedStructType = nullptr;
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	module.TryInitializedData(store, config, id);
	TestFalse(TEXT("Null expected type rejects resolution"), module.IsAllDataValid);
	return true;
}
#endif
