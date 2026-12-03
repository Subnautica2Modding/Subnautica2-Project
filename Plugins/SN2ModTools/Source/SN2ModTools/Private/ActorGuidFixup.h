#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"

class AActor;
class UObject;
class UWorld;
class FObjectPreSaveContext;

/**
 * Gives placed actors the unique save GUIDs the game's own editor code would have assigned.
 *
 * Some game actors (e.g. AUWEWorldPopResourceBaseActor::ResourceId) store an EditConst FGuid that the
 * save system keys their state on. UWE's editor fills these in natively when an actor is placed or
 * duplicated; the cooked editor only has Suzie's generated classes, so without this every placed
 * actor keeps an all-zero GUID and they all share one save entry.
 *
 * - Actors added to an editor world get a fresh GUID (next tick, after paste/import has finished)
 *   when theirs is zero or already used by another actor in the world.
 * - Before an actor is saved, a zero GUID is replaced so old maps get fixed. Cooking never changes
 *   GUIDs, since those must stay stable between builds of a mod.
 * - FixWorld() regenerates zero and duplicate GUIDs across every loaded actor in a world.
 */
class FActorGuidFixup
{
public:
	void Register();
	void Unregister();

	/** Fixes zero and duplicate GUIDs on all loaded actors in the world. Returns the number of actors changed. */
	static int32 FixWorld(UWorld* World);

private:
	void OnLevelActorAdded(AActor* Actor);
	void OnObjectPreSave(UObject* Object, FObjectPreSaveContext Context);
	bool ProcessPendingActors(float DeltaTime);

	TArray<TWeakObjectPtr<AActor>> PendingActors;
	FDelegateHandle LevelActorAddedHandle;
	FDelegateHandle PreSaveHandle;
	FDelegateHandle PostEngineInitHandle;
	FTSTicker::FDelegateHandle TickerHandle;
};
