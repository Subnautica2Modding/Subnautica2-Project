#pragma once

#include "CoreMinimal.h"

class UObject;

// Bulk base sync: a report window over many linked data assets, content browser and menu entry points, and a startup check.
namespace DataAssetSyncBulk
{
	void Register();
	void Unregister();

	// Report window over every linked data asset under the package paths.
	void OpenForPaths(const TArray<FString>& PackagePaths);

	// Report window over the given assets (unlinked ones are skipped).
	void OpenForAssets(const TArray<FSoftObjectPath>& Assets);

	// One line per asset: "Asset: N change(s)" plus stale/missing-base notes. Syncs and optionally saves unless dry run.
	TArray<FString> SyncAssets(const TArray<UObject*>& Assets, bool bDryRun, bool bSave);
}
