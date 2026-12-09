#include "DataAssetSyncLibrary.h"
#include "DataAssetSync.h"
#include "DataAssetSyncBulk.h"

namespace
{
	TArray<FString> FormatChanges(const TArray<DataAssetSync::FChange>& Changes)
	{
		TArray<FString> Lines;
		for (const DataAssetSync::FChange& Change : Changes)
		{
			Lines.Add(FString::Printf(TEXT("%s: %s -> %s"), *Change.Path, *Change.Current, *Change.Base));
		}
		return Lines;
	}
}

bool UDataAssetSyncLibrary::LinkToBase(UObject* Asset, UObject* Base, bool bDetectOverrides, FString& Error)
{
	return DataAssetSync::Link(Asset, Base, bDetectOverrides, Error);
}

void UDataAssetSyncLibrary::UnlinkFromBase(UObject* Asset)
{
	DataAssetSync::Unlink(Asset);
}

FString UDataAssetSyncLibrary::GetBasePath(UObject* Asset)
{
	return DataAssetSync::GetBasePath(Asset);
}

TArray<FString> UDataAssetSyncLibrary::GetOverrides(UObject* Asset)
{
	return DataAssetSync::GetOverrides(Asset);
}

bool UDataAssetSyncLibrary::SetOverride(UObject* Asset, const FString& Path, bool bOverride)
{
	return DataAssetSync::SetOverride(Asset, Path, bOverride);
}

TArray<FString> UDataAssetSyncLibrary::GetStaleOverrides(UObject* Asset)
{
	return DataAssetSync::GetStaleOverrides(Asset);
}

TArray<FString> UDataAssetSyncLibrary::PreviewSync(UObject* Asset)
{
	return FormatChanges(DataAssetSync::Preview(Asset));
}

TArray<FString> UDataAssetSyncLibrary::DiffAssets(UObject* A, UObject* B)
{
	return FormatChanges(DataAssetSync::Diff(A, B));
}

int32 UDataAssetSyncLibrary::SyncFromBase(UObject* Asset, FString& Error)
{
	return DataAssetSync::Sync(Asset, Error);
}

TArray<FString> UDataAssetSyncLibrary::SyncLinkedAssetsInPaths(const TArray<FString>& PackagePaths, bool bDryRun, bool bSave)
{
	const TArray<FString> Paths = PackagePaths.Num() > 0 ? PackagePaths : DataAssetSync::GetModContentPaths();
	return DataAssetSyncBulk::SyncAssets(DataAssetSync::GatherLinkedAssets(Paths), bDryRun, bSave);
}

TArray<FString> UDataAssetSyncLibrary::FindTaggedLinkedAssets()
{
	TArray<FString> Result;
	for (const FSoftObjectPath& Path : DataAssetSync::FindTaggedAssets())
	{
		Result.Add(Path.ToString());
	}
	return Result;
}

void UDataAssetSyncLibrary::OpenSyncWindowForPaths(const TArray<FString>& PackagePaths)
{
	DataAssetSyncBulk::OpenForPaths(PackagePaths.Num() > 0 ? PackagePaths : DataAssetSync::GetModContentPaths());
}
