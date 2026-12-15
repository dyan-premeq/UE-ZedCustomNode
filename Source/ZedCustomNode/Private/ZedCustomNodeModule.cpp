#include "ZedCustomNodeModule.h"
#include "ZedCustomNodeDetails.h"
#include "ZedCustomNodeSyncManager.h"

#include "EdGraph/EdGraphNode.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "MaterialGraph/MaterialGraphNode_Custom.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ToolMenus.h"

DEFINE_LOG_CATEGORY(LogZedCustomNode);

#define LOCTEXT_NAMESPACE "FZedCustomNodeModule"

void FZedCustomNodeModule::StartupModule()
{
	SyncManager = MakeUnique<FZedCustomNodeSyncManager>();
	FZedCustomNodeSyncManager::CleanupLiveDirectory();

	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyModule.RegisterCustomClassLayout(
		UMaterialExpressionCustom::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FZedCustomNodeDetails::MakeInstance)
	);
	PropertyModule.NotifyCustomizationModuleChanged();

	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FZedCustomNodeModule::RegisterMenus)
	);
}

void FZedCustomNodeModule::ShutdownModule()
{
	if (UToolMenus::IsToolMenuUIEnabled())
	{
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
	}

	if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
	{
		FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		PropertyModule.UnregisterCustomClassLayout(UMaterialExpressionCustom::StaticClass()->GetFName());
	}

	if (SyncManager.IsValid())
	{
		SyncManager->Shutdown();
		SyncManager.Reset();
	}
}

FZedCustomNodeSyncManager& FZedCustomNodeModule::GetSyncManager()
{
	FZedCustomNodeModule& Module = FModuleManager::LoadModuleChecked<FZedCustomNodeModule>(TEXT("ZedCustomNode"));
	check(Module.SyncManager.IsValid());
	return *Module.SyncManager;
}

void FZedCustomNodeModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	auto AddZedSection = [](UToolMenu* Menu)
	{
		if (!Menu)
		{
			return;
		}
		FToolMenuSection& Section = Menu->AddSection(
			TEXT("ZedCustomNodeActions"),
			LOCTEXT("ZedCustomNodeSection", "Zed HLSL"),
			FToolMenuInsert(NAME_None, EToolMenuInsertType::First)
		);

		Section.AddDynamicEntry(TEXT("ZedCustomNodeDynamic"), FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
		{
			const UGraphNodeContextMenuContext* Context = InSection.FindContext<UGraphNodeContextMenuContext>();
			if (!Context || !Context->Node)
			{
				return;
			}
			const UMaterialGraphNode* MatNode = Cast<UMaterialGraphNode>(Context->Node);
			if (!MatNode)
			{
				return;
			}
			UMaterialExpressionCustom* CustomExpr = Cast<UMaterialExpressionCustom>(MatNode->MaterialExpression.Get());
			if (!CustomExpr)
			{
				return;
			}

			TWeakObjectPtr<UMaterialExpressionCustom> WeakExpr(CustomExpr);

			InSection.AddMenuEntry(
				TEXT("ZedEditCodeLiveSync"),
				LOCTEXT("ZedEditCodeLiveSyncLabel", "Edit Code in Zed (Live Sync)"),
				LOCTEXT("ZedEditCodeLiveSyncTooltip", "Open this Custom Node's Code in Zed; Ctrl+S syncs back to Unreal immediately."),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([WeakExpr]()
				{
					if (UMaterialExpressionCustom* Expr = WeakExpr.Get())
					{
						FZedCustomNodeModule::GetSyncManager().OpenLiveSyncInZed(Expr);
					}
				}))
			);

			InSection.AddMenuEntry(
				TEXT("ZedOpenIncludedUsh"),
				LOCTEXT("ZedOpenIncludedUshLabel", "Open / Create Included .ush in Zed"),
				LOCTEXT("ZedOpenIncludedUshTooltip", "Open the first Include File Path in Zed, or create a new /Project/*.ush and bind it."),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([WeakExpr]()
				{
					if (UMaterialExpressionCustom* Expr = WeakExpr.Get())
					{
						FZedCustomNodeModule::GetSyncManager().OpenOrCreateIncludedUshInZed(Expr);
					}
				}))
			);
		}));
	};

	AddZedSection(UToolMenus::Get()->ExtendMenu(TEXT("GraphEditor.GraphNodeContextMenu.MaterialGraphNode_Custom")));
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FZedCustomNodeModule, ZedCustomNode)
