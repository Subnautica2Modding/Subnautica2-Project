#include "DataAssetSyncUI.h"
#include "DataAssetSync.h"

#include "Engine/DataAsset.h"
#include "PropertyEditorModule.h"
#include "PropertyEditorDelegates.h"
#include "PropertyHandle.h"
#include "IDetailCustomization.h"
#include "IPropertyUtilities.h"
#include "IDetailsView.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "PropertyCustomizationHelpers.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Brushes/SlateImageBrush.h"
#include "Modules/ModuleManager.h"

namespace DataAssetSyncUI
{
namespace
{
	using DataAssetSync::ERowState;

	const FName StyleName(TEXT("SN2BaseSyncStyle"));
	TSharedPtr<FSlateStyleSet> Style;
	FDelegateHandle RowExtensionHandle;
	FDelegateHandle PropertyChangedHandle;
	FDelegateHandle TransactedHandle;
	TArray<TWeakPtr<IDetailsView>> WidenedViews;

	// Makes room in the extension column for the override button next to reset-to-default.
	void WidenExtensionColumn(const TSharedPtr<IDetailsView>& View)
	{
		WidenedViews.RemoveAll([](const TWeakPtr<IDetailsView>& Weak) { return !Weak.IsValid(); });
		if (!View.IsValid() || WidenedViews.Contains(TWeakPtr<IDetailsView>(View))) return;
		WidenedViews.Add(View);
		View->SetRightColumnMinWidth(View->GetRightColumnMinWidth() + 22.f);
	}

	void Notify(const FString& Message, bool bSuccess)
	{
		FNotificationInfo Info(FText::FromString(Message));
		Info.ExpireDuration = 4.f;
		TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item.IsValid())
		{
			Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
		}
	}

	void RegisterStyle()
	{
		Style = MakeShared<FSlateStyleSet>(StyleName);
		const FString Dir = FPaths::EngineContentDir() / TEXT("Slate/Starship/Common");
		const FVector2D Size(16.f, 16.f);
		auto Add = [&](const TCHAR* Key, const TCHAR* File, const FLinearColor& Tint)
		{
			Style->Set(Key, new FSlateVectorImageBrush(Dir / File, Size, Tint));
		};
		Add(TEXT("BaseSync.Synced"), TEXT("Linked.svg"), FLinearColor(0.45f, 0.45f, 0.45f));
		Add(TEXT("BaseSync.Changed"), TEXT("refresh.svg"), FLinearColor(0.2f, 0.6f, 1.f));
		Add(TEXT("BaseSync.Overridden"), TEXT("lock.svg"), FLinearColor(1.f, 0.55f, 0.1f));
		Add(TEXT("BaseSync.InheritedOverride"), TEXT("lock.svg"), FLinearColor(0.55f, 0.35f, 0.15f));
		Add(TEXT("BaseSync.PartialOverride"), TEXT("lock-unlocked.svg"), FLinearColor(1.f, 0.55f, 0.1f));
		FSlateStyleRegistry::RegisterSlateStyle(*Style);
	}

	// Dot path of a row's property, or empty for rows that can't be overridden (container elements, subobject members).
	FString BuildPath(const TSharedPtr<IPropertyHandle>& Handle)
	{
		TArray<FString> Parts;
		for (TSharedPtr<IPropertyHandle> Cur = Handle; Cur.IsValid(); Cur = Cur->GetParentHandle())
		{
			const FProperty* Property = Cur->GetProperty();
			if (!Property) break;
			if (Cur->GetIndexInArray() != INDEX_NONE || !DataAssetSync::ShouldSyncProperty(Property)) return FString();

			const TSharedPtr<IPropertyHandle> Parent = Cur->GetParentHandle();
			if (Parent.IsValid() && Parent->GetProperty() && !Parent->GetProperty()->IsA<FStructProperty>()) return FString();

			Parts.Insert(Property->GetName(), 0);
		}
		return FString::Join(Parts, TEXT("."));
	}

