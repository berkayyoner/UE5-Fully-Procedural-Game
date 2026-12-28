#include "Weather/AedirSkyBodiesComponent.h"

#include "Aedir.h"
#include "Components/PostProcessComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Weather/AedirWeatherSettings.h"

namespace
{
	// The cards and the sphere they are drawn on, and the materials made by Source/AedirEditor/Scripts/sky_bodies.py.
	const TCHAR* const SkyCardMeshPath = TEXT("/Engine/BasicShapes/Plane.Plane");
	const TCHAR* const SkySphereMeshPath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	const TCHAR* const SkyMoonMaterialPath = TEXT("/Game/Aedir/Sky/M_AedirMoon.M_AedirMoon");
	const TCHAR* const SkyCoronaMaterialPath = TEXT("/Game/Aedir/Sky/M_AedirSunCorona.M_AedirSunCorona");
	const TCHAR* const SkyStarsMaterialPath = TEXT("/Game/Aedir/Sky/M_AedirStars.M_AedirStars");
	const TCHAR* const SkyMoonGlowMaterialPath = TEXT("/Game/Aedir/Sky/M_AedirMoonGlow.M_AedirMoonGlow");
	const TCHAR* const SkyMoonTexturePaths[2][2] = {
		{ TEXT("/Game/Aedir/Sky/T_AedirMoonLesser_Albedo.T_AedirMoonLesser_Albedo"), TEXT("/Game/Aedir/Sky/T_AedirMoonLesser_Normal.T_AedirMoonLesser_Normal") },
		{ TEXT("/Game/Aedir/Sky/T_AedirMoonGreater_Albedo.T_AedirMoonGreater_Albedo"), TEXT("/Game/Aedir/Sky/T_AedirMoonGreater_Normal.T_AedirMoonGreater_Normal") },
	};
	// The card and sphere meshes are this many cm from their middle to their edge.
	constexpr float SkyMeshHalfCm = 50.f;
	// A moon's card is this much wider than its disc, room for its soft edge; the corona's and the flare's reach this many
	// of the sun's radii from its middle.
	constexpr float SkyMoonCardMargin = 1.15f;
	constexpr float SkyCoronaCardSunRadii = 8.f;
	constexpr float SkyFlareCardSunRadii = 14.f;
	// The moon textures' mean brightness: the albedo asked for is the mean over the face.
	constexpr float SkyMoonTextureMean = 0.6f;
	// Drawn back to front: stars, corona, the greater moon, the lesser (nearer, it passes in front of the greater), flare.
	constexpr int32 SkySortStars = -40;
	constexpr int32 SkySortCorona = -30;
	constexpr int32 SkySortMoon[2] = { -15, -20 };
	// Each moon's glow just behind its own disc.
	constexpr int32 SkySortMoonGlow[2] = { -16, -21 };
	constexpr int32 SkySortFlare = -10;
	// Each a little nearer than the one behind it, so their order holds whatever the sort.
	constexpr float SkyDistanceCorona = 1.02f;
	constexpr float SkyDistanceMoon[2] = { 0.99f, 1.f };
	constexpr float SkyDistanceMoonGlow[2] = { 0.995f, 1.005f };
	constexpr float SkyDistanceFlare = 0.97f;
	constexpr float SkyDistanceStars = 1.05f;
	// Shown only while there is something to see: a moon whose disc is wholly below the horizon is put away, and the stars,
	// corona and flare while too faint to matter.
	constexpr float SkyHiddenBelowDegrees = -3.f;
	constexpr float SkyFaintest = 0.002f;
	constexpr float SkyEyeLimitLeast = 0.01f;
}

UAedirSkyBodiesComponent::UAedirSkyBodiesComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

