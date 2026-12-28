#include "HUD/AedirHUD.h"
#include "UI/AedirSubtitleSubsystem.h"

#include "Items/AedirItemActor.h"
#include "Npc/AedirNpc.h"
#include "Player/AedirPlayerCharacter.h"

#include "Settings/AedirSettingsSubsystem.h"
#include "HUD/AedirMarkerSubsystem.h"
#include "CanvasTypes.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Combat/AedirCombatComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/Canvas.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Physics/AedirBalanceComponent.h"
#include "UI/AedirJournalSubsystem.h"
#include "UI/AedirMenuSubsystem.h"
#include "UI/AedirUIStyle.h"

namespace
{
	// The lift bar shown while getting up: half its width and its thickness at a 1080-high screen.
	constexpr float AedirGetUpBarHalfWidth = 70.f;
	constexpr float AedirGetUpBarThickness = 6.f;
}

namespace
{
	constexpr float HudLookRangeCm = 1500.f;
	constexpr float HudPointRadiusCm = 45.f;
	constexpr float HudPointItemRadiusCm = 30.f;
	constexpr float HudPointLiftCm = 3.f;
	constexpr float HudPointPostCm = 60.f;
	constexpr int32 HudPointRingSteps = 28;
	constexpr float HudPointTextHeight = 0.62f;
	constexpr float HudTalkRangeCm = 300.f;
	constexpr float HudTargetGap = 10.f;
	constexpr float HudTargetFontSize = 14.f;
	constexpr float HudSubtitleFontSize = 15.f;
	constexpr float HudSubtitleWidthShare = 0.5f;
	constexpr float HudSubtitleBottomMargin = 170.f;
	constexpr int32 HudSubtitleMaxLines = 2;
	// A thin dark ring around every letter of a subtitle, so the words read over snow and sky as well as over shade.
	constexpr float HudSubtitleOutlineReach = 1.2f;
	constexpr float HudSubtitleOutlineAlpha = 0.55f;
	constexpr float HudSubtitleShadowAlpha = 1.f;
	constexpr float HudTargetBarWidth = 300.f;
	constexpr float HudTargetBarHeight = 4.f;
	constexpr float HudTargetBarGap = 3.f;
	constexpr float HudTargetOverHeadCm = 26.f;
	// Seconds a foe's life bar stays after the player last looked at it while it fought, so a sidestep does not hide it.
	constexpr double HudFoeLingerSeconds = 8.0;
	constexpr float HudNeedBarHeight = 7.f;
	constexpr float HudNeedBarGap = 6.f;
	constexpr float HudNeedBarSpace = 3.f;
	constexpr float HudNeedFontSize = 10.f;
	constexpr float HudNeedLowShare = 0.25f;
	const FLinearColor HudHungerColor(0.42f, 0.24f, 0.05f);
	const FLinearColor HudThirstColor(0.07f, 0.26f, 0.36f);
	const FLinearColor HudNeedLowColor(0.5f, 0.07f, 0.04f);
	constexpr float HudPromptLift = 14.f;
	constexpr float HudPromptFontSize = 13.f;
	// Names shown in the world, over a thing that can be taken and over the head of someone looked at: small, not to cover what they name.
	constexpr float HudWorldLabelFontSize = 9.5f;
	constexpr float HudBarFullThreshold = 0.999f;
	constexpr float HudBarVisibleThreshold = 0.01f;
	constexpr float HudBarTrailSpeed = 0.4f;
	constexpr float HudBarCenterFractions[3] = { 0.22f, 0.5f, 0.78f };
	constexpr float HudBarTaper = 16.f;
	constexpr float HudMarkerClampAlpha = 0.55f;
	constexpr float HudUndiscoveredAlpha = 0.45f;
	constexpr float HudMetersPerUnit = 0.01f;
	constexpr float HudMarkerLabelDegrees = 7.f;
	constexpr float HudCompassEndFade = 0.26f;
	constexpr float HudCompassTaper = 0.2f;
	constexpr float HudCompassPoleFontSize = 12.f;
	constexpr float HudCompassLabelFontSize = 9.f;
	constexpr float HudNotificationLifetime = 4.f;
	constexpr float HudNotificationFadeIn = 0.3f;
	constexpr float HudNotificationFadeOut = 0.7f;
	constexpr float HudNotificationTop = 118.f;
	constexpr float HudNotificationSpacing = 42.f;
	constexpr float HudNotificationFontSize = 16.f;
	const FLinearColor HudMissionColor(FColor(226, 190, 112));
	// Those fighting the player, on the compass.
	const FLinearColor HudFoeColor(FColor(188, 28, 22));
	constexpr float HudFoeDotRadius = 3.f;
	// Out of breath the sight closes in from the edges. The middle stays visible even with nothing left.
	constexpr int32 HudFatigueCells = 56;
	constexpr float HudFatigueEdgeAlpha = 0.85f;
	constexpr float HudFatigueCenterAlpha = 0.22f;
	constexpr float HudFatigueFollowSpeed = 1.5f;
	constexpr float HudFatigueClearStart = 0.9f;
	constexpr float HudFatigueClearEnd = 0.12f;
	constexpr float HudFatigueBlackAt = 1.3f;
	constexpr float HudFatiguePulseShare = 0.04f;
	constexpr float HudFatiguePulseSpeed = 1.6f;

	struct FHudCompassPole
	{
		const TCHAR* Text;
		float Bearing;
	};

	const FHudCompassPole HudCompassPoles[] =
	{
		{ TEXT("N"), 0.f },
		{ TEXT("E"), 90.f },
		{ TEXT("S"), 180.f },
		{ TEXT("W"), 270.f }
	};

	float HudNormalizeDegrees(float Degrees)
	{
		float Result = FMath::Fmod(Degrees, 360.f);
		if (Result < 0.f)
		{
			Result += 360.f;
		}
		return Result;
	}

	// Maps any angle to the range [-180, 180).
	float HudSignedDegrees(float Degrees)
	{
		return HudNormalizeDegrees(Degrees + 180.f) - 180.f;
	}

	// Full in the middle of the strip, nothing at its ends. Position runs from -1 to 1.
	float HudCompassFade(float Position)
	{
		return FMath::SmoothStep(0.f, HudCompassEndFade, 1.f - FMath::Abs(Position));
	}

	// Half height of the compass strip at a position from -1 to 1: full in the middle, narrowing towards the ends.
	float HudCompassHalfHeight(float Position, float FullHalfHeight)
	{
		return FullHalfHeight * FMath::Lerp(0.12f, 1.f, FMath::SmoothStep(0.f, HudCompassTaper, 1.f - FMath::Abs(Position)));
	}

