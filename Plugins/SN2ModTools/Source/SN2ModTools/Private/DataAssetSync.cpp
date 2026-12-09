#include "DataAssetSync.h"

#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "Serialization/FindReferencersArchive.h"
#include "ScopedTransaction.h"
#include "Algo/Unique.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "Engine/DataAsset.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/ScopedSlowTask.h"
#include "UObject/AssetRegistryTagsContext.h"

namespace DataAssetSync
{
namespace
{
	const FName BaseKey(TEXT("SN2Sync.Base"));
	const FName OverridesKey(TEXT("SN2Sync.Overrides"));
	const FName AssetBundleDataName(TEXT("AssetBundleData"));

	struct FCacheEntry
	{
		bool bLinked = false;
		TSet<FString> Overrides;
		TSet<FString> DiffPaths;
	};

	TMap<TWeakObjectPtr<const UObject>, FCacheEntry>& GetCache()
	{
		static TMap<TWeakObjectPtr<const UObject>, FCacheEntry> Cache;
		return Cache;
	}

	FMetaData* GetMeta(const UObject* Asset)
	{
		UPackage* Package = Asset ? Asset->GetPackage() : nullptr;
		return Package ? &Package->GetMetaData() : nullptr;
	}

	// Structs compared and copied as one value unless an override sits beneath them.
	bool IsLeafStruct(const UScriptStruct* Struct)
	{
		if (!Struct || (Struct->StructFlags & STRUCT_IdenticalNative))
		{
			return true;
		}
		if (Struct->GetOutermost()->GetFName() == TEXT("/Script/CoreUObject"))
		{
			return true;
		}
		int32 NumProps = 0;
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (++NumProps > 1)
			{
				return false;
			}
		}
		return true;
	}