	FText StateTooltip(ERowState State)
	{
		switch (State)
		{
		case ERowState::Synced: return FText::FromString(TEXT("Synced with base. Click to override."));
		case ERowState::Changed: return FText::FromString(TEXT("Differs from base and will be replaced on sync. Click to override."));
		case ERowState::Overridden: return FText::FromString(TEXT("Overridden: sync keeps this value. Click to sync it from base again."));
		case ERowState::InheritedOverride: return FText::FromString(TEXT("Overridden through a parent property."));
		case ERowState::PartialOverride: return FText::FromString(TEXT("Some members are overridden. Click to override the whole value."));
		default: return FText::GetEmpty();
		}
	}

	FName StateBrush(ERowState State)
	{
		switch (State)
		{
		case ERowState::Changed: return TEXT("BaseSync.Changed");
		case ERowState::Overridden: return TEXT("BaseSync.Overridden");
		case ERowState::InheritedOverride: return TEXT("BaseSync.InheritedOverride");
		case ERowState::PartialOverride: return TEXT("BaseSync.PartialOverride");
		default: return TEXT("BaseSync.Synced");
		}
	}

	void OnGenerateRowExtension(const FOnGenerateGlobalRowExtensionArgs& Args, TArray<FPropertyRowExtensionButton>& OutExtensions)
	{
		const TSharedPtr<IPropertyHandle> Handle = Args.PropertyHandle;
		if (!Handle.IsValid() || !Handle->IsValidHandle()) return;

		TArray<UObject*> Outers;
		Handle->GetOuterObjects(Outers);
		if (Outers.Num() != 1 || !Cast<UDataAsset>(Outers[0]) || !DataAssetSync::IsLinkable(Outers[0])) return;

		const FString Path = BuildPath(Handle);
		if (Path.IsEmpty()) return;

		const TWeakObjectPtr<UObject> WeakAsset = Outers[0];
		auto GetState = [WeakAsset, Path]()
		{
			const UObject* Asset = WeakAsset.Get();
			return Asset ? DataAssetSync::GetRowState(Asset, Path) : ERowState::None;
		};

		FPropertyRowExtensionButton& Button = OutExtensions.AddDefaulted_GetRef();
		Button.Label = FText::FromString(TEXT("Base Sync Override"));
		Button.Icon = TAttribute<FSlateIcon>::CreateLambda([GetState]() { return FSlateIcon(StyleName, StateBrush(GetState())); });
		Button.ToolTip = TAttribute<FText>::CreateLambda([GetState]() { return StateTooltip(GetState()); });
		Button.UIAction = FUIAction(
			FExecuteAction::CreateLambda([WeakAsset, Path, GetState]()
			{
				if (UObject* Asset = WeakAsset.Get())
				{
					DataAssetSync::SetOverride(Asset, Path, GetState() != ERowState::Overridden);
				}
			}),
			FCanExecuteAction::CreateLambda([GetState]()
			{
				const ERowState State = GetState();
				return State != ERowState::None && State != ERowState::InheritedOverride;
			}),
			FIsActionChecked(),
			FIsActionButtonVisible::CreateLambda([GetState]() { return GetState() != ERowState::None; }));
	}

	class FDataAssetSyncDetails : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance() { return MakeShared<FDataAssetSyncDetails>(); }

		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			TArray<TWeakObjectPtr<UObject>> Objects;
			DetailBuilder.GetObjectsBeingCustomized(Objects);
			if (Objects.Num() != 1 || !DataAssetSync::IsLinkable(Objects[0].Get())) return;

			const TWeakObjectPtr<UObject> WeakAsset = Objects[0];
			const TWeakPtr<IPropertyUtilities> WeakUtils = DetailBuilder.GetPropertyUtilities();
			UClass* AssetClass = WeakAsset->GetClass();
			WidenExtensionColumn(DetailBuilder.GetDetailsViewSharedPtr());
			DataAssetSync::InvalidateCache(WeakAsset.Get());

