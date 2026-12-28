#pragma once

#include "CoreMinimal.h"
#include "Audio/AedirUISoundTable.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirUISoundSubsystem.generated.h"

class AAedirCreature;
class AAedirItemActor;
class UAudioComponent;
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

	// An item put on by a creature: shoes or boots, clothing, or (anything else) the sound of taking it up. Heard only
	// when that creature is the local player.
	static void PlayWear(const AAedirCreature* Creature, const AAedirItemActor* Item);

	// An item taken off by a creature: the same recordings as putting it on, lower and softer; mail, plate and the rest
	// sound of being put down. Heard only when that creature is the local player.
	static void PlayTakeOff(const AAedirCreature* Creature, const AAedirItemActor* Item);

	// An item let go of from the hand (dropped, thrown down out of the pack or off the belt). Heard only when that
	// creature is the local player; the sound of it landing is the world's own.
	static void PlayRelease(const AAedirCreature* Creature, const AAedirItemActor* Item);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	// Putting on (or taking off) an item: shoes or boots, clothing, or the item's own take-up (put-down) sound.
	static void PlayWornChange(const AAedirCreature* Creature, const AAedirItemActor* Item, bool bPutOn);

	void PlayNow(EAedirUISound Sound, float VolumeScale, const TCHAR* Why);
	void WatchPlayer();

	// Every take of the table, loaded in the background as the world begins, so the first menu opened or thing taken up
	// does not stop the game to read its sound from disk; held for as long as the world is.
	TSharedPtr<struct FStreamableHandle> TakesPreload;

	UPROPERTY()
	TArray<TObjectPtr<USoundBase>> AllTakes;
	TArray<TObjectPtr<USoundBase>> Takes[static_cast<int32>(EAedirUISound::Count)];
	bool bLoaded[static_cast<int32>(EAedirUISound::Count)] = {};
	bool bEmptyLogged[static_cast<int32>(EAedirUISound::Count)] = {};
	int32 LastTake[static_cast<int32>(EAedirUISound::Count)] = {};
	double LastPlayed[static_cast<int32>(EAedirUISound::Count)] = {};
	// The last playing of each sound that fades its last one out (FadeLastSeconds).
	TWeakObjectPtr<UAudioComponent> LastVoice[static_cast<int32>(EAedirUISound::Count)];

	// What was last seen of the local player, to hear what changed.
	TWeakObjectPtr<const AAedirCreature> WatchedCreature;
	TArray<int32> SeenSkillFloors;
	int32 SeenLevel = 0;
	bool bStaminaSpent = false;
};
