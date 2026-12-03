#include "ActorGuidFixup.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Misc/CoreDelegates.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogSN2ActorGuid, Log, All);

namespace ActorGuidFixup
{
	/** Game classes whose placed instances need a unique, persistent FGuid. */
	struct FGuidPropertySpec
	{
		const TCHAR* ClassPath;
		const TCHAR* PropertyName;
	};

	static const FGuidPropertySpec GSpecs[] =
	{
		// Save key for world-pop pickups (the class implements UWECustomActorUIDInterface / UWEPersistentPickupInterface).
		{ TEXT("/Script/UWEWorldPopulation2.UWEWorldPopResourceBaseActor"), TEXT("ResourceId") },
	};

	struct FResolvedSpec
	{
		TWeakObjectPtr<UClass> Class;
		FStructProperty* Property = nullptr;
	};

	// Suzie generates the game classes during its own PostEngineInit, so resolve lazily on first use.
	static const TArray<FResolvedSpec>& GetResolvedSpecs()
	{
		static TArray<FResolvedSpec> Resolved;
		static bool bResolved = false;
		if (bResolved)
		{
			return Resolved;
		}

		bool bAllFound = true;
		Resolved.Reset();
		for (const FGuidPropertySpec& Spec : GSpecs)
		{
			UClass* Class = FindObject<UClass>(nullptr, Spec.ClassPath);
			FStructProperty* Prop = Class ? FindFProperty<FStructProperty>(Class, Spec.PropertyName) : nullptr;
			if (!Prop || Prop->Struct != TBaseStructure<FGuid>::Get())
			{
				bAllFound = false;
				continue;
			}
			Resolved.Add({ Class, Prop });
		}

		// Keep retrying until every class exists; once they do, the result never changes.
		bResolved = bAllFound;
		return Resolved;
	}

	static bool IsEditableInstance(const AActor* Actor)
	{
		if (!IsValid(Actor) || Actor->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
		{
			return false;
		}
		const UWorld* World = Actor->GetWorld();
		return World && World->WorldType == EWorldType::Editor;
	}

	static FGuid* GetGuid(AActor* Actor, const FResolvedSpec& Spec)
	{
		const UClass* Class = Spec.Class.Get();
		return (Class && Actor->IsA(Class)) ? Spec.Property->ContainerPtrToValuePtr<FGuid>(Actor) : nullptr;
	}

	/** Returns true if Guid is used by any other loaded actor of the same spec in the world. */
	static bool IsUsedElsewhere(UWorld* World, const AActor* Self, const FResolvedSpec& Spec, const FGuid& Guid)
	{
		for (TActorIterator<AActor> It(World, Spec.Class.Get()); It; ++It)
		{
			AActor* Other = *It;
			if (Other == Self || !IsEditableInstance(Other))
			{
				continue;
			}
			const FGuid* OtherGuid = GetGuid(Other, Spec);
			if (OtherGuid && *OtherGuid == Guid)
			{
				return true;
			}
		}
		return false;
	}

	static void AssignNewGuid(AActor* Actor, FGuid& Guid, const FResolvedSpec& Spec, bool bTransact, const TCHAR* Reason)
	{
		if (bTransact)
		{
			Actor->Modify();
		}
		const FGuid Old = Guid;
		Guid = FGuid::NewGuid();
		UE_LOG(LogSN2ActorGuid, Log, TEXT("%s: %s %s -> %s (%s)"),
			*Actor->GetActorNameOrLabel(), *Spec.Property->GetName(),
			*Old.ToString(), *Guid.ToString(), Reason);
	}
}

void FActorGuidFixup::Register()
{
	auto BindEngineDelegates = [this]()
	{
		if (GEngine && !LevelActorAddedHandle.IsValid())
		{
			LevelActorAddedHandle = GEngine->OnLevelActorAdded().AddRaw(this, &FActorGuidFixup::OnLevelActorAdded);
		}
	};

	if (GEngine)
	{
		BindEngineDelegates();
	}
	else
	{
		PostEngineInitHandle = FCoreDelegates::OnPostEngineInit.AddLambda(BindEngineDelegates);
	}

	PreSaveHandle = FCoreUObjectDelegates::OnObjectPreSave.AddRaw(this, &FActorGuidFixup::OnObjectPreSave);
}

void FActorGuidFixup::Unregister()
{
	if (GEngine && LevelActorAddedHandle.IsValid())
	{
		GEngine->OnLevelActorAdded().Remove(LevelActorAddedHandle);
	}
	LevelActorAddedHandle.Reset();

	FCoreDelegates::OnPostEngineInit.Remove(PostEngineInitHandle);
	FCoreUObjectDelegates::OnObjectPreSave.Remove(PreSaveHandle);

	if (TickerHandle.IsValid())
	{
		FTSTicker::RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	PendingActors.Reset();
}

void FActorGuidFixup::OnLevelActorAdded(AActor* Actor)
{
	if (!ActorGuidFixup::IsEditableInstance(Actor))
	{
		return;
	}

	// Pasted/imported actors get their properties applied after they are added, so wait a tick
	// before deciding whether the GUID needs replacing.
	PendingActors.Add(Actor);
	if (!TickerHandle.IsValid())
	{
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FActorGuidFixup::ProcessPendingActors));
	}
}