UStaticMeshComponent* UAedirSkyBodiesComponent::MakeCard(UStaticMesh* Mesh, UMaterialInterface* Material, int32 SortPriority, TObjectPtr<UMaterialInstanceDynamic>& OutMaterial)
{
	UStaticMeshComponent* Card = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
	Card->SetUsingAbsoluteLocation(true);
	Card->SetUsingAbsoluteRotation(true);
	Card->SetUsingAbsoluteScale(true);
	Card->SetMobility(EComponentMobility::Movable);
	Card->SetStaticMesh(Mesh);
	Card->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Card->SetGenerateOverlapEvents(false);
	Card->SetCastShadow(false);
	Card->bReceivesDecals = false;
	Card->bAffectDistanceFieldLighting = false;
	Card->bAffectDynamicIndirectLighting = false;
	Card->bVisibleInReflectionCaptures = false;
	Card->bVisibleInRealTimeSkyCaptures = false;
	Card->bVisibleInRayTracing = false;
	Card->bNeverDistanceCull = true;
	Card->bRenderCustomDepth = false;
	Card->SetTranslucentSortPriority(SortPriority);
	OutMaterial = UMaterialInstanceDynamic::Create(Material, this);
	Card->SetMaterial(0, OutMaterial);
	Card->SetVisibility(false);
	Card->RegisterComponent();
	return Card;
}

bool UAedirSkyBodiesComponent::Build()
{
	if (bBuilt || bBuildFailed)
	{
		return bBuilt;
	}
	UStaticMesh* CardMesh = LoadObject<UStaticMesh>(nullptr, SkyCardMeshPath);
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, SkySphereMeshPath);
	UMaterialInterface* MoonMaterial = LoadObject<UMaterialInterface>(nullptr, SkyMoonMaterialPath);
	UMaterialInterface* CoronaBase = LoadObject<UMaterialInterface>(nullptr, SkyCoronaMaterialPath);
	UMaterialInterface* StarsBase = LoadObject<UMaterialInterface>(nullptr, SkyStarsMaterialPath);
	if (!CardMesh || !SphereMesh || !MoonMaterial || !CoronaBase || !StarsBase || !GetOwner())
	{
		UE_LOG(LogAedir, Warning, TEXT("[Sky] The moons and stars cannot be shown: their materials are missing (run Source/AedirEditor/Scripts/sky_bodies.py)."));
		bBuildFailed = true;
		return false;
	}

	for (int32 Index = 0; Index < 2; ++Index)
	{
		TObjectPtr<UMaterialInstanceDynamic> Material;
		Moons.Add(MakeCard(CardMesh, MoonMaterial, SkySortMoon[Index], Material));
		Material->SetTextureParameterValue(TEXT("Albedo"), LoadObject<UTexture2D>(nullptr, SkyMoonTexturePaths[Index][0]));
		Material->SetTextureParameterValue(TEXT("Normal"), LoadObject<UTexture2D>(nullptr, SkyMoonTexturePaths[Index][1]));
		Material->SetScalarParameterValue(TEXT("CardMargin"), SkyMoonCardMargin);
		MoonMaterials.Add(Material);
	}
	if (UMaterialInterface* GlowBase = LoadObject<UMaterialInterface>(nullptr, SkyMoonGlowMaterialPath))
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			TObjectPtr<UMaterialInstanceDynamic> GlowMaterial;
			MoonGlows.Add(MakeCard(CardMesh, GlowBase, SkySortMoonGlow[Index], GlowMaterial));
			MoonGlowMaterials.Add(GlowMaterial);
		}
	}
	else
	{
		UE_LOG(LogAedir, Warning, TEXT("[Sky] The moons are shown without their glow: its material is missing (run Source/AedirEditor/Scripts/sky_bodies.py)."));
	}
	Corona = MakeCard(CardMesh, CoronaBase, SkySortCorona, CoronaMaterial);
	CoronaMaterial->SetScalarParameterValue(TEXT("CardSunRadii"), SkyCoronaCardSunRadii);
	CoronaMaterial->SetScalarParameterValue(TEXT("RingStrength"), 0.f);
	Flare = MakeCard(CardMesh, CoronaBase, SkySortFlare, FlareMaterial);
	FlareMaterial->SetScalarParameterValue(TEXT("CardSunRadii"), SkyFlareCardSunRadii);
	FlareMaterial->SetScalarParameterValue(TEXT("CoronaStrength"), 0.f);
	Stars = MakeCard(SphereMesh, StarsBase, SkySortStars, StarsMaterial);

	// The eye's limit: above the level's own look, changing only its exposure bias.
	EyeLimit = NewObject<UPostProcessComponent>(GetOwner(), NAME_None, RF_Transient);
	EyeLimit->bUnbound = true;
	EyeLimit->bEnabled = false;
	// The bias the level's own volumes come to, laid over each other from the lowest priority up as the engine does, on
	// the engine's own default.
	SceneExposureBias = FPostProcessSettings().AutoExposureBias;
	TArray<APostProcessVolume*> Volumes;
	for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It)
	{
		if (It->bUnbound && It->bEnabled)
		{
			Volumes.Add(*It);
		}
	}
	Volumes.Sort([](const APostProcessVolume& A, const APostProcessVolume& B) { return A.Priority < B.Priority; });
	for (const APostProcessVolume* Volume : Volumes)
	{
		SceneExposurePriority = FMath::Max(SceneExposurePriority, Volume->Priority);
		if (Volume->Settings.bOverride_AutoExposureBias)
		{
			SceneExposureBias = FMath::Lerp(SceneExposureBias, Volume->Settings.AutoExposureBias, FMath::Clamp(Volume->BlendWeight, 0.f, 1.f));
		}
	}
	EyeLimit->Priority = SceneExposurePriority + 1.f;
	EyeLimit->BlendWeight = 1.f;
	EyeLimit->Settings.bOverride_AutoExposureBias = true;
	EyeLimit->Settings.AutoExposureBias = SceneExposureBias;
	EyeLimit->RegisterComponent();

	bBuilt = true;
	UE_LOG(LogAedir, Log, TEXT("[Sky] Moons, corona and stars ready; the level's exposure bias is %.2f from %d volumes."), SceneExposureBias, Volumes.Num());
	return true;
}

