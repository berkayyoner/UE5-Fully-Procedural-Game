#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Weather/AedirWeatherTypes.h"
#include "AedirWeatherSettings.generated.h"

class UNiagaraSystem;
class USoundBase;

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Aedir Weather"))
class AEDIR_API UAedirWeatherSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAedirWeatherSettings();

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Profiles")
	TMap<EAedirWeather, FAedirWeatherProfile> Profiles;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Automatic")
	TMap<EAedirWeather, float> AutoWeights;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Automatic")
	FVector2D WeatherChangeIntervalMinMax = FVector2D(300.f, 900.f);

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Automatic", meta=(ClampMin=0))
	float DefaultTransitionSeconds = 45.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Automatic")
	bool bAutoChangeWeather = true;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Automatic")
	EAedirWeather StartWeather = EAedirWeather::Sunny;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float LightningStrikeRadius = 60.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float LightningDamage = 60.f;

	// How far from a player a bolt comes down (cm), and how much the far end is favoured: 1 spreads them evenly by distance
	// scale, lower keeps more of them far off, so a strike close by is rare.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning")
	FVector2D LightningStrikeDistanceMinMaxCm = FVector2D(6000.f, 200000.f);

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0.05, ClampMax=1))
	float LightningNearness = 0.7f;

	// A bolt lights the land by up to this many lux when it comes down within LightningFlashFullWithinCm, less as the square
	// of the distance past it.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float LightningFlashLux = 1.5f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=1))
	float LightningFlashFullWithinCm = 25000.f;

	// Thunder is heard only from bolts within this distance, at once with the flash, at full loudness up to
	// ThunderFullWithinCm and down to ThunderFarShare at the edge. Farther ones are seen and not heard.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float ThunderHeardWithinCm = 250000.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float ThunderFullWithinCm = 10000.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0, ClampMax=1))
	float ThunderFarShare = 0.45f;

	// Flashes inside the clouds that never reach the ground: so many for each bolt that does, how bright (candelas) and how
	// far round their light spreads in the cloud (cm), and how much of it falls on the land below.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float CloudFlashesPerStrike = 1.2f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float CloudFlashCandelas = 1.2e7f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float CloudFlashRadiusCm = 200000.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Lightning", meta=(ClampMin=0))
	float CloudFlashLandLux = 0.4f;

	// Rain-soaked: everything within WetReachCm of the eye darkens by up to WetDarkenShare and shines with a roughness of
	// WetRoughness over up to WetGlossShare of its own, as wet as the ground is.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0, ClampMax=1))
	float WetDarkenShare = 0.35f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0, ClampMax=1))
	float WetGlossShare = 0.8f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0, ClampMax=1))
	float WetRoughness = 0.08f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=1000))
	float WetReachCm = 12000.f;

	// The ground as a whole shows its wetness to this power: above 1 it looks dry longer as rain begins, while each drop
	// still leaves a mark of its own, and soaks through all at once after.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0.2, ClampMax=5))
	float WetShowPower = 1.8f;

	// The first drops on dry ground each leave a wet mark: RainMarkMinCm to RainMarkMaxCm across, at every splash seen and
	// RainMarksPerSquareMetre of them a second on all the ground round the eye in full rain, darkening it by
	// RainMarkStrength. Once the ground is as wet as RainMarksFadeFrom they fade into it, and are gone at RainMarksGoneAt;
	// with the rain full on that is about ten to fourteen seconds after it starts.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0.1))
	float RainMarkMinCm = 1.8f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0.1))
	float RainMarkMaxCm = 4.8f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0, ClampMax=200))
	float RainMarksPerSquareMetre = 45.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0, ClampMax=1))
	float RainMarkStrength = 0.8f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0, ClampMax=1))
	float RainMarksFadeFrom = 0.65f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Wet", meta=(ClampMin=0, ClampMax=1))
	float RainMarksGoneAt = 0.95f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Effects")
	TSoftObjectPtr<UNiagaraSystem> RainSystem;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Effects")
	TSoftObjectPtr<UNiagaraSystem> SnowSystem;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Effects")
	TSoftObjectPtr<UNiagaraSystem> LightningBoltSystem;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Effects")
	TSoftObjectPtr<UNiagaraSystem> RainSplashSystem;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Audio")
	TSoftObjectPtr<USoundBase> RainLoop;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Audio")
	TSoftObjectPtr<USoundBase> WindLoop;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Weather|Audio")
	TSoftObjectPtr<USoundBase> ThunderSound;

	// The two moons. The lesser crosses the sun every noon; it goes round the sky twice a day the way the sun does, up from
	// about nine to three and again from nine at night to three, full at midnight. The greater goes round twice a day the
	// other way, up in the same hours, so the two meet by the sun at noon and cross again high in the sky at midnight.
	// Sizes are across the disc: the lesser's against the sun's, the greater's in degrees. The sun is the biggest disc in the
	// sky, so the lesser moon never hides it whole: at noon a ring of sun stands round it (above 1 it could hide the sun).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0.3, ClampMax=4))
	float LesserMoonSizeVsSun = 0.78f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0.1, ClampMax=10))
	float GreaterMoonDiameterDegrees = 0.72f;

	// The lesser moon is the day moon: it keeps near the sun, behind it in the morning, across its face at noon and ahead
	// of it in the afternoon. The greater is the night moon, standing opposite it. How far the day moon drifts from the sun
	// at its farthest (game hours of the sun's course, at 6 and 18), how steeply its way leans across the sun's (degrees),
	// and how far aside it stands at midnight so it does not cross the sun again under the ground.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0.5, ClampMax=6))
	float DayMoonDriftHours = 3.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=-60, ClampMax=60))
	float LesserMoonTiltDegrees = 7.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=45))
	float DayMoonMidnightLeanDegrees = 10.f;

	// How much brighter the day moon is drawn than its ground alone would make it, so it can be found in the day sky, and
	// how bright its dark side is by the sunlit planet's light (share of its full brightness).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=20))
	float DayMoonBrightness = 4.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=1))
	float DayMoonEarthshineShare = 0.15f;

	// The earthshine shows fully once the day moon is this far from the sun, and fades out nearer than this (degrees).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons")
	FVector2D DayMoonEarthshineFromSunDegreesMinMax = FVector2D(4.f, 25.f);

	// Both moons drawn this many times their size (the sun stays as it is). The day moon's true size decides how deep the
	// noon eclipse is; its times stay as they are.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0.25, ClampMax=5))
	float MoonSizeScale = 1.f;

	// The sun's disc across, in degrees, set on the sun light at the start (the true sun is 0.53). It is also how soft the
	// shadows' edges are, so it is kept well short of a size that would blur them; the moons follow it through their sizes
	// against the sun, and the eclipse keeps its depth and times. 0 leaves the level's own light as it is.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Sun", meta=(ClampMin=0, ClampMax=3))
	float SunDiscDegrees = 0.85f;

	// The moons' own glow: a soft light round each disc, as bright as this share of the disc's lit face at its middle, fading
	// out to this many of its radii. It shows through thin and middling cloud far more than the disc does (what shows is
	// (1 - cover) to MoonGlowCloudHidePower), so a moon behind cloud is still found by its glow. The day moon's glow is
	// scaled by DayMoonGlowShare, so it does not spread a pale blot over the day sky.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=4))
	float MoonGlowStrength = 0.35f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=1.5, ClampMax=20))
	float MoonGlowMoonRadii = 7.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=10))
	float MoonGlowCloudHidePower = 0.2f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=1))
	float DayMoonGlowShare = 0.15f;

	// The Three Lights: once a year the night moon leaves its place opposite the day moon and comes up into the day sky
	// beside the sun and the day moon. How many days apart in the year its approach and going are spread (it is nearly
	// all the way there for half this either side of the day), and how far ahead of the sun it stands on the day itself
	// (game hours of the sun's course; above 0, so it never crosses the sun).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Calendar", meta=(ClampMin=0.2, ClampMax=30))
	float ThreeLightsSpreadDays = 1.5f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Calendar", meta=(ClampMin=1, ClampMax=8))
	float ThreeLightsNightMoonLeadHours = 4.5f;

	// How far aside of the sun's course it stands that day (degrees, towards the high side of the sky), so it hangs high,
	// about half lit, through the morning and early afternoon.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Calendar", meta=(ClampMin=-80, ClampMax=80))
	float ThreeLightsNightMoonLeanDegrees = 60.f;

	// The calendar: a year runs from one Three Lights to the next, its first day the day of the Three Lights; years are
	// counted from them. How many days a year has, and the year and day of it (1 the first) the game's clock starts on.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Calendar", meta=(ClampMin=8))
	int32 CalendarDaysPerYear = 120;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Calendar")
	int32 CalendarStartYear = 412;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Calendar", meta=(ClampMin=1))
	int32 CalendarStartDayOfYear = 37;

	// The colour of each moon's ground, over its texture, and how much of the sunlight that falls on it it gives back.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons")
	FLinearColor LesserMoonTint = FLinearColor(0.95f, 0.86f, 0.78f);

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons")
	FLinearColor GreaterMoonTint = FLinearColor(0.9f, 0.94f, 1.f);

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=1))
	float LesserMoonAlbedo = 0.08f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=1))
	float GreaterMoonAlbedo = 0.14f;

	// The light each moon throws on the land when full and high (lux, on the scale of the game's sun), in its colour.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0))
	float LesserMoonFullLux = 0.1f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0))
	float GreaterMoonFullLux = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons")
	FLinearColor MoonLightColor = FLinearColor(0.55f, 0.68f, 1.f);

	// The disc's own brightness against sunlit ground of the same colour (1 is true), and how bright its dark side is in the
	// light of the planet, as a share of its lit side (at its darkest phase).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0))
	float MoonDiscBrightness = 1.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=0.2))
	float MoonDarkSideShare = 0.012f;

	// The light at night leans to the brighter moon: the two moons' directions are weighed by their light to this power, so
	// the shadows follow the brighter one and only swing over when the other overtakes it.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=1, ClampMax=16))
	float MoonLightLeanPower = 6.f;

	// How much of the sun's disc the lesser moon is asked to cover at the height of the noon eclipse, as far as its size can:
	// a moon smaller than the sun covers at most the square of its size against the sun (0.78: 0.61), and asked for that or
	// more it goes through the middle, a ring of sun round it. Asked for less it passes aside, the sun a crescent. Only a
	// moon bigger than the sun can hide it whole (totality: corona, diamond ring, stars, dusk all round).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse", meta=(ClampMin=0, ClampMax=1))
	float EclipseGreatestCoverage = 0.93f;

	// Real seconds from the moon's first touch of the sun to the height of the eclipse (and from its end to its last touch),
	// and how long the height lasts (the ring, or totality if total); each day picks its own between Min and Max.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse")
	FVector2D EclipsePartialSecondsMinMax = FVector2D(25.f, 35.f);

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse")
	FVector2D EclipseGreatestSecondsMinMax = FVector2D(8.f, 14.f);

	// The light the sky all round beyond the moon's shadow gives the land for the covered part of the sun (lux, were the sun
	// wholly covered; a full sun is 7.7). High enough that the noon is never too dark to play in.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse", meta=(ClampMin=0))
	float EclipseTotalityLux = 1.2f;

	// As the sun thins the light turns this cold, metallic colour (reached with most of the sun covered).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse")
	FLinearColor EclipseLightTint = FLinearColor(0.8f, 0.88f, 1.f);

	// The eye makes up for a thinning sun by itself, so the land stays in daylight until most of the sun is gone; in the
	// dusk of a deep eclipse the picture is let go this many stops darker than the eye would have it (at the darkest).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse", meta=(ClampMin=0, ClampMax=10))
	float EclipseDuskDarkerStops = 0.5f;

	// How deep the dusk of an eclipse feels against how much light is lost: higher keeps dusk (stars, the glow all round,
	// the quiet) for the last of the sun only.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse", meta=(ClampMin=0.5, ClampMax=6))
	float EclipseDuskPower = 3.f;

	// The corona and diamond ring at totality, and the sunset glow all round the horizon (colour and brightness).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse", meta=(ClampMin=0))
	float EclipseCoronaBrightness = 4.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse", meta=(ClampMin=0))
	float EclipseRingBrightness = 60.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse")
	FLinearColor EclipseHorizonGlowColor = FLinearColor(1.f, 0.42f, 0.16f);

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Eclipse", meta=(ClampMin=0))
	float EclipseHorizonGlowBrightness = 0.4f;

	// The stars: how bright, and between which depths of the sun below the horizon they come out (degrees, Min nearer).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Stars", meta=(ClampMin=0))
	float StarBrightness = 0.9f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Stars")
	FVector2D StarsOutSunBelowDegreesMinMax = FVector2D(3.f, 12.f);

	// How bright the many faint stars are beside the few bright ones (1 at the edge of seeing).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Stars", meta=(ClampMin=0, ClampMax=10))
	float StarFaintBrightness = 1.f;

	// How thick the stars lie: the share of sky cells holding a star, in the sparse layer of bright ones (about 1/60 rad
	// apart) and in the dense layer of faint ones (about 1/200 rad apart).
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Stars", meta=(ClampMin=0, ClampMax=1))
	float StarBrightShare = 0.04f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Stars", meta=(ClampMin=0, ClampMax=1))
	float StarFaintShare = 0.015f;

	// How fast cloud cover hides the stars: what shows is (1 - cover) to this power.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Stars", meta=(ClampMin=0, ClampMax=10))
	float StarCloudHidePower = 1.5f;

	// The same for the moons, which shine through thinner cloud than the stars do.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Stars", meta=(ClampMin=0, ClampMax=10))
	float MoonCloudHidePower = 0.6f;

	// The day moon stays wholly solid while it is over the sun or within this many degrees of touching it: the cloud in front
	// of it is in front of the sun as well, and a moon thinned by cloud would let the bright sun through it in specks.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky|Moons", meta=(ClampMin=0, ClampMax=10))
	float DayMoonSolidNearSunDegrees = 1.f;

	// How far off the moons and stars are drawn (cm): past the clouds, so the clouds cover them.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Sky", meta=(ClampMin=1000000))
	float SkyBodiesDistanceCm = 10000000.f;

	FAedirWeatherProfile GetProfile(EAedirWeather Weather) const;
};
