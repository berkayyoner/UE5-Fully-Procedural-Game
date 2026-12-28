#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirMenuMusicSubsystem.generated.h"

class UAudioComponent;
class USoundBase;

// The title screen's music (Prologue). The recording starts clean and keeps its hall tail after the loop length; each
// pass starts the next at LoopSeconds on the sound engine's own clock while the last one's tail rings on under it, so
// the first hearing begins from silence and every return is seamless.
UCLASS()
class AEDIR_API UAedirMenuMusicSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|MenuMusic")
	TSoftObjectPtr<USoundBase> Music = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Aedir/Audio/Music/S_Music_MainMenu_Prologue.S_Music_MainMenu_Prologue")));

	// The recording is mastered at the game's music loudness (-18 LUFS); this scales it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|MenuMusic", meta=(ClampMin="0", ClampMax="4"))
	float Volume = 1.f;

	// The first pass waits this long after the title screen's world begins, so it starts after the loading hitch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|MenuMusic", meta=(ClampMin="0", Units="s"))
	float StartDelaySeconds = 1.f;

	// Where the music turns back to its start (the end of the last bar, before the tail).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|MenuMusic", meta=(ClampMin="1", Units="s"))
	float LoopSeconds = 264.f;

private:
	void StartPass();
	double GetClock() const;

	UPROPERTY()
	TArray<TObjectPtr<UAudioComponent>> Passes;

	double PassStartClock = -1.0;
	double BeginClock = -1.0;
	int32 PassCount = 0;
	bool bPlaying = false;
};
