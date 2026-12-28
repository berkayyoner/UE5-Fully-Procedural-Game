#include "Creature/AedirBodyList.h"

#include "Creature/AedirCreature.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirSharedBodies(TEXT("aedir.SharedBodies"), 0, TEXT("The minds go through one shared list of the bodies (1), or each gathers them from the world every time (0)."));
}

void UAedirBodyList::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	SpawnedHandle = InWorld.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &UAedirBodyList::NoteBody));
	DestroyedHandle = InWorld.AddOnActorDestroyedHandler(FOnActorDestroyed::FDelegate::CreateUObject(this, &UAedirBodyList::NoteBody));
}

void UAedirBodyList::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->RemoveOnActorSpawnedHandler(SpawnedHandle);
		World->RemoveOnActorDestroyedHandler(DestroyedHandle);
	}
	Bodies.Reset();
	Super::Deinitialize();
}

void UAedirBodyList::NoteBody(AActor* Actor)
{
	bStale |= Actor && Actor->IsA<AAedirCreature>();
}

bool UAedirBodyList::IsShared()
{
	return CVarAedirSharedBodies.GetValueOnGameThread() != 0;
}

UAedirBodyList::FBodies UAedirBodyList::Of(const UWorld* World)
{
	FBodies Now;
	if (!World)
	{
		return Now;
	}
	UAedirBodyList* List = IsShared() ? World->GetSubsystem<UAedirBodyList>() : nullptr;
	if (!List)
	{
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			Now.Add(*It);
		}
		return Now;
	}
	// Real seconds: the list keeps its pace whatever the speed of the game's time.
	const double Seconds = World->GetRealTimeSeconds();
	if (List->bStale || Seconds - List->GatheredAt >= List->BodyListSeconds)
	{
		List->Bodies.Reset();
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			List->Bodies.Add(*It);
		}
		List->GatheredAt = Seconds;
		List->bStale = false;
	}
	for (const TWeakObjectPtr<AAedirCreature>& Body : List->Bodies)
	{
		if (AAedirCreature* Here = Body.Get())
		{
			Now.Add(Here);
		}
	}
	return Now;
}