	bool IsInstancedObjectProperty(const FProperty* Property)
	{
		return Property->IsA<FObjectProperty>()
			&& Property->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance);
	}

	bool ValueIdentical(const FProperty* Property, const void* A, const void* B, int32 Depth);

	bool ObjectsIdentical(const UObject* A, const UObject* B, int32 Depth)
	{
		if (A == B) return true;
		if (!A || !B || A->GetClass() != B->GetClass() || Depth > 8) return false;

		for (TFieldIterator<FProperty> It(A->GetClass()); It; ++It)
		{
			if (!ShouldSyncProperty(*It)) continue;
			for (int32 Idx = 0; Idx < It->ArrayDim; ++Idx)
			{
				if (!ValueIdentical(*It, It->ContainerPtrToValuePtr<void>(A, Idx), It->ContainerPtrToValuePtr<void>(B, Idx), Depth + 1))
				{
					return false;
				}
			}
		}
		return true;
	}

	// Compares one element; instanced subobjects are compared by content instead of pointer.
	bool ValueIdentical(const FProperty* Property, const void* A, const void* B, int32 Depth)
	{
		if (!Property->ContainsInstancedObjectProperty())
		{
			return Property->Identical(A, B, PPF_None);
		}

		if (IsInstancedObjectProperty(Property))
		{
			const FObjectProperty* ObjProp = CastFieldChecked<FObjectProperty>(Property);
			return ObjectsIdentical(ObjProp->GetObjectPropertyValue(A), ObjProp->GetObjectPropertyValue(B), Depth);
		}

		if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
		{
			for (TFieldIterator<FProperty> It(StructProp->Struct); It; ++It)
			{
				for (int32 Idx = 0; Idx < It->ArrayDim; ++Idx)
				{
					if (!ValueIdentical(*It, It->ContainerPtrToValuePtr<void>(A, Idx), It->ContainerPtrToValuePtr<void>(B, Idx), Depth))
					{
						return false;
					}
				}
			}
			return true;
		}

		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper HelperA(ArrayProp, A);
			FScriptArrayHelper HelperB(ArrayProp, B);
			if (HelperA.Num() != HelperB.Num()) return false;
			for (int32 Idx = 0; Idx < HelperA.Num(); ++Idx)
			{
				if (!ValueIdentical(ArrayProp->Inner, HelperA.GetRawPtr(Idx), HelperB.GetRawPtr(Idx), Depth))
				{
					return false;
				}
			}
			return true;
		}

		return Property->Identical(A, B, PPF_None);
	}

	bool AllIdentical(const FProperty* Property, const void* A, const void* B)
	{
		for (int32 Idx = 0; Idx < Property->ArrayDim; ++Idx)
		{
			const int32 Offset = Idx * Property->GetElementSize();
			if (!ValueIdentical(Property, static_cast<const uint8*>(A) + Offset, static_cast<const uint8*>(B) + Offset, 0))
			{
				return false;
			}
		}
		return true;
	}

	FString ExportValue(const FProperty* Property, const void* Value)
	{
		FString Text;
		Property->ExportText_Direct(Text, Value, nullptr, nullptr, PPF_None);
		if (Text.Len() > 200)
		{
			Text = Text.Left(200) + TEXT("...");
		}
		return Text;
	}

	bool HasOverrideBeneath(const TSet<FString>& Overrides, const FString& Path)
	{
		const FString Prefix = Path + TEXT(".");
		for (const FString& Override : Overrides)
		{
			if (Override.StartsWith(Prefix)) return true;
		}
		return false;
	}

	struct FWalkContext
	{
		const TSet<FString>* Overrides = nullptr;
		bool bApply = false;
		TArray<FChange>* Changes = nullptr;
	};

	void WalkStruct(const UStruct* Struct, void* Dst, const void* Src, const FString& Prefix, FWalkContext& Ctx)
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			FProperty* Property = *It;
			if (!ShouldSyncProperty(Property)) continue;

			const FString Path = Prefix.IsEmpty() ? Property->GetName() : Prefix + TEXT(".") + Property->GetName();
			if (Ctx.Overrides && Ctx.Overrides->Contains(Path)) continue;

			void* DstValue = Property->ContainerPtrToValuePtr<void>(Dst);
			const void* SrcValue = Property->ContainerPtrToValuePtr<void>(Src);

			const FStructProperty* StructProp = CastField<FStructProperty>(Property);
			if (StructProp && Property->ArrayDim == 1
				&& (!IsLeafStruct(StructProp->Struct) || (Ctx.Overrides && HasOverrideBeneath(*Ctx.Overrides, Path))))
			{
				WalkStruct(StructProp->Struct, DstValue, SrcValue, Path, Ctx);
				continue;
			}

			if (AllIdentical(Property, DstValue, SrcValue)) continue;

			if (Ctx.Changes)
			{
				Ctx.Changes->Add({ Path, ExportValue(Property, DstValue), ExportValue(Property, SrcValue) });
			}
			if (Ctx.bApply)
			{
				Property->CopyCompleteValue(DstValue, SrcValue);
			}
		}
	}

	bool ResolvePath(const UStruct* Struct, const FString& Path)
	{
		TArray<FString> Parts;
		Path.ParseIntoArray(Parts, TEXT("."));
		for (int32 Idx = 0; Idx < Parts.Num(); ++Idx)
		{
			const FProperty* Property = Struct ? FindFProperty<FProperty>(Struct, *Parts[Idx]) : nullptr;
			if (!Property || !ShouldSyncProperty(Property)) return false;
			if (Idx + 1 < Parts.Num())
			{
				const FStructProperty* StructProp = CastField<FStructProperty>(Property);
				if (!StructProp || Property->ArrayDim != 1) return false;
				Struct = StructProp->Struct;
			}
		}
		return Parts.Num() > 0;
	}

	TArray<UObject*> GetReferencedSubobjects(UObject* Asset, UObject* Outer, bool bRecursive)
	{
		TArray<UObject*> Subobjects;
		GetObjectsWithOuter(Outer, Subobjects, bRecursive);
		if (Subobjects.Num() == 0) return Subobjects;

		TMap<UObject*, int32> Counts;
		FFindReferencersArchive Finder(Asset, Subobjects);
		Finder.GetReferenceCounts(Counts);

		TArray<UObject*> Result;
		for (const TPair<UObject*, int32>& Pair : Counts)
		{
			if (Pair.Value > 0) Result.Add(Pair.Key);
		}
		return Result;
	}

	// Duplicates base subobjects the asset now points at into the asset, and drops its own subobjects nothing references anymore.
	void FixupInstancedReferences(UObject* Asset, UObject* Base, const TArray<UObject*>& OwnReferencedBefore)
	{
		const TArray<UObject*> BaseRefs = GetReferencedSubobjects(Asset, Base, true);
		TSet<UObject*> BaseRefSet(BaseRefs);

		TMap<UObject*, UObject*> Replacements;
		for (UObject* Ref : BaseRefs)
		{
			bool bOuterReferenced = false;
			for (UObject* Outer = Ref->GetOuter(); Outer && Outer != Base; Outer = Outer->GetOuter())
			{
				bOuterReferenced |= BaseRefSet.Contains(Outer);
			}
			if (bOuterReferenced) continue;

			const FName Name = MakeUniqueObjectName(Asset, Ref->GetClass(), Ref->GetFName());
			FObjectDuplicationParameters Params = InitStaticDuplicateObjectParams(Ref, Asset, Name);
			TMap<UObject*, UObject*> Created;
			Params.CreatedObjects = &Created;
			UObject* Dup = StaticDuplicateObjectEx(Params);
			Dup->SetFlags(RF_Transactional);
			Replacements.Append(Created);
			Replacements.Add(Ref, Dup);
		}

		if (Replacements.Num() > 0)
		{
			FArchiveReplaceObjectRef<UObject> Replacer(Asset, Replacements,
				EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef);
		}

		if (OwnReferencedBefore.Num() > 0)
		{
			TArray<UObject*> Candidates = OwnReferencedBefore;
			TMap<UObject*, int32> Counts;
			FFindReferencersArchive Finder(Asset, Candidates);
			Finder.GetReferenceCounts(Counts);
			for (UObject* Old : OwnReferencedBefore)
			{
				if (Counts.FindRef(Old) == 0)
				{
					Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_DoNotDirty);
					Old->ClearFlags(RF_Public | RF_Standalone);
				}
			}
		}
	}

	FCacheEntry& GetEntry(const UObject* Asset)
	{
		TMap<TWeakObjectPtr<const UObject>, FCacheEntry>& Cache = GetCache();
		if (FCacheEntry* Found = Cache.Find(Asset))
		{
			return *Found;
		}

		FCacheEntry Entry;
		Entry.bLinked = IsLinked(Asset);
		if (Entry.bLinked)
		{
			Entry.Overrides = TSet<FString>(GetOverrides(Asset));
			if (const UObject* Base = LoadBase(Asset))
			{
				for (const FChange& Change : Diff(Asset, Base))
				{
					Entry.DiffPaths.Add(Change.Path);
				}
			}
		}
		return Cache.Add(Asset, MoveTemp(Entry));
	}

	void NotifyChanged(UObject* Asset)
	{
		InvalidateCache(Asset);
		OnLinkChanged().Broadcast(Asset);
	}
}

