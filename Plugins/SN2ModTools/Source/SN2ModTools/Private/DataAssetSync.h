#pragma once

#include "CoreMinimal.h"

class UObject;

// Links a mod asset to a base game asset and copies the base's property values into it, skipping overridden property paths.
// Paths are dot-separated property names (e.g. "ItemAnimation.HolsterTime"); container elements are never addressed individually.
namespace DataAssetSync
{
	struct FChange
	{
		FString Path;
		FString Current;
		FString Base;
	};

	// True for uncooked assets in mod content (plugins or /Game/Mods), never base game, engine or script packages.
	bool IsLinkable(const UObject* Asset);
	bool IsLinkablePath(const FString& PackageName);

	// Asset registry tag holding the base path, written on save so linked assets can be found without loading them.
	extern const FName LinkTagName;
	void RegisterRegistryTag();
	void UnregisterRegistryTag();

	// Linked assets known to the asset registry through the tag.
	TArray<FSoftObjectPath> FindTaggedAssets();

	// Loads every data asset under the paths and returns the linked ones (also finds assets saved before the tag existed).
	TArray<UObject*> GatherLinkedAssets(const TArray<FString>& PackagePaths);

	// Content roots of project plugins plus /Game/Mods.
	TArray<FString> GetModContentPaths();

	FString GetBasePath(const UObject* Asset);
	UObject* LoadBase(const UObject* Asset);
	bool IsLinked(const UObject* Asset);

	bool Link(UObject* Asset, UObject* Base, bool bDetectOverrides, FString& OutError);
	void Unlink(UObject* Asset);

	TArray<FString> GetOverrides(const UObject* Asset);
	void SetOverrides(UObject* Asset, TArray<FString> Paths);
	bool SetOverride(UObject* Asset, const FString& Path, bool bOverride);

	// Override paths that no longer resolve to a property of the asset's class.
	TArray<FString> GetStaleOverrides(const UObject* Asset);

	// Property paths whose values differ between A and B (same class required).
	TArray<FChange> Diff(const UObject* A, const UObject* B);

	// Changes a sync would make, overrides excluded.
	TArray<FChange> Preview(const UObject* Asset);

	// Copies non-overridden values from the base. Returns the number of changed paths, or INDEX_NONE on error.
	int32 Sync(UObject* Asset, FString& OutError);

	// Cached state for the details panel.
	enum class ERowState : uint8 { None, Synced, Changed, Overridden, InheritedOverride, PartialOverride };
	ERowState GetRowState(const UObject* Asset, const FString& Path);
	void GetSummary(const UObject* Asset, int32& OutNumOverrides, int32& OutNumChanged, int32& OutNumStale);
	void InvalidateCache(const UObject* Asset = nullptr);

	// Fires when an asset's link or overrides change.
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnLinkChanged, UObject*);
	FOnLinkChanged& OnLinkChanged();

	bool ShouldSyncProperty(const FProperty* Property);
}
