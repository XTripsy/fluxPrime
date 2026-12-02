#pragma once

#include "CoreMinimal.h"

class SWidget;

namespace FluxPrimeWorkbench
{
	class SWorkbench;

	namespace Panels
	{
		extern const FName Configs;
		extern const FName Archetypes;
		extern const FName Details;
		extern const FName Inspector;
		extern const FName Graph;
		extern const FName Diagnostics;

		const TArray<FName>& All();
		FText Title(FName Id);
		TSharedRef<SWidget> MakePanel(FName Id, TWeakPtr<SWorkbench> WeakWorkbench);
	}
}