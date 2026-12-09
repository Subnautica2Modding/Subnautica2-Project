#include "DataAssetSyncBulk.h"
#include "DataAssetSync.h"
#include "SN2ModToolsSettings.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "ContentBrowserModule.h"
#include "ContentBrowserDelegates.h"
#include "Containers/Ticker.h"
#include "Misc/CoreDelegates.h"
#include "Editor.h"
#include "Misc/PackageName.h"
#include "Engine/DataAsset.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"

namespace DataAssetSyncBulk
{
namespace
{
	struct FReportRow;

	struct FReportItem
	{
		TWeakObjectPtr<UObject> Asset;
		FString Name;
		FString Folder;
		FString BasePath;
		bool bBaseMissing = false;
		bool bChecked = true;
		TArray<DataAssetSync::FChange> Changes;
		TArray<FString> Stale;

		bool NeedsSync() const { return !bBaseMissing && Changes.Num() > 0; }
		bool HasProblem() const { return bBaseMissing || Stale.Num() > 0; }

		void Evaluate()
		{
			Changes.Reset();
			Stale.Reset();
			const UObject* Object = Asset.Get();
			bBaseMissing = !Object || !DataAssetSync::LoadBase(Object);
			if (Object)
			{
				BasePath = DataAssetSync::GetBasePath(Object);
				Stale = DataAssetSync::GetStaleOverrides(Object);
				if (!bBaseMissing) Changes = DataAssetSync::Preview(Object);
			}
		}
	};

	struct FReportRow
	{
		TSharedPtr<FReportItem> Item;
		FString Text;
		FLinearColor Color = FLinearColor::White;
		TArray<TSharedPtr<FReportRow>> Children;
	};

	FReportItem MakeItem(UObject* Asset)
	{
		FReportItem Item;
		Item.Asset = Asset;
		Item.Name = Asset->GetName();
		Item.Folder = FPackageName::GetLongPackagePath(Asset->GetPackage()->GetName());
		Item.Evaluate();
		return Item;
	}

	void Notify(const FString& Message, bool bSuccess)
	{
		FNotificationInfo Info(FText::FromString(Message));
		Info.ExpireDuration = 5.f;
		if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
		}
	}

