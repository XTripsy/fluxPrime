#pragma once
#include "CoreMinimal.h"
class UFluxPrimeAnimationData;
class UFluxPrimeBaseEntityConfiguration;
struct FFluxPrimeResolvedProfile;
namespace FluxPrimeAuthoringMenus
{
	void OpenDraftDialog(TFunction<void(UFluxPrimeBaseEntityConfiguration*)> OnCreated);
	void OpenVATBundleDialog(TFunction<void(UFluxPrimeAnimationData*)> OnCreated);
	void OpenRegistrationDialog(UFluxPrimeBaseEntityConfiguration* Identity,
		TFunction<FFluxPrimeResolvedProfile()> ResolveContext, TFunction<void()> OnRegistered);
	void Register();
	void Unregister();
}
