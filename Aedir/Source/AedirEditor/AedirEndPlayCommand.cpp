#include "CoreMinimal.h"

#include "Containers/Ticker.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"

namespace
{
	// Seconds the editor stands with play ended before it closes, so whatever play left to clean up is done by then.
	constexpr float EndPlayQuitAfterSeconds = 3.f;

	// aedir.EndPlay [quit]: the toolbar's Stop, as a person presses it; with "quit", the editor then closes once play has
	// ended, as a person closes it after stopping.
	FAutoConsoleCommand EndPlayCommand(
		TEXT("aedir.EndPlay"),
		TEXT("Ends Play in Editor as the toolbar's Stop does; with \"quit\", closes the editor once play has ended."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (!GEditor)
			{
				return;
			}
			if (GEditor->IsPlaySessionInProgress())
			{
				GEditor->RequestEndPlayMap();
			}
			if (Args.Num() == 0 || !Args[0].Equals(TEXT("quit"), ESearchCase::IgnoreCase))
			{
				return;
			}
			TSharedRef<float> Ended = MakeShared<float>(-1.f);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Ended](float DeltaTime)
			{
				if (GEditor && GEditor->IsPlaySessionInProgress())
				{
					return true;
				}
				*Ended = FMath::Max(*Ended, 0.f) + DeltaTime;
				if (*Ended < EndPlayQuitAfterSeconds)
				{
					return true;
				}
				UE_LOG(LogTemp, Display, TEXT("[EndPlay] play ended, the editor closes"));
				FPlatformMisc::RequestExit(false, TEXT("aedir.EndPlay"));
				return false;
			}));
		}));
}