	class SBaseSyncReport : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SBaseSyncReport) {}
			SLATE_ARGUMENT(TFunction<TArray<UObject*>()>, Gather)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Gather = InArgs._Gather;

			ChildSlot
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::Get().GetBrush("ToolPanel.GroupBorder"))
				.Padding(8.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(Summary()); })
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(SCheckBox)
							.IsChecked_Lambda([this]() { return bShowInSync ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bShowInSync = State == ECheckBoxState::Checked; RebuildRows(); })
							[
								SNew(STextBlock).Text(FText::FromString(TEXT("Show in-sync assets")))
							]
						]
					]
					+ SVerticalBox::Slot().FillHeight(1.f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::Get().GetBrush("Brushes.Recessed"))
						[
							SAssignNew(Tree, STreeView<TSharedPtr<FReportRow>>)
							.TreeItemsSource(&Roots)
							.SelectionMode(ESelectionMode::None)
							.OnGenerateRow(this, &SBaseSyncReport::GenerateRow)
							.OnGetChildren_Lambda([](TSharedPtr<FReportRow> Row, TArray<TSharedPtr<FReportRow>>& OutChildren) { OutChildren = Row->Children; })
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
						[
							SNew(SButton).Text(FText::FromString(TEXT("Select All")))
							.OnClicked_Lambda([this]() { SetAllChecked(true); return FReply::Handled(); })
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
						[
							SNew(SButton).Text(FText::FromString(TEXT("Select None")))
							.OnClicked_Lambda([this]() { SetAllChecked(false); return FReply::Handled(); })
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton).Text(FText::FromString(TEXT("Refresh")))
							.ToolTipText(FText::FromString(TEXT("Find linked assets again and recompare them with their bases")))
							.OnClicked_Lambda([this]() { Reload(); return FReply::Handled(); })
						]
						+ SHorizontalBox::Slot().FillWidth(1.f)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
						[
							SNew(SCheckBox)
							.IsChecked_Lambda([this]() { return bSaveAfterSync ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bSaveAfterSync = State == ECheckBoxState::Checked; })
							[
								SNew(STextBlock).Text(FText::FromString(TEXT("Save synced assets")))
							]
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
							.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("Sync Selected (%d)"), NumSelected())); })
							.IsEnabled_Lambda([this]() { return NumSelected() > 0; })
							.OnClicked_Lambda([this]() { SyncSelected(); return FReply::Handled(); })
						]
					]
				]
			];

			Reload();
		}

	private:
		TFunction<TArray<UObject*>()> Gather;
		TArray<TSharedPtr<FReportItem>> Items;
		TArray<TSharedPtr<FReportRow>> Roots;
		TSharedPtr<STreeView<TSharedPtr<FReportRow>>> Tree;
		bool bShowInSync = false;
		bool bSaveAfterSync = true;

		void Reload()
		{
			Items.Reset();
			if (Gather)
			{
				for (UObject* Asset : Gather())
				{
					Items.Add(MakeShared<FReportItem>(MakeItem(Asset)));
				}
			}
			Items.Sort([](const TSharedPtr<FReportItem>& A, const TSharedPtr<FReportItem>& B)
			{
				auto Rank = [](const FReportItem& Item) { return Item.NeedsSync() ? 0 : Item.HasProblem() ? 1 : 2; };
				const int32 RankA = Rank(*A), RankB = Rank(*B);
				return RankA != RankB ? RankA < RankB : A->Name < B->Name;
			});
			RebuildRows();
		}

		void RebuildRows()
		{
			Roots.Reset();
			for (const TSharedPtr<FReportItem>& Item : Items)
			{
				if (!bShowInSync && !Item->NeedsSync() && !Item->HasProblem()) continue;

				TSharedPtr<FReportRow> Row = MakeShared<FReportRow>();
				Row->Item = Item;
				for (const DataAssetSync::FChange& Change : Item->Changes)
				{
					TSharedPtr<FReportRow> Child = MakeShared<FReportRow>();
					Child->Text = FString::Printf(TEXT("%s:   %s   ->   %s"), *Change.Path,
						Change.Current.IsEmpty() ? TEXT("(empty)") : *Change.Current, Change.Base.IsEmpty() ? TEXT("(empty)") : *Change.Base);
					Row->Children.Add(Child);
				}
				for (const FString& Stale : Item->Stale)
				{
					TSharedPtr<FReportRow> Child = MakeShared<FReportRow>();
					Child->Text = FString::Printf(TEXT("Stale override, property no longer exists: %s"), *Stale);
					Child->Color = FLinearColor(1.f, 0.55f, 0.1f);
					Row->Children.Add(Child);
				}
				Roots.Add(Row);
			}
			if (Tree.IsValid()) Tree->RequestTreeRefresh();
		}

		FString Summary() const
		{
			int32 NumOut = 0, NumProblems = 0;
			for (const TSharedPtr<FReportItem>& Item : Items)
			{
				NumOut += Item->NeedsSync() ? 1 : 0;
				NumProblems += Item->HasProblem() ? 1 : 0;
			}
			if (Items.Num() == 0) return TEXT("No linked data assets found.");
			FString Text = FString::Printf(TEXT("%d linked data asset(s): %d out of sync, %d in sync"), Items.Num(), NumOut, Items.Num() - NumOut);
			if (NumProblems > 0) Text += FString::Printf(TEXT(", %d with problems"), NumProblems);
			return Text;
		}

		int32 NumSelected() const
		{
			int32 Num = 0;
			for (const TSharedPtr<FReportItem>& Item : Items) Num += Item->bChecked && Item->NeedsSync() ? 1 : 0;
			return Num;
		}

		void SetAllChecked(bool bChecked)
		{
			for (const TSharedPtr<FReportItem>& Item : Items) Item->bChecked = bChecked;
		}

		void SyncSelected()
		{
			TArray<UObject*> Assets;
			for (const TSharedPtr<FReportItem>& Item : Items)
			{
				if (Item->bChecked && Item->NeedsSync() && Item->Asset.IsValid()) Assets.Add(Item->Asset.Get());
			}
			const TArray<FString> Lines = SyncAssets(Assets, false, bSaveAfterSync);
			const bool bAllOk = !Lines.ContainsByPredicate([](const FString& Line) { return Line.Contains(TEXT("failed")); });
			Notify(FString::Printf(TEXT("Synced %d data asset(s) from base%s"), Assets.Num(), bSaveAfterSync ? TEXT(" and saved") : TEXT("")), bAllOk);

			for (const TSharedPtr<FReportItem>& Item : Items) Item->Evaluate();
			RebuildRows();
		}

		TSharedRef<ITableRow> GenerateRow(TSharedPtr<FReportRow> Row, const TSharedRef<STableViewBase>& OwnerTable)
		{
			if (!Row->Item.IsValid())
			{
				return SNew(STableRow<TSharedPtr<FReportRow>>, OwnerTable)
					.Padding(FMargin(4.f, 1.f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(Row->Text))
						.ToolTipText(FText::FromString(Row->Text))
						.ColorAndOpacity(Row->Color)
						.Font(FAppStyle::Get().GetFontStyle("SmallFont"))
					];
			}

			const TSharedPtr<FReportItem> Item = Row->Item;
			return SNew(STableRow<TSharedPtr<FReportRow>>, OwnerTable)
				.Padding(FMargin(2.f, 3.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
					[
						SNew(SCheckBox)
						.Visibility_Lambda([Item]() { return Item->NeedsSync() ? EVisibility::Visible : EVisibility::Hidden; })
						.IsChecked_Lambda([Item]() { return Item->bChecked ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([Item](ECheckBoxState State) { Item->bChecked = State == ECheckBoxState::Checked; })
					]
					+ SHorizontalBox::Slot().FillWidth(0.25f).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Item->Folder))
						.ToolTipText(FText::FromString(Item->Folder))
						.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.Margin(FMargin(0.f, 0.f, 8.f, 0.f))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SHorizontalBox::Slot().FillWidth(0.35f).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Item->Name))
						.ToolTipText_Lambda([Item]()
						{
							const UObject* Asset = Item->Asset.Get();
							return FText::FromString(FString::Printf(TEXT("%s\nBase: %s"), Asset ? *Asset->GetPathName() : TEXT("?"), *Item->BasePath));
						})
						.Font(FAppStyle::Get().GetFontStyle("BoldFont"))
					]
					+ SHorizontalBox::Slot().FillWidth(0.4f).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([Item]()
						{
							if (Item->bBaseMissing) return FText::FromString(FString::Printf(TEXT("Base missing or class changed: %s"), *Item->BasePath));
							FString Text = Item->Changes.Num() > 0 ? FString::Printf(TEXT("%d field(s) out of sync"), Item->Changes.Num()) : FString(TEXT("In sync"));
							if (Item->Stale.Num() > 0) Text += FString::Printf(TEXT(", %d stale override(s)"), Item->Stale.Num());
							return FText::FromString(Text);
						})
						.ColorAndOpacity_Lambda([Item]()
						{
							if (Item->bBaseMissing) return FSlateColor(FLinearColor(1.f, 0.25f, 0.25f));
							if (Item->NeedsSync()) return FSlateColor(FLinearColor(0.2f, 0.6f, 1.f));
							if (Item->HasProblem()) return FSlateColor(FLinearColor(1.f, 0.55f, 0.1f));
							return FSlateColor::UseSubduedForeground();
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SButton)
						.Text(FText::FromString(TEXT("Open")))
						.OnClicked_Lambda([Item]()
						{
							if (UObject* Asset = Item->Asset.Get())
							{
								GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
							}
							return FReply::Handled();
						})
					]
				];
		}
	};

	void OpenWindow(const FString& Title, TFunction<TArray<UObject*>()> Gather)
	{
		TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(Title))
			.ClientSize(FVector2D(1000.f, 600.f))
			.SupportsMinimize(false)
			[
				SNew(SBaseSyncReport).Gather(MoveTemp(Gather))
			];

		if (const TSharedPtr<SWindow> Root = FGlobalTabmanager::Get()->GetRootWindow())
		{
			FSlateApplication::Get().AddWindowAsNativeChild(Window, Root.ToSharedRef());
		}
		else
		{
			FSlateApplication::Get().AddWindow(Window);
		}
	}

	TArray<UObject*> LoadLinked(const TArray<FSoftObjectPath>& Paths)
	{
		TArray<UObject*> Linked;
		for (const FSoftObjectPath& Path : Paths)
		{
			UObject* Asset = Path.TryLoad();
			if (Asset && DataAssetSync::IsLinked(Asset)) Linked.AddUnique(Asset);
		}
		return Linked;
	}

	FDelegateHandle PathExtenderHandle;
	FDelegateHandle AssetExtenderHandle;
	FTSTicker::FDelegateHandle StartupTickerHandle;
	FDelegateHandle EngineLoopInitHandle;
	bool bEngineLoopInitComplete = false;
	TWeakPtr<SNotificationItem> StartupNotification;

	TSharedRef<FExtender> ExtendPathMenu(const TArray<FString>& SelectedPaths)
	{
		TSharedRef<FExtender> Extender = MakeShared<FExtender>();
		if (SelectedPaths.Num() == 0) return Extender;
		for (const FString& Path : SelectedPaths)
		{
			if (!DataAssetSync::IsLinkablePath(Path / TEXT(""))) return Extender;
		}

		Extender->AddMenuExtension(TEXT("PathViewFolderOptions"), EExtensionHook::After, nullptr,
			FMenuExtensionDelegate::CreateLambda([SelectedPaths](FMenuBuilder& Builder)
			{
				Builder.BeginSection(TEXT("SN2BaseSync"), FText::FromString(TEXT("Base Sync")));
				Builder.AddMenuEntry(
					FText::FromString(TEXT("Sync Linked Data Assets...")),
					FText::FromString(TEXT("Compare every linked data asset in this folder with its base and sync the ones that drifted")),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([SelectedPaths]() { OpenForPaths(SelectedPaths); })));
				Builder.EndSection();
			}));
		return Extender;
	}

	TSharedRef<FExtender> ExtendAssetMenu(const TArray<FAssetData>& SelectedAssets)
	{
		TSharedRef<FExtender> Extender = MakeShared<FExtender>();

		TArray<FSoftObjectPath> Paths;
		for (const FAssetData& AssetData : SelectedAssets)
		{
			const UClass* Class = AssetData.GetClass();
			if (Class && Class->IsChildOf(UDataAsset::StaticClass()) && DataAssetSync::IsLinkablePath(AssetData.PackageName.ToString()))
			{
				Paths.Add(AssetData.GetSoftObjectPath());
			}
		}
		if (Paths.Num() == 0) return Extender;

		Extender->AddMenuExtension(TEXT("GetAssetActions"), EExtensionHook::After, nullptr,
			FMenuExtensionDelegate::CreateLambda([Paths](FMenuBuilder& Builder)
			{
				Builder.AddMenuEntry(
					FText::FromString(TEXT("Sync with Base...")),
					FText::FromString(TEXT("Review and sync the selected linked data assets with their base assets")),
					FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Refresh")),
					FUIAction(FExecuteAction::CreateLambda([Paths]() { OpenForAssets(Paths); })));
			}));
		return Extender;
	}

	void RunStartupCheck()
	{
		const TArray<FSoftObjectPath> Tagged = DataAssetSync::FindTaggedAssets();
		if (Tagged.Num() == 0)
		{
			UE_LOG(LogTemp, Log, TEXT("Base sync startup check: no linked data assets in the asset registry"));
			return;
		}

		int32 NumOut = 0;
		for (UObject* Asset : LoadLinked(Tagged))
		{
			FReportItem Item = MakeItem(Asset);
			NumOut += Item.NeedsSync() || Item.HasProblem() ? 1 : 0;
		}
		UE_LOG(LogTemp, Log, TEXT("Base sync startup check: %d of %d linked data asset(s) differ from base"), NumOut, Tagged.Num());
		if (NumOut == 0) return;

		FNotificationInfo Info(FText::FromString(FString::Printf(
			TEXT("%d linked data asset(s) differ from their base game asset"), NumOut)));
		Info.SubText = FText::FromString(TEXT("The game data may have changed since they were last synced."));
		Info.bFireAndForget = false;
		Info.ButtonDetails.Add(FNotificationButtonInfo(
			FText::FromString(TEXT("Review")), FText::GetEmpty(),
			FSimpleDelegate::CreateLambda([Tagged]()
			{
				if (TSharedPtr<SNotificationItem> Item = StartupNotification.Pin()) { Item->ExpireAndFadeout(); }
				OpenForAssets(Tagged);
			}),
			SNotificationItem::CS_None));
		Info.ButtonDetails.Add(FNotificationButtonInfo(
			FText::FromString(TEXT("Dismiss")), FText::GetEmpty(),
			FSimpleDelegate::CreateLambda([]()
			{
				if (TSharedPtr<SNotificationItem> Item = StartupNotification.Pin()) { Item->ExpireAndFadeout(); }
			}),
			SNotificationItem::CS_None));
		StartupNotification = FSlateNotificationManager::Get().AddNotification(Info);
	}

	void ScheduleStartupCheck()
	{
		// Polls until the engine loop is up and the asset registry has finished its initial scan.
		StartupTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			if (!bEngineLoopInitComplete || IAssetRegistry::GetChecked().IsLoadingAssets()) return true;
			RunStartupCheck();
			return false;
		}), 2.f);
	}
}

