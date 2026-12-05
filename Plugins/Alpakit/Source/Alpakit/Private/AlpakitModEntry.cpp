#include "AlpakitModEntry.h"
#include "Alpakit.h"
#include "AlpakitSettings.h"
#include "AlpakitStyle.h"
#include "Slate.h"
#include "Async/Async.h"
#include "IUATHelperModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "AlpakitModListEntry"

void SAlpakitModEntry::Construct(const FArguments& Args, TSharedRef<IPlugin> InMod, TSharedRef<SAlpakitModEntryList> InOwner) {
    Mod = InMod;
	Owner = InOwner;

    UAlpakitSettings* Settings = UAlpakitSettings::Get();
    const FString PluginName = Mod->GetName();

    Checkbox = SNew(SCheckBox)
        .OnCheckStateChanged(this, &SAlpakitModEntry::OnEnableCheckboxChanged)
        .IsChecked(Settings->ModSelection.FindOrAdd(PluginName, false));

    ChildSlot[
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 5, 0).VAlign(VAlign_Center)[
            Checkbox.ToSharedRef()
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 5, 0).VAlign(VAlign_Center)[
            SNew(SButton)
            .Text(LOCTEXT("PackageModAlpakit", "Cook & Install"))
            .OnClicked_Lambda([this](){
                PackageMod(TArray<TSharedPtr<SAlpakitModEntry>>());
                return FReply::Handled();
            })
            .ToolTipText_Lambda([this](){
                return FText::FromString(FString::Printf(TEXT("Cook & install %s into the game"), *this->Mod->GetName()));
            })
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 5, 0).VAlign(VAlign_Center)[
            SNew(SCheckBox)
            .Visibility(PluginName == ModLibPluginName ? EVisibility::Collapsed : EVisibility::Visible)
            .IsChecked_Lambda([this]() {
                return DependsOnModLib() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
            })
            .OnCheckStateChanged(this, &SAlpakitModEntry::OnModLibDependencyChanged)
            .ToolTipText(LOCTEXT("ModLibDependencyTooltip", "Add SN2ModLib as a dependency in this plugin's .uplugin."))
            [
                SNew(STextBlock).Text(LOCTEXT("ModLibDependency", "Uses SN2ModLib"))
            ]
        ]
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[
            SNew(STextBlock)
            .Text_Lambda([InMod]() {
                const FString DisplayText = FString::Printf(TEXT("%s (%s)"), *InMod->GetDescriptor().FriendlyName, *InMod->GetName());
                return FText::FromString(DisplayText);
            })
            .HighlightText_Lambda([InOwner]() {
                return FText::FromString(InOwner->GetLastFilter());
            })
        ]
    ];
}

FText GetCurrentPlatformName() {
#if PLATFORM_WINDOWS
    return LOCTEXT("PlatformName_Windows", "Windows");
#elif PLATFORM_MAC
    return LOCTEXT("PlatformName_Mac", "Mac");
#elif PLATFORM_LINUX
    return LOCTEXT("PlatformName_Linux", "Linux");
#else
    return LOCTEXT("PlatformName_Other", "Other OS");
#endif
}

// Mods may only depend on /SN2ModLib/Public/
static void WarnOnModLibNonPublicReferences(const FString& PluginName) {
    if (PluginName == SAlpakitModEntry::ModLibPluginName) {
        return;
    }

    const FString ModLibRoot = TEXT("/") + SAlpakitModEntry::ModLibPluginName + TEXT("/");
    const FString ModLibPublicRoot = ModLibRoot + TEXT("Public/");

    IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
    TArray<FAssetData> ModAssets;
    AssetRegistry.GetAssetsByPath(FName(TEXT("/") + PluginName), ModAssets, true);

    TSet<FName> ModPackages;
    for (const FAssetData& Asset : ModAssets) {
        ModPackages.Add(Asset.PackageName);
    }

    TArray<FString> Offenders;
    for (const FName& Package : ModPackages) {
        TArray<FName> Dependencies;
        AssetRegistry.GetDependencies(Package, Dependencies, UE::AssetRegistry::EDependencyCategory::Package);
        for (const FName& Dependency : Dependencies) {
            const FString DependencyStr = Dependency.ToString();
            if (DependencyStr.StartsWith(ModLibRoot) && !DependencyStr.StartsWith(ModLibPublicRoot)) {
                Offenders.Add(FString::Printf(TEXT("%s -> %s"), *Package.ToString(), *DependencyStr));
            }
        }
    }

    if (Offenders.IsEmpty()) {
        return;
    }

    for (const FString& Offender : Offenders) {
        UE_LOG(LogAlpakit, Warning, TEXT("%s references non-public SN2ModLib content: %s"), *PluginName, *Offender);
    }

    FNotificationInfo Info(FText::Format(
        LOCTEXT("ModLibNonPublicRefs", "{0} references {1} SN2ModLib asset(s) outside /SN2ModLib/Public/. These can change between SN2ModLib releases and break your mod. See the Output Log for details."),
        FText::FromString(PluginName), FText::AsNumber(Offenders.Num())));
    Info.ExpireDuration = 10.0f;
    Info.bUseLargeFont = false;
    if (TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info)) {
        Notification->SetCompletionState(SNotificationItem::CS_Fail);
    }
}