bool ShouldSyncProperty(const FProperty* Property)
{
	return Property
		&& !Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)
		&& Property->GetFName() != AssetBundleDataName;
}

bool IsLinkablePath(const FString& PackageName)
{
	if (PackageName.StartsWith(TEXT("/Game/Mods/"))) return true;
	return !PackageName.StartsWith(TEXT("/Game/")) && !PackageName.StartsWith(TEXT("/Script/"))
		&& !PackageName.StartsWith(TEXT("/Engine/")) && !PackageName.StartsWith(TEXT("/Temp/"));
}

bool IsLinkable(const UObject* Asset)
{
	if (!Asset || Asset->IsTemplate() || !Asset->IsAsset()) return false;

	const UPackage* Package = Asset->GetPackage();
	return Package && !Package->HasAnyPackageFlags(PKG_Cooked) && IsLinkablePath(Package->GetName());
}

const FName LinkTagName(TEXT("SN2SyncBase"));

namespace
{
	FDelegateHandle RegistryTagHandle;

	void AddLinkTag(FAssetRegistryTagsContext Context)
	{
		if (Context.IsCooking()) return;

		const UObject* Object = Context.GetObject();
		if (!Object || !Object->IsAsset()) return;

		UPackage* Package = Object->GetPackage();
		if (!Package || Package->HasAnyPackageFlags(PKG_Cooked)) return;

		FMetaData& Meta = Package->GetMetaData();
		if (Meta.HasValue(Object, BaseKey))
		{
			Context.AddTag(UObject::FAssetRegistryTag(LinkTagName, Meta.GetValue(Object, BaseKey), UObject::FAssetRegistryTag::TT_Hidden));
		}
	}
}