	// Backing strip and its thin metal edge lines, built from columns so the ends taper and fade together.
	void HudAddCompassStrip(FAedirUIMesh& Mesh, const FVector2f& Center, float HalfWidth, float HalfHeight, float Scale)
	{
		using namespace AedirUIStyle;

		constexpr int32 Columns = 36;
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			const float PositionA = -1.f + 2.f * Column / Columns;
			const float PositionB = -1.f + 2.f * (Column + 1) / Columns;
			const float FadeA = HudCompassFade(PositionA);
			const float FadeB = HudCompassFade(PositionB);
			const float HeightA = HudCompassHalfHeight(PositionA, HalfHeight);
			const float HeightB = HudCompassHalfHeight(PositionB, HalfHeight);
			const float XA = Center.X + PositionA * HalfWidth;
			const float XB = Center.X + PositionB * HalfWidth;

			const FLinearColor MiddleA(0.f, 0.f, 0.f, 0.62f * FadeA);
			const FLinearColor MiddleB(0.f, 0.f, 0.f, 0.62f * FadeB);
			const FLinearColor EdgeA(0.f, 0.f, 0.f, 0.42f * FadeA);
			const FLinearColor EdgeB(0.f, 0.f, 0.f, 0.42f * FadeB);

			Mesh.AddQuad(FVector2f(XA, Center.Y - HeightA), FVector2f(XB, Center.Y - HeightB), FVector2f(XB, Center.Y), FVector2f(XA, Center.Y), EdgeA, EdgeB, MiddleB, MiddleA);
			Mesh.AddQuad(FVector2f(XA, Center.Y), FVector2f(XB, Center.Y), FVector2f(XB, Center.Y + HeightB), FVector2f(XA, Center.Y + HeightA), MiddleA, MiddleB, EdgeB, EdgeA);

			const FLinearColor LineA = WithAlpha(Metal, 0.8f * FadeA);
			const FLinearColor LineB = WithAlpha(Metal, 0.8f * FadeB);
			const float LineThickness = FMath::Max(1.f, Scale);
			Mesh.AddLine(FVector2f(XA, Center.Y - HeightA), FVector2f(XB, Center.Y - HeightB), LineThickness, LineA, LineB);
			Mesh.AddLine(FVector2f(XA, Center.Y + HeightA), FVector2f(XB, Center.Y + HeightB), LineThickness, LineA, LineB);
		}
	}

	// Small metal ornament that closes one end of the strip. Side is -1 for the left end and 1 for the right.
	void HudAddCompassCap(FAedirUIMesh& Mesh, const FVector2f& Tip, float Side, float Scale)
	{
		using namespace AedirUIStyle;

		const FLinearColor Solid = WithAlpha(Metal, 0.95f);
		const FLinearColor Soft = WithAlpha(Metal, 0.5f);
		AddDiamond(Mesh, Tip, 3.2f * Scale, 6.f * Scale, Solid);
		AddDiamondOutline(Mesh, Tip, 6.5f * Scale, 10.f * Scale, Scale, Soft);
		AddDiamond(Mesh, Tip + FVector2f(Side * 11.f * Scale, 0.f), 3.5f * Scale, 1.6f * Scale, Solid);

		// Two barbs curling back towards the strip.
		const FVector2f BarbRoot = Tip - FVector2f(Side * 7.f * Scale, 0.f);
		for (const float Vertical : { -1.f, 1.f })
		{
			const FVector2f BarbEnd = BarbRoot + FVector2f(-Side * 15.f * Scale, Vertical * 7.f * Scale);
			Mesh.AddLine(BarbRoot, BarbEnd, Scale, Solid, WithAlpha(Metal, 0.f));
		}
	}

	// Arrow pointing down at the strip for quests.
	void HudAddQuestArrow(FAedirUIMesh& Mesh, const FVector2f& Tip, float Scale, const FLinearColor& Color)
	{
		const FVector2f ShadowOffset(0.f, 1.5f * Scale);
		const FVector2f Left = Tip + FVector2f(-7.f, -11.f) * Scale;
		const FVector2f Right = Tip + FVector2f(7.f, -11.f) * Scale;
		const FVector2f Notch = Tip + FVector2f(0.f, -7.f) * Scale;
		const FVector2f ShadowLeft[] = { Left + ShadowOffset, Notch + ShadowOffset, Tip + ShadowOffset };
		const FVector2f ShadowRight[] = { Notch + ShadowOffset, Right + ShadowOffset, Tip + ShadowOffset };
		const FLinearColor Shadow(0.f, 0.f, 0.f, 0.6f * Color.A);
		Mesh.AddConvex(ShadowLeft, Shadow);
		Mesh.AddConvex(ShadowRight, Shadow);
		const FVector2f LeftPoints[] = { Left, Notch, Tip };
		const FVector2f RightPoints[] = { Notch, Right, Tip };
		Mesh.AddConvex(LeftPoints, Color);
		Mesh.AddConvex(RightPoints, AedirUIStyle::WithAlpha(Color, 0.72f));
	}
}

void AAedirHUD::DrawFatigue(const UAedirStatsComponent* Stats)
{
	using namespace AedirUIStyle;

	// The sight closes and clears slowly, whatever the stamina jumps by.
	const float FatigueTarget = Stats && !Stats->IsDead() ? Stats->GetFatigue() : 0.f;
	const UWorld* FatigueWorld = GetWorld();
	FatigueShown = FMath::FInterpTo(FatigueShown, FatigueTarget, FatigueWorld ? FatigueWorld->GetDeltaSeconds() : 0.f, HudFatigueFollowSpeed);
	const float Fatigue = FatigueShown;
	if (!Canvas || !Canvas->Canvas || Fatigue <= 0.002f)
	{
		return;
	}

	const FVector2f Size(static_cast<float>(Canvas->SizeX), static_cast<float>(Canvas->SizeY));
	const UWorld* World = GetWorld();
	const float Pulse = FMath::Sin((World ? World->GetTimeSeconds() : 0.f) * HudFatiguePulseSpeed) * HudFatiguePulseShare * Fatigue;
	const float Clear = FMath::Lerp(HudFatigueClearStart, HudFatigueClearEnd, Fatigue) + Pulse;
	const float EdgeAlpha = HudFatigueEdgeAlpha * FMath::SmoothStep(0.f, 0.2f, Fatigue);
	const float CenterAlpha = HudFatigueCenterAlpha * Fatigue * Fatigue;
	const auto ColorAt = [&](int32 CellX, int32 CellY)
	{
		const FVector2f Offset(CellX * 2.f / HudFatigueCells - 1.f, CellY * 2.f / HudFatigueCells - 1.f);
		const float Dark = FMath::SmoothStep(Clear, FMath::Max(HudFatigueBlackAt, Clear + 0.5f), Offset.Size());
		return FLinearColor(0.f, 0.f, 0.f, FMath::Lerp(CenterAlpha, EdgeAlpha, Dark));
	};

	FAedirUIMesh Mesh(1.f);
	for (int32 CellY = 0; CellY < HudFatigueCells; ++CellY)
	{
		for (int32 CellX = 0; CellX < HudFatigueCells; ++CellX)
		{
			const FVector2f Min(Size.X * CellX / HudFatigueCells, Size.Y * CellY / HudFatigueCells);
			const FVector2f Max(Size.X * (CellX + 1) / HudFatigueCells, Size.Y * (CellY + 1) / HudFatigueCells);
			Mesh.AddGradientRect(Min, Max, ColorAt(CellX, CellY), ColorAt(CellX + 1, CellY), ColorAt(CellX + 1, CellY + 1), ColorAt(CellX, CellY + 1));
		}
	}
	DrawMesh(*Canvas->Canvas, Mesh);
}

void AAedirHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas)
	{
		return;
	}

	const UWorld* World = GetWorld();
	const float DeltaSeconds = World ? World->GetDeltaSeconds() : 0.f;

	APawn* Pawn = GetOwningPawn();
	AAedirCreature* Creature = Cast<AAedirCreature>(Pawn);
	const UAedirStatsComponent* Stats = Creature ? Creature->Stats.Get() : nullptr;

	// Menus cover the screen on their own, like in the games the HUD steps aside while one is open.
	const APlayerController* PlayerController = GetOwningPlayerController();
	const ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	const UAedirMenuSubsystem* Menus = LocalPlayer ? LocalPlayer->GetSubsystem<UAedirMenuSubsystem>() : nullptr;
	const bool bMenuOpen = Menus && (Menus->IsMenuOpen() || Menus->IsCharacterCreationOpen());

	UpdateSkillNotifications(DeltaSeconds, Stats);
	// The free camera shows the world alone: no bars, no compass, no names over people or things.
	const AAedirPlayerCharacter* PhotoPlayer = Cast<AAedirPlayerCharacter>(Pawn);
	if (bMenuOpen || (PhotoPlayer && PhotoPlayer->IsPhotoCamera()))
	{
		return;
	}

	DrawFatigue(Stats);

	const FAedirGameplaySettings& Shown = UAedirSettingsSubsystem::GetValues();
	if (Shown.bShowCompass)
	{
		DrawCompass(Pawn);
	}
	if (Shown.bShowBars)
	{
		DrawBars(DeltaSeconds, Stats);
	}
	DrawSkillNotifications();
	DrawPrompt(Creature);
	DrawLookTarget(Creature);
	DrawPointMarker(Creature);
	DrawConsoleSelection(Creature);
	DrawNeeds(Stats);
	DrawSubtitles(Pawn);

	if (const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(Pawn))
	{
		DrawHurtEdges(Player->GetHurtShare() * Player->HurtEdgeMaxAlpha * (0.85f + 0.15f * Player->GetHeartPulse()));
		DrawSenseDarkness(Player->GetSenseDarkness());
	}
}

