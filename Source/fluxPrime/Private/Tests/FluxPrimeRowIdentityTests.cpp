#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "NativeGameplayTags.h"

#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentityValue, "FluxPrime.Tests.RowIdentity.Value");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentityClip, "FluxPrime.Tests.RowIdentity.Clip");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentityPhase, "FluxPrime.Tests.RowIdentity.Phase");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentitySerial, "FluxPrime.Tests.RowIdentity.Serial");

template<typename T>
static T* AddIdentityColumn(FFluxPrimeArchetypeDataStore& Store, FGameplayTag Tag)
{
	if (!Store.AddBuffer(Tag, T::StaticStruct(), sizeof(T), Store.GetTotalEntityCount())) return nullptr;
	return reinterpret_cast<T*>(Store.GetRawBufferData(Store.GetDataID(Tag)));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRowIdentityTest, "FluxPrime.Medium.RowCompaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRowIdentityTest::RunTest(const FString& Parameters)
{
	FFluxPrimeArchetypeDataStore Store;
	constexpr int32 Count = 5;
	Store.SetTotalEntityCount(Count);
	Store.SetActiveEntityCount(Count);
	auto* Values = AddIdentityColumn<FFluxPrimeWrapperInt32>(Store, TAG_RowIdentityValue);
	auto* Clips = AddIdentityColumn<FFluxPrimeWrapperInt32>(Store, TAG_RowIdentityClip);
	auto* Phases = AddIdentityColumn<FFluxPrimeWrapperFloat>(Store, TAG_RowIdentityPhase);
	auto* Serials = AddIdentityColumn<FFluxPrimeWrapperUint32>(Store, TAG_RowIdentitySerial);
	if (!TestTrue(TEXT("All row columns register"), Values && Clips && Phases && Serials)) return false;
	for (int32 Row = 0; Row < Count; ++Row)
	{
		Values[Row].ValueInt32 = 10 + Row;
		Clips[Row].ValueInt32 = 2 * Row;
		Phases[Row].ValueFloat = Row + 0.625f;
		Serials[Row].ValueUint32 = MAX_uint32 - Row;
	}

	const uint32 Before = Store.GetCompactionGeneration();
	Store.SwapManualBuffer(1, 4);
	Store.SetActiveEntityCount(4);
	Store.SwapManualBuffer(0, 3);
	Store.SetActiveEntityCount(3);
	TestEqual(TEXT("Two row swaps advance generation twice"), Store.GetCompactionGeneration(), Before + 2u);
	Store.SwapManualBuffer(2, 2);
	Store.SetActiveEntityCount(2);
	TestEqual(TEXT("Removing the tail does not advance generation"), Store.GetCompactionGeneration(), Before + 2u);

	constexpr int32 OriginalRows[Count] = {3, 4, 2, 0, 1};
	for (int32 Row = 0; Row < Count; ++Row)
	{
		const int32 Original = OriginalRows[Row];
		TestEqual(TEXT("Identity follows swap order"), Values[Row].ValueInt32, 10 + Original);
		TestEqual(TEXT("Clip stays with identity"), Clips[Row].ValueInt32, 2 * Original);
		TestEqual(TEXT("Fractional phase stays with identity"), Phases[Row].ValueFloat, Original + 0.625f);
		TestEqual(TEXT("Full serial stays with identity"), Serials[Row].ValueUint32, MAX_uint32 - Original);
	}
	return true;
}
#endif
