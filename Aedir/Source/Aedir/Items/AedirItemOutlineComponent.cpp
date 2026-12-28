#include "Items/AedirItemOutlineComponent.h"

#include "Aedir.h"
#include "Components/PostProcessComponent.h"
#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Game/AedirDoor.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Player/AedirOrbitCamera.h"
#include "Settings/AedirSettingsSubsystem.h"

static TAutoConsoleVariable<int32> CVarAedirOutlineLog(TEXT("aedir.OutlineLog"), 0,
	TEXT("1: logs the item outlined, the fade in and out, and whether the setting has it on, each tenth of a second while it changes."));

namespace
{
	// The stencil the item code draws a targeted item with, and the one an item still fading out is drawn with here.
	constexpr int32 OutlineTargetStencil = 250;
	constexpr int32 OutlineFadingStencil = 251;
	// Custom depth with the stencil written too, which the outline reads.
	constexpr int32 OutlineCustomDepthWithStencil = 3;
	constexpr float OutlineLogInterval = 0.1f;
}

UAedirItemOutlineComponent::UAedirItemOutlineComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	// The photo camera may hold the world still, and the outline still has to go.
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

void UAedirItemOutlineComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner || Owner->GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);
		return;
	}

	// The stencil is only written with custom depth at 3; the project leaves it at the engine's default.
	if (IConsoleVariable* CustomDepth = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth")))
	{
		if (CustomDepth->GetInt() < OutlineCustomDepthWithStencil)
		{
			UE_LOG(LogAedir, Log, TEXT("[Outline] r.CustomDepth %d -> %d so the item outline can read the stencil"), CustomDepth->GetInt(), OutlineCustomDepthWithStencil);
			CustomDepth->Set(OutlineCustomDepthWithStencil, ECVF_SetByCode);
		}
	}

	Screen = NewObject<UPostProcessComponent>(Owner, TEXT("ItemOutlineScreen"));
	Screen->bUnbound = true;
	Screen->Priority = 5.f;
	Screen->BlendWeight = 1.f;
	Screen->bEnabled = false;
	if (UMaterialInterface* Material = Cast<UMaterialInterface>(OutlineMaterial.TryLoad()))
	{
		ScreenInstance = UMaterialInstanceDynamic::Create(Material, this);
		Screen->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, ScreenInstance));
	}
	else
	{
		UE_LOG(LogAedir, Warning, TEXT("[Outline] the outline material %s is missing"), *OutlineMaterial.ToString());
	}
	Screen->RegisterComponent();
}

void UAedirItemOutlineComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	ReleaseFading();
	UnmarkItem(Targeted.Get());
	Targeted.Reset();
	Super::EndPlay(Reason);
}

void UAedirItemOutlineComponent::MarkItem(AActor* Item, int32 Stencil) const
{
	if (!Item)
	{
		return;
	}
	// Of a door only the handle on the face before the player.
	if (const AAedirDoor* Door = Cast<AAedirDoor>(Item))
	{
		const float Face = Door->GetFace(GetOwner()->GetActorLocation());
		for (const float Each : { -1.f, 1.f })
		{
			if (UStaticMeshComponent* Pull = Door->GetPull(Each))
			{
				Pull->SetRenderCustomDepth(Each == Face);
				Pull->SetCustomDepthStencilValue(Stencil);
			}
		}
		return;
	}
	// Every mesh of the item that is drawn: a catalog item shows its model on detail meshes, not on its root.
	TInlineComponentArray<UMeshComponent*> Meshes(Item);
	for (UMeshComponent* Each : Meshes)
	{
		if (Each && Each->IsVisible())
		{
			Each->SetRenderCustomDepth(true);
			Each->SetCustomDepthStencilValue(Stencil);
		}
	}
}

void UAedirItemOutlineComponent::UnmarkItem(AActor* Item) const
{
	if (!Item)
	{
		return;
	}
	// The root mesh of the item the interaction still highlights is left as the item code set it.
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const UAedirInteractionComponent* Interaction = Pawn ? Pawn->FindComponentByClass<UAedirInteractionComponent>() : nullptr;
	const bool bHighlighted = Interaction && Interaction->GetHighlightedItem() == Item;
	TInlineComponentArray<UMeshComponent*> Meshes(Item);
	for (UMeshComponent* Each : Meshes)
	{
		if (Each && !(bHighlighted && Each == CastChecked<AAedirItemActor>(Item)->Mesh))
		{
			Each->SetRenderCustomDepth(false);
			Each->SetCustomDepthStencilValue(OutlineTargetStencil);
		}
	}
}

void UAedirItemOutlineComponent::ReleaseFading()
{
	AActor* Item = Fading.Get();
	Fading.Reset();
	FadeOut = 0.f;
	if (Item && Item != Targeted.Get())
	{
		UnmarkItem(Item);
	}
}

void UAedirItemOutlineComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	// In the photo camera no edge is drawn, as the compass and the bars are not: it goes at once and fades in again after.
	const UAedirOrbitCameraComponent* PhotoCamera = Pawn ? Pawn->FindComponentByClass<UAedirOrbitCameraComponent>() : nullptr;
	if (PhotoCamera && PhotoCamera->IsOrbitWanted())
	{
		ReleaseFading();
		FadeIn = 0.f;
		if (Screen)
		{
			Screen->bEnabled = false;
		}
		return;
	}
	if (GetWorld()->IsPaused())
	{
		return;
	}
	const bool bEnabled = UAedirSettingsSubsystem::GetValues().bItemOutline && Pawn && Pawn->IsLocallyControlled();
	const UAedirInteractionComponent* Interaction = Pawn ? Pawn->FindComponentByClass<UAedirInteractionComponent>() : nullptr;
	AActor* Now = bEnabled && Interaction ? Interaction->GetLookedAtActor() : nullptr;

	if (Now != Targeted.Get())
	{
		AActor* Was = Targeted.Get();
		const float WasFade = FadeIn;
		Targeted = Now;
		FadeIn = 0.f;
		if (Now && Now == Fading.Get())
		{
			// Looked back at the item still fading: it fades in again from where it was.
			FadeIn = FadeOut;
			Fading.Reset();
			FadeOut = 0.f;
		}
		if (Was && bEnabled && WasFade > 0.f)
		{
			// The item looked away from stays in the custom stencil, under its own value, for as long as it fades out.
			ReleaseFading();
			Fading = Was;
			FadeOut = WasFade;
		}
		else if (Was)
		{
			UnmarkItem(Was);
		}
	}
	// Marked each frame, so a model built or shown after the item was targeted is outlined too.
	MarkItem(Targeted.Get(), OutlineTargetStencil);
	MarkItem(Fading.Get(), OutlineFadingStencil);

	if (Targeted.IsValid())
	{
		FadeIn = FadeInSeconds > 0.f ? FMath::Min(FadeIn + DeltaTime / FadeInSeconds, 1.f) : 1.f;
	}
	if (Fading.IsValid())
	{
		FadeOut = FadeOutSeconds > 0.f ? FadeOut - DeltaTime / FadeOutSeconds : 0.f;
		if (FadeOut <= 0.f)
		{
			ReleaseFading();
		}
	}
	else
	{
		FadeOut = 0.f;
	}

	const bool bShown = bEnabled && ScreenInstance && (FadeIn > 0.f || FadeOut > 0.f);
	if (Screen && Screen->bEnabled != bShown)
	{
		Screen->bEnabled = bShown;
	}
	if (bShown)
	{
		// Eased, so the edge comes and goes softly rather than at an even rate.
		ScreenInstance->SetScalarParameterValue(TEXT("FadeIn"), FMath::SmoothStep(0.f, 1.f, FadeIn));
		ScreenInstance->SetScalarParameterValue(TEXT("FadeOut"), FMath::SmoothStep(0.f, 1.f, FMath::Max(FadeOut, 0.f)));
		ScreenInstance->SetScalarParameterValue(TEXT("Width"), WidthPixels);
		ScreenInstance->SetScalarParameterValue(TEXT("Opacity"), Opacity);
		ScreenInstance->SetScalarParameterValue(TEXT("Brightness"), Brightness);
		ScreenInstance->SetScalarParameterValue(TEXT("Tolerance"), OccluderToleranceCm);
		ScreenInstance->SetVectorParameterValue(TEXT("Tint"), Tint);
	}

	// Logged while the outline fades either way, and whenever the setting or the target changes.
	const bool bFading = (Targeted.IsValid() && FadeIn < 1.f) || Fading.IsValid();
	const bool bChanged = bEnabled != bLastEnabled || Targeted.Get() != LastLoggedTarget.Get();
	if (CVarAedirOutlineLog.GetValueOnGameThread() != 0 && (bFading || bChanged || bWasFading))
	{
		const double Time = GetWorld()->GetTimeSeconds();
		if (Time - LastLogTime >= OutlineLogInterval || bChanged || !bFading)
		{
			LastLogTime = Time;
			LastLoggedTarget = Targeted;
			UE_LOG(LogAedir, Display, TEXT("[Outline] t=%.2f setting=%s target=%s in=%.2f fading=%s out=%.2f shown=%d"), Time, bEnabled ? TEXT("on") : TEXT("off"),
				*GetNameSafe(Targeted.Get()), FadeIn, *GetNameSafe(Fading.Get()), FMath::Max(FadeOut, 0.f), bShown ? 1 : 0);
		}
	}
	bLastEnabled = bEnabled;
	bWasFading = bFading;
}
