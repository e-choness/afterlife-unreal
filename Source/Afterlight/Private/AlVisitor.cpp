#include "AlVisitor.h"

#include "AlGait.h"
#include "AlMover.h"
#include "AlPool.h"
#include "AlWaves.h"
#include "AlScreen.h"
#include "AlUse.h"
#include "Animation/SkeletalMeshActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "PhysicsEngine/PhysicsAsset.h"

namespace
{
constexpr float EyeHeight = 158, LowBy = 57, Half = 88, Radius = 25.5f, Afloat = 18.4f;

/** The steel ladders of La Nocturne's pool: the rim, and the way out of the water. */
const struct { FVector Rim, Out; } Ladders[] = {
	{ FVector(2404, -24750, 0), FVector(0, 1, 0) },
	{ FVector(2275, -26765, 0), FVector(-1, 0, 0) },
	{ FVector(3525, -26785, 0), FVector(1, 0, 0) },
	{ FVector(3525, -25355, 0), FVector(1, 0, 0) } };

float Ease(float T)
{
	T = FMath::Clamp(T, 0.f, 1.f);
	return T * T * (3 - 2 * T);
}
void Follow(float& Value, float Target, float Rate, float Seconds) { Value += (Target - Value) * (1 - FMath::Exp(-Rate * Seconds)); }

bool IsHead(const UPrimitiveComponent* Part)
{
	const FString Name = Part->GetName();
	for (const TCHAR* Word : { TEXT("Face"), TEXT("Hair"), TEXT("Eyebrow"), TEXT("Eyelash"), TEXT("Fuzz"), TEXT("Mustache"), TEXT("Beard") })
		if (Name.Contains(Word)) return true;
	return false;
}
}

AAlVisitor::AAlVisitor()
{
	PrimaryActorTick.bCanEverTick = true;
	GetCapsuleComponent()->InitCapsuleSize(Radius, Half);
	bUseControllerRotationYaw = true;
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->JumpZVelocity = 363;
	M->AirControl = .25f;
	M->MaxStepHeight = 34;
	M->SetWalkableFloorAngle(48);
	M->MaxAcceleration = 2100;
	M->GroundFriction = 9;
	M->bUseSeparateBrakingFriction = true;
	M->BrakingFriction = 13;
	M->BrakingDecelerationWalking = 60;
	M->BrakingDecelerationFlying = 130;
	M->SetCrouchedHalfHeight(52);
	M->NavAgentProps.bCanCrouch = true;
	M->bCanWalkOffLedgesWhenCrouching = true;
	M->bEnablePhysicsInteraction = true;
	M->bImpartBaseVelocityX = M->bImpartBaseVelocityY = M->bImpartBaseVelocityZ = M->bImpartBaseAngularVelocity = false;
	M->StandingDownwardForceScale = 0;
	GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -Half), FRotator(0, -90, 0));

	Eye = CreateDefaultSubobject<UCameraComponent>(TEXT("Eye"));
	Eye->SetupAttachment(GetCapsuleComponent());
	Eye->SetUsingAbsoluteLocation(true);
	Eye->SetUsingAbsoluteRotation(true);
	Torch = CreateDefaultSubobject<USpotLightComponent>(TEXT("Torch"));
	Torch->SetupAttachment(GetCapsuleComponent());
	Torch->SetUsingAbsoluteLocation(true);
	Torch->SetUsingAbsoluteRotation(true);
	Torch->SetIntensityUnits(ELightUnits::Candelas);
	Torch->SetIntensity(40);
	Torch->SetLightColor(FLinearColor(1, .9f, .74f));
	Torch->SetOuterConeAngle(25);
	Torch->SetInnerConeAngle(3);
	Torch->SetSourceRadius(1.6f);
	Torch->SetAttenuationRadius(3300);
	Torch->SetVolumetricScatteringIntensity(1.6f);
	Torch->SetVisibility(false);
	Person = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/Game/MetaHumans/Builds/MH_Vivian/BP_MH_Vivian.BP_MH_Vivian_C")));
}

void AAlVisitor::BeginPlay()
{
	Super::BeginPlay();
	DressUp();
	FString Start;
	if (!FParse::Value(FCommandLine::Get(), TEXT("alstart="), Start)) Start = TEXT("bassin");
	GoTo(*Start);
	if (FParse::Param(FCommandLine::Get(), TEXT("althird"))) bThird = true;
	bTorch = FParse::Param(FCommandLine::Get(), TEXT("altorch"));
}

