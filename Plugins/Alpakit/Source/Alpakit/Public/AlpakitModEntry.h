#pragma once
#include "AlpakitModEntryList.h"
#include "Interfaces/IPluginManager.h"

/**
 * Entry of a plugin within the plugin list of the Alpakit window
 */
class SAlpakitModEntry : public SCompoundWidget {
    SLATE_BEGIN_ARGS(SAlpakitModEntry) {}
    SLATE_END_ARGS()

    void Construct(const FArguments& Args, TSharedRef<IPlugin> InMod, TSharedRef<SAlpakitModEntryList> InOwner);

    void PackageMod(const TArray<TSharedPtr<SAlpakitModEntry>>& NextEntries) const;
    void OnEnableCheckboxChanged(ECheckBoxState NewState);
    void OnModLibDependencyChanged(ECheckBoxState NewState);
    bool DependsOnModLib() const;

    static inline const FString ModLibPluginName = TEXT("SN2ModLib");

    FORCEINLINE bool IsSelected() {
        return Checkbox && Checkbox->IsChecked();
    }

    FORCEINLINE void SetSelected(bool bInSelected) {
        if (Checkbox) {
            Checkbox->SetIsChecked(bInSelected);
        }
    }

private:
    TSharedPtr<IPlugin> Mod;
    TSharedPtr<SAlpakitModEntryList> Owner;
    TSharedPtr<class SCheckBox> Checkbox;
};