void SAlpakitModEntry::PackageMod(const TArray<TSharedPtr<SAlpakitModEntry>>& NextEntries) const {
    UAlpakitSettings* Settings = UAlpakitSettings::Get();
    const FString PluginName = Mod->GetName();

    WarnOnModLibNonPublicReferences(PluginName);

    const FString ProjectPath = FPaths::IsProjectFilePathSet()
        ? FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath())
        : FPaths::RootDir() / FApp::GetProjectName() / FApp::GetProjectName() + TEXT(".uproject");

    // The game install dir is read from GameInstallDirectory.txt
    FString AdditionalUATArguments;
    if (Settings->LaunchGameAfterPacking == EAlpakitStartGameType::STEAM && NextEntries.Num() == 0) {
        AdditionalUATArguments.Append(TEXT("-LaunchGame "));
    }

    UE_LOG(LogAlpakit, Display, TEXT("Cook & install plugin \"%s\". %d remaining"), *PluginName, NextEntries.Num());

    // On source engine builds UAT does not search project/plugin folders for automation script modules
    // makes UAT compile Alpakit.Automation when its build record is missing or stale
    FString ScriptDirArgument;
    if (const TSharedPtr<IPlugin> AlpakitPlugin = IPluginManager::Get().FindPlugin(TEXT("Alpakit"))) {
        const FString ScriptDir = FPaths::ConvertRelativePathToFull(AlpakitPlugin->GetBaseDir() / TEXT("Source") / TEXT("Alpakit.Automation"));
        if (FPaths::DirectoryExists(ScriptDir)) {
            ScriptDirArgument = FString::Printf(TEXT("-ScriptDir=\"%s\" "), *ScriptDir);
        } else {
            UE_LOG(LogAlpakit, Warning, TEXT("Alpakit.Automation source directory not found at \"%s\"; UAT may fail to find the PackagePlugin command"), *ScriptDir);
        }
    }

    const FString CommandLine = FString::Printf(TEXT("-ScriptsForProject=\"%s\" %sPackagePlugin -Project=\"%s\" -PluginName=\"%s\" %s"),
                                                *ProjectPath, *ScriptDirArgument, *ProjectPath, *PluginName, *AdditionalUATArguments);

    const FText PlatformName = GetCurrentPlatformName();
    IUATHelperModule::Get().CreateUatTask(
        CommandLine,
        PlatformName,
        LOCTEXT("PackageModTaskName", "Cooking & Installing Mod"),
        LOCTEXT("PackageModTaskShortName", "Cook & Install Mod"),
        FAlpakitStyle::Get().GetBrush("Alpakit.OpenPluginWindow"),
        nullptr,
        NextEntries.Num() == 0 ? (IUATHelperModule::UatTaskResultCallack)nullptr : [NextEntries](FString resultType, double runTime) {
            AsyncTask(ENamedThreads::GameThread, [NextEntries]() {
                TSharedPtr<SAlpakitModEntry> NextMod = NextEntries[0];

                TArray<TSharedPtr<SAlpakitModEntry>> RemainingEntries = NextEntries.FilterByPredicate([NextMod](const TSharedPtr<SAlpakitModEntry>& X) {
                    return X != NextMod;
                });

                NextMod->PackageMod(RemainingEntries);
            });
        }
    );
}

void SAlpakitModEntry::OnEnableCheckboxChanged(ECheckBoxState NewState) {
    UAlpakitSettings* Settings = UAlpakitSettings::Get();
    const FString PluginName = Mod->GetName();

    Settings->ModSelection.Add(PluginName, NewState == ECheckBoxState::Checked);

    Settings->SaveSettings();
}

bool SAlpakitModEntry::DependsOnModLib() const {
    return Mod->GetDescriptor().Plugins.ContainsByPredicate([](const FPluginReferenceDescriptor& Ref) {
        return Ref.Name == ModLibPluginName;
    });
}

void SAlpakitModEntry::OnModLibDependencyChanged(ECheckBoxState NewState) {
    FPluginDescriptor Descriptor = Mod->GetDescriptor();
    Descriptor.Plugins.RemoveAll([](const FPluginReferenceDescriptor& Ref) {
        return Ref.Name == ModLibPluginName;
    });
    if (NewState == ECheckBoxState::Checked) {
        Descriptor.Plugins.Add(FPluginReferenceDescriptor(ModLibPluginName, true));
    }

    FText FailReason;
    if (!Mod->UpdateDescriptor(Descriptor, FailReason)) {
        UE_LOG(LogAlpakit, Error, TEXT("Failed to update %s.uplugin: %s"), *Mod->GetName(), *FailReason.ToString());
    }
}

#undef LOCTEXT_NAMESPACE