			auto Refresh = [WeakUtils]()
			{
				if (const TSharedPtr<IPropertyUtilities> Utils = WeakUtils.Pin()) Utils->ForceRefresh();
			};
			auto IsLinked = [WeakAsset]() { return DataAssetSync::IsLinked(WeakAsset.Get()); };

			IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(
				TEXT("BaseSync"), FText::FromString(TEXT("Base Sync")), ECategoryPriority::Important);

			Category.AddCustomRow(FText::FromString(TEXT("Base Asset")))
				.NameContent()
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Base Asset")))
					.ToolTipText(FText::FromString(TEXT("Base game asset this one copies. Sync replaces every non-overridden field with the base's value.")))
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
				.ValueContent()
				.MinDesiredWidth(250.f)
				.MaxDesiredWidth(600.f)
				[
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(AssetClass)
					.AllowClear(true)
					.DisplayThumbnail(false)
					.ObjectPath_Lambda([WeakAsset]() { return DataAssetSync::GetBasePath(WeakAsset.Get()); })
					.OnShouldFilterAsset_Lambda([WeakAsset](const FAssetData& AssetData)
					{
						return AssetData.GetSoftObjectPath() == FSoftObjectPath(WeakAsset.Get());
					})
					.OnObjectChanged_Lambda([WeakAsset, Refresh](const FAssetData& AssetData)
					{
						UObject* Asset = WeakAsset.Get();
						if (!Asset) return;
						if (!AssetData.IsValid())
						{
							DataAssetSync::Unlink(Asset);
						}
						else
						{
							FString Error;
							if (DataAssetSync::Link(Asset, AssetData.GetAsset(), true, Error))
							{
								Notify(FString::Printf(TEXT("Linked to %s; %d differing field(s) marked as overrides"),
									*AssetData.AssetName.ToString(), DataAssetSync::GetOverrides(Asset).Num()), true);
							}
							else
							{
								Notify(Error, false);
							}
						}
						Refresh();
					})
				];

