#include "Workbench/FluxPrimeWorkbench.h"
#include "Workbench/FluxPrimeWorkbenchWidget.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"

namespace FluxPrimeWorkbench
{
    static const FName TabName(TEXT("FluxPrimeWorkbench"));

    void Register()
    {
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
            TabName,
            FOnSpawnTab::CreateLambda([](const FSpawnTabArgs& Args)
            {
                const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab);
                Tab->SetContent(SNew(SWorkbench).OwnerTab(Tab));
                return Tab;
            }))
            .SetDisplayName(FText::FromString(TEXT("FluxPrime Entity & Behavior Workbench")))
            .SetAutoGenerateMenuEntry(false);
    }

    void Unregister()
    {
        if (const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabName)))
        {
            Tab->RequestCloseTab();
        }
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
    }
}