void RegisterRegistryTag()
{
	RegistryTagHandle = UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.AddStatic(&AddLinkTag);
}

void UnregisterRegistryTag()
{
	UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.Remove(RegistryTagHandle);
}

TArray<FSoftObjectPath> FindTaggedAssets()
{
	FARFilter Filter;
	Filter.TagsAndValues.Add(LinkTagName);

	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssets(Filter, Assets);

	TArray<FSoftObjectPath> Paths;
	for (const FAssetData& Asset : Assets)
	{
		if (IsLinkablePath(Asset.PackageName.ToString())) Paths.Add(Asset.GetSoftObjectPath());
	}
	return Paths;
}

TArray<UObject*> GatherLinkedAssets(const TArray<FString>& PackagePaths)
{
	FARFilter Filter;
	Filter.bRecursivePaths = true;
	Filter.bRecursiveClasses = true;
	Filter.ClassPaths.Add(UDataAsset::StaticClass()->GetClassPathName());
	for (const FString& Path : PackagePaths)
	{
		FString Clean = Path;
		Clean.RemoveFromEnd(TEXT("/"));
		if (!Clean.IsEmpty() && IsLinkablePath(Clean + TEXT("/"))) Filter.PackagePaths.Add(*Clean);
	}

	TArray<UObject*> Linked;
	if (Filter.PackagePaths.Num() == 0) return Linked;

	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssets(Filter, Assets);

	FScopedSlowTask SlowTask(Assets.Num(), FText::FromString(TEXT("Finding linked data assets...")));
	SlowTask.MakeDialogDelayed(0.5f);
	for (const FAssetData& AssetData : Assets)
	{
		SlowTask.EnterProgressFrame(1.f);
		UObject* Asset = AssetData.GetAsset();
		if (Asset && IsLinked(Asset)) Linked.Add(Asset);
	}
	return Linked;
}

TArray<FString> GetModContentPaths()
{
	TArray<FString> Paths;
	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetEnabledPluginsWithContent())
	{
		if (Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project)
		{
			Paths.Add(Plugin->GetMountedAssetPath());
		}
	}
	Paths.Add(TEXT("/Game/Mods/"));
	return Paths;
}

FString GetBasePath(const UObject* Asset)
{
	FMetaData* Meta = GetMeta(Asset);
	return Meta && Meta->HasValue(Asset, BaseKey) ? Meta->GetValue(Asset, BaseKey) : FString();
}

bool IsLinked(const UObject* Asset)
{
	return IsLinkable(Asset) && !GetBasePath(Asset).IsEmpty();
}

UObject* LoadBase(const UObject* Asset)
{
	const FString Path = GetBasePath(Asset);
	if (Path.IsEmpty()) return nullptr;

	UObject* Base = FSoftObjectPath(Path).TryLoad();
	return Base && Base != Asset && Base->GetClass() == Asset->GetClass() ? Base : nullptr;
}

