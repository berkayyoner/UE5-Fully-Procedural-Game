#include "UI/AedirWaitSubsystem.h"

#include "Aedir.h"
#include "Audio/AedirUISoundSubsystem.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Physics/AedirBalanceComponent.h"
#include "Travel/AedirTravelSubsystem.h"
#include "UI/AedirMenuSubsystem.h"
#include "UI/AedirWaitSettings.h"
#include "UI/SAedirWaitDial.h"
#include "Weather/AedirSky.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSettings.h"
#include "Weather/AedirWeatherSubsystem.h"
#include "Wounds/AedirBloodSubsystem.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	constexpr int32 WaitDialZOrder = 125;
	// After the hours have run, the dial stays a moment on the hour reached before it goes.
	constexpr float WaitHoldSeconds = 0.5f;

	TAutoConsoleVariable<int32> CVarAedirWaitLog(TEXT("aedir.WaitLog"), 0, TEXT("Logs the clock, the date, the weather and the player's needs and blood before and after each wait."));

	const UAedirWaitSettings& WaitSettings()
	{
		return *GetDefault<UAedirWaitSettings>();
	}
}

void UAedirWaitSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	if (Dial.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Dial.ToSharedRef());
	}
	Dial.Reset();
	if (bPausedByWait)
	{
		if (UWorld* World = GetGameWorld())
		{
			UGameplayStatics::SetGamePaused(World, false);
		}
	}
	bPausedByWait = false;
	Phase = EPhase::Closed;
	Super::Deinitialize();
}

UWorld* UAedirWaitSubsystem::GetGameWorld() const
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	return LocalPlayer ? LocalPlayer->GetWorld() : nullptr;
}

APlayerController* UAedirWaitSubsystem::GetController() const
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	return LocalPlayer ? LocalPlayer->GetPlayerController(LocalPlayer->GetWorld()) : nullptr;
}

AAedirCreature* UAedirWaitSubsystem::GetPawn() const
{
	const APlayerController* Controller = GetController();
	return Controller ? Cast<AAedirCreature>(Controller->GetPawn()) : nullptr;
}

AAedirWeatherManager* UAedirWaitSubsystem::GetManager() const
{
	const UWorld* World = GetGameWorld();
	const UAedirWeatherSubsystem* Weather = World ? World->GetSubsystem<UAedirWeatherSubsystem>() : nullptr;
	return Weather ? Weather->GetManager() : nullptr;
}

FText UAedirWaitSubsystem::GetRefusal() const
{
	const AAedirCreature* Pawn = GetPawn();
	UWorld* World = GetGameWorld();
	if (!Pawn || !World || !Pawn->Stats || Pawn->Stats->IsDead())
	{
		return NSLOCTEXT("Aedir", "WaitNoBody", "You cannot wait now");
	}
	const AGameStateBase* GameState = World->GetGameState();
	if (World->GetNetMode() == NM_Client || (GameState && GameState->PlayerArray.Num() > 1))
	{
		return NSLOCTEXT("Aedir", "WaitCoop", "You cannot wait while others share the world");
	}
	if (Pawn->Stats->IsDying() || Pawn->Stats->IsKnockedOut() || (Pawn->Balance && (Pawn->Balance->IsRagdoll() || Pawn->Balance->IsGettingUp())))
	{
		return NSLOCTEXT("Aedir", "WaitDown", "You cannot wait while you are down");
	}
	if (const UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement(); Movement && Movement->IsFalling())
	{
		return NSLOCTEXT("Aedir", "WaitFalling", "You cannot wait while falling");
	}
	if (Pawn->IsInFightStance())
	{
		return NSLOCTEXT("Aedir", "WaitFight", "You cannot wait in a fight");
	}
	// Too hungry or thirsty to sleep it off: the wait is refused, and one running is broken off when the first runs this low.
	const float Floor = WaitSettings().WaitNeedsFloor;
	if (Pawn->Stats->GetThirst() <= Floor)
	{
		return NSLOCTEXT("Aedir", "WaitThirst", "You are too thirsty to wait: drink first");
	}
	if (Pawn->Stats->GetHunger() <= Floor)
	{
		return NSLOCTEXT("Aedir", "WaitHunger", "You are too hungry to wait: eat first");
	}
	const float Near = WaitSettings().EnemyNearCm;
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		const AAedirCreature* Other = *It;
		if (Other != Pawn && !(Other->Stats && Other->Stats->IsDead()) && FVector::Dist(Other->GetActorLocation(), Pawn->GetActorLocation()) < Near && Pawn->IsEnemyOf(Other))
		{
			return NSLOCTEXT("Aedir", "WaitEnemies", "You cannot wait with enemies nearby");
		}
	}
	return FText::GetEmpty();
}