/** Puts the MetaHuman on. Its own Blueprint keeps face, hair and clothes together; only its walk is ours. */
void AAlVisitor::DressUp()
{
	UClass* Class = Person.LoadSynchronous();
	if (!Class)
	{
		UE_LOG(LogTemp, Warning, TEXT("LogAfterlight: the MetaHuman is missing: %s"), *Person.ToString());
		return;
	}
	FActorSpawnParameters P;
	P.Owner = this;
	P.Instigator = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Body = GetWorld()->SpawnActor<AActor>(Class, GetMesh()->GetComponentTransform(), P);
	if (!Body) return;
	Body->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	TArray<UPrimitiveComponent*> Parts;
	Body->GetComponents(Parts);
	for (UPrimitiveComponent* Part : Parts)
	{
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->bCastHiddenShadow = true;
		// The cached shadow map is wiped where the part was and is: arms and hair swing past the bounds of the still pose
		// and would leave square scraps of old shadow behind.
		Part->SetBoundsScale(1.6f);
		Part->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Always;
		// One's own head is not in the way of one's own eyes, but the shadow and the mirrors keep it.
		if (IsHead(Part)) Part->SetOwnerNoSee(true);
		if (USkeletalMeshComponent* M = Cast<USkeletalMeshComponent>(Part))
		{
			M->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			if (M->GetFName() == TEXT("Body")) Skin = M;
		}
	}
	if (!Skin) return;
	Skin->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	Skin->SetAnimInstanceClass(UAlGait::StaticClass());

	// The fabric that moves (NeDO's cloth) feels the body: its physics asset lends the cloth its capsules.
	if (UPhysicsAsset* Bodies = Skin->GetPhysicsAsset())
	{
		int32 Lent = 0;
		for (TActorIterator<ASkeletalMeshActor> It(GetWorld()); It; ++It)
			if (It->ActorHasTag(TEXT("cloth")))
			{
				It->GetSkeletalMeshComponent()->AddClothCollisionSource(Skin, Bodies);
				++Lent;
			}
		UE_LOG(LogTemp, Display, TEXT("LogAfterlight: the body touches %d cloths"), Lent);
	}
}

void AAlVisitor::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	const APlayerController* Player = Cast<APlayerController>(NewController);
	if (!Player || !Player->PlayerCameraManager) return;
	Player->PlayerCameraManager->ViewPitchMin = -87.9f;
	Player->PlayerCameraManager->ViewPitchMax = 80.8f;
}

bool AAlVisitor::GoTo(FName Start)
{
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		if (It->PlayerStartTag != Start) continue;
		Drop(FVector::ZeroVector);
		UnCrouch();
		bLadder = bSwims = false;
		ClimbTime = -1;
		GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		GetCharacterMovement()->StopMovementImmediately();
		FHitResult Floor;
		const FCollisionQueryParams Q(NAME_None, false, this);
		const FVector At = It->GetActorLocation();
		const bool bFloor = GetWorld()->LineTraceSingleByChannel(Floor, At, At - FVector(0, 0, 260), ECC_Pawn, Q);
		const double Feet = bFloor ? Floor.ImpactPoint.Z : At.Z - EyeHeight;
		SetActorLocation(FVector(At.X, At.Y, Feet + Half + 1.5), false, nullptr, ETeleportType::TeleportPhysics);
		if (Controller) Controller->SetControlRotation(It->GetActorRotation());
		LensFloor = float(Feet);
		Pool = nullptr;
		AirTime = 0;
		return true;
	}
	return false;
}

bool AAlVisitor::IsUnderwater() const
{
	const FVector At = Eye->GetComponentLocation();
	return Pool && Pool->Holds(At) && At.Z < Pool->HeightAt(At);
}

