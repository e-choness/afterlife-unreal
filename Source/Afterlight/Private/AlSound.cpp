#include "AlSound.h"
#include "AlMover.h"
#include "AlPool.h"
#include "AlRooms.h"
#include "AlSky.h"
#include "AlUse.h"
#include "AlVisitor.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/ReverbEffect.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"

namespace
{
/** Web metres to centimetres. */
FVector At3(double X, double Y, double Z) { return FVector(X, Z, Y) * 100.; }
const FName BedNames[] = { "hall", "plant", "lapping", "marble", "deep", "garden", "storm", "glassrain", "diner", "under" };
}

bool UAlSound::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* W = Cast<UWorld>(Outer);
	return W && W->IsGameWorld() && !IsRunningCommandlet();
}

USoundBase* UAlSound::Find(FName Sound)
{
	if (const TObjectPtr<USoundBase>* Known = Sounds.Find(Sound)) return *Known;
	const FString Path = FString::Printf(TEXT("/Game/Afterlight/Sounds/%s.%s"), *Sound.ToString(), *Sound.ToString());
	return Sounds.Add(Sound, LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
}

void UAlSound::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	auto Shape = [&](float Inner, float Falloff)
	{
		USoundAttenuation* A = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& S = A->Attenuation;
		S.AttenuationShapeExtents = FVector(Inner);
		S.FalloffDistance = Falloff;
		S.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		S.dBAttenuationAtMax = -50;
		S.bEnableOcclusion = true;
		S.OcclusionTraceChannel = ECC_Visibility;
		S.OcclusionLowPassFilterFrequency = 1400;
		S.OcclusionVolumeAttenuation = .55f;
		S.OcclusionInterpolationTime = .25f;
		S.bEnableReverbSend = true;
		S.ReverbWetLevelMin = .25f;
		S.ReverbWetLevelMax = .95f;
		S.ReverbDistanceMin = 100;
		S.ReverbDistanceMax = Falloff * .6f;
		S.bAttenuateWithLPF = true;
		S.LPFRadiusMin = Falloff * .3f;
		S.LPFRadiusMax = Falloff;
		S.LPFFrequencyAtMax = 2400;
		return A;
	};
	Near = Shape(120, 2200);
	Feet = Shape(120, 2200);
	Feet->Attenuation.ReverbWetLevelMin = .06f;
	Feet->Attenuation.ReverbWetLevelMax = .3f;
	Feet->Attenuation.bEnableOcclusion = false;
	Far = Shape(700, 7000);

	// The echo of each kind of room: seconds, how much comes back, how dark it is.
	struct FRoom { float Decay, Late, Hf, Delay; };
	for (const FRoom& R : { FRoom{ 2.9f, .5f, .5f, .03f } /* great halls */, FRoom{ 1.5f, .55f, .75f, .012f } /* tiled rooms */, FRoom{ 4.4f, .6f, .62f, .035f } /* marble, the tank's hall */,
		FRoom{ .7f, .22f, .5f, .008f } /* small furnished rooms */, FRoom{ .9f, .06f, .4f, .09f } /* outside */, FRoom{ 1.9f, .6f, .25f, .02f } /* concrete cellars */ })
	{
		UReverbEffect* E = NewObject<UReverbEffect>(this);
		E->DecayTime = R.Decay;
		E->LateGain = R.Late;
		E->DecayHFRatio = R.Hf;
		E->GainHF = .6f;
		E->Gain = .32f;
		E->LateDelay = R.Delay;
		E->ReflectionsGain = R.Late * .35f;
		E->ReflectionsDelay = R.Delay * .5f;
		Rooms.Add(E);
	}

	for (const FName Bed : BedNames)
		if (USoundBase* S = Find(FName(TEXT("bed_") + Bed.ToString())))
			if (UAudioComponent* C = UGameplayStatics::SpawnSound2D(&World, S, .001f, 1, FMath::FRandRange(0.f, 15.f), nullptr, true, false))
			{
				C->bIsUISound = false;
				Beds.Add(Bed, C);
			}

	Source(TEXT("bed_neon"), At3(18.2, 2.6, -253), .22f);
	Surf = Source(TEXT("bed_surf"), At3(29, 0, -195), .001f);
	if (Surf) Surf->AttenuationSettings = Far;
	for (TActorIterator<AAlMover> It(&World); It; ++It)
		if (It->Kind == EAlMover::Curtain)
		{
			Curtain = *It;
			Fountain = Source(TEXT("bed_fountain"), It->GetActorLocation() + FVector(0, 0, 60), .6f);
		}
	for (TActorIterator<AAlUse> It(&World); It; ++It)
	{
		const EAlUse K = It->Kind;
		const FName Loop = K == EAlUse::Shower ? FName("bed_shower") : K == EAlUse::Projector ? FName("bed_projector") : K == EAlUse::Radio ? FName("one_radio")
			: K == EAlUse::Pump ? FName("bed_pump") : K == EAlUse::Gramophone ? FName("one_gramophone") : NAME_None;
		if (Loop.IsNone()) continue;
		if (UAudioComponent* C = Source(Loop, It->GetActorLocation() + FVector(0, 0, K == EAlUse::Shower ? 60 : 0), K == EAlUse::Radio || K == EAlUse::Gramophone ? .35f : K == EAlUse::Shower ? 1.5f : K == EAlUse::Pump ? .7f : .5f))
		{
			Running.Add(*It, C);
			if (!It->bOn) C->SetPaused(true);
		}
	}
	OnUse = AAlUse::OnUse.AddUObject(this, &UAlSound::Used);
	OnKnock = AAlMover::OnKnock.AddUObject(this, &UAlSound::Knock);
	for (TActorIterator<AAlSky> It(&World); It; ++It) It->OnStrike.AddUObject(this, &UAlSound::Thunder);
}