void AAedirHUD::DrawSubtitles(const APawn* Pawn)
{
	const UAedirSubtitleSubsystem* Subtitles = GetWorld() ? GetWorld()->GetSubsystem<UAedirSubtitleSubsystem>() : nullptr;
	if (!Canvas || !Pawn || !Subtitles)
	{
		return;
	}
	TArray<FAedirSubtitle> Heard;
	Subtitles->GetHeard(Pawn->GetActorLocation(), Heard);
	if (Heard.IsEmpty())
	{
		return;
	}

	// As in Skyrim: low in the middle, the speaker's name dimmed before the words, the newest line at the bottom.
	using namespace AedirUIStyle;
	const float Scale = ScaleForHeight(static_cast<float>(Canvas->SizeY));
	// The regular face rather than the light one of the dialogue: during play the words stand over the bright world, not over
	// the darkening a conversation lays on the screen, and the thin strokes vanish there.
	const FSlateFontInfo Font = RegularFont(HudSubtitleFontSize * Scale);
	const float OutlineReach = FMath::Max(1.f, HudSubtitleOutlineReach * Scale);
	const auto DrawSubtitleText = [this, &Font, OutlineReach](const FString& Text, const FVector2f& Position, const FLinearColor& Color)
	{
		const FLinearColor Outline(0.f, 0.f, 0.f, HudSubtitleOutlineAlpha * Color.A);
		for (int32 Step = 0; Step < 8; ++Step)
		{
			const float Angle = UE_TWO_PI * Step / 8.f;
			const FVector2f Offset(FMath::Cos(Angle) * OutlineReach, FMath::Sin(Angle) * OutlineReach);
			AedirUIStyle::DrawText(*Canvas, Text, Font, Position + Offset, Outline, EAedirTextAlign::Left, 0.f);
		}
		AedirUIStyle::DrawText(*Canvas, Text, Font, Position, Color, EAedirTextAlign::Left, HudSubtitleShadowAlpha);
	};
	const float MaxWidth = static_cast<float>(Canvas->SizeX) * HudSubtitleWidthShare;
	const float CenterX = static_cast<float>(Canvas->SizeX) * 0.5f;
	float Bottom = static_cast<float>(Canvas->SizeY) - HudSubtitleBottomMargin * Scale;
	for (int32 Index = Heard.Num() - 1; Index >= 0 && Index >= Heard.Num() - HudSubtitleMaxLines; --Index)
	{
		const FString Name = Heard[Index].Speaker.ToString() + TEXT(": ");
		// Words are wrapped into rows no wider than the share of the screen; the name stands before the first row.
		TArray<FString> Words;
		Heard[Index].Line.ToString().ParseIntoArrayWS(Words);
		TArray<FString> Rows;
		FString Row = Name;
		for (const FString& Word : Words)
		{
			const FString Tried = Row.IsEmpty() ? Word : Row + TEXT(" ") + Word;
			if (!Row.IsEmpty() && Row != Name && MeasureText(Tried, Font).X > MaxWidth)
			{
				Rows.Add(Row);
				Row = Word;
			}
			else
			{
				Row = Row == Name ? Row + Word : Tried;
			}
		}
		Rows.Add(Row);

		const float RowHeight = MeasureText(TEXT("Ag"), Font).Y * 1.15f;
		Bottom -= RowHeight * Rows.Num();
		for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
		{
			const float Y = Bottom + RowHeight * RowIndex;
			const float Width = MeasureText(Rows[RowIndex], Font).X;
			const float Left = CenterX - Width * 0.5f;
			if (RowIndex == 0)
			{
				const float NameWidth = MeasureText(Name, Font).X;
				DrawSubtitleText(Name, FVector2f(Left, Y), TextDim);
				DrawSubtitleText(Rows[RowIndex].RightChop(Name.Len()), FVector2f(Left + NameWidth, Y), IvoryBright);
			}
			else
			{
				DrawSubtitleText(Rows[RowIndex], FVector2f(Left, Y), IvoryBright);
			}
		}
		Bottom -= RowHeight * 0.4f;
	}
}