void AAlVisitor::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	UEnhancedInputComponent* In = CastChecked<UEnhancedInputComponent>(Input);
	Keys = NewObject<UInputMappingContext>(this);
	auto Action = [&](EInputActionValueType Type)
	{
		UInputAction* A = NewObject<UInputAction>(this);
		A->ValueType = Type;
		return A;
	};
	auto Map = [&](UInputAction* A, const FKey& Key, bool bOther = false, bool bNegative = false)
	{
		FEnhancedActionKeyMapping& K = Keys->MapKey(A, Key);
		if (bNegative) K.Modifiers.Add(NewObject<UInputModifierNegate>(Keys));
		if (bOther) K.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Keys)); // y instead of x
	};
	auto Button = [&](TObjectPtr<UInputAction>& A, std::initializer_list<FKey> On)
	{
		A = Action(EInputActionValueType::Boolean);
		for (const FKey& Key : On) Map(A, Key);
	};
	MoveKey = Action(EInputActionValueType::Axis2D);
	Map(MoveKey, EKeys::D);
	Map(MoveKey, EKeys::A, false, true);
	Map(MoveKey, EKeys::W, true);
	Map(MoveKey, EKeys::S, true, true);
	Map(MoveKey, EKeys::Gamepad_Left2D);
	LookKey = Action(EInputActionValueType::Axis2D);
	Map(LookKey, EKeys::Mouse2D);
	TurnKey = Action(EInputActionValueType::Axis2D);
	Map(TurnKey, EKeys::Right);
	Map(TurnKey, EKeys::Left, false, true);
	Map(TurnKey, EKeys::Up, true);
	Map(TurnKey, EKeys::Down, true, true);
	Map(TurnKey, EKeys::Gamepad_Right2D);
	Button(RunKey, { EKeys::LeftShift, EKeys::RightShift, EKeys::Gamepad_LeftThumbstick });
	Button(LowKey, { EKeys::C, EKeys::LeftControl, EKeys::Gamepad_FaceButton_Right });
	Button(JumpKey, { EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom });
	Button(UseKey, { EKeys::E, EKeys::Gamepad_FaceButton_Left });
	Button(ThrowKey, { EKeys::LeftMouseButton, EKeys::Gamepad_RightTrigger });
	Button(TorchKey, { EKeys::F, EKeys::L, EKeys::Gamepad_DPad_Up });
	Button(BounceKey, { EKeys::G });
	Button(ViewKey, { EKeys::V, EKeys::Gamepad_RightThumbstick });
	Button(PauseKey, { EKeys::Escape, EKeys::P, EKeys::Gamepad_Special_Right });
	Button(ScreenKey, { EKeys::F11 });

	In->BindAction(MoveKey, ETriggerEvent::Triggered, this, &AAlVisitor::Move);
	In->BindActionValueLambda(MoveKey, ETriggerEvent::Completed, [this](const FInputActionValue&) { Wish = FVector2D::ZeroVector; });
	In->BindAction(LookKey, ETriggerEvent::Triggered, this, &AAlVisitor::Look);
	In->BindActionValueLambda(TurnKey, ETriggerEvent::Triggered, [this](const FInputActionValue& V)
	{
		const FVector2D A = V.Get<FVector2D>() * GetWorld()->GetDeltaSeconds();
		AddControllerYawInput(FMath::RadiansToDegrees(A.X * 1.82));
		AddControllerPitchInput(FMath::RadiansToDegrees(A.Y * 1.34));
	});
	In->BindActionValueLambda(RunKey, ETriggerEvent::Started, [this](const FInputActionValue&) { bRun = true; });
	In->BindActionValueLambda(RunKey, ETriggerEvent::Completed, [this](const FInputActionValue&) { bRun = false; });
	In->BindActionValueLambda(LowKey, ETriggerEvent::Started, [this](const FInputActionValue&) { bLow = true; });
	In->BindActionValueLambda(LowKey, ETriggerEvent::Completed, [this](const FInputActionValue&) { bLow = false; });
	In->BindActionValueLambda(JumpKey, ETriggerEvent::Started, [this](const FInputActionValue&)
	{
		bRise = true;
		if (ClimbTime < 0 && !TryVault() && !bSwims) Jump();
	});
	In->BindActionValueLambda(JumpKey, ETriggerEvent::Completed, [this](const FInputActionValue&)
	{
		bRise = false;
		StopJumping();
	});
	In->BindActionValueLambda(UseKey, ETriggerEvent::Started, [this](const FInputActionValue&) { Use(); });
	In->BindActionValueLambda(ThrowKey, ETriggerEvent::Started, [this](const FInputActionValue&) { ThrowOrPush(); });
	In->BindActionValueLambda(TorchKey, ETriggerEvent::Started, [this](const FInputActionValue&)
	{
		bTorch = !bTorch;
		TorchAge = 0;
	});
	In->BindActionValueLambda(BounceKey, ETriggerEvent::Started, [this](const FInputActionValue&) { bBounce = !bBounce; });
	In->BindActionValueLambda(ViewKey, ETriggerEvent::Started, [this](const FInputActionValue&) { bThird = !bThird; });
	In->BindActionValueLambda(PauseKey, ETriggerEvent::Started, [this](const FInputActionValue&)
	{
		if (const APlayerController* Player = GetController<APlayerController>())
			if (AAlScreen* Screen = Cast<AAlScreen>(Player->GetHUD())) Screen->Open();
	});
	In->BindActionValueLambda(ScreenKey, ETriggerEvent::Started, [](const FInputActionValue&)
	{
		UGameUserSettings* S = GEngine->GetGameUserSettings();
		S->SetFullscreenMode(S->GetFullscreenMode() == EWindowMode::Windowed ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
		S->ApplySettings(false);
	});
	if (const APlayerController* Player = GetController<APlayerController>())
		if (UEnhancedInputLocalPlayerSubsystem* Inputs = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer())) Inputs->AddMappingContext(Keys, 0);
}

void AAlVisitor::Move(const FInputActionValue& Value) { Wish = Value.Get<FVector2D>().GetClampedToMaxSize(1); }

void AAlVisitor::Look(const FInputActionValue& Value)
{
	// .00215 radians to a count of the mouse.
	const FVector2D A = Value.Get<FVector2D>() * FMath::RadiansToDegrees(.00215) * LookSpeed;
	AddControllerYawInput(A.X);
	AddControllerPitchInput(bInvertLook ? -A.Y : A.Y);
}

void AAlVisitor::Tick(float Seconds)
{
	Super::Tick(Seconds);
	if (!Controller) return;
	Seconds = FMath::Min(Seconds, .05f);
	const FVector At = GetActorLocation();
	const AAlPool* Here = AAlPool::Find(GetWorld(), At);
	if (Here) Pool = Here;
	const double Feet = At.Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), Depth = Here ? Here->HeightAt(At) - Feet : 0;
	WaterDepth = float(FMath::Max(0., Depth) / 100);

	if (ClimbTime >= 0) Climb(Seconds);
	else if (bSwims) Swim(Seconds);
	else if (Depth > 128) // out of one's depth
	{
		bSwims = true;
		UnCrouch();
		const float Fell = float(-GetVelocity().Z);
		Sink = FMath::Min(0.f, -Fell * .45f);
		if (Fell > 120)
		{
			const_cast<AAlPool*>(Here)->Disturb(At, FMath::Clamp(Fell / 450, .4f, 1.6f));
			OnSplash.Broadcast(FVector(At.X, At.Y, Here->Top), FMath::Clamp(Fell / 700, .15f, 1.f));
		}
		GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	}
	else Walk(Seconds);

	// The body in the water pushes it about: the legs when wading, the whole body when swimming near the surface.
	if (UAlWaves* Waves = GetWorld()->GetSubsystem<UAlWaves>(); Waves && Here && Waves->Active() == Here)
	{
		const double Surface = Here->HeightAt(At);
		if (bSwims && FMath::Abs(Eye->GetComponentLocation().Z - Surface) < 70) Waves->Wake(FVector(At.X, At.Y, Surface), GetVelocity(), 34, Seconds);
		else if (!bSwims && WaterDepth > .05f) Waves->Wake(FVector(At.X, At.Y, Surface), GetVelocity(), 20, Seconds);
	}
	PoseEye(Seconds);
	Reach();
	const bool bUnder = IsUnderwater();
	if (bUnder != bWasUnder && bSwims) OnSplash.Broadcast(Eye->GetComponentLocation(), .12f);
	bWasUnder = bUnder;
}

