#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Math/RandomStream.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "AedirWaitSubsystem.generated.h"

class AAedirCreature;
class AAedirWeatherManager;
class APlayerController;
class SAedirWaitDial;

// Waiting (U), for one local player: the dial comes up, the player turns it to the hour to wait for, and the hours then run
// fast with the world going on. The sky turns with the clock; every body catches up on hunger, thirst, bleeding and healing
// for the hours gone by; the weather changes as it would have. Refused in a fight, with enemies near, falling, down or
// senseless, and in co-op. Stops early if danger comes.
UCLASS()
class AEDIR_API UAedirWaitSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	// Opens the dial, or leaves it when it is open (stopping the hours if they run).
	void ToggleWait();
	bool IsWaitOpen() const { return Phase != EPhase::Closed; }

	// Empty when the player may wait now, otherwise why not.
	FText GetRefusal() const;

private:
	enum class EPhase : uint8
	{
		Closed,
		Opening,
		Choosing,
		Skipping,
		Holding,
		Closing
	};

	bool Tick(float DeltaSeconds);
	void Open();
	void BeginClose();
	void FinishClose();
	void HandleConfirm(float Hours);
	void HandleCancel();

	void StepSkip(float DeltaSeconds);
	void EndSkip(const FText& Why);
	// Puts the game clock at this many unwrapped hours.
	void SetClock(double Clock) const;
	// Every body and the weather live through this many seconds of their own time at once.
	void PassTime(float Seconds);
	void PassWeather(float Seconds);
	void LogState(const TCHAR* When) const;

	AAedirCreature* GetPawn() const;
	APlayerController* GetController() const;
	AAedirWeatherManager* GetManager() const;
	UWorld* GetGameWorld() const;

	TSharedPtr<SAedirWaitDial> Dial;
	FTSTicker::FDelegateHandle TickHandle;
	EPhase Phase = EPhase::Closed;
	float PhaseElapsed = 0.f;
	bool bPausedByWait = false;

	// The wait running now: how many hours, over how many real seconds, from which clock and world time.
	float SkipHours = 0.f;
	float SkipSeconds = 1.f;
	double SkipStartClock = 0.0;
	double SkipStartWorldTime = 0.0;
	// Seconds of the bodies' own time already lived through beyond what the world ran by itself.
	double PassedSeconds = 0.0;
	float WeatherSeconds = 0.f;
	float NextWeatherSeconds = -1.f;
	FRandomStream WeatherRandom;
};
