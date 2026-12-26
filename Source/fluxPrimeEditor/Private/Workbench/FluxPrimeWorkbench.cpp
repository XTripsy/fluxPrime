#include "Workbench/FluxPrimeWorkbench.h"
#include "Workbench/FluxPrimeWorkbenchWidget.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "StatusBarSubsystem.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

namespace FluxPrimeWorkbench
{
	static const FName TabName(TEXT("FluxPrimeWorkbench"));
	static const FName StatusBarName(TEXT("FluxPrimeWorkbench.StatusBar"));

	void Register()
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
			TabName,
			FOnSpawnTab::CreateLambda([](const FSpawnTabArgs& Args)
			{
				const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab);
				const TSharedRef<SVerticalBox> RootContent = SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						SNew(SWorkbench).OwnerTab(Tab)
					];

				if (GEditor && !IsRunningCommandlet())
				{
					if (UStatusBarSubsystem* StatusBarSubsystem = GEditor->GetEditorSubsystem<UStatusBarSubsystem>())
					{
						RootContent->AddSlot()
							.AutoHeight()
							[
								SNew(SBox)
								.HeightOverride(4.0f)
								[
									SNew(SColorBlock)
									.Color(FLinearColor::Black)
								]
							];

						RootContent->AddSlot()
							.AutoHeight()
							[
								StatusBarSubsystem->MakeStatusBarWidget(
									StatusBarName,
									Tab,
									UE::Editor::Toolbars::ECreateStatusBarOptions::Default)
							];
					}
				}

				Tab->SetContent(RootContent);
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