void OpenForPaths(const TArray<FString>& PackagePaths)
{
	FString Title = TEXT("Base Sync");
	if (PackagePaths.Num() == 1) Title += TEXT(" - ") + PackagePaths[0];
	OpenWindow(Title, [PackagePaths]() { return DataAssetSync::GatherLinkedAssets(PackagePaths); });
}

void OpenForAssets(const TArray<FSoftObjectPath>& Assets)
{
	OpenWindow(TEXT("Base Sync"), [Assets]() { return LoadLinked(Assets); });
}

TArray<FString> SyncAssets(const TArray<UObject*>& Assets, bool bDryRun, bool bSave)
{
	TArray<FString> Lines;
	TArray<UPackage*> Packages;
	{
		TUniquePtr<FScopedTransaction> Transaction;
		if (!bDryRun && Assets.Num() > 0)
		{
			Transaction = MakeUnique<FScopedTransaction>(FText::FromString(TEXT("Sync data assets from base")));
		}

		for (UObject* Asset : Assets)
		{
			if (!Asset) continue;
			FReportItem Item = MakeItem(Asset);
			FString Line = Item.Folder / Item.Name + TEXT(": ");
			if (Item.bBaseMissing)
			{
				Line += TEXT("failed, base missing or class changed (") + Item.BasePath + TEXT(")");
			}
			else if (bDryRun)
			{
				Line += FString::Printf(TEXT("%d change(s)"), Item.Changes.Num());
				for (const DataAssetSync::FChange& Change : Item.Changes) Line += TEXT("\n    ") + Change.Path;
			}
			else
			{
				FString Error;
				const int32 Num = DataAssetSync::Sync(Asset, Error);
				Line += Num == INDEX_NONE ? TEXT("failed, ") + Error : FString::Printf(TEXT("synced %d field(s)"), Num);
				if (Num > 0) Packages.AddUnique(Asset->GetPackage());
			}
			if (Item.Stale.Num() > 0) Line += TEXT("; stale overrides: ") + FString::Join(Item.Stale, TEXT(", "));
			Lines.Add(Line);
		}
	}

	if (bSave && Packages.Num() > 0)
	{
		UEditorLoadingAndSavingUtils::SavePackages(Packages, true);
	}
	return Lines;
}

