#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Weather/AedirSky.h"
#include "Weather/AedirWeatherTypes.h"
#include "AedirWeatherManager.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;
class UAedirSkyBodiesComponent;
class UAedirSurfaceSubsystem;

UCLASS()
class AEDIR_API AAedirWeatherManager : public AActor
{
	GENERATED_BODY()

public:
	// Lightning in the clouds: a flash inside the cloud layer above a point, lighting the clouds from within (the engine's
	// local lights in volumetric clouds, switched on only while a storm has lightning).
	void FlashClouds(const FVector& Below);

	AAedirWeatherManager();

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Weather")
	EAedirWeather CurrentWeather = EAedirWeather::Sunny;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Weather")
	EAedirWeather PreviousWeather = EAedirWeather::Sunny;

	// How hard the wind blows now, from still air to the worst of a storm.
	float GetWindShare() const { return FMath::Clamp(FAedirWeatherProfile::MakeDefaultProfile(CurrentWeather).WindSpeed / 18.f, 0.f, 1.f); }

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Weather")
	double TransitionStartServerTime = 0.0;

	UPROPERTY(ReplicatedUsing=OnRep_Weather, BlueprintReadOnly, Category="Aedir|Weather")
	float TransitionSeconds = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Weather")
	float RandomSeed = 0.f;

	// Hours the clock has been moved on from its own course (by settime and by waiting), whole days included.
	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Weather")
	double HourShift = 0.0;

	// Puts the clock forward to the next time it reads this hour of the day (0 to 24); server only.
	void SetHour(float Hour);
	// Moves the clock on by this many hours (days and the calendar with it); server only, seen by every machine.
	UFUNCTION(BlueprintCallable, Category="Aedir|Weather")
	void AdvanceClock(float Hours);

	// The weather the automatic changes would turn to next from Current, by the settings' weights (never Current itself),
	// and how many seconds of play they would wait before the next change, both rolled from Random.
	static EAedirWeather PickNextWeather(EAedirWeather Current, FRandomStream& Random);
	static float RollWeatherChangeSeconds(FRandomStream& Random);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, Category="Aedir|Weather")
	void SetWeather(EAedirWeather NewWeather, float NewTransitionSeconds);

	UFUNCTION(BlueprintPure, Category="Aedir|Weather")
	EAedirWeather GetWeather() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Weather")
	FAedirWeatherProfile GetBlendedProfile() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Weather")
	float GetRainIntensity() const;
	// How soaked the open ground is (0 to 1).
	float GetGroundWetness() const { return SmoothedWetness; }

	UFUNCTION(BlueprintPure, Category="Aedir|Weather")
	float GetSnowIntensity() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Weather")
	FVector GetWindVector() const;
	// The way the wind blows, the same for the trees, the grass and the rain (degrees of yaw).
	static constexpr float WeatherWindYawDegrees = 35.f;

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastLightning(FVector StrikeLocation, float Seed);

	// Strikes a bolt at once, somewhere around the players, whatever the weather.
	void StrikeLightningNow() { StrikeLightning(); }

private:
	double GetServerTime() const;
	void UpdateServerSchedules(double ServerTime, const FAedirWeatherProfile& Profile);
	void ScheduleNextAutoChange(double ServerTime);
	void StrikeLightning();
	bool FindLightningStrikeLocation(FVector& OutLocation) const;
	void ApplyLightningDamage(const FVector& StrikeLocation) const;
	void PlayThunderAt(FVector StrikeLocation);
	void RefreshSceneActors();
	void ApplySceneLighting(const FAedirWeatherProfile& Profile);
	void UpdateSurfaceCoupling(const FAedirWeatherProfile& Profile, float DeltaSeconds);

	// The volumetric clouds follow the weather: how much of the sky they cover, how thick and how dark.
	void ApplyClouds(const FAedirWeatherProfile& Profile);

	UFUNCTION()
	void OnRep_Weather();

	TWeakObjectPtr<class UVolumetricCloudComponent> CloudComponent;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> CloudMaterial;

	float AppliedCloudCover = -100.f;
	float AppliedCloudStorm = -100.f;

	TWeakObjectPtr<ADirectionalLight> SunLight;

	// The day goes round: the sun rises in the east, stands highest at noon and sets in the west; at night the same light is
	// the moonlight, from where the brighter of the two moons stands, and the sky is dark. At noon the lesser moon crosses
	// the sun and the light thins. The yaw the sun was placed at is where it stands at noon.
	float NoonYaw = 0.f;
	bool bNoonYawKnown = false;
	bool bMoonUp = false;
	void ApplyDayCycle(UDirectionalLightComponent* SunComponent, float WeatherLux, float WeatherShare);

	// The sky now (sun, moons, eclipse, stars), worked out from the clock each tick on every machine.
	void UpdateSky();
	FAedirSkyState SkyState;
	// Where the moonlight last came from, kept while no moon is up to give it.
	FVector MoonLightDirection = FVector::UpVector;
	double NextSkyLogTime = 0.0;
	bool bSkyZoomHeld = false;

	UPROPERTY(Transient)
	TObjectPtr<UAedirSkyBodiesComponent> SkyBodies;