void UAlSound::Deinitialize()
{
	AAlUse::OnUse.Remove(OnUse);
	AAlMover::OnKnock.Remove(OnKnock);
	Super::Deinitialize();
}

UAudioComponent* UAlSound::Source(FName Sound, const FVector& Where, float Volume)
{
	USoundBase* S = Find(Sound);
	return S ? UGameplayStatics::SpawnSoundAtLocation(this, S, Where, FRotator::ZeroRotator, Volume, 1, FMath::FRandRange(0.f, 10.f), Near, nullptr, false) : nullptr;
}

UAudioComponent* UAlSound::Play(FName Sound, const FVector& Where, float Volume, float Pitch, USoundAttenuation* Shape)
{
	USoundBase* S = Find(Sound);
	return S ? UGameplayStatics::SpawnSoundAtLocation(this, S, Where, FRotator::ZeroRotator, Volume, Pitch, 0, Shape ? Shape : Near.Get()) : nullptr;
}

TMap<FName, float> UAlSound::Air(const FVector& P)
{
	const double X = P.X / 100, Y = P.Z / 100, Z = P.Y / 100;
	// 1 inside a box of the plan, falling to 0 over Soft metres outside it.
	auto In = [&](double X0, double X1, double Z0, double Z1, double Soft)
	{
		const double D = FMath::Max3(FMath::Max(X0 - X, X - X1), FMath::Max(Z0 - Z, Z - Z1), 0.);
		return float(FMath::Square(FMath::Clamp(1 - D / Soft, 0., 1.)));
	};
	const float Low = float(FMath::SmoothStep(.6, 1.6, 1.4 - Y)); // the storey of the tank, under the halls
	TMap<FName, float> A;
	const int32 Area = UAlRooms::AreaOf(P);
	A.Add("hall", In(-30, 30, -22, 60, 7) * 1.3f);
	A.Add("plant", In(-9, 4, -42, -24, 5) * .5f);
	A.Add("lapping", (In(-13, 12, -92, -58, 6) + In(13, 28, -84, -68, 6)) * 1.f * (Area == UAlRooms::Second ? 1 - Low : 0) + (Area == UAlRooms::Nocturne ? In(21, 38, -274, -240, 8) * .25f : 0));
	A.Add("marble", In(13, 36, -66, -30, 5) * 1.1f + (Area == UAlRooms::Theatre ? (1 - Low) * .55f : 0));
	A.Add("deep", Area == UAlRooms::Theatre ? Low * .7f : Area == UAlRooms::Second ? Low * .4f : 0);
	A.Add("garden", In(10, 22, -152, -139, 5) * (Area == UAlRooms::Theatre ? .4f : 0));
	const bool bTower = Area == UAlRooms::Marees && Y > 4;
	A.Add("storm", Area == UAlRooms::Marees ? (bTower ? .28f : .8f) * In(8, 70, -216, -165, 8) : Area == UAlRooms::Nocturne ? .1f : 0);
	A.Add("glassrain", Area == UAlRooms::Nocturne ? .24f * (1 - In(10, 18.5, -275, -247, 2)) : bTower ? .5f : 0);
	A.Add("diner", Area == UAlRooms::Nocturne ? In(10, 18.2, -275, -247, 2) * .6f : 0);
	return A;
}