void Register()
{
	DataAssetSync::RegisterRegistryTag();

	FContentBrowserModule& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	auto PathExtender = FContentBrowserMenuExtender_SelectedPaths::CreateStatic(&ExtendPathMenu);
	PathExtenderHandle = PathExtender.GetHandle();
	ContentBrowser.GetAllPathViewContextMenuExtenders().Add(MoveTemp(PathExtender));

	auto AssetExtender = FContentBrowserMenuExtender_SelectedAssets::CreateStatic(&ExtendAssetMenu);
	AssetExtenderHandle = AssetExtender.GetHandle();
	ContentBrowser.GetAllAssetViewContextMenuExtenders().Add(MoveTemp(AssetExtender));

	if (GetDefault<USN2ModToolsSettings>()->bCheckLinkedDataAssetsOnStartup)
	{
		bEngineLoopInitComplete = GIsRunning;
		if (!bEngineLoopInitComplete)
		{
			EngineLoopInitHandle = FCoreDelegates::OnFEngineLoopInitComplete.AddLambda([]() { bEngineLoopInitComplete = true; });
		}
		ScheduleStartupCheck();
	}
}

void Unregister()
{
	DataAssetSync::UnregisterRegistryTag();
	FTSTicker::GetCoreTicker().RemoveTicker(StartupTickerHandle);

	FCoreDelegates::OnFEngineLoopInitComplete.Remove(EngineLoopInitHandle);

	if (FContentBrowserModule* ContentBrowser = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser")))
	{
		ContentBrowser->GetAllPathViewContextMenuExtenders().RemoveAll(
			[](const FContentBrowserMenuExtender_SelectedPaths& D) { return D.GetHandle() == PathExtenderHandle; });
		ContentBrowser->GetAllAssetViewContextMenuExtenders().RemoveAll(
			[](const FContentBrowserMenuExtender_SelectedAssets& D) { return D.GetHandle() == AssetExtenderHandle; });
	}
}
}