void UAedirWaitSubsystem::ToggleWait()
{
	if (Phase == EPhase::Closed)
	{
		Open();
	}
	else
	{
		HandleCancel();
	}
}

void UAedirWaitSubsystem::Open()
{
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	APlayerController* Controller = GetController();
	UWorld* World = GetGameWorld();
	if (!LocalPlayer || !Controller || !World || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	// Another screen up, or travelling: the key does nothing.
	const UAedirMenuSubsystem* Menus = LocalPlayer->GetSubsystem<UAedirMenuSubsystem>();
	const UAedirTravelSubsystem* Travel = LocalPlayer->GetSubsystem<UAedirTravelSubsystem>();
	if ((Menus && (Menus->IsMenuOpen() || Menus->IsCharacterCreationOpen())) || (Travel && Travel->IsTravelling()))
	{
		return;
	}
	const FText Refusal = GetRefusal();
	if (!Refusal.IsEmpty())
	{
		if (UAedirTravelSubsystem* Notices = LocalPlayer->GetSubsystem<UAedirTravelSubsystem>())
		{
			Notices->ShowNotification(Refusal);
		}
		UE_LOG(LogAedir, Log, TEXT("[Wait] refused: %s"), *Refusal.ToString());
		return;
	}

	Dial = SNew(SAedirWaitDial)
		.World(World)
		.OnConfirm(FAedirWaitConfirmed::CreateUObject(this, &UAedirWaitSubsystem::HandleConfirm))
		.OnCancel(FSimpleDelegate::CreateUObject(this, &UAedirWaitSubsystem::HandleCancel));
	GEngine->GameViewport->AddViewportWidgetContent(Dial.ToSharedRef(), WaitDialZOrder);

	// Nothing reaches the body while the dial is up; the world holds still while the hour is chosen.
	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(Dial);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	Controller->SetInputMode(InputMode);
	Controller->SetShowMouseCursor(true);
	if (World->GetNetMode() == NM_Standalone && !UGameplayStatics::IsGamePaused(World))
	{
		UGameplayStatics::SetGamePaused(World, true);
		bPausedByWait = true;
	}
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocus(Dial, EFocusCause::SetDirectly);
	}

	UAedirUISoundSubsystem::Play(nullptr, EAedirUISound::MenuOpen);
	Phase = EPhase::Opening;
	PhaseElapsed = 0.f;
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UAedirWaitSubsystem::Tick));
	UE_LOG(LogAedir, Log, TEXT("[Wait] dial opened at %.3f h"), AAedirWeatherManager::GetDayClock(World));
}

