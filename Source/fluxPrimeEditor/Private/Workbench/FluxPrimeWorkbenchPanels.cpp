#include "Workbench/FluxPrimeWorkbenchPanels.h"
#include "Workbench/FluxPrimeWorkbenchWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace FluxPrimeWorkbench
{
	namespace Panels
	{
		const FName Configs(TEXT("FluxPrimeWorkbench.Configs"));
		const FName Archetypes(TEXT("FluxPrimeWorkbench.Archetypes"));
		const FName Details(TEXT("FluxPrimeWorkbench.Details"));
		const FName Inspector(TEXT("FluxPrimeWorkbench.IdentityInspector"));
		const FName Graph(TEXT("FluxPrimeWorkbench.StateGraph"));
		const FName Diagnostics(TEXT("FluxPrimeWorkbench.Diagnostics"));

		const TArray<FName>& All()
		{
			static const TArray<FName> Ids = { Configs, Archetypes, Details, Inspector, Graph, Diagnostics };
			return Ids;
		}

		FText Title(FName Id)
		{
			if (Id == Configs) return FText::FromString(TEXT("Workspace Configs"));
			if (Id == Archetypes) return FText::FromString(TEXT("Archetypes & Drafts"));
			if (Id == Details) return FText::FromString(TEXT("Details"));
			if (Id == Inspector) return FText::FromString(TEXT("Identity & VAT"));
			if (Id == Graph) return FText::FromString(TEXT("State Machine Graph"));
			return FText::FromString(TEXT("Validator & Systems Order"));
		}

		TSharedRef<SWidget> MakePanel(FName Id, TWeakPtr<SWorkbench> WeakWorkbench)
		{
			if (const TSharedPtr<SWorkbench> Workbench = WeakWorkbench.Pin())
			{
				if (Id == Configs) return Workbench->MakeConfigsPanel();
				if (Id == Archetypes) return Workbench->MakeArchetypesPanel();
				if (Id == Details) return Workbench->MakeDetailsPanel();
				if (Id == Inspector) return Workbench->MakeInspectorPanel();
				if (Id == Graph) return Workbench->MakeGraphPanel();
				if (Id == Diagnostics) return Workbench->MakeDiagnosticsPanel();
			}
			return SNew(STextBlock).Text(FText::FromString(TEXT("Unknown Panel")));
		}
	}
}