void AAedirHUD::DrawCompass(const APawn* Pawn)
{
	using namespace AedirUIStyle;

	APlayerController* PlayerController = GetOwningPlayerController();
	if (!Canvas || !Canvas->Canvas || !PlayerController || !PlayerController->PlayerCameraManager)
	{
		return;
	}

	const float Scale = ScaleForHeight(static_cast<float>(Canvas->SizeY));
	const float Heading = HudNormalizeDegrees(PlayerController->PlayerCameraManager->GetCameraRotation().Yaw);
	const float HalfFov = FMath::Max(1.f, CompassFovDegrees * 0.5f);
	const float ScreenWidth = static_cast<float>(Canvas->SizeX);
	const float HalfWidth = ScreenWidth * CompassWidthFraction * 0.5f;
	const float HalfHeight = CompassHeight * 0.5f * Scale;
	const FVector2f Center(ScreenWidth * 0.5f, (CompassTopMargin + CompassHeight * 0.5f) * Scale);
	const float StripBottom = Center.Y + HalfHeight;

	FAedirUIMesh Mesh(1.f);
	HudAddCompassStrip(Mesh, Center, HalfWidth, HalfHeight, Scale);
	HudAddCompassCap(Mesh, Center - FVector2f(HalfWidth, 0.f), -1.f, Scale);
	HudAddCompassCap(Mesh, Center + FVector2f(HalfWidth, 0.f), 1.f, Scale);

	// Heading pointer in the middle of the upper edge.
	const FVector2f PointerTip(Center.X, Center.Y - HalfHeight + 4.f * Scale);
	const FVector2f PointerPoints[] = { PointerTip, FVector2f(Center.X - 3.5f * Scale, PointerTip.Y - 4.f * Scale), FVector2f(Center.X + 3.5f * Scale, PointerTip.Y - 4.f * Scale) };
	Mesh.AddConvex(PointerPoints, WithAlpha(Metal, 0.85f));

	for (int32 Step = 0; Step < 24; ++Step)
	{
		const float Relative = HudSignedDegrees(Step * 15.f - Heading);
		if (FMath::Abs(Relative) > HalfFov || Step % 6 == 0)
		{
			continue;
		}

		const float Position = Relative / HalfFov;
		const float Fade = HudCompassFade(Position);
		const float X = Center.X + Position * HalfWidth;
		if (Step % 3 == 0)
		{
			AddDiamond(Mesh, FVector2f(X, Center.Y), 2.6f * Scale, 4.2f * Scale, WithAlpha(Metal, 0.75f * Fade));
		}
		else
		{
			const FVector2f TickBottom(X, Center.Y + HalfHeight * 0.72f);
			const FLinearColor TickColor = WithAlpha(Metal, 0.5f * Fade);
			Mesh.AddLine(TickBottom, TickBottom - FVector2f(0.f, 5.f * Scale), Scale, TickColor, TickColor);
		}
	}

	const FAedirMapMarker* LabelledMarker = nullptr;
	float LabelledRelative = HudMarkerLabelDegrees;
	UWorld* World = GetWorld();
	const UAedirMarkerSubsystem* Markers = World ? World->GetSubsystem<UAedirMarkerSubsystem>() : nullptr;
	const FVector PawnLocation = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;

	if (Markers && Pawn)
	{
		for (const FAedirMapMarker& Marker : Markers->GetMarkers())
		{
			if (!Marker.bRevealed)
			{
				continue;
			}

			const FVector Delta = Marker.Location - PawnLocation;
			const float Bearing = HudNormalizeDegrees(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X))));
			const float Relative = HudSignedDegrees(Bearing - Heading);
			const FLinearColor BaseColor = Marker.Type == EAedirMarkerType::Mission ? HudMissionColor : (Marker.Type == EAedirMarkerType::Area ? Ivory : Marker.Color);
			const FLinearColor Color = Marker.bDiscovered ? BaseColor : WithAlpha(BaseColor, HudUndiscoveredAlpha);

			if (FMath::Abs(Relative) > HalfFov * 0.92f)
			{
				// Behind the player: quests rest on the end of the strip they are closest to.
				if (Marker.Type == EAedirMarkerType::Mission)
				{
					const float Side = Relative > 0.f ? 1.f : -1.f;
					AddDiamond(Mesh, FVector2f(Center.X + Side * HalfWidth * 0.9f, Center.Y), 3.5f * Scale, 3.5f * Scale, WithAlpha(Color, HudMarkerClampAlpha));
				}
				continue;
			}

			const FVector2f Spot(Center.X + Relative / HalfFov * HalfWidth, Center.Y);
			if (Marker.Type == EAedirMarkerType::Mission)
			{
				HudAddQuestArrow(Mesh, Spot + FVector2f(0.f, HalfHeight * 0.6f), Scale, Color);
			}
			else if (Marker.Type == EAedirMarkerType::Area)
			{
				AddDiamond(Mesh, Spot, 7.f * Scale, 7.f * Scale, FLinearColor(0.f, 0.f, 0.f, 0.6f * Color.A));
				AddDiamondOutline(Mesh, Spot, 7.f * Scale, 7.f * Scale, 1.2f * Scale, Color);
				if (Marker.bDiscovered)
				{
					AddDiamond(Mesh, Spot, 2.5f * Scale, 2.5f * Scale, Color);
				}
			}
			else
			{
				const FVector2f FlagPoints[] = { Spot + FVector2f(0.f, -7.f) * Scale, Spot + FVector2f(6.f, -3.f) * Scale, Spot + FVector2f(0.f, 1.f) * Scale };
				Mesh.AddConvex(FlagPoints, Color);
				Mesh.AddLine(Spot + FVector2f(0.f, -7.f) * Scale, Spot + FVector2f(0.f, 7.f) * Scale, 1.2f * Scale, Color, Color);
			}

			// Only the marker the player is facing gets its name, otherwise labels pile up under the strip.
			if (FMath::Abs(Relative) < LabelledRelative && !Marker.Label.IsEmpty())
			{
				LabelledRelative = FMath::Abs(Relative);
				LabelledMarker = &Marker;
			}
		}
	}

	// Every living body fighting the player is a small red dot where it is, at the end of the strip it is nearest to when
	// out of sight.
	if (World && Pawn)
	{
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			const AAedirCreature* Foe = *It;
			if (Foe == Pawn || !Foe->Combat || Foe->Combat->GetAITarget() != Pawn || (Foe->Stats && (Foe->Stats->IsDead() || Foe->Stats->IsDying())))
			{
				continue;
			}
			// Where the body is: lying or flung, the capsule stays where it fell while the body itself goes on moving.
			const USkeletalMeshComponent* FoeBody = Foe->GetMesh();
			const FVector FoeAt = FoeBody && FoeBody->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE ? FoeBody->GetBoneLocation(TEXT("pelvis")) : Foe->GetActorLocation();
			const FVector Delta = FoeAt - PawnLocation;
			const float Relative = HudSignedDegrees(HudNormalizeDegrees(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X)))) - Heading);
			const bool bSeen = FMath::Abs(Relative) <= HalfFov * 0.92f;
			const float Position = bSeen ? Relative / HalfFov : (Relative > 0.f ? 0.92f : -0.92f);
			const FVector2f Spot(Center.X + Position * HalfWidth, Center.Y);
			const float Radius = HudFoeDotRadius * Scale;
			FVector2f Rim[12];
			FVector2f Dot[12];
			for (int32 Corner = 0; Corner < 12; ++Corner)
			{
				const float Angle = UE_TWO_PI * Corner / 12.f;
				Rim[Corner] = Spot + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * (Radius + Scale);
				Dot[Corner] = Spot + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
			}
			Mesh.AddConvex(Rim, FLinearColor(0.f, 0.f, 0.f, 0.6f));
			Mesh.AddConvex(Dot, WithAlpha(HudFoeColor, bSeen ? 1.f : HudMarkerClampAlpha));
		}
	}

	DrawMesh(*Canvas->Canvas, Mesh);

	const FSlateFontInfo PoleFont = RegularFont(HudCompassPoleFontSize * Scale);
	const float PoleHeight = MeasureText(TEXT("N"), PoleFont).Y;
	for (const FHudCompassPole& Pole : HudCompassPoles)
	{
		const float Relative = HudSignedDegrees(Pole.Bearing - Heading);
		if (FMath::Abs(Relative) > HalfFov)
		{
			continue;
		}

		const float Position = Relative / HalfFov;
		const FLinearColor Color = WithAlpha(Pole.Bearing == 0.f ? IvoryBright : Ivory, HudCompassFade(Position));
		AedirUIStyle::DrawText(*Canvas, Pole.Text, PoleFont, FVector2f(Center.X + Position * HalfWidth, Center.Y - PoleHeight * 0.5f), Color, EAedirTextAlign::Center, 0.8f);
	}

	if (LabelledMarker)
	{
		const FSlateFontInfo LabelFont = RegularFont(HudCompassLabelFontSize * Scale, 70);
		const FString Text = LabelledMarker->bShowDistance
			? FString::Printf(TEXT("%s   %.0f m"), *LabelledMarker->Label.ToString(), (LabelledMarker->Location - PawnLocation).Size2D() * HudMetersPerUnit)
			: LabelledMarker->Label.ToString();
		AedirUIStyle::DrawText(*Canvas, Text, LabelFont, FVector2f(Center.X, StripBottom + 6.f * Scale), Ivory, EAedirTextAlign::Center, 0.9f);
	}
}

