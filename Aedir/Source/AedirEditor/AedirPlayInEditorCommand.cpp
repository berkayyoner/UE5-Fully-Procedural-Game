#include "CoreMinimal.h"

#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "HAL/IConsoleManager.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UObject/Package.h"

namespace
{
	constexpr int32 PlayInEditorWindowWidth = 1280;
	constexpr int32 PlayInEditorWindowHeight = 720;

	// The toolbar's Play in a new window of a set size at the top left of the screen, one player, no network:
	// a scripted run (-ExecCmds) can then see and click what the editor's Play shows, at known screen positions.
	FAutoConsoleCommand PlayInEditorCommand(
		TEXT("aedir.PlayInEditor"),
		TEXT("Starts Play in Editor in a 1280x720 window at the top left of the screen, as the toolbar's Play does."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (!GEditor || GEditor->IsPlaySessionInProgress())
			{
				return;
			}

			ULevelEditorPlaySettings* Settings = NewObject<ULevelEditorPlaySettings>(GetTransientPackage(), NAME_None, RF_Transient, GetMutableDefault<ULevelEditorPlaySettings>());
			Settings->NewWindowWidth = PlayInEditorWindowWidth;
			Settings->NewWindowHeight = PlayInEditorWindowHeight;
			Settings->NewWindowPosition = FIntPoint::ZeroValue;
			Settings->CenterNewWindow = false;
			Settings->SetPlayNetMode(PIE_Standalone);
			Settings->SetPlayNumberOfClients(1);

			FRequestPlaySessionParams Params;
			Params.EditorPlaySettings = Settings;
			GEditor->RequestPlaySession(Params);
		}));
}