			Category.AddCustomRow(FText::FromString(TEXT("Sync Status")))
				.Visibility(TAttribute<EVisibility>::CreateLambda([IsLinked]() { return IsLinked() ? EVisibility::Visible : EVisibility::Collapsed; }))
				.NameContent()
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Status")))
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
				.ValueContent()
				.MinDesiredWidth(250.f)
				.MaxDesiredWidth(600.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
					[
						SNew(STextBlock)
						.Font(IDetailLayoutBuilder::GetDetailFont())
						.Text_Lambda([WeakAsset]()
						{
							const UObject* Asset = WeakAsset.Get();
							if (!Asset) return FText::GetEmpty();
							if (!DataAssetSync::LoadBase(Asset)) return FText::FromString(TEXT("Base asset missing or class changed"));
							int32 NumOverrides = 0, NumChanged = 0, NumStale = 0;
							DataAssetSync::GetSummary(Asset, NumOverrides, NumChanged, NumStale);
							FString Text = FString::Printf(TEXT("%d override(s), %d field(s) out of sync"), NumOverrides, NumChanged);
							if (NumStale > 0) Text += FString::Printf(TEXT(", %d stale override(s)"), NumStale);
							return FText::FromString(Text);
						})
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
					[
						SNew(SWrapBox)
						.UseAllottedSize(true)
						+ SWrapBox::Slot().Padding(0.f, 0.f, 4.f, 0.f)
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("Sync")))
							.ToolTipText(FText::FromString(TEXT("Copy every non-overridden field from the base asset")))
							.OnClicked_Lambda([WeakAsset, Refresh]()
							{
								if (UObject* Asset = WeakAsset.Get())
								{
									FString Error;
									const int32 Num = DataAssetSync::Sync(Asset, Error);
									if (Num == INDEX_NONE) Notify(Error, false);
									else Notify(Num == 0 ? FString(TEXT("Already in sync")) : FString::Printf(TEXT("Synced %d field(s) from base"), Num), true);
									Refresh();
								}
								return FReply::Handled();
							})
						]
						+ SWrapBox::Slot().Padding(0.f, 0.f, 4.f, 0.f)
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("Preview")))
							.ToolTipText(FText::FromString(TEXT("List what Sync would change")))
							.OnClicked_Lambda([WeakAsset]()
							{
								if (const UObject* Asset = WeakAsset.Get())
								{
									const TArray<DataAssetSync::FChange> Changes = DataAssetSync::Preview(Asset);
									FString Message;
									if (Changes.Num() == 0) Message = TEXT("Already in sync with base.");
									for (int32 Idx = 0; Idx < Changes.Num() && Idx < 40; ++Idx)
									{
										Message += FString::Printf(TEXT("%s\n    %s\n -> %s\n"), *Changes[Idx].Path, *Changes[Idx].Current, *Changes[Idx].Base);
									}
									if (Changes.Num() > 40) Message += FString::Printf(TEXT("...and %d more"), Changes.Num() - 40);
									for (const FString& Stale : DataAssetSync::GetStaleOverrides(Asset))
									{
										Message += FString::Printf(TEXT("\nStale override (property no longer exists): %s"), *Stale);
									}
									FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message), FText::FromString(TEXT("Sync Preview")));
								}
								return FReply::Handled();
							})
						]
						+ SWrapBox::Slot().Padding(0.f, 0.f, 4.f, 0.f)
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("Detect Overrides")))
							.ToolTipText(FText::FromString(TEXT("Replace the override list with every field that currently differs from base")))
							.OnClicked_Lambda([WeakAsset, Refresh]()
							{
								UObject* Asset = WeakAsset.Get();
								const UObject* Base = DataAssetSync::LoadBase(Asset);
								if (Asset && Base)
								{
									TArray<FString> Paths;
									for (const DataAssetSync::FChange& Change : DataAssetSync::Diff(Asset, Base)) Paths.Add(Change.Path);
									const FText Prompt = FText::FromString(FString::Printf(
										TEXT("Replace the current %d override(s) with the %d field(s) that differ from base?"),
										DataAssetSync::GetOverrides(Asset).Num(), Paths.Num()));
									if (FMessageDialog::Open(EAppMsgType::YesNo, Prompt) == EAppReturnType::Yes)
									{
										DataAssetSync::SetOverrides(Asset, MoveTemp(Paths));
										Refresh();
									}
								}
								return FReply::Handled();
							})
						]
						+ SWrapBox::Slot()
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("Unlink")))
							.ToolTipText(FText::FromString(TEXT("Remove the base link and all overrides")))
							.OnClicked_Lambda([WeakAsset, Refresh]()
							{
								UObject* Asset = WeakAsset.Get();
								if (Asset && FMessageDialog::Open(EAppMsgType::YesNo,
									FText::FromString(TEXT("Remove the base link and all overrides from this asset?"))) == EAppReturnType::Yes)
								{
									DataAssetSync::Unlink(Asset);
									Refresh();
								}
								return FReply::Handled();
							})
						]
					]
				];
		}
	};
}

void Register()
{
	RegisterStyle();

	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyEditor.RegisterCustomClassLayout(UDataAsset::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FDataAssetSyncDetails::MakeInstance));
	RowExtensionHandle = PropertyEditor.GetGlobalRowExtensionDelegate().AddStatic(&OnGenerateRowExtension);
	PropertyEditor.NotifyCustomizationModuleChanged();

	PropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda(
		[](UObject* Object, FPropertyChangedEvent&) { DataAssetSync::InvalidateCache(Object); });
	TransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddLambda(
		[](UObject* Object, const FTransactionObjectEvent&) { DataAssetSync::InvalidateCache(Object); });
}

void Unregister()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChangedHandle);
	FCoreUObjectDelegates::OnObjectTransacted.Remove(TransactedHandle);

	if (FPropertyEditorModule* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
	{
		PropertyEditor->UnregisterCustomClassLayout(UDataAsset::StaticClass()->GetFName());
		PropertyEditor->GetGlobalRowExtensionDelegate().Remove(RowExtensionHandle);
	}

	if (Style.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*Style);
		Style.Reset();
	}
	DataAssetSync::InvalidateCache();
}
}