void AAedirHUD::DrawBars(float DeltaSeconds, const UAedirStatsComponent* Stats)
{
	using namespace AedirUIStyle;

	if (!Canvas || !Canvas->Canvas || !Stats)
	{
		return;
	}

	const float Values[3] = { Stats->GetHealth(), Stats->GetMana(), Stats->GetStamina() };
	const float Maxima[3] = { Stats->GetMaxHealth(), Stats->GetMaxMana(), Stats->GetMaxStamina() };
	const FLinearColor BarColors[3] = { HealthBarColor, ManaBarColor, StaminaBarColor };
	const float Scale = ScaleForHeight(static_cast<float>(Canvas->SizeY));
	const float ScreenWidth = static_cast<float>(Canvas->SizeX);
	const float CenterY = static_cast<float>(Canvas->SizeY) - (BarBottomMargin + BarHeight * 0.5f) * Scale;
	const float HalfWidth = BarWidth * 0.5f * Scale;
	const float HalfHeight = BarHeight * 0.5f * Scale;
	const float Taper = HudBarTaper * Scale;

	FAedirUIMesh Mesh(1.f);

	for (int32 Index = 0; Index < 3; ++Index)
	{
		FAedirHudBarState& State = BarStates[Index];
		const float Fraction = Maxima[Index] > 0.f ? FMath::Clamp(Values[Index] / Maxima[Index], 0.f, 1.f) : 0.f;
		// The blood lies behind the health in the same bar: while any of it is gone, the bar stays.
		const float BloodShare = Index == 0 ? Stats->GetBloodFraction() : 0.f;
		const bool bFull = Fraction >= HudBarFullThreshold && (Index != 0 || BloodShare >= HudBarFullThreshold);

		if (bFull)
		{
			State.FullTime = FMath::Min(State.FullTime + DeltaSeconds, BarFadeOutDelay);
		}
		else
		{
			State.FullTime = 0.f;
		}

		const float TargetAlpha = (!bFull || State.FullTime < BarFadeOutDelay) ? 1.f : 0.f;
		State.Alpha = FMath::FInterpConstantTo(State.Alpha, TargetAlpha, DeltaSeconds, TargetAlpha > State.Alpha ? BarFadeInSpeed : BarFadeOutSpeed);

		if (State.Trail < 0.f || Fraction > State.Trail)
		{
			State.Trail = Fraction;
		}
		else
		{
			State.Trail = FMath::FInterpConstantTo(State.Trail, Fraction, DeltaSeconds, HudBarTrailSpeed);
		}

		if (State.Alpha < HudBarVisibleThreshold)
		{
			continue;
		}

		const float A = State.Alpha;
		const FVector2f Center(ScreenWidth * HudBarCenterFractions[Index], CenterY);
		const FLinearColor Base = BarColors[Index];
		const FLinearColor Bright(FMath::Min(Base.R * 2.4f + 0.02f, 1.f), FMath::Min(Base.G * 2.4f + 0.02f, 1.f), FMath::Min(Base.B * 2.4f + 0.02f, 1.f), A);
		const FLinearColor Dark(Base.R * 0.42f, Base.G * 0.42f, Base.B * 0.42f, A);
		const FLinearColor Core(FMath::Min(Base.R * 3.5f + 0.18f, 1.f), FMath::Min(Base.G * 3.5f + 0.18f, 1.f), FMath::Min(Base.B * 3.5f + 0.18f, 1.f), 1.f);

		const FLinearColor BackEdge(0.f, 0.f, 0.f, 0.5f * A);
		const FLinearColor BackMiddle(0.f, 0.f, 0.f, 0.72f * A);
		AddTaperedBar(Mesh, Center, HalfWidth, HalfHeight, Taper, BackEdge, BackMiddle, BackEdge);

		// Fill and trail keep a small gap to the frame and shrink from both ends towards the centre.
		const float InnerHalfHeight = HalfHeight - 1.5f * Scale;
		const float InnerHalfWidth = HalfWidth - 3.f * Scale;
		const float TrailHalfWidth = InnerHalfWidth * State.Trail;
		const float FillHalfWidth = InnerHalfWidth * Fraction;
		const float InnerTaper = Taper * (InnerHalfHeight / HalfHeight);

		if (Index == 0)
		{
			// Half seen through, as far as there is blood; a thin mark where the wounds leave room for no more.
			const float BloodHalfWidth = InnerHalfWidth * BloodShare;
			if (BloodHalfWidth > 0.5f)
			{
				const FLinearColor BloodMiddle(BloodBarColor.R, BloodBarColor.G, BloodBarColor.B, BloodBarColor.A * A);
				const FLinearColor BloodEdge(BloodBarColor.R * 0.5f, BloodBarColor.G * 0.5f, BloodBarColor.B * 0.5f, BloodBarColor.A * A);
				AddTaperedBar(Mesh, Center, BloodHalfWidth, InnerHalfHeight, InnerTaper, BloodEdge, BloodMiddle, BloodEdge);
			}
			const float Room = Stats->GetBloodCapacityFraction();
			if (Room < HudBarFullThreshold)
			{
				for (const float Side : { -1.f, 1.f })
				{
					const FVector2f Mark = Center + FVector2f(Side * InnerHalfWidth * Room, 0.f);
					AddFadedLine(Mesh, Mark - FVector2f(0.f, InnerHalfHeight), Mark + FVector2f(0.f, InnerHalfHeight), FMath::Max(1.f, 1.5f * Scale), WithAlpha(Metal, 0.9f * A), 0.6f, 0.6f);
				}
			}
		}
		if (State.Trail > Fraction + 0.002f)
		{
			const FLinearColor Lag(Bright.R * 0.8f + 0.1f, Bright.G * 0.8f + 0.1f, Bright.B * 0.8f + 0.1f, 0.42f * A);
			AddTaperedBar(Mesh, Center, TrailHalfWidth, InnerHalfHeight, InnerTaper, Lag, Lag, Lag);
		}
		if (FillHalfWidth > 0.5f)
		{
			AddTaperedBar(Mesh, Center, FillHalfWidth, InnerHalfHeight, InnerTaper, Dark, FLinearColor(Base.R, Base.G, Base.B, A), Dark);

			const float SheenHalf = FMath::Max(0.f, FillHalfWidth - InnerTaper * 0.7f);
			AddFadedLine(Mesh, Center + FVector2f(-SheenHalf, -InnerHalfHeight * 0.45f), Center + FVector2f(SheenHalf, -InnerHalfHeight * 0.45f), FMath::Max(1.f, 2.f * Scale), WithAlpha(Bright, 0.5f), 0.08f, 0.08f);
			AddFadedLine(Mesh, Center - FVector2f(SheenHalf, 0.f), Center + FVector2f(SheenHalf, 0.f), Scale, WithAlpha(Core, 0.42f * A), 0.28f, 0.28f);
		}

		AddTaperedFrame(Mesh, Center, HalfWidth, HalfHeight, Taper, FMath::Max(1.f, Scale), WithAlpha(Metal, 0.95f * A));

		const float EndOffset = HalfWidth + 7.f * Scale;
		for (const float Side : { -1.f, 1.f })
		{
			AddDiamond(Mesh, Center + FVector2f(Side * EndOffset, 0.f), 5.f * Scale, 2.4f * Scale, WithAlpha(Metal, 0.85f * A));
		}
	}

	DrawMesh(*Canvas->Canvas, Mesh);
}

void AAedirHUD::UpdateSkillNotifications(float DeltaSeconds, const UAedirStatsComponent* Stats)
{
	if (!Stats)
	{
		NotificationStats.Reset();
		LastSkillLevels.Reset();
		SkillNotifications.Reset();
		return;
	}

	if (NotificationStats.Get() != Stats)
	{
		NotificationStats = Stats;
		LastSkillLevels.Reset();
		SkillNotifications.Reset();
	}

	const int32 SkillCount = static_cast<int32>(EAedirSkill::Count);
	const bool bInitialized = LastSkillLevels.Num() == SkillCount;
	if (!bInitialized)
	{
		LastSkillLevels.SetNumZeroed(SkillCount);
	}

	for (int32 Index = 0; Index < SkillCount; ++Index)
	{
		const EAedirSkill Skill = static_cast<EAedirSkill>(Index);
		const int32 Level = FMath::FloorToInt(Stats->GetSkill(Skill));
		if (bInitialized && Level > LastSkillLevels[Index])
		{
			FAedirHudNotification Notification;
			Notification.Text = FString::Printf(TEXT("%s increased to %d"), *UAedirJournalSubsystem::GetSkillDisplayName(Skill), Level);
			SkillNotifications.Add(Notification);
		}
		LastSkillLevels[Index] = Level;
	}

	for (FAedirHudNotification& Notification : SkillNotifications)
	{
		Notification.Age += DeltaSeconds;
	}
	SkillNotifications.RemoveAll([](const FAedirHudNotification& Notification)
	{
		return Notification.Age >= HudNotificationLifetime;
	});
}