void AAlVisitor::Walk(float Seconds)
{
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->BrakingFrictionFactor = 2;
	if (bSeated && (Wish.SizeSquared() > .01 || bRise)) bSeated = false;
	const bool bDown = bLow || bSeated;
	if (bDown && !bIsCrouched) Crouch();
	else if (!bDown && bIsCrouched) UnCrouch();
	const float Size = float(Wish.Size()), Ahead = Size > 0 ? float(Wish.Y) / Size : 0;
	const float Quick = 475 * (.745f + .255f * FMath::Max(0.f, Ahead) + .102f * FMath::Min(0.f, Ahead));
	// Water up to the thighs makes every step heavy.
	const float Drag = 1 - .62f * Ease(WaterDepth - .22f);
	M->MaxWalkSpeed = (bRun ? Quick : 148) * Drag;
	M->MaxWalkSpeedCrouched = 78 * Drag;
	if (Size > 0 && !bSeated)
	{
		const FRotationMatrix Axes(FRotator(0, GetControlRotation().Yaw, 0));
		AddMovementInput(Axes.GetScaledAxis(EAxis::X) * Wish.Y + Axes.GetScaledAxis(EAxis::Y) * Wish.X);
	}
	const bool bGround = M->IsMovingOnGround();
	if (!bGround)
	{
		AirTime += Seconds;
		LandForce = FMath::Clamp(float(-GetVelocity().Z) / 420, 0.f, 1.6f);
	}
	else if (AirTime > 0)
	{
		if (AirTime > .16f)
		{
			LandAge = 0;
			StepDown();
		}
		AirTime = 0;
	}

	const float Pace = float(GetVelocity().Size2D()) / 100;
	Follow(Speed, Pace, 14, Seconds);
	Follow(Low, bIsCrouched ? 1 : 0, 10, Seconds);
	const float Work = FMath::Min(1.f, .27f * Pace);
	Follow(Effort, Work, Work > Effort ? .44f : .135f, Seconds);
	HeelAge += Seconds;
	if (!bGround) return;
	const int32 Before = FMath::FloorToInt(Stride);
	Stride += Pace * Seconds / ((.48f + .17f * Pace) * (1 - .14f * Low));
	if (FMath::FloorToInt(Stride) != Before) StepDown();
}

void AAlVisitor::StepDown()
{
	HeelAge = 0;
	const float Side = FMath::FloorToInt(Stride) & 1 ? 10.4f : -10.4f;
	const FVector At = GetActorLocation() + GetActorRightVector() * Side - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	OnStep.Broadcast(At, FMath::Max(Speed, LandAge < .05f ? 3.f : 0.f), WaterDepth);
	if (WaterDepth > .01f && Pool) const_cast<AAlPool*>(Pool.Get())->Disturb(At, FMath::Clamp(.25f + Speed * .16f, .25f, .9f));
}

