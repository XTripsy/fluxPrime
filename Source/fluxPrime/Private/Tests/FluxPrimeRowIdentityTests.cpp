#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentityValue, "FluxPrime.Tests.RowIdentity.Value");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentityClip, "FluxPrime.Tests.RowIdentity.ActiveClipIndex");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentityCycle, "FluxPrime.Tests.RowIdentity.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentitySerial, "FluxPrime.Tests.RowIdentity.RestartSerial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RowIdentityPending, "FluxPrime.Tests.RowIdentity.PendingSample");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRowIdentityTest, "FluxPrime.Medium.RowCompaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRowIdentityTest::RunTest(const FString& Parameters)
{
	FFluxPrimeArchetypeDataStore Store;
	Store.SetTotalEntityCount(3);
	Store.SetActiveEntityCount(3);
	TestTrue(TEXT("Row identity buffer registers"),
		Store.AddBuffer(TAG_RowIdentityValue, FFluxPrimeWrapperInt32::StaticStruct(),
			sizeof(FFluxPrimeWrapperInt32), 3));
	TestTrue(TEXT("ActiveClipIndex buffer registers"),
		Store.AddBuffer(TAG_RowIdentityClip, FFluxPrimeWrapperInt32::StaticStruct(),
			sizeof(FFluxPrimeWrapperInt32), 3));
	TestTrue(TEXT("Cycle buffer registers"),
		Store.AddBuffer(TAG_RowIdentityCycle, FFluxPrimeWrapperUint32::StaticStruct(),
			sizeof(FFluxPrimeWrapperUint32), 3));
	TestTrue(TEXT("RestartSerial buffer registers"),
		Store.AddBuffer(TAG_RowIdentitySerial, FFluxPrimeWrapperUint32::StaticStruct(),
			sizeof(FFluxPrimeWrapperUint32), 3));
	TestTrue(TEXT("PendingSample buffer registers"),
		Store.AddBuffer(TAG_RowIdentityPending, FFluxPrimePendingAnimationSample::StaticStruct(),
			sizeof(FFluxPrimePendingAnimationSample), 3));

	auto* Values = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Store.GetDataID(TAG_RowIdentityValue)));
	auto* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Store.GetDataID(TAG_RowIdentityClip)));
	auto* Cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(Store.GetDataID(TAG_RowIdentityCycle)));
	auto* Serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(Store.GetDataID(TAG_RowIdentitySerial)));
	auto* Pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(Store.GetRawBufferData(Store.GetDataID(TAG_RowIdentityPending)));

	for (int32 Row = 0; Row < 3; ++Row)
	{
		Values[Row].ValueInt32 = (Row + 1) * 10;
		Clips[Row].ValueInt32 = 100 + Row;
		Cycles[Row].ValueUint32 = static_cast<uint32>(200 + Row);
		Serials[Row].ValueUint32 = static_cast<uint32>(300 + Row);
		Pending[Row] = { 400 + Row, static_cast<uint32>(500 + Row), 1.25f + Row };
	}

	const uint32 GenBefore = Store.GetCompactionGeneration();
	Store.SwapManualBuffer(1, 2);
	Store.SetActiveEntityCount(2);

	TestEqual(TEXT("Single SwapManualBuffer increments CompactionGeneration by 1"),
		Store.GetCompactionGeneration(), GenBefore + 1);
	TestEqual(TEXT("Last entity moves into removed row"), Values[1].ValueInt32, 30);
	TestEqual(TEXT("Unrelated row is unchanged"), Values[0].ValueInt32, 10);
	TestEqual(TEXT("Removed entity lies outside active prefix"), Values[2].ValueInt32, 20);

	TestEqual(TEXT("Survivor clip relocated once into row 1"), Clips[1].ValueInt32, 102);
	TestEqual(TEXT("Survivor cycle relocated once into row 1"), Cycles[1].ValueUint32, 202u);
	TestEqual(TEXT("Survivor serial relocated once into row 1"), Serials[1].ValueUint32, 302u);
	TestEqual(TEXT("Survivor pending clip relocated into row 1"), Pending[1].ClipIndex, 402);
	TestEqual(TEXT("Survivor pending serial relocated into row 1"), Pending[1].RestartSerial, 502u);
	TestTrue(TEXT("Survivor pending start time relocated into row 1"), FMath::IsNearlyEqual(Pending[1].LocalStartSeconds, 3.25f));

	TestEqual(TEXT("Row 0 clip untouched"), Clips[0].ValueInt32, 100);
	TestEqual(TEXT("Row 0 cycle untouched"), Cycles[0].ValueUint32, 200u);
	TestEqual(TEXT("Row 0 serial untouched"), Serials[0].ValueUint32, 300u);
	TestEqual(TEXT("Row 0 pending clip untouched"), Pending[0].ClipIndex, 400);

	TestEqual(TEXT("Removed row 1 clip moved outside active prefix"), Clips[2].ValueInt32, 101);
	return true;
}
#endif
