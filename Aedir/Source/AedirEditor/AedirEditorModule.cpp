#include "AedirEditor.h"

#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Kismet2/DebuggerCommands.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogAedirEditor);

namespace
{
	const FName EditorPlayWorldContext(TEXT("PlayWorld"));
	const FName EditorStopPlayCommand(TEXT("StopPlaySession"));

	// Escape belongs to the in-game pause menu, so the editor's Stop Play shortcut moves to P.
	void EditorRebindStopPlayShortcut()
	{
		FInputBindingManager& Bindings = FInputBindingManager::Get();
		const TSharedPtr<FUICommandInfo> StopCommand = Bindings.FindCommandInContext(EditorPlayWorldContext, EditorStopPlayCommand);
		if (!StopCommand.IsValid())
		{
			UE_LOG(LogAedirEditor, Warning, TEXT("Stop Play shortcut not rebound: command %s in context %s was not found"), *EditorStopPlayCommand.ToString(), *EditorPlayWorldContext.ToString());
			return;
		}

		const FInputChord NewChord(EKeys::P);
		const FInputChord ActiveChord = *StopCommand->GetActiveChord(EMultipleKeyBindingIndex::Primary);
		if (ActiveChord == NewChord)
		{
			return;
		}

		if (ActiveChord != FInputChord(EKeys::Escape))
		{
			UE_LOG(LogAedirEditor, Log, TEXT("Stop Play shortcut left as %s (customised by the user)"), *ActiveChord.GetInputText().ToString());
			return;
		}

		if (Bindings.FindCommandInContext(EditorPlayWorldContext, NewChord, false).IsValid())
		{
			UE_LOG(LogAedirEditor, Warning, TEXT("Stop Play shortcut not rebound: P is already used in the Play World context"));
			return;
		}

		StopCommand->SetActiveChord(NewChord, EMultipleKeyBindingIndex::Primary);
		Bindings.SaveInputBindings();
		UE_LOG(LogAedirEditor, Log, TEXT("Stop Play in Editor shortcut moved from Escape to P so Escape opens the pause menu"));
	}

	// The editor closed while a play session still runs (a scripted quit, or "quit" typed in the console): play is ended
	// first, as Stop would, so the play world is torn down whole. Left to the final clean-up instead, a play world that
	// came from a level change keeps its world subsystems up to the end, and DynamicWind's wind source is destroyed while
	// still registered with the renderer, which asserts.
	void EditorEndPlayBeforeExit()
	{
		if (GEditor && GEditor->PlayWorld)
		{
			UE_LOG(LogAedirEditor, Display, TEXT("The editor closes during play: play is ended first"));
			GEditor->EndPlayMap();
		}
	}

	// Test runs (-AedirNoThrottle): an editor opened hidden is never in the foreground, and the editor slows itself to a few
	// frames a second then; a run that measures editor Play as a person has it in front of them asks it not to.
	void EditorKeepFullSpeedForTests()
	{
		if (GEditor && FParse::Param(FCommandLine::Get(), TEXT("AedirNoThrottle")))
		{
			GEditor->ShouldDisableCPUThrottlingDelegates.Add(UEditorEngine::FShouldDisableCPUThrottling::CreateLambda([]() { return true; }));
			UE_LOG(LogAedirEditor, Display, TEXT("The editor keeps its full speed out of the foreground (-AedirNoThrottle)"));
		}
	}

	class FAedirEditorModule : public FDefaultGameModuleImpl
	{
	public:
		virtual void StartupModule() override
		{
			// UnrealEd registers the Play World commands while the editor initialises, which happens after modules like this one load.
			if (FPlayWorldCommands::IsRegistered())
			{
				EditorRebindStopPlayShortcut();
				EditorKeepFullSpeedForTests();
			}
			else
			{
				EditorInitializedHandle = FEditorDelegates::OnEditorInitialized.AddLambda([](double)
				{
					EditorRebindStopPlayShortcut();
					EditorKeepFullSpeedForTests();
				});
			}
			EditorPreExitHandle = FEditorDelegates::OnEditorPreExit.AddStatic(&EditorEndPlayBeforeExit);
		}

		virtual void ShutdownModule() override
		{
			FEditorDelegates::OnEditorInitialized.Remove(EditorInitializedHandle);
			FEditorDelegates::OnEditorPreExit.Remove(EditorPreExitHandle);
		}

	private:
		FDelegateHandle EditorInitializedHandle;
		FDelegateHandle EditorPreExitHandle;
	};
}

IMPLEMENT_MODULE(FAedirEditorModule, AedirEditor);
