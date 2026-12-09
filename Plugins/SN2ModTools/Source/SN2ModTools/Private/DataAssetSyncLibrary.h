#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DataAssetSyncLibrary.generated.h"

// Editor scripting access to base-asset sync.
UCLASS()
class UDataAssetSyncLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static bool LinkToBase(UObject* Asset, UObject* Base, bool bDetectOverrides, FString& Error);

	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static void UnlinkFromBase(UObject* Asset);

	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static FString GetBasePath(UObject* Asset);

	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static TArray<FString> GetOverrides(UObject* Asset);

	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static bool SetOverride(UObject* Asset, const FString& Path, bool bOverride);

	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static TArray<FString> GetStaleOverrides(UObject* Asset);

	// "Path: current -> base" for every change a sync would make.
	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static TArray<FString> PreviewSync(UObject* Asset);

	// "Path: a -> b" for every differing property path.
	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static TArray<FString> DiffAssets(UObject* A, UObject* B);

	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static int32 SyncFromBase(UObject* Asset, FString& Error);

	// Syncs every linked data asset under the package paths (all mods when empty). One report line per asset.
	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static TArray<FString> SyncLinkedAssetsInPaths(const TArray<FString>& PackagePaths, bool bDryRun, bool bSave);

	// Linked assets the asset registry knows about through the saved tag.
	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static TArray<FString> FindTaggedLinkedAssets();

	UFUNCTION(BlueprintCallable, Category = "SN2 Mod Tools|Base Sync")
	static void OpenSyncWindowForPaths(const TArray<FString>& PackagePaths);
};
