#pragma once

#include "CoreMinimal.h"
#include "Audio/AedirUISoundTable.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirUISoundSubsystem.generated.h"

class AAedirCreature;
class AAedirItemActor;
class USoundBase;

// Plays the sounds of the UI sound table for the local player, heard as they are (not placed in the world) and while the
// game is paused. It also listens for the moments the game has no call for of its own: the player's stamina running out
// and a skill or the level rising.
UCLASS()
class AEDIR_API UAedirUISoundSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// Plays a sound of the table, VolumeScale times its own volume. A null context plays in the game's own viewport world.
	static void Play(const UObject* WorldContext, EAedirUISound Sound, float VolumeScale = 1.f);

	// An item taken up (or put down) by a creature, heard only when that creature is the local player.
	static void PlayItem(const AAedirCreature* Creature, const AAedirItemActor* Item, bool bPickUp, float VolumeScale = 1.f);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	void PlayNow(EAedirUISound Sound, float VolumeScale, const TCHAR* Why);
	void WatchPlayer();

	UPROPERTY()
	TArray<TObjectPtr<USoundBase>> AllTakes;
	TArray<TObjectPtr<USoundBase>> Takes[static_cast<int32>(EAedirUISound::Count)];
	bool bLoaded[static_cast<int32>(EAedirUISound::Count)] = {};
	bool bEmptyLogged[static_cast<int32>(EAedirUISound::Count)] = {};
	int32 LastTake[static_cast<int32>(EAedirUISound::Count)] = {};
	double LastPlayed[static_cast<int32>(EAedirUISound::Count)] = {};

	// What was last seen of the local player, to hear what changed.
	TWeakObjectPtr<const AAedirCreature> WatchedCreature;
	TArray<int32> SeenSkillFloors;
	int32 SeenLevel = 0;
	bool bStaminaSpent = false;
};
