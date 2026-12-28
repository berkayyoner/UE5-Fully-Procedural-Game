#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirBodyList.generated.h"

class AAedirCreature;

// The one list of the bodies in the world, for all the minds that look through them every frame: gathered a few times a
// second, and at once when a body comes into the world or leaves it, instead of by every mind for itself. It holds who is
// there, not where or how they are: those are always read off the bodies as they stand.
UCLASS()
class AEDIR_API UAedirBodyList : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	using FBodies = TArray<AAedirCreature*, TInlineAllocator<64>>;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// The bodies in the world now, in the order they are gone through there. A copy: bodies may come and go while it is read.
	static FBodies Of(const UWorld* World);

	// Whether the minds share the list (aedir.SharedBodies), or go the old way for a comparison.
	static bool IsShared();

	// How often the list is gathered anew though nobody was seen to come or go (bodies streamed in with a level).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Performance", meta = (ClampMin = "0.0"))
	float BodyListSeconds = 0.2f;

private:
	void NoteBody(AActor* Actor);

	TArray<TWeakObjectPtr<AAedirCreature>> Bodies;
	double GatheredAt = 0.0;
	bool bStale = true;
	FDelegateHandle SpawnedHandle;
	FDelegateHandle DestroyedHandle;
};