void AAlVisitor::Swim(float Seconds)
{
	UCharacterMovementComponent* M = GetCharacterMovement();
	const FVector At = GetActorLocation();
	const double Surface = Pool ? Pool->HeightAt(At) : At.Z;
	FHitResult Floor;
	const FCollisionQueryParams Q(NAME_None, false, this);
	const bool bFloor = GetWorld()->LineTraceSingleByChannel(Floor, At, At - FVector(0, 0, 160), ECC_Pawn, Q);
	if (!Pool || !Pool->Holds(At, -20) || (bFloor && Surface - Floor.ImpactPoint.Z < 112 && At.Z - Floor.ImpactPoint.Z < Half + 20))
	{
		bSwims = false;
		M->SetMovementMode(MOVE_Falling);
		return;
	}
	const FRotator View = GetControlRotation();
	const bool bUnder = Eye->GetComponentLocation().Z < Surface - 8;
	const float Size = float(Wish.Size());
	// Under water one swims where one looks; on the surface, along it.
	const FVector Ahead = bUnder || FRotator::NormalizeAxis(View.Pitch) < -38 ? View.Vector() : FRotator(0, View.Yaw, 0).Vector();
	const FVector Way = Ahead * Wish.Y + FRotationMatrix(FRotator(0, View.Yaw, 0)).GetScaledAxis(EAxis::Y) * Wish.X;
	const float Was = FMath::Frac(Stroke);
	Stroke += Seconds * (Size > 0 ? (bRun ? .82f : .58f) : .18f);
	const float C = FMath::Frac(Stroke), Drive = Ease(C / .3f) * (1 - Ease((C - .5f) / .5f));
	if (C < Was && Size > 0)
	{
		if (!bUnder) const_cast<AAlPool*>(Pool.Get())->Disturb(At + Ahead * 45, .6f);
		OnSplash.Broadcast(At, bUnder ? .05f : .2f);
	}
	const float Pace = (bRun ? 181 : 119) * (.62f + .7f * Drive);
	const double Rest = Surface + Afloat - (EyeHeight - Half), Short = Rest - At.Z;
	float Up;
	if (bLow) Up = -158;
	else if (bRise) Up = FMath::Min(228.f, float(Short) * 5);
	else if (bUnder && Size > 0) Up = float(Way.Z) * Pace + 9;
	else if (bUnder && Short > 45) Up = 26; // the breath in the lungs brings one up slowly
	else if (Size > 0 && Way.Z < -.3) Up = float(Way.Z) * Pace;
	else Up = FMath::Clamp(float(Short) * 4.4f, -90.f, 120.f);
	if (Short < 0 && Up > 0) Up = float(Short) * 4.4f;
	Follow(Sink, Up, 3.2f, Seconds);
	FVector V = GetVelocity();
	V.X += (Way.X * Pace - V.X) * (1 - FMath::Exp(-2.6 * Seconds));
	V.Y += (Way.Y * Pace - V.Y) * (1 - FMath::Exp(-2.6 * Seconds));
	V.Z = Sink;
	if (Pool->bWaves)
	{
		// The breaker carries a swimmer along.
		const FAlBreaker B = FAlBreaker::At(GetWorld()->GetTimeSeconds());
		const double D = (At.Y - Pool->Plan.Max.Y) / 100 + .6 - B.Crest;
		if (FMath::Abs(D) < 2.2) V.Y += B.Direction * B.Height * 620 * Seconds;
	}
	// The water's resistance is in the numbers above: no braking on top of it.
	M->BrakingFrictionFactor = 0;
	M->BrakingDecelerationFlying = 0;
	M->Velocity = V;
	M->MaxFlySpeed = 400;
	Speed = float(V.Size2D()) / 100;
	Follow(Effort, Size > 0 ? (bRun ? .8f : .45f) : .15f, .35f, Seconds);
	Follow(Low, 0, 8, Seconds);
}

/** Up over an edge: out of a pool, onto a ledge. */
bool AAlVisitor::TryVault()
{
	const FVector At = GetActorLocation(), Ahead = FRotator(0, GetControlRotation().Yaw, 0).Vector();
	const double Base = bSwims && Pool ? Pool->HeightAt(At) : At.Z - Half;
	const FCollisionQueryParams Q(NAME_None, false, this);
	for (const double Far : { 48., 66., 88. })
	{
		FHitResult Top;
		const FVector Over = FVector(At.X, At.Y, Base + 128) + Ahead * Far;
		if (!GetWorld()->LineTraceSingleByChannel(Top, Over, Over - FVector(0, 0, 130), ECC_Pawn, Q) || Top.bStartPenetrating) continue;
		const double Rise = Top.ImpactPoint.Z - Base;
		if (Top.ImpactNormal.Z < .75 || Rise > 109 || Rise < (bSwims ? -4 : 48)) continue;
		const FVector Goal = Top.ImpactPoint + Ahead * 16 + FVector(0, 0, Half + 3);
		if (GetWorld()->OverlapBlockingTestByChannel(Goal, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, Half - 2), Q)) continue;
		if (bSwims) OnSplash.Broadcast(At, .35f);
		StartClimb(Goal, 1.02f);
		return true;
	}
	return false;
}

void AAlVisitor::StartClimb(const FVector& Goal, float Seconds)
{
	From = GetActorLocation();
	To = Goal;
	ClimbTime = 0;
	ClimbFor = Seconds;
	bLadder = bSwims = false;
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->SetMovementMode(MOVE_None);
}

bool AAlVisitor::TryLadder()
{
	const FVector At = GetActorLocation();
	for (const auto& L : Ladders)
	{
		if (FVector::Dist2D(At, L.Rim) > 130 || FMath::Abs(At.Z - L.Rim.Z) > 420) continue;
		const bool bDown = !bSwims && At.Z > L.Rim.Z - 20;
		StartClimb(bDown ? L.Rim - L.Out * 48 - FVector(0, 0, 60) : L.Rim + L.Out * 52 + FVector(0, 0, Half + 3), bDown ? 1.55f : 1.87f);
		bLadder = true;
		bLadderDown = bDown;
		return true;
	}
	return false;
}

