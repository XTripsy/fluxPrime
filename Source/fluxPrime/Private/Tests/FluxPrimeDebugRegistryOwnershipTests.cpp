#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/Debug/FluxPrimeDebugSystemRegistry.h"
#include "Generics/Systems/Debug/FluxPrimeAnimationDebugSystem.h"
#include "Generics/Systems/Debug/FluxPrimeBoidsDebugSystem.h"
#include "Generics/Systems/Debug/FluxPrimeHealthDebugSystem.h"
#include "Generics/Systems/Debug/FluxPrimeIdentityDebugSystem.h"
#include "Generics/Systems/Debug/FluxPrimeMovementDebugSystem.h"
#include "Generics/Systems/Debug/FluxPrimeNavigationDebugSystem.h"
#include "Generics/Systems/Debug/FluxPrimeSpatialGridDebugSystem.h"
#include "Misc/ScopeExit.h"

namespace
{
struct FFluxPrimeDebugRegistryOwnedMacroStub
{
	static UScriptStruct* StaticStruct()
	{
		return FFluxPrimeDebugLimits::StaticStruct();
	}

	void Initialized(const FFluxPrimeDebugInitContext&) {}
	void ExecuteDebug(const FFluxPrimeDebugExecuteContext&, FFluxPrimeDebugFrame&) const {}
};

UScriptStruct* GetTestDebugStructA()
{
	return FFluxPrimeWrapperInt16::StaticStruct();
}

UScriptStruct* GetTestDebugStructB()
{
	return FFluxPrimeWrapperInt32::StaticStruct();
}

void TestDebugInitA(FInstancedStruct&, const FFluxPrimeDebugInitContext&) {}
void TestDebugExecA(const FInstancedStruct&, const FFluxPrimeDebugExecuteContext&, FFluxPrimeDebugFrame&) {}
void TestDebugInitB(FInstancedStruct&, const FFluxPrimeDebugInitContext&) {}
void TestDebugExecB(const FInstancedStruct&, const FFluxPrimeDebugExecuteContext&, FFluxPrimeDebugFrame&) {}
}

FLUXPRIME_REGISTER_DEBUG_SYSTEM_OWNED(FluxPrimeDebugRegistryTestOwned, FFluxPrimeDebugRegistryOwnedMacroStub)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeDebugRegistryAutoOwnershipTest,
	"FluxPrime.Debug.Registry.AutoOwnershipAndMacros",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeDebugRegistryAutoOwnershipTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeDebugSystemRegistry& Registry = FFluxPrimeDebugSystemRegistry::Get();
	const FName CoreModuleName(TEXT("fluxPrime"));

#ifdef UE_MODULE_NAME
	TestEqual(TEXT("UE_MODULE_NAME expands cleanly without embedded quotes"),
		FName(TEXT(UE_MODULE_NAME)), CoreModuleName);