bool FActorGuidFixup::ProcessPendingActors(float DeltaTime)
{
	TArray<TWeakObjectPtr<AActor>> Actors = MoveTemp(PendingActors);
	PendingActors.Reset();
	TickerHandle.Reset();

	for (const TWeakObjectPtr<AActor>& WeakActor : Actors)
	{
		AActor* Actor = WeakActor.Get();
		if (!ActorGuidFixup::IsEditableInstance(Actor))
		{
			continue;
		}

		for (const ActorGuidFixup::FResolvedSpec& Spec : ActorGuidFixup::GetResolvedSpecs())
		{
			FGuid* Guid = ActorGuidFixup::GetGuid(Actor, Spec);
			if (!Guid)
			{
				continue;
			}

			if (!Guid->IsValid())
			{
				ActorGuidFixup::AssignNewGuid(Actor, *Guid, Spec, true, TEXT("new actor"));
			}
			else if (ActorGuidFixup::IsUsedElsewhere(Actor->GetWorld(), Actor, Spec, *Guid))
			{
				ActorGuidFixup::AssignNewGuid(Actor, *Guid, Spec, true, TEXT("duplicate of an existing actor"));
			}
		}
	}

	return false; // one-shot
}

void FActorGuidFixup::OnObjectPreSave(UObject* Object, FObjectPreSaveContext Context)
{
	AActor* Actor = Cast<AActor>(Object);
	if (!ActorGuidFixup::IsEditableInstance(Actor) || Context.IsProceduralSave())
	{
		return;
	}

	for (const ActorGuidFixup::FResolvedSpec& Spec : ActorGuidFixup::GetResolvedSpecs())
	{
		FGuid* Guid = ActorGuidFixup::GetGuid(Actor, Spec);
		if (!Guid)
		{
			continue;
		}

		if (Context.IsCooking())
		{
			// Never invent IDs during a cook: they would change on every build and break existing saves.
			if (!Guid->IsValid())
			{
				UE_LOG(LogSN2ActorGuid, Warning,
					TEXT("%s is being cooked with an empty %s. Open and save its map in the editor to assign one."),
					*Actor->GetPathName(), *Spec.Property->GetName());
			}
			continue;
		}

		if (!Guid->IsValid())
		{
			// Mid-save, so no transaction; the value is written by this save.
			ActorGuidFixup::AssignNewGuid(Actor, *Guid, Spec, false, TEXT("empty on save"));
		}
	}
}

int32 FActorGuidFixup::FixWorld(UWorld* World)
{
	if (!World)
	{
		return 0;
	}

	int32 NumChanged = 0;
	for (const ActorGuidFixup::FResolvedSpec& Spec : ActorGuidFixup::GetResolvedSpecs())
	{
		TSet<FGuid> Seen;
		for (TActorIterator<AActor> It(World, Spec.Class.Get()); It; ++It)
		{
			AActor* Actor = *It;
			if (!ActorGuidFixup::IsEditableInstance(Actor))
			{
				continue;
			}
			FGuid* Guid = ActorGuidFixup::GetGuid(Actor, Spec);
			if (!Guid)
			{
				continue;
			}

			if (!Guid->IsValid())
			{
				ActorGuidFixup::AssignNewGuid(Actor, *Guid, Spec, true, TEXT("empty"));
				++NumChanged;
			}
			else if (Seen.Contains(*Guid))
			{
				// The first actor keeps its ID; later copies get new ones.
				ActorGuidFixup::AssignNewGuid(Actor, *Guid, Spec, true, TEXT("duplicate"));
				++NumChanged;
			}
			Seen.Add(*Guid);
		}
	}

	UE_LOG(LogSN2ActorGuid, Display, TEXT("Fixed %d actor GUID(s) in %s"), NumChanged, *World->GetName());
	return NumChanged;
}