public:
	// The hour of the day, 0 to 24, and how much of full day it is (0 at night, 1 with the sun well up), for anything lit by
	// its own fire or lamp.
	static float GetHourOfDay(const UWorld* World);
	// How many seconds of play one day of the game's clock takes.
	static float GetDayRealSeconds();
	static float GetDaylight(const UWorld* World);
	// The game's clock in hours, not wrapped at midnight (day 0 began at 0), so each day can be told apart.
	static double GetDayClock(const UWorld* World);
	// The calendar date now: the year, counted from the Three Lights, and the day of it (1 the day of the Three Lights).
	static FAedirCalendarDate GetCalendarDate(const UWorld* World);
	UFUNCTION(BlueprintPure, Category="Aedir|Calendar", meta=(WorldContext="WorldContextObject", DisplayName="Get Calendar Date"))
	static FAedirCalendarDate GetCalendarDateFor(const UObject* WorldContextObject);
	// How deep into dusk the noon eclipse has taken the land now (0 none, 1 the darkest of a total eclipse).
	static float GetEclipseDusk(const UWorld* World);
	const FAedirSkyState& GetSkyState() const { return SkyState; }

private:
	TWeakObjectPtr<AExponentialHeightFog> HeightFog;
	TWeakObjectPtr<ASkyLight> SkyLight;
	TWeakObjectPtr<UAedirSurfaceSubsystem> SurfaceSubsystem;

	FLinearColor AppliedSunColor = FLinearColor::Transparent;
	double NextSceneSearchTime = 0.0;
	double NextSkyLightApplyTime = 0.0;
	float AppliedSkyLightIntensity = -1.f;

	// When the server last weighed whether a bolt comes down.
	double LightningCheckServerTime = -1.0;
	double NextAutoChangeServerTime = -1.0;
	double LightningFlashWorldTime = -1000.0;
	// How much of its light the last bolt threw over the land here, by how far off it came down (0..1).
	float LightningFlashShare = 0.f;
	// The same for the flash in the clouds going now.
	float CloudFlashShare = 0.f;
	// Rain on everything round the eye: a decal from above that darkens it, one that makes it shine.
	void StepWet();
	UPROPERTY(Transient)
	TObjectPtr<class UDecalComponent> WetDarken;
	UPROPERTY(Transient)
	TObjectPtr<class UDecalComponent> WetGloss;
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> WetDarkenMaterial;
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> WetGlossMaterial;
	float AppliedWet = -1.f;
	// When the wet decals were made; they are not shown before WetShowAfterSeconds and their shaders are ready.
	double WetMadeTime = -1.0;
	static constexpr float WetShowAfterSeconds = 1.f;
	bool IsWetReady() const;
	FLinearColor FogSkyColor = FLinearColor::White;
	bool bFogColorKnown = false;

	float SmoothedWetness = 0.f;
	float SmoothedSnow = 0.f;

	// The bolt itself: a jagged glowing line from the clouds to where it strikes, with a few forks, flickering for a moment.
	void BuildBolt(const FVector& StrikeLocation, float Seed);
	void StepBolt(float DeltaSeconds);
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> BoltMesh;
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> BoltMaterial;
	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> BoltLight;

	// The white-hot core of the channel, drawn over its glow.
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> BoltCore;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> BoltCoreMaterial;

	// Thunder from a bolt here: heard at once with the flash when it is near enough, quieter the further off; not at all
	// past that.
	void QueueThunder(const FVector& From, float Loudness);
	// Where the local view is, or this actor when there is none.
	FVector ViewLocation() const;
	void PlayThunder(float Loudness);
	// Segment ends, two per segment, and each segment's width.
	TArray<FVector> BoltPoints;
	TArray<float> BoltWidths;
	float BoltAge = 1000.f;

	void StepCloudFlashes(float DeltaSeconds, float LightningPerMinute);
	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> CloudFlashLight;
	float CloudFlashAge = 1000.f;
	float CloudFlashSeed = 0.f;
	float CloudFlashGlow = 0.f;
	double NextCloudFlashTime = -1.0;
	bool bCloudLightsOn = false;
};