void AAedirHUD::DrawSkillNotifications()
{
	using namespace AedirUIStyle;

	if (!Canvas || !Canvas->Canvas || SkillNotifications.IsEmpty())
	{
		return;
	}

	const float Scale = ScaleForHeight(static_cast<float>(Canvas->SizeY));
	const FSlateFontInfo Font = LightFont(HudNotificationFontSize * Scale, 60);
	const float CenterX = static_cast<float>(Canvas->SizeX) * 0.5f;
	float Y = HudNotificationTop * Scale;

	// Newest notification sits on top, older ones move down.
	for (int32 Index = SkillNotifications.Num() - 1; Index >= 0; --Index)
	{
		const FAedirHudNotification& Notification = SkillNotifications[Index];
		const float FadeIn = FMath::Clamp(Notification.Age / HudNotificationFadeIn, 0.f, 1.f);
		const float FadeOut = FMath::Clamp((HudNotificationLifetime - Notification.Age) / HudNotificationFadeOut, 0.f, 1.f);
		const float Alpha = FMath::Min(FadeIn, FadeOut);

		const FVector2f TextSize = AedirUIStyle::DrawText(*Canvas, Notification.Text, Font, FVector2f(CenterX, Y), WithAlpha(Ivory, Alpha), EAedirTextAlign::Center, 0.9f);

		FAedirUIMesh Mesh(1.f);
		const FLinearColor RuleColor = WithAlpha(Metal, 0.8f * Alpha);
		const float RuleY = Y + TextSize.Y + 3.f * Scale;
		const float RuleHalf = FMath::Max(TextSize.X * 0.65f, 120.f * Scale);
		AddFadedLine(Mesh, FVector2f(CenterX - RuleHalf, RuleY), FVector2f(CenterX + RuleHalf, RuleY), Scale, RuleColor, 0.45f, 0.45f);
		AddDiamond(Mesh, FVector2f(CenterX, RuleY), 3.f * Scale, 3.f * Scale, RuleColor);
		DrawMesh(*Canvas->Canvas, Mesh);

		Y += HudNotificationSpacing * Scale;
	}
}

void AAedirHUD::DrawPrompt(const AAedirCreature* Creature)
{
	const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
	if (!Canvas || !Interaction)
	{
		return;
	}

	// Down and able to get up: which key does it, for the way the body lies.
	const UAedirBalanceComponent* BalanceComponent = Creature->Balance.Get();
	if (BalanceComponent && BalanceComponent->bPlayerChoosesGetUp && BalanceComponent->IsReadyToGetUp() && !BalanceComponent->IsHoisting())
	{
		const float Scale = AedirUIStyle::ScaleForHeight(static_cast<float>(Canvas->SizeY));
		const FSlateFontInfo Font = AedirUIStyle::RegularFont(HudPromptFontSize * 1.3f * Scale, 40);
		// The key towards the feet: the camera comes round to look along the body, so S face down and W on the back.
		const FString Hint = BalanceComponent->GetLyingStyle() == EAedirGetUpStyle::FromFront
			? TEXT("Hold S (towards your feet)   Push up onto hands and knees")
			: TEXT("Hold W (towards your feet)   Sit up and stand");
		AedirUIStyle::DrawText(*Canvas, Hint, Font, FVector2f(static_cast<float>(Canvas->SizeX) * 0.5f, static_cast<float>(Canvas->SizeY) * 0.72f), AedirUIStyle::Ivory, EAedirTextAlign::Center, 1.f);
	}

	// Getting up: how hard the body still lifts itself, a bar that blows shorten.
	if (BalanceComponent && BalanceComponent->bPlayerChoosesGetUp && (BalanceComponent->IsGettingUp() || BalanceComponent->IsHoisting()))
	{
		const float Scale = AedirUIStyle::ScaleForHeight(static_cast<float>(Canvas->SizeY));
		const float Lift = FMath::Clamp(BalanceComponent->GetGetUpLift(), 0.f, 1.f);
		const FVector2D Left(Canvas->SizeX * 0.5f - AedirGetUpBarHalfWidth * Scale, Canvas->SizeY * 0.74f);
		const FVector2D Right(Canvas->SizeX * 0.5f + AedirGetUpBarHalfWidth * Scale, Canvas->SizeY * 0.74f);
		const FLinearColor Colour = FLinearColor::LerpUsingHSV(FLinearColor(0.85f, 0.2f, 0.15f), AedirUIStyle::Ivory, Lift);
		Canvas->K2_DrawLine(Left, Right, AedirGetUpBarThickness * Scale, FLinearColor(0.f, 0.f, 0.f, 0.4f));
		Canvas->K2_DrawLine(Left, FMath::Lerp(Left, Right, static_cast<double>(Lift)), AedirGetUpBarThickness * Scale, Colour);
		const FSlateFontInfo Font = AedirUIStyle::RegularFont(HudPromptFontSize * Scale, 40);
		AedirUIStyle::DrawText(*Canvas, TEXT("Hold the key towards your feet to get up"), Font, FVector2f(Canvas->SizeX * 0.5f, static_cast<float>(Left.Y) + 14.f * Scale), AedirUIStyle::Ivory, EAedirTextAlign::Center, 1.f);
	}

	const AAedirItemActor* Item = Interaction->GetHighlightedItem();
	if (!IsValid(Item) || !Item->Mesh)
	{
		return;
	}

	FString Name = Item->ItemName.ToString();
	if (Name.IsEmpty())
	{
		Name = Item->GetClass()->GetName();
	}

	const FBoxSphereBounds& Bounds = Item->Mesh->Bounds;
	const FVector Projected = Canvas->Project(Bounds.Origin + FVector(0.0, 0.0, Bounds.BoxExtent.Z));
	const bool bOnScreen = Projected.Z > 0.0
		&& Projected.X >= 0.0 && Projected.X <= Canvas->SizeX
		&& Projected.Y >= 0.0 && Projected.Y <= Canvas->SizeY;
	if (!bOnScreen)
	{
		return;
	}

	const float Scale = AedirUIStyle::ScaleForHeight(static_cast<float>(Canvas->SizeY));
	const FSlateFontInfo Font = AedirUIStyle::RegularFont(HudWorldLabelFontSize * Scale, 40);
	const float TextHeight = AedirUIStyle::MeasureText(Name, Font).Y;
	const FVector2f Position(static_cast<float>(Projected.X), static_cast<float>(Projected.Y) - TextHeight - HudPromptLift * Scale);
	AedirUIStyle::DrawText(*Canvas, Name, Font, Position, AedirUIStyle::Ivory, EAedirTextAlign::Center, 1.f);
}

