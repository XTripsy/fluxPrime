#pragma once
#include "CoreMinimal.h"
class UFluxPrimeBaseIdentity;
struct FFluxPrimeResolvedProfile;
namespace FluxPrimeAuthoringMenus
{
	void OpenDraftDialog(TFunction<void(UFluxPrimeBaseIdentity*)> OnCreated);
	void OpenRegistrationDialog(UFluxPrimeBaseIdentity* Identity,
		TFunction<FFluxPrimeResolvedProfile()> ResolveContext, TFunction<void()> OnRegistered);
	void Register();
	void Unregister();
}