void AAlVisitor::Climb(float Seconds)
{
	ClimbTime += Seconds;
	const float T = FMath::Clamp(ClimbTime / ClimbFor, 0.f, 1.f);
	// First up, then over; a ladder is climbed in four pulls.
	float Up = Ease(T * 1.34f), Over = Ease((T - .42f) / .58f);
	if (bLadder)
	{
		const float Rungs = 4, P = FMath::Min(1.f, T / .86f) * Rungs;
		Up = bLadderDown ? Ease((T - .25f) / .75f) : FMath::Clamp((FMath::FloorToFloat(P) + Ease(FMath::Frac(P))) / Rungs, 0.f, 1.f);
		Over = bLadderDown ? Ease(T / .4f) : Ease((T - .74f) / .26f);
		const int32 Before = FMath::FloorToInt(Stride);
		Stride += Seconds * Rungs / ClimbFor;
		if (FMath::FloorToInt(Stride) != Before) OnStep.Broadcast(GetActorLocation() - FVector(0, 0, Half), 1.2f, -1); // -1: on steel
	}
	SetActorLocation(FVector(FMath::Lerp(From.X, To.X, double(Over)), FMath::Lerp(From.Y, To.Y, double(Over)), FMath::Lerp(From.Z, To.Z, double(Up))), false, nullptr, ETeleportType::TeleportPhysics);
	Follow(Effort, .9f, .8f, Seconds);
	Speed = 0;
	if (T < 1) return;
	ClimbTime = -1;
	bLadder = false;
	LandAge = 0;
	LandForce = .25f;
	AirTime = 0;
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
}