void UAlSound::Echo(const FVector& P)
{
	const double X = P.X / 100, Y = P.Z / 100, Z = P.Y / 100;
	const int32 Area = UAlRooms::AreaOf(P);
	int32 Now = 0;
	if (Area == UAlRooms::Hall) Now = Z < -24 ? 5 : 0;
	else if (Area == UAlRooms::Second) Now = Y < .4 ? 5 : X > 12.1 && Z > -67 ? 2 : Z > -57.5 ? 1 : 0;
	else if (Area == UAlRooms::Theatre) Now = Y < .4 ? (Z > -118 ? 5 : 2) : 2;
	else if (Area == UAlRooms::Marees) Now = Y > 4 ? 3 : 4;
	else Now = X < 18.5 && Z < -247 ? 3 : Z > -238.7 ? 5 : 0;
	if (Now == Room) return;
	Room = Now;
	UGameplayStatics::ActivateReverbEffect(this, Rooms[Room], TEXT("Room"), 1, .7f, 1.2f);
}

void UAlSound::Tick(float Seconds)
{
	Super::Tick(Seconds);
	UWorld* World = GetWorld();
	const APlayerController* Player = World->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager) return;
	const FVector Ear = Player->PlayerCameraManager->GetCameraLocation();
	if (!Visitor.IsValid())
		if (AAlVisitor* V = Cast<AAlVisitor>(Player->GetPawn()))
		{
			Visitor = V;
			V->OnStep.AddUObject(this, &UAlSound::Step);
			V->OnSplash.AddUObject(this, &UAlSound::Splash);
		}

	const bool bUnder = Visitor.IsValid() && Visitor->IsUnderwater();
	Deep = FMath::FInterpTo(Deep, bUnder ? 1.f : 0.f, Seconds, 9.f);
	const TMap<FName, float> Level = Air(Ear);
	for (const auto& [Name, Bed] : Beds)
	{
		const float Goal = Name == TEXT("under") ? Deep * .75f : Level.FindRef(Name) * (1 - Deep * .6f);
		Bed->SetVolumeMultiplier(FMath::Max(FMath::FInterpTo(Bed->VolumeMultiplier, Goal, Seconds, Name == TEXT("under") ? 9.f : 1.6f), .0005f));
		Bed->SetLowPassFilterEnabled(Deep > .02f && Name != TEXT("under"));
		Bed->SetLowPassFilterFrequency(FMath::Lerp(16000.f, 380.f, FMath::Sqrt(Deep)));
	}
	Echo(Ear);

	// The breaker is heard where it is.
	if (Surf)
	{
		const FAlBreaker B = FAlBreaker::At(World->GetTimeSeconds());
		Surf->SetWorldLocation(FVector(FMath::Clamp(Ear.X, 1400., 4400.), -17740 + 100 * B.Crest, 20));
		Surf->SetVolumeMultiplier(FMath::Max(.001f, UAlRooms::AreaOf(Ear) == UAlRooms::Marees ? FMath::Min(1.f, .25f + B.Height * .6f + B.Broken * .4f) : 0.f));
	}
	if (Fountain) Fountain->SetVolumeMultiplier(Curtain.IsValid() && Curtain->IsOpen() ? .6f : .001f);

	// Somewhere near, a drop falls.
	if ((NextDrip -= Seconds) < 0)
	{
		NextDrip = FMath::FRandRange(2.5f, 11.f);
		const int32 Area = UAlRooms::AreaOf(Ear);
		if (!bUnder && Area != UAlRooms::Marees) Play(TEXT("one_drip"), Ear + FVector(FMath::FRandRange(-900., 900.), FMath::FRandRange(-900., 900.), -120.), FMath::FRandRange(.08f, .3f), FMath::FRandRange(.85f, 1.25f));
	}
	for (auto It = Running.CreateIterator(); It; ++It) if (!It->Key || !It->Value) It.RemoveCurrent();
}