void AAedirHUD::DrawLookTarget(const AAedirCreature* Creature)
{
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(Creature);
	const AAedirCreature* Target = Player ? Player->FindLookTarget(HudLookRangeCm) : nullptr;
	const AAedirNpc* Npc = Cast<AAedirNpc>(Target);
	if (!Canvas || !Creature)
	{
		return;
	}

	// The bar belongs to a fight, not to a faction: a body counts as a foe only while its own target is the player. A friend the
	// player strikes turns on the player and shows its bar; a hostile busy elsewhere, or not yet aware of the player, does not.
	const auto IsFightingPlayer = [Creature](const AAedirNpc* Other)
	{
		const UAedirStatsComponent* OtherStats = Other ? Other->Stats.Get() : nullptr;
		return Other && Other->Combat && Other->Combat->GetAITarget() == Creature && !(OtherStats && OtherStats->IsDead());
	};
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (IsFightingPlayer(Npc))
	{
		FoeShown = Npc;
		FoeShownUntil = Now + HudFoeLingerSeconds;
	}
	const AAedirNpc* Foe = Cast<AAedirNpc>(FoeShown.Get());
	if (!IsFightingPlayer(Foe) || Now > FoeShownUntil)
	{
		FoeShown.Reset();
		Foe = nullptr;
	}

	using namespace AedirUIStyle;
	const float Scale = ScaleForHeight(static_cast<float>(Canvas->SizeY));

	// A foe's name stands under the compass with a thin red line for its life. Nothing tells the number.
	if (Foe)
	{
		const FString Name = Foe->NpcName.ToString();
		const float CenterX = static_cast<float>(Canvas->SizeX) * 0.5f;
		const float Top = (CompassTopMargin + CompassHeight + HudTargetGap) * Scale;
		const FSlateFontInfo Font = RegularFont(HudTargetFontSize * Scale, 40);
		const float TextHeight = MeasureText(Name, Font).Y;
		AedirUIStyle::DrawText(*Canvas, Name, Font, FVector2f(CenterX, Top), Ivory, EAedirTextAlign::Center, 1.f);

		// Only its life shows; its breath and magicka are its own to know.
		const UAedirStatsComponent* NpcStats = Foe->Stats.Get();
		const auto Share = [](float Value, float Max) { return FMath::Clamp(Value / FMath::Max(Max, 1.f), 0.f, 1.f); };
		struct FTargetBar { float Fraction; float HeightShare; FLinearColor Color; };
		const FTargetBar Bars[] =
		{
			{ NpcStats ? Share(NpcStats->GetHealth(), NpcStats->GetMaxHealth()) : 0.f, 1.f, FLinearColor(0.52f, 0.03f, 0.02f) },
		};
		const float HalfWidth = HudTargetBarWidth * 0.5f * Scale;
		float Y = Top + TextHeight + HudTargetBarGap * Scale;
		FAedirUIMesh Mesh(1.f);
		for (const FTargetBar& Bar : Bars)
		{
			const float HalfHeight = FMath::Max(HudTargetBarHeight * 0.5f * Bar.HeightShare * Scale, 1.f);
			const FVector2f Center(CenterX, Y + HalfHeight);
			AddTaperedBar(Mesh, Center, HalfWidth, HalfHeight, HalfHeight * 2.f, FLinearColor(0.f, 0.f, 0.f, 0.5f), FLinearColor(0.f, 0.f, 0.f, 0.72f), FLinearColor(0.f, 0.f, 0.f, 0.5f));
			// Its blood behind it, half seen through.
			const float FoeBlood = NpcStats ? NpcStats->GetBloodFraction() : 0.f;
			if (FoeBlood > 0.f)
			{
				const FLinearColor BloodEdge(BloodBarColor.R * 0.5f, BloodBarColor.G * 0.5f, BloodBarColor.B * 0.5f, BloodBarColor.A);
				AddTaperedBar(Mesh, Center, HalfWidth * FoeBlood, FMath::Max(HalfHeight - 0.5f * Scale, 0.5f), HalfHeight * 2.f, BloodEdge, BloodBarColor, BloodEdge);
			}
			if (Bar.Fraction > 0.f)
			{
				const FLinearColor Dark = Bar.Color * 0.4f;
				AddTaperedBar(Mesh, Center, HalfWidth * Bar.Fraction, FMath::Max(HalfHeight - 0.5f * Scale, 0.5f), HalfHeight * 2.f, Dark, Bar.Color, Dark);
			}
			Y += HalfHeight * 2.f + 2.f * Scale;
		}
		DrawMesh(*Canvas->Canvas, Mesh);
	}

	// Anybody else looked at has their name over their head, and the key to talk to them when they are near enough; a follower
	// the key would speak to, though not in the middle of the view, comes before them.
	bool bTapIsHands = false;
	const AAedirNpc* ToOrder = Player ? Player->FindFollowerToOrder(bTapIsHands) : nullptr;
	Npc = ToOrder ? ToOrder : Npc;
	if (!Npc || Npc == Foe)
	{
		return;
	}
	const FString Name = Npc->NpcName.ToString();
	const FVector Over = Npc->GetActorLocation() + FVector(0.0, 0.0, Npc->GetSimpleCollisionHalfHeight() + HudTargetOverHeadCm);
	const FVector Projected = Canvas->Project(Over);
	if (Projected.Z <= 0.0)
	{
		return;
	}
	const FSlateFontInfo Font = RegularFont(HudWorldLabelFontSize * Scale, 40);
	const FVector2f Spot(static_cast<float>(Projected.X), static_cast<float>(Projected.Y));
	AedirUIStyle::DrawText(*Canvas, Name, Font, Spot, Ivory, EAedirTextAlign::Center, 1.f);
	const AAedirPlayerCharacter* Asker = Cast<AAedirPlayerCharacter>(Creature);
	const bool bTakesOrders = Asker && Npc->Role_Npc == EAedirNpcRole::Follower;
	if (Npc->CanTalkTo(Creature) && FVector::Dist(Npc->GetActorLocation(), Creature->GetActorLocation()) <= (bTakesOrders ? Asker->FollowerOrderRangeCm : HudTalkRangeCm))
	{
		AedirUIStyle::DrawText(*Canvas, bTakesOrders ? (bTapIsHands ? TEXT("Hold [E] Orders") : TEXT("[E] Talk   Hold [E] Orders")) : TEXT("[F] Talk"), LightFont(HudWorldLabelFontSize * 0.85f * Scale, 20), Spot + FVector2f(0.f, MeasureText(Name, Font).Y + 2.f * Scale), TextDim, EAedirTextAlign::Center, 1.f);
	}
}

void AAedirHUD::DrawPointMarker(const AAedirCreature* Creature)
{
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(Creature);
	const AAedirNpc* Npc = Player ? Player->GetPointingNpc() : nullptr;
	if (!Canvas || !Npc)
	{
		return;
	}

	using namespace AedirUIStyle;
	const float Scale = ScaleForHeight(static_cast<float>(Canvas->SizeY));
	FVector Where;
	AAedirItemActor* Item = nullptr;
	const bool bFound = Player->FindPointTarget(Where, Item);
	if (bFound)
	{
		// A ring lying on the spot, in the world's own perspective, with a short post standing in it.
		const FLinearColor Mark(0.95f, 0.78f, 0.36f, 0.95f);
		const float Radius = Item ? HudPointItemRadiusCm : HudPointRadiusCm;
		FVector2D Previous = FVector2D::ZeroVector;
		for (int32 Step = 0; Step <= HudPointRingSteps; ++Step)
		{
			const float Angle = UE_TWO_PI * Step / HudPointRingSteps;
			const FVector Projected = Canvas->Project(Where + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, HudPointLiftCm));
			const FVector2D Point(Projected.X, Projected.Y);
			if (Step > 0 && Projected.Z > 0.0)
			{
				Canvas->K2_DrawLine(Previous, Point, 2.f * Scale, Mark);
			}
			Previous = Point;
		}
		const FVector Foot = Canvas->Project(Where + FVector(0.f, 0.f, HudPointLiftCm));
		const FVector Top = Canvas->Project(Where + FVector(0.f, 0.f, HudPointPostCm));
		if (Foot.Z > 0.0 && Top.Z > 0.0)
		{
			Canvas->K2_DrawLine(FVector2D(Foot.X, Foot.Y), FVector2D(Top.X, Top.Y), 2.f * Scale, Mark);
		}
	}

	const FString Who = Npc->NpcName.ToString();
	const FString Text = !bFound ? FString::Printf(TEXT("Show %s where to go"), *Who)
		: Item ? FString::Printf(TEXT("[E] %s, take the %s"), *Who, *Item->ItemName.ToString())
		: FString::Printf(TEXT("[E] %s, go there"), *Who);
	const FSlateFontInfo Font = RegularFont(HudTargetFontSize * Scale, 40);
	const FVector2f Spot(static_cast<float>(Canvas->SizeX) * 0.5f, static_cast<float>(Canvas->SizeY) * HudPointTextHeight);
	AedirUIStyle::DrawText(*Canvas, Text, Font, Spot, Ivory, EAedirTextAlign::Center, 1.f);
	AedirUIStyle::DrawText(*Canvas, TEXT("[Esc] Never mind"), LightFont(HudTargetFontSize * 0.85f * Scale, 20), Spot + FVector2f(0.f, MeasureText(Text, Font).Y + 2.f * Scale), TextDim, EAedirTextAlign::Center, 1.f);
}