/** The web version's head: it sways and dips with the steps, breathes, leans into turns, and sinks on landing. */
void AAlVisitor::PoseEye(float Seconds)
{
	const FRotator View = GetControlRotation();
	const float Pitch = FMath::DegreesToRadians(float(FRotator::NormalizeAxis(View.Pitch))), Time = GetWorld()->GetTimeSeconds(), Z = Motion;
	const float HalfNow = GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), Feet = float(GetActorLocation().Z) - HalfNow;
	if (bSwims || ClimbTime >= 0 || AirTime > 0) LensFloor = Feet;
	else Follow(LensFloor, Feet, 23, Seconds);
	LandAge += Seconds;
	Breath += Seconds * (1.39f + 1.07f * Effort);
	const FVector V = GetVelocity() / 100;
	const float Ahead = float(FVector::DotProduct(V, GetActorForwardVector())), Aside = float(FVector::DotProduct(V, GetActorRightVector()));
	Follow(Weight, Ahead, 8, Seconds);
	Follow(Nod, FMath::Clamp((Weight - Ahead) * .014f, -.024f, .024f), 12, Seconds);
	const float Turn = Seconds > 0 ? -FMath::DegreesToRadians(float(FRotator::NormalizeAxis(View.Yaw - LastYaw))) / Seconds : 0;
	LastYaw = float(View.Yaw);
	Follow(Roll, FMath::Clamp(.006f * Turn - .009f * Aside, -.028f, .028f), 9.5f, Seconds);

	const float Run = Ease((Speed - 2.1f) / 2), D = Stride * PI, O = 1 + .062f * FMath::Sin(.77f * Stride + 1) + .037f * FMath::Sin(2.03f * Stride);
	const bool bStands = !bSwims && ClimbTime < 0 && AirTime <= 0;
	const float T = bStands ? Z * O * FMath::Min(1.f, Speed * 1.6f) * FMath::Min(1.62f, .49f + .34f * Speed - .2f * Run) * (1 - .45f * Low) : 0;
	const float Heel = FMath::Sin(HeelAge * 45) * FMath::Exp(-HeelAge * 19);
	const float Lateral = T * ((.021f - .005f * Run) * FMath::Sin(D + .36f) + .0027f * FMath::Sin(3 * D));
	const float Lift = T * (-(.021f + .0035f * Run) * FMath::Cos(2 * D - .65f - 1.15f * Run) - (.005f + .002f * Run) * Heel + .003f * FMath::Sin(D) + Run * .004f * FMath::Cos(4 * D - .9f));
	const float I = Breath + .19f * FMath::Sin(.93f * Time), Air = (FMath::Sin(I) + .29f * FMath::Sin(2 * I)) * (1 + .31f * Effort);
	const float Down = Ease((-Pitch - .33f) / .99f), Forward = Z * Low * .047f + Down * (.258f + Z * .016f * Run);
	const float Land = LandForce * FMath::Exp(-10 * LandAge) * FMath::Sin(19 * LandAge), K = Ease(Low);

	const FRotator Yaw(0, View.Yaw, 0);
	FVector At(GetActorLocation().X, GetActorLocation().Y, LensFloor + EyeHeight - LowBy * K + 100 * (Lift + .0048f * Z * Air));
	At += (FRotationMatrix(Yaw).GetScaledAxis(EAxis::Y) * Lateral + Yaw.Vector() * (bThird ? 0 : Forward)) * 100;
	float AddPitch = Z * (Nod + .00145f * Air + .00031f * FMath::Sin(8.7f * Time)) + T * (.0042f * FMath::Sin(2 * D - .21f) - .0052f * Heel + .0016f * FMath::Sin(D));
	const float AddYaw = Z * .0011f * FMath::Sin(1.17f * Time) + T * (.0054f * FMath::Sin(D - .68f) + .0019f * FMath::Sin(2 * D));
	const float AddRoll = Z * (Roll + .0019f * FMath::Sin(1.04f * Time)) + T * (.0118f * FMath::Sin(D - .26f) + .0025f * FMath::Cos(2 * D));
	if (bSwims)
	{
		const float C = FMath::Frac(Stroke) * UE_TWO_PI, Go = FMath::Min(1.f, Speed);
		At.Z += 100 * Z * (.009f * FMath::Sin(Time * 2.7f) + .027f * Go * FMath::Sin(C - .8f));
		AddPitch += Z * .018f * Go * FMath::Sin(C - .5f);
	}
	else if (bStands)
	{
		At.Z -= 13.1f * Z * Land;
		AddPitch -= .092f * Z * Land;
	}
	const FRotator Facing(FRotator::NormalizeAxis(View.Pitch) + FMath::RadiansToDegrees(AddPitch), View.Yaw - FMath::RadiansToDegrees(AddYaw), -FMath::RadiansToDegrees(AddRoll));
	const FRotationMatrix Axes(Facing);
	const FVector X = Axes.GetScaledAxis(EAxis::X), Y = Axes.GetScaledAxis(EAxis::Y), Up = Axes.GetScaledAxis(EAxis::Z);
	const FVector Hand = bThird ? GetActorLocation() + FVector(0, 0, 30) + GetActorForwardVector() * 34 + GetActorRightVector() * 20 : At + Y * 13.9 - Up * 16.8 + X * 9.6;

	if (bThird)
	{
		// Over the shoulder: as far back as the walls allow.
		const FVector Off = X * -235 + Y * 38 + FVector(0, 0, 8);
		FHitResult Hit;
		const FCollisionQueryParams Q(NAME_None, false, this);
		const float Room = GetWorld()->SweepSingleByChannel(Hit, At, At + Off, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(13), Q) ? Hit.Time : 1;
		Behind = Room < Behind ? Room : FMath::FInterpTo(Behind, Room, Seconds, 6.f);
		At += Off * Behind;
	}
	else Behind = 0;
	Eye->SetWorldLocationAndRotation(At, Facing);
	if (const APlayerController* Player = GetController<APlayerController>())
	{
		// The setting is the angle from top to bottom, as in the web version.
		int32 W = 16, H = 9;
		Player->GetViewportSize(W, H);
		Eye->SetFieldOfView(FMath::RadiansToDegrees(2 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(FieldOfView / 2)) * W / FMath::Max(1, H))));
	}
	const bool bHeadSeen = Behind > .25f;
	if (Body && bHeadSeen != bHeadShown)
	{
		bHeadShown = bHeadSeen;
		TArray<UPrimitiveComponent*> Parts;
		Body->GetComponents(Parts);
		for (UPrimitiveComponent* Part : Parts) if (IsHead(Part)) Part->SetOwnerNoSee(!bHeadSeen);
	}

	// The torch hangs a little behind the eyes' own turning.
	const FVector Wanted = (X + Y * (.008f + .013f * FMath::Cos(Time * 2.1f) * Z) + Up * (-.027f + .009f * FMath::Sin(Time * 2.93f) * Z)).GetSafeNormal();
	TorchAim = (TorchAim + (Wanted - TorchAim) * (1 - FMath::Exp(-14 * Seconds))).GetSafeNormal(1e-4, Wanted);
	TorchAge += Seconds;
	if (Torch->IsVisible() != bTorch) Torch->SetVisibility(bTorch);
	Torch->SetIndirectLightingIntensity(bBounce ? 1 : 0); // Lumen carries the bounce
	Torch->SetWorldLocationAndRotation(Hand, TorchAim.Rotation());
	Torch->SetIntensity(39.7f * (1 + .11f * FMath::Exp(-TorchAge * 19)));

	if (!Skin) return;
	// The body stands a little behind the eyes, so that looking down shows it whole.
	GetMesh()->SetRelativeLocation(FVector(bThird ? 0 : -15, 0, -HalfNow));
	if (UAlGait* Gait = Cast<UAlGait>(Skin->GetAnimInstance()))
	{
		FAlGaitState& S = Gait->State;
		const FVector2f Going(FVector2D(GetActorRotation().UnrotateVector(GetVelocity())));
		// The steps turn within a fifth of a second, not at once, when a rail or a wall turns the visitor aside.
		Follow(S.Velocity.X, Going.X, 11, Seconds);
		Follow(S.Velocity.Y, Going.Y, 11, Seconds);
		S.Crouch = K;
		S.Stride = Stride;
		S.Time = Time;
		S.Stroke = Stroke;
		S.Look = FMath::RadiansToDegrees(Pitch);
		Follow(S.Swim, bSwims ? 1 : 0, 5, Seconds);
		Follow(S.Air, AirTime > .12f && !bSwims ? 1 : 0, 8, Seconds);
		Follow(S.Climb, ClimbTime >= 0 ? 1 : 0, 9, Seconds);
		Follow(S.Reach, Held || bTorch ? 1 : 0, 8, Seconds);
	}
}

void AAlVisitor::Sit(const AAlUse* Seat)
{
	if (bSwims) return;
	// Up to the seat, as far as it lets one come, then down.
	const FVector At = GetActorLocation(), Goal(Seat->GetActorLocation().X, Seat->GetActorLocation().Y, At.Z);
	const FVector Way = Goal - At;
	if (Way.Size2D() > 30) SetActorLocation(At + Way.GetSafeNormal2D() * (Way.Size2D() - 30), true);
	GetCharacterMovement()->StopMovementImmediately();
	bSeated = true;
}