void UAlSound::Step(const FVector& Where, float Speed, float Water)
{
	const double X = Where.X / 100, Y = Where.Z / 100, Z = Where.Y / 100;
	const int32 Area = UAlRooms::AreaOf(Where);
	const TCHAR* On = TEXT("tile");
	if (Water < 0) On = TEXT("steel");
	else if (Water > .008f || (Area == UAlRooms::Marees && Y < 3 && X > 8)) On = TEXT("wet");
	else if (Area == UAlRooms::Marees && Y > 4) On = TEXT("wood");
	else if ((Area == UAlRooms::Hall && Z > -24) || (Area == UAlRooms::Theatre && Y < .2 && Z > -118) || (Z < -214 && Z > -238.7)) On = TEXT("grit");
	else if (Area == UAlRooms::Nocturne && X < 18.3 && Z < -262) On = TEXT("wood");
	int32 Which = FMath::RandRange(1, 10);
	if (Which == LastStep) Which = Which % 10 + 1;
	LastStep = Which;
	const float Loud = FMath::GetMappedRangeValueClamped(FVector2f(.6f, 4.5f), FVector2f(.14f, .5f), Speed);
	Play(FName(FString::Printf(TEXT("step_%s_%d"), On, Which)), Where, Loud, FMath::FRandRange(.93f, 1.07f), Feet);
	if (Water > .25f) Play(FMath::RandBool() ? TEXT("one_stroke1") : TEXT("one_stroke2"), Where, Loud * .7f, FMath::FRandRange(.9f, 1.2f));
}

void UAlSound::Splash(const FVector& Where, float Strength)
{
	const TCHAR* What = Strength > .55f ? (FMath::RandBool() ? TEXT("one_plunge1") : TEXT("one_plunge2")) : Strength > .25f ? TEXT("one_surface") : FMath::RandBool() ? TEXT("one_stroke1") : TEXT("one_stroke2");
	Play(What, Where, FMath::Clamp(.2f + Strength * .8f, 0.f, 1.f), FMath::FRandRange(.93f, 1.08f));
}

void UAlSound::Knock(AAlMover* What, const FVector& Where, float Strength)
{
	if (What->Kind == EAlMover::Door) Play(TEXT("one_door"), Where, .3f + .3f * Strength, FMath::FRandRange(.95f, 1.05f));
	else Play(FMath::RandBool() ? TEXT("one_bounce1") : TEXT("one_bounce2"), Where, FMath::Clamp(Strength, .05f, .7f), FMath::FRandRange(.85f, 1.2f));
}