void AAedirHUD::DrawNeeds(const UAedirStatsComponent* Stats)
{
	if (!Canvas || !Canvas->Canvas || !Stats)
	{
		return;
	}

	// Two short bars over the energy bar, in the same frame as the others. Low ones go red.
	using namespace AedirUIStyle;
	const float Scale = ScaleForHeight(static_cast<float>(Canvas->SizeY));
	const float ScreenWidth = static_cast<float>(Canvas->SizeX);
	const float StaminaY = static_cast<float>(Canvas->SizeY) - (BarBottomMargin + BarHeight * 0.5f) * Scale;
	const float CenterY = StaminaY - (BarHeight * 0.5f + HudNeedBarGap + HudNeedBarHeight * 0.5f) * Scale;
	const float HalfWidth = (BarWidth * 0.5f - HudNeedBarSpace) * 0.5f * Scale;
	const float HalfHeight = HudNeedBarHeight * 0.5f * Scale;
	const float Taper = HudNeedBarHeight * Scale;
	const float Offsets[2] = { -(HalfWidth + HudNeedBarSpace * Scale), HalfWidth + HudNeedBarSpace * Scale };
	const float Values[2] = { Stats->GetHunger() / 100.f, Stats->GetThirst() / 100.f };
	const FLinearColor Colors[2] = { HudHungerColor, HudThirstColor };
	const TCHAR* const Labels[2] = { TEXT("Hunger"), TEXT("Thirst") };
	const FSlateFontInfo Font = LightFont(HudNeedFontSize * Scale, 20);

	FAedirUIMesh Mesh(1.f);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector2f Center(ScreenWidth * HudBarCenterFractions[2] + Offsets[Index], CenterY);
		const float Fraction = FMath::Clamp(Values[Index], 0.f, 1.f);
		const FLinearColor Base = Fraction < HudNeedLowShare ? HudNeedLowColor : Colors[Index];
		const FLinearColor Dark(Base.R * 0.42f, Base.G * 0.42f, Base.B * 0.42f, 1.f);
		AddTaperedBar(Mesh, Center, HalfWidth, HalfHeight, Taper, FLinearColor(0.f, 0.f, 0.f, 0.5f), FLinearColor(0.f, 0.f, 0.f, 0.72f), FLinearColor(0.f, 0.f, 0.f, 0.5f));
		const float InnerHalfHeight = FMath::Max(HalfHeight - Scale, 0.5f);
		const float FillHalfWidth = (HalfWidth - 2.f * Scale) * Fraction;
		if (FillHalfWidth > 0.5f)
		{
			AddTaperedBar(Mesh, Center, FillHalfWidth, InnerHalfHeight, Taper * 0.6f, Dark, Base, Dark);
		}
		AddTaperedFrame(Mesh, Center, HalfWidth, HalfHeight, Taper, FMath::Max(1.f, Scale), WithAlpha(Metal, 0.9f));
	}
	DrawMesh(*Canvas->Canvas, Mesh);

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector2f Spot(ScreenWidth * HudBarCenterFractions[2] + Offsets[Index], CenterY - HalfHeight - MeasureText(Labels[Index], Font).Y - 1.f * Scale);
		AedirUIStyle::DrawText(*Canvas, Labels[Index], Font, Spot, TextDim, EAedirTextAlign::Center, 1.f);
	}
}

void AAedirHUD::DrawConsoleSelection(const AAedirCreature* Creature)
{
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(Creature);
	const AActor* Selected = Player ? Player->GetConsoleSelection() : nullptr;
	if (!Canvas || !Selected)
	{
		return;
	}

	const FBox Box = Selected->GetComponentsBoundingBox(true);
	FVector2D Least(UE_BIG_NUMBER, UE_BIG_NUMBER);
	FVector2D Most(-UE_BIG_NUMBER, -UE_BIG_NUMBER);
	for (int32 Corner = 0; Corner < 8; ++Corner)
	{
		const FVector Point((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
		const FVector Projected = Canvas->Project(Point);
		if (Projected.Z <= 0.0)
		{
			return;
		}
		Least = FVector2D(FMath::Min(Least.X, Projected.X), FMath::Min(Least.Y, Projected.Y));
		Most = FVector2D(FMath::Max(Most.X, Projected.X), FMath::Max(Most.Y, Projected.Y));
	}
	const FLinearColor Mark(0.95f, 0.78f, 0.36f, 0.95f);
	Canvas->K2_DrawLine(Least, FVector2D(Most.X, Least.Y), 2.f, Mark);
	Canvas->K2_DrawLine(FVector2D(Most.X, Least.Y), Most, 2.f, Mark);
	Canvas->K2_DrawLine(Most, FVector2D(Least.X, Most.Y), 2.f, Mark);
	Canvas->K2_DrawLine(FVector2D(Least.X, Most.Y), Least, 2.f, Mark);
}

void AAedirHUD::DrawHurtEdges(float Alpha)
{
	using namespace AedirUIStyle;

	if (!Canvas || !Canvas->Canvas || Alpha <= 0.002f)
	{
		return;
	}
	// The edges of the view gone red with the blood lost, as the sight closes worn out: clear in the middle, the red coming
	// in from the edges, deepest in the corners.
	const FVector2f Size(static_cast<float>(Canvas->SizeX), static_cast<float>(Canvas->SizeY));
	const auto ColorAt = [&](int32 CellX, int32 CellY)
	{
		const FVector2f Offset(CellX * 2.f / HudFatigueCells - 1.f, CellY * 2.f / HudFatigueCells - 1.f);
		return FLinearColor(0.42f, 0.f, 0.f, Alpha * FMath::SmoothStep(0.55f, 1.35f, Offset.Size()));
	};
	FAedirUIMesh Mesh(1.f);
	for (int32 CellY = 0; CellY < HudFatigueCells; ++CellY)
	{
		for (int32 CellX = 0; CellX < HudFatigueCells; ++CellX)
		{
			const FVector2f Min(Size.X * CellX / HudFatigueCells, Size.Y * CellY / HudFatigueCells);
			const FVector2f Max(Size.X * (CellX + 1) / HudFatigueCells, Size.Y * (CellY + 1) / HudFatigueCells);
			Mesh.AddGradientRect(Min, Max, ColorAt(CellX, CellY), ColorAt(CellX + 1, CellY), ColorAt(CellX + 1, CellY + 1), ColorAt(CellX, CellY + 1));
		}
	}
	DrawMesh(*Canvas->Canvas, Mesh);
}

void AAedirHUD::DrawSenseDarkness(float Darkness)
{
	using namespace AedirUIStyle;

	if (!Canvas || !Canvas->Canvas || Darkness <= 0.002f)
	{
		return;
	}
	// The sight closing as it does worn out, darker at the edges than in the middle, over the whole of it.
	const FVector2f Size(static_cast<float>(Canvas->SizeX), static_cast<float>(Canvas->SizeY));
	const auto ColorAt = [&](int32 CellX, int32 CellY)
	{
		const FVector2f Offset(CellX * 2.f / HudFatigueCells - 1.f, CellY * 2.f / HudFatigueCells - 1.f);
		const float Edge = FMath::SmoothStep(0.3f, 1.4f, Offset.Size());
		return FLinearColor(0.f, 0.f, 0.f, FMath::Clamp(Darkness * FMath::Lerp(0.92f, 1.08f, Edge), 0.f, 1.f));
	};
	FAedirUIMesh Mesh(1.f);
	for (int32 CellY = 0; CellY < HudFatigueCells; ++CellY)
	{
		for (int32 CellX = 0; CellX < HudFatigueCells; ++CellX)
		{
			const FVector2f Min(Size.X * CellX / HudFatigueCells, Size.Y * CellY / HudFatigueCells);
			const FVector2f Max(Size.X * (CellX + 1) / HudFatigueCells, Size.Y * (CellY + 1) / HudFatigueCells);
			Mesh.AddGradientRect(Min, Max, ColorAt(CellX, CellY), ColorAt(CellX + 1, CellY), ColorAt(CellX + 1, CellY + 1), ColorAt(CellX, CellY + 1));
		}
	}
	DrawMesh(*Canvas->Canvas, Mesh);
}