void UAedirWaitSubsystem::HandleConfirm(float Hours)
{
	UWorld* World = GetGameWorld();
	if ((Phase != EPhase::Choosing && Phase != EPhase::Opening) || !Dial.IsValid() || !World || Hours <= 0.f)
	{
		return;
	}
	const UAedirWaitSettings& Settings = WaitSettings();
	const float Low = FMath::Min(Settings.WaitHoursMinMax.X, Settings.WaitHoursMinMax.Y);
	const float High = FMath::Max(Settings.WaitHoursMinMax.X, Settings.WaitHoursMinMax.Y);
	const float Share = High > Low ? FMath::Clamp((Hours - Low) / (High - Low), 0.f, 1.f) : 1.f;
	SkipHours = Hours;
	SkipSeconds = FMath::Max(FMath::Lerp(static_cast<float>(Settings.SkipRealSecondsMinMax.X), static_cast<float>(Settings.SkipRealSecondsMinMax.Y), Share), 0.2f);
	SkipStartClock = AAedirWeatherManager::GetDayClock(World);
	PassedSeconds = 0.0;
	WeatherSeconds = 0.f;
	WeatherRandom.Initialize(FMath::Rand());
	NextWeatherSeconds = AAedirWeatherManager::RollWeatherChangeSeconds(WeatherRandom);

	// The world runs again so the sky, the weather and everyone in it go on.
	if (bPausedByWait)
	{
		UGameplayStatics::SetGamePaused(World, false);
		bPausedByWait = false;
	}
	SkipStartWorldTime = World->GetTimeSeconds();
	Dial->BeginSkipping(SkipStartClock);
	UAedirUISoundSubsystem::Play(nullptr, EAedirUISound::MenuConfirm);
	LogState(TEXT("before"));
	UE_LOG(LogAedir, Log, TEXT("[Wait] waiting %.2f h from %.3f h over %.2f s"), SkipHours, SkipStartClock, SkipSeconds);
	Phase = EPhase::Skipping;
	PhaseElapsed = 0.f;
}

void UAedirWaitSubsystem::HandleCancel()
{
	switch (Phase)
	{
	case EPhase::Opening:
	case EPhase::Choosing:
		UAedirUISoundSubsystem::Play(nullptr, EAedirUISound::MenuBack);
		BeginClose();
		break;
	case EPhase::Skipping:
		EndSkip(NSLOCTEXT("Aedir", "WaitStopped", "You stop waiting"));
		break;
	default:
		break;
	}
}

void UAedirWaitSubsystem::SetClock(double Clock) const
{
	UWorld* World = GetGameWorld();
	AAedirWeatherManager* Manager = GetManager();
	IConsoleVariable* HeldHour = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.Hour"));
	IConsoleVariable* HeldDay = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.Day"));
	// A clock held still for pictures is moved by its own settings; otherwise the day is shifted on from its course.
	if (HeldDay && HeldDay->GetInt() >= 0)
	{
		HeldDay->Set(static_cast<int32>(FMath::FloorToDouble(Clock / 24.0)), ECVF_SetByConsole);
	}
	if (HeldHour && HeldHour->GetFloat() >= 0.f)
	{
		const double Hour = FMath::Fmod(Clock, 24.0);
		HeldHour->Set(static_cast<float>(Hour < 0.0 ? Hour + 24.0 : Hour), ECVF_SetByConsole);
		return;
	}
	if (Manager && World)
	{
		Manager->AdvanceClock(static_cast<float>(Clock - AAedirWeatherManager::GetDayClock(World)));
	}
}

void UAedirWaitSubsystem::PassTime(float Seconds)
{
	UWorld* World = GetGameWorld();
	if (!World || Seconds <= 0.f)
	{
		return;
	}
	const UAedirWaitSettings& Settings = WaitSettings();
	// Wounds first, so the blood they let out is in before the body makes more.
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		AAedirCreature* Creature = *It;
		UAedirStatsComponent* Stats = Creature->Stats;
		if (!Stats || Stats->IsDead())
		{
			continue;
		}
		if (Creature->Wounds)
		{
			Creature->Wounds->PassTime(Seconds);
		}
		if (!Stats->IsDead())
		{
			const float Hunger = Stats->GetHunger();
			const float Thirst = Stats->GetThirst();
			Stats->TickComponent(Seconds, LEVELTICK_All, &Stats->PrimaryComponentTick);
			// Resting, the body may be set to want food and water slower than on its feet.
			if (Settings.bSlowNeedsWhileWaiting && !Stats->IsDead())
			{
				const float Share = FMath::Clamp(Settings.WaitNeedsRateShare, 0.f, 1.f);
				Stats->SetNeeds(Hunger - FMath::Max(Hunger - Stats->GetHunger(), 0.f) * Share, Thirst - FMath::Max(Thirst - Stats->GetThirst(), 0.f) * Share);
			}
		}
	}
	PassWeather(Seconds);
}