void UAlSound::Used(AAlUse* What)
{
	const FVector Where = What->GetActorLocation();
	if (const TObjectPtr<UAudioComponent>* Loop = Running.Find(What))
	{
		const EAlUse K = What->Kind;
		if (K == EAlUse::Shower || K == EAlUse::Radio || K == EAlUse::Projector || K == EAlUse::Pump || K == EAlUse::Gramophone)
		{
			(*Loop)->SetPaused(!What->bOn);
			Play(K == EAlUse::Shower || K == EAlUse::Pump ? TEXT("one_valve") : TEXT("one_switch"), Where, .5f, K == EAlUse::Pump ? .7f : 1.f);
			return;
		}
		// A call or a game that still runs ends before another begins.
		(*Loop)->FadeOut(.15f, 0);
		Running.Remove(What);
	}
	switch (What->Kind)
	{
	case EAlUse::Phone:
	case EAlUse::Arcade:
	{
		if (!What->bOn) { Play(TEXT("one_switch"), Where, .3f); break; }
		const FName Sound = What->Kind == EAlUse::Phone ? FName("one_phone") : What->ActorHasTag(TEXT("pinball")) ? FName("one_pinball") : FName("one_arcade");
		if (UAudioComponent* C = Play(Sound, Where, .6f)) Running.Add(What, C);
		break;
	}
	case EAlUse::Cover:
		// The drum's motor: the projector's chain drive, an octave and more down, for as long as the slats run.
		Play(TEXT("one_switch"), Where, .6f);
		if (UAudioComponent* C = Source(TEXT("bed_projector"), Where, .75f))
		{
			C->SetPitchMultiplier(.42f);
			C->bAutoDestroy = true;
			Running.Add(What, C);
			TWeakObjectPtr<UAudioComponent> Weak = C;
			FTimerHandle Stop;
			GetWorld()->GetTimerManager().SetTimer(Stop, FTimerDelegate::CreateLambda([Weak] { if (Weak.IsValid()) Weak->FadeOut(.6f, 0); }), AAlUse::Run, false);
		}
		break;
	case EAlUse::Bell: Play(TEXT("one_bell"), Where, .7f); break;
	case EAlUse::Seat: break;
	case EAlUse::Whistle: Play(TEXT("one_whistle"), Where + FVector(0, 0, 60), .8f, FMath::FRandRange(.97f, 1.03f)); break;
	case EAlUse::Waves: Play(TEXT("one_horn"), Where + FVector(0, 0, 300), 1, 1, Far); break;
	case EAlUse::Knock:
	{
		Play(TEXT("one_knock"), Where, .7f, FMath::FRandRange(.95f, 1.05f));
		// Now and then somebody knocks back.
		if (FMath::FRand() < .3f)
		{
			TWeakObjectPtr<UAlSound> Self = this;
			FTimerHandle Later;
			GetWorld()->GetTimerManager().SetTimer(Later, FTimerDelegate::CreateLambda([Self, Where] { if (Self.IsValid()) Self->Play(TEXT("one_reply"), Where, .5f); }), FMath::FRandRange(1.4f, 2.4f), false);
		}
		break;
	}
	case EAlUse::Fountain: Play(TEXT("one_valve"), Where, .4f); break;
	default:
		Play(TEXT("one_switch"), Where, .6f);
		if (What->bOn) Play(TEXT("one_catch"), Where + FVector(0, 0, 150), .5f);
	}
}

void UAlSound::Thunder(float Distance)
{
	// Sound needs three seconds for every kilometre.
	const FName What = Distance < 900 ? FName("one_thunder2") : Distance < 1800 ? FName("one_thunder1") : FName("one_thunder3");
	FTimerHandle Wait;
	GetWorld()->GetTimerManager().SetTimer(Wait, FTimerDelegate::CreateWeakLambda(this, [this, What, Distance]
	{
		if (USoundBase* S = Find(What)) UGameplayStatics::PlaySound2D(this, S, FMath::GetMappedRangeValueClamped(FVector2f(400, 2600), FVector2f(.9f, .35f), Distance), FMath::FRandRange(.88f, 1.06f));
	}), FMath::Max(.05f, Distance / 340), false);
}
