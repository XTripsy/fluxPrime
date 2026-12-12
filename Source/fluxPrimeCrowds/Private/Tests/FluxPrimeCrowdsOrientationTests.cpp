#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "UObject/UnrealType.h"
#include "Systems/FluxPrimeCrowdsAbilitySystem.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsAbilityState.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsOrientationTest, "FluxPrime.Medium.CrowdsSharedOrientation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsOrientationTest::RunTest(const FString& Parameters)
{
	UFluxPrimeSystemsConfiguration* Config = NewObject<UFluxPrimeSystemsConfiguration>();
	FFluxPrimeCrowdsAbilitySystem Ability;
	Ability.MeshOrientation = &Config->MeshOrientation;
	for (float Offset : {-85.0f, 0.0f, 90.0f})
	{
		Config->MeshOrientation.ForwardYawOffsetDegrees = Offset;
		TestEqual(TEXT("Ability uses inverse"), Ability.MeshOrientation->ToTravelYaw(20.0f + Offset), 20.0f);
	}
	auto CheckDefault = [this](UScriptStruct* Type, const void* Object, const TCHAR* Name, float Expected)
	{
		FFloatProperty* Field = FindFProperty<FFloatProperty>(Type, Name);
		if (TestNotNull(Name, Field)) TestEqual(Name, Field->GetPropertyValue_InContainer(Object), Expected);
	};
	FFluxPrimeCrowdsAbilityState AbilityState;
	CheckDefault(AbilityState.StaticStruct(), &AbilityState, TEXT("AimTurnRateDegreesPerSecond"), 180.0f);
	FAbilityStateDataTagConfig AimDefaults;
	TestTrue(TEXT("Aim config pre-sets both expected struct types"),
		AimDefaults.EntityDataRotationConfig.ExpectedStructType == TBaseStructure<FRotator>::Get()
		&& AimDefaults.EntityDataTargetLocationConfig.ExpectedStructType == TBaseStructure<FVector>::Get());
	FFluxPrimeCrowdsMeleeAbility Melee;
	CheckDefault(Melee.StaticStruct(), &Melee, TEXT("TraceForwardDistance"), 200.0f);
	CheckDefault(Melee.StaticStruct(), &Melee, TEXT("TraceSphereRadius"), 50.0f);
	CheckDefault(Melee.StaticStruct(), &Melee, TEXT("TraceHeightOffset"), 75.0f);
	TestEqual(TEXT("Melee channel default"), Melee.TraceChannel.GetValue(), ECC_Pawn);
	return true;
}
#endif