void UAedirWaitSubsystem::PassWeather(float Seconds)
{
	AAedirWeatherManager* Manager = GetManager();
	if (!Manager || !Manager->HasAuthority() || !GetDefault<UAedirWeatherSettings>()->bAutoChangeWeather)
	{
		return;
	}
	WeatherSeconds += Seconds;
	while (NextWeatherSeconds > 0.f && WeatherSeconds >= NextWeatherSeconds)
	{
		WeatherSeconds -= NextWeatherSeconds;
		NextWeatherSeconds = AAedirWeatherManager::RollWeatherChangeSeconds(WeatherRandom);
		const EAedirWeather Next = AAedirWeatherManager::PickNextWeather(Manager->GetWeather(), WeatherRandom);
		Manager->SetWeather(Next, WaitSettings().SkipWeatherTransitionSeconds);
		UE_LOG(LogAedir, Log, TEXT("[Wait] the weather turns to %s"), *UEnum::GetValueAsString(Next));
	}
}

void UAedirWaitSubsystem::StepSkip(float DeltaSeconds)
{
	UWorld* World = GetGameWorld();
	if (!World)
	{
		EndSkip(FText::GetEmpty());
		return;
	}
	// Danger breaks the wait off where it has got to.
	const FText Danger = GetRefusal();
	if (!Danger.IsEmpty())
	{
		EndSkip(FText::Format(NSLOCTEXT("Aedir", "WaitBroken", "{0}: the wait is broken off"), Danger));
		return;
	}

	// The hours run slowly at first, fast in the middle and slow again at the end.
	const float Progress = FMath::Clamp(PhaseElapsed / SkipSeconds, 0.f, 1.f);
	const float Eased = 0.5f - 0.5f * FMath::Cos(UE_PI * Progress);
	SetClock(SkipStartClock + SkipHours * Eased);

	// What the world did not run by itself is lived through by every body, a step at a time.
	const UAedirWaitSettings& Settings = WaitSettings();
	const double DaySeconds = AAedirWeatherManager::GetDayRealSeconds();
	const double RanBySelf = World->GetTimeSeconds() - SkipStartWorldTime;
	const double Owed = FMath::Max(SkipHours * Eased * DaySeconds / 24.0 - RanBySelf, 0.0) - PassedSeconds;
	const float Step = FMath::Max(Settings.CatchUpStepSeconds, 1.f);
	double Left = Owed;
	for (int32 Count = 0; Left >= Step && Count < Settings.CatchUpStepsPerFrame; ++Count)
	{
		PassTime(Step);
		PassedSeconds += Step;
		Left -= Step;
	}
	if (Progress >= 1.f)
	{
		// The last of it at once, whatever the steps left.
		const double Rest = FMath::Max(SkipHours * DaySeconds / 24.0 - RanBySelf, 0.0) - PassedSeconds;
		for (double Done = 0.0; Done < Rest - 0.01; Done += Step)
		{
			PassTime(static_cast<float>(FMath::Min<double>(Step, Rest - Done)));
		}
		PassedSeconds += FMath::Max(Rest, 0.0);
		EndSkip(FText::GetEmpty());
	}
}

void UAedirWaitSubsystem::EndSkip(const FText& Why)
{
	// Blood on the ground ages by all the time the wait skipped, at once.
	if (UWorld* World = GetGameWorld(); World && PassedSeconds > 0.0)
	{
		if (UAedirBloodSubsystem* Blood = World->GetSubsystem<UAedirBloodSubsystem>())
		{
			Blood->PassTime(static_cast<float>(PassedSeconds));
		}
	}
	LogState(TEXT("after"));
	if (const UWorld* World = GetGameWorld())
	{
		UE_LOG(LogAedir, Log, TEXT("[Wait] done at %.3f h (%.2f h waited, bodies lived %.0f s more)%s%s"), AAedirWeatherManager::GetDayClock(World),
			AAedirWeatherManager::GetDayClock(World) - SkipStartClock, PassedSeconds, Why.IsEmpty() ? TEXT("") : TEXT(": "), *Why.ToString());
	}
	if (!Why.IsEmpty())
	{
		if (UAedirTravelSubsystem* Notices = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UAedirTravelSubsystem>() : nullptr)
		{
			Notices->ShowNotification(Why);
		}
	}
	Phase = EPhase::Holding;
	PhaseElapsed = 0.f;
}

