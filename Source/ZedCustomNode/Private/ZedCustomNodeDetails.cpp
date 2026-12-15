#include "ZedCustomNodeDetails.h"
#include "ZedCustomNodeModule.h"
#include "ZedCustomNodeSyncManager.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FZedCustomNodeDetails"

TSharedRef<IDetailCustomization> FZedCustomNodeDetails::MakeInstance()
{
	return MakeShareable(new FZedCustomNodeDetails());
}

void FZedCustomNodeDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);

	CachedExpression.Reset();
	for (const TWeakObjectPtr<UObject>& Obj : Objects)
	{
		if (UMaterialExpressionCustom* CustomExpr = Cast<UMaterialExpressionCustom>(Obj.Get()))
		{
			CachedExpression = CustomExpr;
			break;
		}
	}

	if (!CachedExpression.IsValid())
	{
		return;
	}

	IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(
		TEXT("MaterialExpressionCustom"),
		FText::GetEmpty(),
		ECategoryPriority::Important
	);

	Category.AddCustomRow(LOCTEXT("ZedCustomNodeFilter", "Zed Edit HLSL Shader"))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ZedBridgeLabel", "Zed HLSL"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		.ValueContent()
		.MaxDesiredWidth(400.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 2.0f, 6.0f, 2.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("EditLiveInZedBtn", "Edit Code in Zed (Live Sync)"))
				.ToolTipText(LOCTEXT("EditLiveInZedTip", "Export this Custom Node's Code to .shader-lsp/live/*.ush and open in Zed. Saving (Ctrl+S) automatically syncs back to Unreal."))
				.OnClicked_Lambda([WeakExpr = CachedExpression]() -> FReply
				{
					if (UMaterialExpressionCustom* Expr = WeakExpr.Get())
					{
						FZedCustomNodeModule::GetSyncManager().OpenLiveSyncInZed(Expr);
					}
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 2.0f, 0.0f, 2.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("OpenIncludedUshBtn", "Open / Create .ush"))
				.ToolTipText(LOCTEXT("OpenIncludedUshTip", "Open the first Include File Path in Zed, or create a new /Project/*.ush and bind it."))
				.OnClicked_Lambda([WeakExpr = CachedExpression]() -> FReply
				{
					if (UMaterialExpressionCustom* Expr = WeakExpr.Get())
					{
						FZedCustomNodeModule::GetSyncManager().OpenOrCreateIncludedUshInZed(Expr);
					}
					return FReply::Handled();
				})
			]
		];
}

#undef LOCTEXT_NAMESPACE
