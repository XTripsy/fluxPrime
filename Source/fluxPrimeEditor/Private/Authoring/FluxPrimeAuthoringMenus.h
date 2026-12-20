#pragma once
#include "CoreMinimal.h"
class UFluxPrimeAnimationData;
class UFluxPrimeBaseEntityConfiguration;
struct FFluxPrimeResolvedProfile;
struct FFluxPrimeVATLODResult;
namespace FluxPrimeAuthoringMenus
{
	void OpenDraftDialog(TFunction<void(UFluxPrimeBaseEntityConfiguration*)> OnCreated);
	void OpenVATBundleDialog(TFunction<void(UFluxPrimeAnimationData*)> OnCreated);
	void OpenRegistrationDialog(UFluxPrimeBaseEntityConfiguration* Identity,
		TFunction<FFluxPrimeResolvedProfile()> ResolveContext, TFunction<void()> OnRegistered);
	/**
	 * Runs Build & Bake VAT LODs; when LODSettings is empty and StaticMesh/SkeletalMesh has > 1 LOD
	 * in an interactive editor session (FApp::CanEverRender()), presents a 3-way confirmation dialog.
	 * Returns false only when the user clicks Cancel.
	 */
	bool RunBuildAndBakeVATLODsWithPrompt(UFluxPrimeAnimationData* AnimationData, FFluxPrimeVATLODResult& OutResult);
	void Register();
	void Unregister();
}