void UAedirWaitSubsystem::BeginClose()
{
	Phase = EPhase::Closing;
	PhaseElapsed = 0.f;
}

void UAedirWaitSubsystem::FinishClose()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
	if (Dial.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Dial.ToSharedRef());
	}
	Dial.Reset();
	if (APlayerController* Controller = GetController())
	{
		Controller->SetShowMouseCursor(false);
		Controller->SetInputMode(FInputModeGameOnly());
	}
	UWorld* World = GetGameWorld();
	if (bPausedByWait && World)
	{
		UGameplayStatics::SetGamePaused(World, false);
	}
	bPausedByWait = false;
	Phase = EPhase::Closed;
	UE_LOG(LogAedir, Log, TEXT("[Wait] dial closed"));
}

bool UAedirWaitSubsystem::Tick(float DeltaSeconds)
{
	if (!Dial.IsValid())
	{
		FinishClose();
		return false;
	}
	PhaseElapsed += DeltaSeconds;
	const UAedirWaitSettings& Settings = WaitSettings();
	switch (Phase)
	{
	case EPhase::Opening:
		Dial->SetShown(FMath::SmoothStep(0.f, 1.f, PhaseElapsed / Settings.FadeInSeconds));
		if (PhaseElapsed >= Settings.FadeInSeconds)
		{
			Phase = EPhase::Choosing;
			PhaseElapsed = 0.f;
		}
		break;
	case EPhase::Choosing:
		Dial->SetShown(1.f);
		break;
	case EPhase::Skipping:
		StepSkip(DeltaSeconds);
		break;
	case EPhase::Holding:
		if (PhaseElapsed >= WaitHoldSeconds)
		{
			UAedirUISoundSubsystem::Play(nullptr, EAedirUISound::MenuClose);
			BeginClose();
		}
		break;
	case EPhase::Closing:
		Dial->SetShown(1.f - FMath::SmoothStep(0.f, 1.f, PhaseElapsed / Settings.FadeOutSeconds));
		if (PhaseElapsed >= Settings.FadeOutSeconds)
		{
			FinishClose();
			return false;
		}
		break;
	default:
		FinishClose();
		return false;
	}
	return true;
}

void UAedirWaitSubsystem::LogState(const TCHAR* When) const
{
	if (CVarAedirWaitLog.GetValueOnGameThread() == 0)
	{
		return;
	}
	const UWorld* World = GetGameWorld();
	const AAedirCreature* Pawn = GetPawn();
	const UAedirStatsComponent* Stats = Pawn ? Pawn->Stats.Get() : nullptr;
	const AAedirWeatherManager* Manager = GetManager();
	const double Clock = AAedirWeatherManager::GetDayClock(World);
	const FAedirCalendarDate Date = AedirSky::CalendarDate(Clock, *GetDefault<UAedirWeatherSettings>());
	UE_LOG(LogAedir, Display, TEXT("[Wait] %s: clock %.3f h (hour %.2f, year %d day %d) weather %s sun %.1f deg | hunger %.2f thirst %.2f blood %.2f/%.2f health %.2f stamina %.2f wounds %d"),
		When, Clock, AAedirWeatherManager::GetHourOfDay(World), Date.Year, Date.DayOfYear,
		Manager ? *UEnum::GetValueAsString(Manager->GetWeather()) : TEXT("-"), Manager ? Manager->GetSkyState().SunElevationDegrees : 0.f,
		Stats ? Stats->GetHunger() : -1.f, Stats ? Stats->GetThirst() : -1.f, Stats ? Stats->GetBlood() : -1.f, Stats ? Stats->BloodCapacity : -1.f,
		Stats ? Stats->GetHealth() : -1.f, Stats ? Stats->GetStamina() : -1.f, Pawn && Pawn->Wounds ? Pawn->Wounds->ActiveWounds.Num() : 0);
}