/** Looks for what the hand could take or work. */
void AAlVisitor::Reach()
{
	const FVector At = Eye->GetComponentLocation(), Ahead = GetControlRotation().Vector();
	InReach = nullptr;
	Offered = FText::GetEmpty();
	if (bSeated)
	{
		Offered = NSLOCTEXT("Afterlight", "Stand", "E or a step to stand up");
		return;
	}
	if (Held)
	{
		UStaticMeshComponent* M = Held->Body;
		const FVector Goal = GetActorLocation() + FVector(0, 0, 52) + Ahead * (52 + FMath::Min(110., M->Bounds.SphereRadius)), Away = Goal - M->Bounds.Origin;
		if (Away.Size() > 260)
		{
			Drop(FVector::ZeroVector);
			return;
		}
		M->SetPhysicsLinearVelocity((Away * 11).GetClampedToMaxSize(700) + GetVelocity() * .8);
		M->SetPhysicsAngularVelocityInDegrees(M->GetPhysicsAngularVelocityInDegrees() * .9);
		Offered = NSLOCTEXT("Afterlight", "Throw", "Click to throw · E to put down");
		return;
	}
	if (Usable.IsEmpty())
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			const AAlMover* Mover = Cast<AAlMover>(*It);
			if (Cast<AAlUse>(*It) || (Mover && (Mover->Kind == EAlMover::Toy || Mover->Kind == EAlMover::Curtain))) Usable.Add(*It);
		}
	// Whatever is near and in view is offered: the nearest, the most ahead, and not behind a wall.
	const FVector Hand = bThird ? GetActorLocation() + FVector(0, 0, 60) : At;
	struct FNear { AActor* Thing; FVector Point; float Score; };
	TArray<FNear, TInlineAllocator<16>> Near;
	for (const TWeakObjectPtr<AActor>& Weak : Usable)
	{
		AActor* Thing = Weak.Get();
		if (!Thing || Thing->IsHidden()) continue;
		const AAlMover* Mover = Cast<AAlMover>(Thing);
		const UPrimitiveComponent* Shape = Mover ? static_cast<const UPrimitiveComponent*>(Mover->Body) : static_cast<const UPrimitiveComponent*>(CastChecked<AAlUse>(Thing)->Touch);
		if (!Shape) continue;
		const FVector Point = Shape->Bounds.GetBox().GetClosestPointTo(Hand);
		const FVector Way = Point - Hand;
		const float Far = float(Way.Size());
		if (Far > 230) continue;
		const float Facing = Far < 30 ? 1.f : float(FVector::DotProduct(Way / Far, Ahead));
		if (Facing < .35f) continue;
		Near.Add({ Thing, Point, Far * (1.8f - Facing) });
	}
	Near.Sort([](const FNear& A, const FNear& B) { return A.Score < B.Score; });
	FCollisionQueryParams Q(NAME_None, false, this);
	if (Body) Q.AddIgnoredActor(Body);
	for (int32 I = 0; I < FMath::Min(Near.Num(), 4); ++I)
	{
		FCollisionQueryParams Line = Q;
		Line.AddIgnoredActor(Near[I].Thing);
		if (GetWorld()->LineTraceTestByChannel(Hand, Near[I].Point, ECC_Visibility, Line)) continue;
		InReach = Near[I].Thing;
		if (const AAlUse* Thing = Cast<AAlUse>(InReach)) Offered = Thing->Offer();
		else Offered = CastChecked<AAlMover>(InReach)->Kind == EAlMover::Toy ? NSLOCTEXT("Afterlight", "Take", "E to take · Click to push") : NSLOCTEXT("Afterlight", "Curtain", "E to turn the water");
		return;
	}
	for (const auto& L : Ladders)
		if (FVector::Dist2D(GetActorLocation(), L.Rim) < 130 && FMath::Abs(GetActorLocation().Z - L.Rim.Z) < 420) Offered = NSLOCTEXT("Afterlight", "Ladder", "E for the ladder");
}

void AAlVisitor::Use()
{
	if (ClimbTime >= 0) return;
	if (bSeated) bSeated = false;
	else if (Held) Drop(FVector::ZeroVector);
	else if (AAlUse* Thing = Cast<AAlUse>(InReach))
	{
		if (Thing->Kind == EAlUse::Seat) Sit(Thing);
		Thing->Use(Eye->GetComponentLocation());
	}
	else if (AAlMover* Mover = Cast<AAlMover>(InReach))
	{
		if (Mover->Kind == EAlMover::Toy) Grab(Mover);
		else Mover->Touch(FVector::ZeroVector, 1);
	}
	else TryLadder();
}

void AAlVisitor::ThrowOrPush()
{
	const FVector Ahead = GetControlRotation().Vector();
	if (Held) Drop(Ahead * 560 + FVector(0, 0, 120));
	else if (AAlMover* Mover = Cast<AAlMover>(InReach)) Mover->Touch((Ahead + FVector(0, 0, .15)).GetSafeNormal(), 260);
}

void AAlVisitor::Grab(AAlMover* What)
{
	Held = What;
	What->Hold(true);
	MoveIgnoreActorAdd(What);
	What->Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
}

void AAlVisitor::Drop(const FVector& Push)
{
	if (!Held) return;
	Held->Hold(false);
	MoveIgnoreActorRemove(Held);
	Held->Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	if (!Push.IsZero()) Held->Body->SetPhysicsLinearVelocity(Push + GetVelocity());
	Held = nullptr;
}