bool Link(UObject* Asset, UObject* Base, bool bDetectOverrides, FString& OutError)
{
	if (!IsLinkable(Asset))
	{
		OutError = TEXT("Asset can't be linked (cooked, /Game or not an asset)");
		return false;
	}
	if (!Base || Base == Asset)
	{
		OutError = TEXT("Invalid base asset");
		return false;
	}
	if (Base->GetClass() != Asset->GetClass())
	{
		OutError = FString::Printf(TEXT("Class mismatch: %s vs %s"), *Asset->GetClass()->GetName(), *Base->GetClass()->GetName());
		return false;
	}

	GetMeta(Asset)->SetValue(Asset, BaseKey, *FSoftObjectPath(Base).ToString());
	if (bDetectOverrides)
	{
		TArray<FString> Paths;
		for (const FChange& Change : Diff(Asset, Base))
		{
			Paths.Add(Change.Path);
		}
		SetOverrides(Asset, MoveTemp(Paths));
	}
	Asset->MarkPackageDirty();
	NotifyChanged(Asset);
	return true;
}

void Unlink(UObject* Asset)
{
	if (FMetaData* Meta = GetMeta(Asset))
	{
		Meta->RemoveValue(Asset, BaseKey);
		Meta->RemoveValue(Asset, OverridesKey);
		Asset->MarkPackageDirty();
	}
	NotifyChanged(Asset);
}

TArray<FString> GetOverrides(const UObject* Asset)
{
	TArray<FString> Paths;
	FMetaData* Meta = GetMeta(Asset);
	if (Meta && Meta->HasValue(Asset, OverridesKey))
	{
		Meta->GetValue(Asset, OverridesKey).ParseIntoArray(Paths, TEXT(";"));
	}
	return Paths;
}

void SetOverrides(UObject* Asset, TArray<FString> Paths)
{
	FMetaData* Meta = GetMeta(Asset);
	if (!Meta) return;

	Paths.Sort();
	Paths.SetNum(Algo::Unique(Paths));
	if (Paths.Num() == 0)
	{
		Meta->RemoveValue(Asset, OverridesKey);
	}
	else
	{
		Meta->SetValue(Asset, OverridesKey, *FString::Join(Paths, TEXT(";")));
	}
	Asset->MarkPackageDirty();
	NotifyChanged(Asset);
}

bool SetOverride(UObject* Asset, const FString& Path, bool bOverride)
{
	if (!IsLinked(Asset) || Path.IsEmpty()) return false;

	TArray<FString> Paths = GetOverrides(Asset);
	const bool bHad = Paths.Contains(Path);
	if (bHad == bOverride) return false;

	if (bOverride)
	{
		// A whole-value override replaces any finer ones beneath it.
		const FString Prefix = Path + TEXT(".");
		Paths.RemoveAll([&Prefix](const FString& P) { return P.StartsWith(Prefix); });
		Paths.Add(Path);
	}
	else
	{
		Paths.Remove(Path);
	}
	SetOverrides(Asset, MoveTemp(Paths));
	return true;
}

TArray<FString> GetStaleOverrides(const UObject* Asset)
{
	TArray<FString> Stale;
	for (const FString& Path : GetOverrides(Asset))
	{
		if (!ResolvePath(Asset->GetClass(), Path)) Stale.Add(Path);
	}
	return Stale;
}

TArray<FChange> Diff(const UObject* A, const UObject* B)
{
	TArray<FChange> Changes;
	if (!A || !B || A->GetClass() != B->GetClass()) return Changes;

	FWalkContext Ctx;
	Ctx.Changes = &Changes;
	WalkStruct(A->GetClass(), const_cast<UObject*>(A), B, FString(), Ctx);
	return Changes;
}