#endif

	const UScriptStruct* ShippedSystems[] = {
		FFluxPrimeAnimationDebugSystem::StaticStruct(),
		FFluxPrimeBoidsDebugSystem::StaticStruct(),
		FFluxPrimeHealthDebugSystem::StaticStruct(),
		FFluxPrimeIdentityDebugSystem::StaticStruct(),
		FFluxPrimeMovementDebugSystem::StaticStruct(),
		FFluxPrimeNavigationDebugSystem::StaticStruct(),
		FFluxPrimeSpatialGridDebugSystem::StaticStruct(),
	};

	for (const UScriptStruct* SystemStruct : ShippedSystems)
	{
		TestNotNull(FString::Printf(TEXT("Shipped debug system %s is registered"), *SystemStruct->GetName()),
			Registry.Find(SystemStruct));
		TestEqual(FString::Printf(TEXT("Shipped debug system %s is owned by fluxPrime"), *SystemStruct->GetName()),
			Registry.FindOwner(SystemStruct), CoreModuleName);
	}

	TestNotNull(TEXT("FLUXPRIME_REGISTER_DEBUG_SYSTEM_OWNED registers thunks"),
		Registry.Find(FFluxPrimeDebugRegistryOwnedMacroStub::StaticStruct()));
	TestEqual(TEXT("FLUXPRIME_REGISTER_DEBUG_SYSTEM_OWNED assigns explicit owner"),
		Registry.FindOwner(FFluxPrimeDebugRegistryOwnedMacroStub::StaticStruct()),
		FName(TEXT("FluxPrimeDebugRegistryTestOwned")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeDebugRegistryOwnershipAndUnloadTest,
	"FluxPrime.Debug.Registry.OwnershipConflictAndUnload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeDebugRegistryOwnershipAndUnloadTest::RunTest(const FString& Parameters)
{
	FFluxPrimeDebugSystemRegistry& Registry = FFluxPrimeDebugSystemRegistry::Get();
	const FName OwnerA(TEXT("FluxPrimeTestDebugOwnerA"));
	const FName OwnerB(TEXT("FluxPrimeTestDebugOwnerB"));
	const int32 BaselineCount = Registry.Num();

	ON_SCOPE_EXIT
	{
		Registry.UnregisterOwner(OwnerA);
		Registry.UnregisterOwner(OwnerB);
	};

	// Null guards
	TestNull(TEXT("Find(nullptr) returns nullptr"), Registry.Find(nullptr));
	TestEqual(TEXT("FindOwner(nullptr) returns NAME_None"), Registry.FindOwner(nullptr), FName(NAME_None));

	AddExpectedError(TEXT("null type getter"), EAutomationExpectedErrorFlags::Contains, 1);
	Registry.Register(nullptr, &TestDebugInitA, &TestDebugExecA, OwnerA);
	TestEqual(TEXT("Null type getter registration is ignored"), Registry.Num(), BaselineCount);

	// Register OwnerA -> TypeA
	Registry.Register(&GetTestDebugStructA, &TestDebugInitA, &TestDebugExecA, OwnerA);
	TestEqual(TEXT("Registering TypeA increases count by 1"), Registry.Num(), BaselineCount + 1);
	const FFluxPrimeDebugThunks* ThunksA = Registry.Find(GetTestDebugStructA());
	TestNotNull(TEXT("Find resolves TypeA after registration"), ThunksA);
	if (ThunksA)
	{
		TestTrue(TEXT("TypeA Init thunk matches OwnerA"), ThunksA->Init == &TestDebugInitA);
		TestTrue(TEXT("TypeA Execute thunk matches OwnerA"), ThunksA->Execute == &TestDebugExecA);
	}
	TestEqual(TEXT("TypeA owner is OwnerA"), Registry.FindOwner(GetTestDebugStructA()), OwnerA);

	// Idempotent re-registration by the same owner
	Registry.Register(&GetTestDebugStructA, &TestDebugInitB, &TestDebugExecB, OwnerA);
	TestEqual(TEXT("Same-owner re-registration is idempotent"), Registry.Num(), BaselineCount + 1);
	const FFluxPrimeDebugThunks* ThunksAAfterIdempotent = Registry.Find(GetTestDebugStructA());
	TestNotNull(TEXT("TypeA remains registered after same-owner re-registration"), ThunksAAfterIdempotent);
	if (ThunksAAfterIdempotent)
	{
		TestTrue(TEXT("Same-owner re-registration preserves original Init thunk"),
			ThunksAAfterIdempotent->Init == &TestDebugInitA);
		TestTrue(TEXT("Same-owner re-registration preserves original Execute thunk"),
			ThunksAAfterIdempotent->Execute == &TestDebugExecA);
	}

	// Cross-owner conflict rejection
	AddExpectedError(TEXT("Debug system registration conflict"), EAutomationExpectedErrorFlags::Contains, 1);
	Registry.Register(&GetTestDebugStructA, &TestDebugInitB, &TestDebugExecB, OwnerB);
	TestEqual(TEXT("Conflicting owner registration does not add an entry"), Registry.Num(), BaselineCount + 1);
	TestEqual(TEXT("Conflicting registration preserves OwnerA"), Registry.FindOwner(GetTestDebugStructA()), OwnerA);
	const FFluxPrimeDebugThunks* ThunksAAfterConflict = Registry.Find(GetTestDebugStructA());
	TestNotNull(TEXT("TypeA remains registered after conflict"), ThunksAAfterConflict);
	if (ThunksAAfterConflict)
	{
		TestTrue(TEXT("Conflicting registration preserves OwnerA Init thunk"),
			ThunksAAfterConflict->Init == &TestDebugInitA);
		TestTrue(TEXT("Conflicting registration preserves OwnerA Execute thunk"),
			ThunksAAfterConflict->Execute == &TestDebugExecA);
	}

	// Register OwnerB -> TypeB independently
	Registry.Register(&GetTestDebugStructB, &TestDebugInitB, &TestDebugExecB, OwnerB);
	TestEqual(TEXT("Registering TypeB under OwnerB increases count by 1"), Registry.Num(), BaselineCount + 2);
	TestEqual(TEXT("TypeB owner is OwnerB"), Registry.FindOwner(GetTestDebugStructB()), OwnerB);

	// UnregisterOwner(NAME_None) is a no-op (verified on both isolated legacy entry and singleton)
	{
		FFluxPrimeDebugSystemRegistry LocalRegistry;
		LocalRegistry.Register(&GetTestDebugStructA, &TestDebugInitA, &TestDebugExecA, NAME_None);
		LocalRegistry.Register(&GetTestDebugStructB, &TestDebugInitB, &TestDebugExecB, OwnerB);
		LocalRegistry.UnregisterOwner(NAME_None);
		TestEqual(TEXT("UnregisterOwner(NAME_None) does not remove legacy NAME_None registrations"),
			LocalRegistry.Num(), 2);
		TestNotNull(TEXT("NAME_None entry still resolves after UnregisterOwner(NAME_None)"),
			LocalRegistry.Find(GetTestDebugStructA()));
		LocalRegistry.UnregisterOwner(OwnerB);
		TestEqual(TEXT("UnregisterOwner(OwnerB) removes only OwnerB from local registry"),
			LocalRegistry.Num(), 1);
		TestNull(TEXT("OwnerB entry removed from local registry"), LocalRegistry.Find(GetTestDebugStructB()));
		TestNotNull(TEXT("NAME_None entry survives OwnerB unload"), LocalRegistry.Find(GetTestDebugStructA()));
	}

	Registry.UnregisterOwner(NAME_None);
	TestEqual(TEXT("Singleton UnregisterOwner(NAME_None) is a no-op"), Registry.Num(), BaselineCount + 2);

	// UnregisterOwner(OwnerA) removes only OwnerA and leaves OwnerB + shipped fluxPrime entries intact
	Registry.UnregisterOwner(OwnerA);
	TestEqual(TEXT("UnregisterOwner(OwnerA) removes exactly OwnerA's entry"), Registry.Num(), BaselineCount + 1);
	TestNull(TEXT("Find(TypeA) returns nullptr after OwnerA unload"), Registry.Find(GetTestDebugStructA()));
	TestEqual(TEXT("FindOwner(TypeA) returns NAME_None after OwnerA unload"),
		Registry.FindOwner(GetTestDebugStructA()), FName(NAME_None));
	TestNotNull(TEXT("OwnerB TypeB survives OwnerA unload"), Registry.Find(GetTestDebugStructB()));
	TestNotNull(TEXT("Shipped fluxPrime debug system survives OwnerA unload"),
		Registry.Find(FFluxPrimeMovementDebugSystem::StaticStruct()));

	// After OwnerA unloads, OwnerB can register TypeA cleanly without conflict
	Registry.Register(&GetTestDebugStructA, &TestDebugInitB, &TestDebugExecB, OwnerB);
	TestEqual(TEXT("OwnerB can claim TypeA after OwnerA unloads"),
		Registry.FindOwner(GetTestDebugStructA()), OwnerB);
	const FFluxPrimeDebugThunks* ReclaimedThunks = Registry.Find(GetTestDebugStructA());
	TestNotNull(TEXT("Reclaimed TypeA resolves"), ReclaimedThunks);
	if (ReclaimedThunks)
	{
		TestTrue(TEXT("Reclaimed TypeA uses OwnerB Init thunk"), ReclaimedThunks->Init == &TestDebugInitB);
		TestTrue(TEXT("Reclaimed TypeA uses OwnerB Execute thunk"), ReclaimedThunks->Execute == &TestDebugExecB);
	}

	// UnregisterOwner(OwnerB) cleans up all OwnerB entries and restores exact baseline count
	Registry.UnregisterOwner(OwnerB);
	TestEqual(TEXT("UnregisterOwner(OwnerB) restores exact baseline registration count"), Registry.Num(), BaselineCount);
	TestNull(TEXT("Find(TypeA) returns nullptr after OwnerB unload"), Registry.Find(GetTestDebugStructA()));
	TestNull(TEXT("Find(TypeB) returns nullptr after OwnerB unload"), Registry.Find(GetTestDebugStructB()));

	return true;
}

#endif
