#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Player/AedirPlayerCharacter.h"
#include "TimerManager.h"

// Space tapped jumps as it is let go and held lies the body down without ever jumping; Ctrl crouches at once, stays
// crouched after a tap, and held longer crouches only while held. Pressed through the same handlers as the keys.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirKeyHoldTest, "Aedir.Player.JumpAndCrouchKeys", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirKeyHoldTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAedirPlayerCharacter* Player = World->SpawnActor<AAedirPlayerCharacter>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	UCharacterMovementComponent* Move = Player ? Player->GetCharacterMovement() : nullptr;
	if (TestNotNull(TEXT("The player stands in the test world"), Move))
	{
		// Time goes on in steps of a 20 fps frame, so a hold is told from a tap as late as it can be.
		const auto Pass = [World](float Seconds)
		{
			for (float Left = Seconds; Left > 0.001f; Left -= 0.05f)
			{
				const float Step = FMath::Min(Left, 0.05f);
				++GFrameCounter;
				World->TimeSeconds += Step;
				World->GetTimerManager().Tick(Step);
			}
		};
		Pass(0.05f);

		Player->bCrouchToggle = true;
		Player->CrouchKey(1);
		TestTrue(TEXT("Ctrl crouches as it is pressed"), Move->bWantsToCrouch);
		Pass(0.1f);
		Player->CrouchKey(0);
		TestTrue(TEXT("A tap leaves the body crouched"), Move->bWantsToCrouch);
		Player->CrouchKey(1);
		Pass(0.1f);
		Player->CrouchKey(0);
		TestFalse(TEXT("The next tap stands it up"), Move->bWantsToCrouch);
		Player->CrouchKey(1);
		Pass(Player->CrouchTapSeconds + 0.5f);
		TestTrue(TEXT("Held it stays crouched"), Move->bWantsToCrouch);
		TestFalse(TEXT("Held Ctrl does not lie the body down"), Player->IsLyingDownByKey());
		Player->CrouchKey(0);
		TestFalse(TEXT("Let go after a hold it stands up"), Move->bWantsToCrouch);
		Player->bCrouchToggle = false;
		Player->CrouchKey(1);
		Player->CrouchKey(0);
		TestFalse(TEXT("Without the toggle a tap leaves nothing"), Move->bWantsToCrouch);

		Player->bPressedJump = false;
		Player->JumpKey(1);
		TestFalse(TEXT("Space does not jump as it is pressed"), static_cast<bool>(Player->bPressedJump));
		Pass(0.1f);
		Player->JumpKey(0);
		TestTrue(TEXT("Let go soon it jumps"), static_cast<bool>(Player->bPressedJump));
		Player->bPressedJump = false;
		Player->JumpKey(1);
		Pass(Player->JumpTapSeconds + 0.15f);
		TestTrue(TEXT("Held it lies the body down"), Player->IsLyingDownByKey());
		Player->JumpKey(0);
		TestFalse(TEXT("Let go it stops lying down"), Player->IsLyingDownByKey());
		TestFalse(TEXT("A hold never jumps"), static_cast<bool>(Player->bPressedJump));
		Player->JumpKey(0);
		TestFalse(TEXT("Let go without a press heard it does nothing"), static_cast<bool>(Player->bPressedJump));
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