TArray<FChange> Preview(const UObject* Asset)
{
	TArray<FChange> Changes;
	const UObject* Base = LoadBase(Asset);
	if (!Base) return Changes;

	const TSet<FString> Overrides(GetOverrides(Asset));
	FWalkContext Ctx;
	Ctx.Overrides = &Overrides;
	Ctx.Changes = &Changes;
	WalkStruct(Asset->GetClass(), const_cast<UObject*>(Asset), Base, FString(), Ctx);
	return Changes;
}

int32 Sync(UObject* Asset, FString& OutError)
{
	if (!IsLinked(Asset))
	{
		OutError = TEXT("Asset is not linked to a base");
		return INDEX_NONE;
	}
	UObject* Base = LoadBase(Asset);
	if (!Base)
	{
		OutError = FString::Printf(TEXT("Base asset '%s' is missing or has a different class"), *GetBasePath(Asset));
		return INDEX_NONE;
	}

	const TArray<FChange> Changes = Preview(Asset);
	if (Changes.Num() == 0) return 0;

	FScopedTransaction Transaction(FText::FromString(FString::Printf(TEXT("Sync %s from base"), *Asset->GetName())));
	Asset->Modify();
	Asset->PreEditChange(nullptr);

	const TArray<UObject*> OwnReferencedBefore = GetReferencedSubobjects(Asset, Asset, false);

	const TSet<FString> Overrides(GetOverrides(Asset));
	FWalkContext Ctx;
	Ctx.Overrides = &Overrides;
	Ctx.bApply = true;
	WalkStruct(Asset->GetClass(), Asset, Base, FString(), Ctx);

	FixupInstancedReferences(Asset, Base, OwnReferencedBefore);

	Asset->PostEditChange();
	Asset->MarkPackageDirty();
	NotifyChanged(Asset);
	return Changes.Num();
}

ERowState GetRowState(const UObject* Asset, const FString& Path)
{
	const FCacheEntry& Entry = GetEntry(Asset);
	if (!Entry.bLinked || Path.IsEmpty()) return ERowState::None;

	if (Entry.Overrides.Contains(Path)) return ERowState::Overridden;

	for (int32 Dot = Path.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromEnd); Dot != INDEX_NONE;
		Dot = Path.Left(Dot).Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromEnd))
	{
		if (Entry.Overrides.Contains(Path.Left(Dot))) return ERowState::InheritedOverride;
	}

	if (HasOverrideBeneath(Entry.Overrides, Path)) return ERowState::PartialOverride;

	const FString Prefix = Path + TEXT(".");
	for (const FString& DiffPath : Entry.DiffPaths)
	{
		if (DiffPath == Path || DiffPath.StartsWith(Prefix) || Path.StartsWith(DiffPath + TEXT(".")))
		{
			return ERowState::Changed;
		}
	}
	return ERowState::Synced;
}

void GetSummary(const UObject* Asset, int32& OutNumOverrides, int32& OutNumChanged, int32& OutNumStale)
{
	const FCacheEntry& Entry = GetEntry(Asset);
	OutNumOverrides = Entry.Overrides.Num();
	OutNumChanged = 0;
	OutNumStale = 0;
	for (const FString& DiffPath : Entry.DiffPaths)
	{
		OutNumChanged += GetRowState(Asset, DiffPath) == ERowState::Changed ? 1 : 0;
	}
	for (const FString& Override : Entry.Overrides)
	{
		OutNumStale += ResolvePath(Asset->GetClass(), Override) ? 0 : 1;
	}
}

void InvalidateCache(const UObject* Asset)
{
	if (!Asset)
	{
		GetCache().Reset();
		return;
	}
	for (const UObject* Obj = Asset; Obj; Obj = Obj->GetOuter())
	{
		GetCache().Remove(Obj);
	}
}

FOnLinkChanged& OnLinkChanged()
{
	static FOnLinkChanged Delegate;
	return Delegate;
}
}