void UAedirSkyBodiesComponent::PlaceCard(UStaticMeshComponent* Card, const FVector& Eye, const FVector& Direction, const FVector& North, float Distance, float HalfAngleDegrees) const
{
	// Facing the eye (+Z towards it), its +Y the body's north.
	const FRotator Facing = FRotationMatrix::MakeFromZY(-Direction, North).Rotator();
	const float Scale = Distance * FMath::Tan(FMath::DegreesToRadians(HalfAngleDegrees)) / SkyMeshHalfCm;
	Card->SetWorldLocationAndRotation(Eye + Direction * Distance, Facing);
	Card->SetWorldScale3D(FVector(Scale, Scale, 1.f));
}

void UAedirSkyBodiesComponent::Show(const FAedirSkyState& Sky, const FVector& Eye, float SunClearLux, float CloudCover)
{
	if (!Build())
	{
		return;
	}
	const UAedirWeatherSettings* Settings = GetDefault<UAedirWeatherSettings>();
	const float Distance = Settings->SkyBodiesDistanceCm;
	// The night clouds are too dark to hide the moons by themselves, so the cloud cover hides them here.
	const float MoonSeen = FMath::Pow(1.f - FMath::Clamp(CloudCover, 0.f, 1.f), Settings->MoonCloudHidePower);

	// The moons: lit by the sun from where it stands against them, their dark side faintly by the planet's light.
	const float Albedo[] = { Settings->LesserMoonAlbedo, Settings->GreaterMoonAlbedo };
	const FLinearColor Tint[] = { Settings->LesserMoonTint, Settings->GreaterMoonTint };
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FAedirMoonSight& Moon = Sky.Moons[Index];
		UStaticMeshComponent* Card = Moons[Index];
		const bool bUp = Moon.ElevationDegrees > SkyHiddenBelowDegrees;
		Card->SetVisibility(bUp);
		UStaticMeshComponent* Glow = MoonGlows.IsValidIndex(Index) ? MoonGlows[Index].Get() : nullptr;
		if (Glow)
		{
			Glow->SetVisibility(bUp && Settings->MoonGlowStrength > 0.f);
		}
		if (!bUp)
		{
			continue;
		}
		PlaceCard(Card, Eye, Moon.Direction, Moon.North, Distance * SkyDistanceMoon[Index], Moon.RadiusDegrees * SkyMoonCardMargin);
		const FTransform& Frame = Card->GetComponentTransform();
		const FVector SunInDisc(
			FVector::DotProduct(Sky.SunDirection, Frame.GetUnitAxis(EAxis::X)),
			FVector::DotProduct(Sky.SunDirection, Frame.GetUnitAxis(EAxis::Y)),
			FVector::DotProduct(Sky.SunDirection, Frame.GetUnitAxis(EAxis::Z)));
		// The day moon is drawn brighter so its thin crescent and ashen disc can be found in the bright day sky; its dark
		// side has the sunlit planet's light on it, gone while the sun is hidden behind it.
		const bool bDayMoon = Index == 0;
		const float Lit = Albedo[Index] / SkyMoonTextureMean * SunClearLux / UE_PI * Settings->MoonDiscBrightness * (bDayMoon ? Settings->DayMoonBrightness : 1.f);
		const float FromSun = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Moon.Direction, Sky.SunDirection)), -1.f, 1.f)));
		const float Away = FMath::SmoothStep(static_cast<float>(Settings->DayMoonEarthshineFromSunDegreesMinMax.X), static_cast<float>(Settings->DayMoonEarthshineFromSunDegreesMinMax.Y), FromSun);
		const float DarkShare = bDayMoon ? FMath::Max(Settings->MoonDarkSideShare, Settings->DayMoonEarthshineShare * Away * Sky.SunLightLeft) : Settings->MoonDarkSideShare;
		UMaterialInstanceDynamic* Material = MoonMaterials[Index];
		Material->SetVectorParameterValue(TEXT("SunInDisc"), FLinearColor(SunInDisc));
		Material->SetVectorParameterValue(TEXT("Tint"), Tint[Index]);
		Material->SetScalarParameterValue(TEXT("LitLuminance"), Lit);
		Material->SetScalarParameterValue(TEXT("DarkLuminance"), Lit * DarkShare * (1.f - Moon.LitShare));
		// Over the sun and near it the day moon is not thinned by cloud: the cloud dims the sun behind it just as much.
		const float Touch = Moon.RadiusDegrees + Sky.SunRadiusDegrees;
		const float OverSun = bDayMoon ? 1.f - FMath::SmoothStep(Touch, Touch + FMath::Max(Settings->DayMoonSolidNearSunDegrees, 0.01f), FromSun) : 0.f;
		Material->SetScalarParameterValue(TEXT("Seen"), FMath::Lerp(MoonSeen, 1.f, OverSun));

		// Its glow: as bright as its lit face by its phase, less behind cloud, but through thin and middling cloud still there.
		if (Glow && Settings->MoonGlowStrength > 0.f)
		{
			const float GlowRadii = FMath::Max(Settings->MoonGlowMoonRadii, 1.5f);
			PlaceCard(Glow, Eye, Moon.Direction, Moon.North, Distance * SkyDistanceMoonGlow[Index], Moon.RadiusDegrees * GlowRadii);
			const float GlowSeen = FMath::Pow(1.f - FMath::Clamp(CloudCover, 0.f, 1.f), Settings->MoonGlowCloudHidePower);
			const float GlowLuminance = Lit * Settings->MoonGlowStrength * Moon.LitShare * GlowSeen * (bDayMoon ? Settings->DayMoonGlowShare : 1.f);
			UMaterialInstanceDynamic* GlowMaterial = MoonGlowMaterials[Index];
			GlowMaterial->SetScalarParameterValue(TEXT("CardMoonRadii"), GlowRadii);
			GlowMaterial->SetScalarParameterValue(TEXT("GlowLuminance"), GlowLuminance);
			GlowMaterial->SetVectorParameterValue(TEXT("Tint"), Tint[Index]);
		}
	}

	// The corona round the hidden sun, and the diamond ring's flare over the moon's edge.
	const bool bCorona = Sky.Corona > SkyFaintest;
	Corona->SetVisibility(bCorona);
	if (bCorona)
	{
		PlaceCard(Corona, Eye, Sky.SunDirection, Sky.Moons[0].North, Distance * SkyDistanceCorona, Sky.SunRadiusDegrees * SkyCoronaCardSunRadii);
		CoronaMaterial->SetScalarParameterValue(TEXT("CoronaStrength"), Sky.Corona * Settings->EclipseCoronaBrightness);
	}
	const bool bRing = Sky.DiamondRing > SkyFaintest;
	Flare->SetVisibility(bRing);
	if (bRing)
	{
		PlaceCard(Flare, Eye, Sky.SunDirection, Sky.Moons[0].North, Distance * SkyDistanceFlare, Sky.SunRadiusDegrees * SkyFlareCardSunRadii);
		const FTransform& Frame = Flare->GetComponentTransform();
		const double Along = FMath::Max(FVector::DotProduct(Sky.DiamondRingDirection, Sky.SunDirection), 1e-3);
		const double PerRadius = FMath::Tan(FMath::DegreesToRadians(static_cast<double>(FMath::Max(Sky.SunRadiusDegrees, 1e-3f))));
		const FVector2D RingAt(
			FVector::DotProduct(Sky.DiamondRingDirection, Frame.GetUnitAxis(EAxis::X)) / Along / PerRadius,
			FVector::DotProduct(Sky.DiamondRingDirection, Frame.GetUnitAxis(EAxis::Y)) / Along / PerRadius);
		FlareMaterial->SetVectorParameterValue(TEXT("RingAt"), FLinearColor(static_cast<float>(RingAt.X), static_cast<float>(RingAt.Y), 0.f));
		FlareMaterial->SetScalarParameterValue(TEXT("RingStrength"), Sky.DiamondRing * Settings->EclipseRingBrightness);
	}

	// The stars, turned with the sky, and the glow all round the horizon at totality.
	// The night clouds are too dark to hide the stars by themselves either.
	const float StarStrength = Sky.StarsShow * Settings->StarBrightness * FMath::Pow(1.f - FMath::Clamp(CloudCover, 0.f, 1.f), Settings->StarCloudHidePower);
	const float Glow = Sky.HorizonGlow * Settings->EclipseHorizonGlowBrightness;
	const bool bStars = StarStrength > SkyFaintest || Glow > SkyFaintest;
	Stars->SetVisibility(bStars);
	if (bStars)
	{
		const float Scale = Distance * SkyDistanceStars / SkyMeshHalfCm;
		Stars->SetWorldLocation(Eye);
		Stars->SetWorldScale3D(FVector(Scale));
		const FQuat Turn(Sky.StarPole, -Sky.StarTurn);
		StarsMaterial->SetVectorParameterValue(TEXT("StarAxisX"), FLinearColor(Turn.UnrotateVector(FVector::XAxisVector)));
		StarsMaterial->SetVectorParameterValue(TEXT("StarAxisY"), FLinearColor(Turn.UnrotateVector(FVector::YAxisVector)));
		StarsMaterial->SetVectorParameterValue(TEXT("StarAxisZ"), FLinearColor(Turn.UnrotateVector(FVector::ZAxisVector)));
		StarsMaterial->SetScalarParameterValue(TEXT("StarStrength"), StarStrength);
		StarsMaterial->SetScalarParameterValue(TEXT("FaintStrength"), Settings->StarFaintBrightness);
		StarsMaterial->SetScalarParameterValue(TEXT("BrightShare"), Settings->StarBrightShare);
		StarsMaterial->SetScalarParameterValue(TEXT("FaintShare"), Settings->StarFaintShare);
		// No stars in a moon's glare: its direction, and how strong its glare is by how much of it is lit.
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FAedirMoonSight& Moon = Sky.Moons[Index];
			const float Glare = Moon.LitShare * FMath::Clamp(Moon.ElevationDegrees / 5.f + 0.5f, 0.f, 1.f);
			StarsMaterial->SetVectorParameterValue(Index == 0 ? TEXT("MoonGlare0") : TEXT("MoonGlare1"),
				FLinearColor(static_cast<float>(Moon.Direction.X), static_cast<float>(Moon.Direction.Y), static_cast<float>(Moon.Direction.Z)));
			StarsMaterial->SetScalarParameterValue(Index == 0 ? TEXT("MoonGlare0Strength") : TEXT("MoonGlare1Strength"), Glare);
		}
		StarsMaterial->SetVectorParameterValue(TEXT("GlowColor"), Settings->EclipseHorizonGlowColor * Glow);
	}

	ShowEyeLimit(Sky.EclipseDusk);
}

void UAedirSkyBodiesComponent::ShowEyeLimit(float EclipseDusk)
{
	// The eye makes up for most of a thinning sun itself; only the dusk of a deep eclipse is let go darker than it would
	// have it, so the land is seen to darken at the end.
	const UAedirWeatherSettings* Settings = GetDefault<UAedirWeatherSettings>();
	const float Darker = Settings->EclipseDuskDarkerStops * EclipseDusk;
	const bool bOn = Darker > SkyEyeLimitLeast;
	if (EyeLimit->bEnabled != bOn)
	{
		EyeLimit->bEnabled = bOn;
	}
	if (bOn)
	{
		EyeLimit->Settings.AutoExposureBias = SceneExposureBias - Darker;
	}
}
