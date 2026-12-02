#pragma once
#include "CoreMinimal.h"
class UFluxPrimeBaseEntityConfiguration;
struct FFluxPrimeResolvedProfile;
namespace FluxPrimeAuthoringMenus
{
	void OpenDraftDialog(TFunction<void(UFluxPrimeBaseEntityConfiguration*)> OnCreated);
	void OpenRegistrationDialog(UFluxPrimeBaseEntityConfiguration* Identity,
		TFunction<FFluxPrimeResolvedProfile()> ResolveContext, TFunction<void()> OnRegistered);
	void Register();
	void Unregister();
}
