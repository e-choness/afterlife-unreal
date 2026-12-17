#include "AlGait.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "TwoBoneIK.h"
#include "Misc/Paths.h"

/** The clips run on for several strides. Finds the one that closes best upon itself, by how far the left foot is ahead. */
static UAlGait::FPair FindPair(const UAnimSequence* Clip, const FVector& Way)
{
	UAlGait::FPair Out;
	if (!Clip || !Clip->GetSkeleton()) return Out;
	const float Length = Clip->GetPlayLength();
	Out.For = Length;
	const FReferenceSkeleton& Bones = Clip->GetSkeleton()->GetReferenceSkeleton();
	auto Feet = [&](float Time)
	{
		// Each foot from the pelvis, in the body's own space.
		TPair<FVector, FVector> Found;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			FTransform Sum = FTransform::Identity;
			for (int32 B = Bones.FindBoneIndex(Side ? TEXT("foot_r") : TEXT("foot_l")); B != INDEX_NONE && Bones.GetBoneName(B) != TEXT("root"); B = Bones.GetParentIndex(B))
			{
				FTransform T;
				Clip->GetBoneTransform(T, FSkeletonPoseBoneIndex(B), FAnimExtractContext(double(Time)), false);
				Sum = Bones.GetBoneName(B) == TEXT("pelvis") ? FTransform(Sum.GetRotation() * 1., T.GetRotation().RotateVector(Sum.GetTranslation())) : Sum * T;
			}
			(Side ? Found.Value : Found.Key) = Sum.GetTranslation();
		}
		return Found;
	};
	constexpr float Step = 1 / 60.f;
	TArray<double> Lead;
	for (float T = 0; T <= Length; T += Step) Lead.Add(FVector::DotProduct(Feet(T).Key, Way));
	const double Top = FMath::Max(Lead), Low = FMath::Min(Lead);
	TArray<float> Lands;
	for (int32 I = 1; I + 1 < Lead.Num(); ++I)
		if (Lead[I] > Lead[I - 1] && Lead[I] >= Lead[I + 1] && Lead[I] > FMath::Lerp(Low, Top, .75) && (Lands.IsEmpty() || I * Step - Lands.Last() > .3f)) Lands.Add(I * Step);
	double Best = DBL_MAX;
	for (int32 I = 0; I + 1 < Lands.Num(); ++I)
	{
		const auto A = Feet(Lands[I]), B = Feet(Lands[I + 1]);
		const double Gap = FVector::Dist(A.Key, B.Key) + FVector::Dist(A.Value, B.Value);
		if (Gap >= Best) continue;
		Best = Gap;
		Out.From = Lands[I];
		Out.For = Lands[I + 1] - Lands[I];
	}
	// A clip of a single stride lands once: it runs round.
	if (Lands.Num() == 1) Out.From = Lands[0];
	UE_LOG(LogTemp, Display, TEXT("LogAfterlight: %s, %.2f s: left foot lands %d times, one stride from %.2f for %.2f, gap %.1f cm"), *Clip->GetName(), Length, Lands.Num(), Out.From, Out.For, Lands.Num() > 1 ? Best : 0);
	return Out;
}

void UAlGait::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	// Not in the constructor: this module starts before Unreal can load animations.
	auto Find = [](const FString& Path) { return LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/%s.%s"), *Path, *FPaths::GetCleanFilename(Path))); };
	Idle = Find(TEXT("MM_Idle"));
	Fall = Find(TEXT("Jump/MM_Fall_Loop"));
	const TCHAR* Ways[] = { TEXT("Fwd"), TEXT("Bwd"), TEXT("Left"), TEXT("Right") };
	for (int32 I = 0; I < 4; ++I)
	{
		Walk[I] = Find(FString::Printf(TEXT("Walk/MF_Unarmed_Walk_%s"), Ways[I]));
		Jog[I] = Find(FString::Printf(TEXT("Jog/MF_Unarmed_Jog_%s"), Ways[I]));
		const FVector Way = I == 0 ? FVector::YAxisVector : I == 1 ? -FVector::YAxisVector : I == 2 ? FVector::XAxisVector : -FVector::XAxisVector;
		WalkPair[I] = FindPair(Walk[I], Way);
		JogPair[I] = FindPair(Jog[I], Way);
	}
}

void FAlGaitProxy::PreUpdate(UAnimInstance* Instance, float Seconds)
{
	FAnimInstanceProxy::PreUpdate(Instance, Seconds);
	Set = CastChecked<UAlGait>(Instance);
	S = Set->State;
}

namespace
{
void Sample(const UAnimSequence* Clip, double Time, FPoseContext& Out)
{
	if (!Clip) { Out.ResetToRefPose(); return; }
	const double Length = FMath::Max(.01, double(Clip->GetPlayLength()));
	FAnimationPoseData Data(Out);
	FAnimExtractContext Context(FMath::Fmod(Time, Length), true); // takes the travel out of the root
	Context.bLooping = true;
	Clip->GetAnimationPose(Data, Context);
}
/** Mixes Clip into Out: Amount 0 keeps Out, 1 takes the clip. */
void Mix(const UAnimSequence* Clip, double Time, float Amount, FPoseContext& Out)
{
	if (Amount <= .005f) return;
	FPoseContext Other(Out);
	Sample(Clip, Time, Other);
	if (Amount >= .995f) { Out = Other; return; }
	FPoseContext Was(Out);
	Was = Out;
	const FAnimationPoseData A(Was), B(Other);
	FAnimationPoseData To(Out);
	FAnimationRuntime::BlendTwoPosesTogether(A, B, 1 - Amount, To);
}
}

bool FAlGaitProxy::Evaluate(FPoseContext& Out)
{
	if (!Set) { Out.ResetToRefPose(); return true; }
	Sample(Set->Idle, S.Time, Out);

	// Two steps to a cycle, so the feet land when the footsteps sound.
	const float Speed = S.Velocity.Size(), Phase = FMath::Frac(S.Stride * .5f);
	if (Speed > 1)
	{
		const float Run = FMath::SmoothStep(190.f, 330.f, Speed), Go = FMath::Clamp(Speed / 90, 0.f, 1.f);
		const FVector2f D = S.Velocity / Speed;
		const float Ways[4] = { FMath::Max(0.f, D.X), FMath::Max(0.f, -D.X), FMath::Max(0.f, -D.Y), FMath::Max(0.f, D.Y) };
		float Sum = 0;
		FPoseContext Moving(Out);
		for (int32 I = 0; I < 4; ++I)
		{
			const float W = Ways[I] * Ways[I];
			if (W < .01f) continue;
			Sum += W;
			const float Share = W / Sum;
			if (Run < .995f) Mix(Set->Walk[I], Set->WalkPair[I].From + Phase * Set->WalkPair[I].For, Share, Moving);
			if (Run > .005f) Mix(Set->Jog[I], Set->JogPair[I].From + Phase * Set->JogPair[I].For, Share * Run, Moving);
		}
		FPoseContext Was(Out);
		Was = Out;
		const FAnimationPoseData A(Was), B(Moving);
		FAnimationPoseData To(Out);
		FAnimationRuntime::BlendTwoPosesTogether(A, B, 1 - Go, To);
	}
	Mix(Set->Fall, S.Time, S.Air * (1 - S.Swim), Out);

	// The rest is bent by hand, in the body's own space: x is to its left, y ahead, z up, as the skeleton is built.
	const FBoneContainer& Bones = Out.Pose.GetBoneContainer();
	auto Index = [&](const TCHAR* Name)
	{
		const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(Name);
		return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
	};
	FCSPose<FCompactPose> Space;
	Space.InitPose(Out.Pose);
	auto Turned = [&](const TCHAR* Name, const FVector& Axis, float Degrees, const FVector& Shift = FVector::ZeroVector)
	{
		const FCompactPoseBoneIndex B = Index(Name);
		if (B == INDEX_NONE || (FMath::Abs(Degrees) < .01f && Shift.IsNearlyZero())) return;
		FTransform T = Space.GetComponentSpaceTransform(B);
		T.SetRotation(FQuat(Axis, FMath::DegreesToRadians(Degrees)) * T.GetRotation());
		T.AddToTranslation(Shift);
		Space.SetComponentSpaceTransform(B, T);
	};
	auto Leg = [&](const TCHAR* Thigh, const TCHAR* Calf, const TCHAR* Foot, const FTransform& Goal, const FVector& Knee)
	{
		const FCompactPoseBoneIndex A = Index(Thigh), B = Index(Calf), C = Index(Foot);
		if (A == INDEX_NONE || B == INDEX_NONE || C == INDEX_NONE) return;
		FTransform Ta = Space.GetComponentSpaceTransform(A), Tb = Space.GetComponentSpaceTransform(B), Tc = Space.GetComponentSpaceTransform(C);
		AnimationCore::SolveTwoBoneIK(Ta, Tb, Tc, Tb.GetLocation() + Knee * 60, Goal.GetLocation(), false, 1, 1);
		Tc.SetRotation(Goal.GetRotation());
		Space.SetComponentSpaceTransform(A, Ta);
		Space.SetComponentSpaceTransform(B, Tb);
		Space.SetComponentSpaceTransform(C, Tc);
	};
	const FVector Side = FVector::XAxisVector, Ahead = FVector::YAxisVector, Up = FVector::ZAxisVector;

	const float Crouch = S.Crouch * (1 - S.Swim);
	if (Crouch > .01f)
	{
		const FCompactPoseBoneIndex Fl = Index(TEXT("foot_l")), Fr = Index(TEXT("foot_r"));
		if (Fl != INDEX_NONE && Fr != INDEX_NONE)
		{
			const FTransform L = Space.GetComponentSpaceTransform(Fl), R = Space.GetComponentSpaceTransform(Fr);
			Turned(TEXT("pelvis"), Side, -12 * Crouch, FVector(0, -14, -50) * Crouch);
			Leg(TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), L, Ahead + Side * .25);
			Leg(TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), R, Ahead - Side * .25);
			Turned(TEXT("spine_01"), Side, -20 * Crouch);
			Turned(TEXT("neck_01"), Side, 26 * Crouch);
		}
	}
	if (S.Swim > .01f)
	{
		// Breaststroke: pull, recover, glide. Standing water when not under way.
		const float W = S.Swim, Way = FMath::Clamp(Speed / 60, 0.f, 1.f), C = FMath::Frac(S.Stroke), Pull = FMath::SmoothStep(0.f, .35f, C) * (1 - FMath::SmoothStep(.55f, .95f, C));
		const float Tread = FMath::Sin(S.Time * 2.6f) * (1 - Way), Kick = FMath::SmoothStep(.35f, .62f, C) * (1 - FMath::SmoothStep(.66f, .82f, C)) * Way;
		Turned(TEXT("pelvis"), Side, -(22 + 56 * Way) * W, FVector(0, 0, 18 * Way) * W);
		Turned(TEXT("neck_01"), Side, (10 + 32 * Way) * W);
		for (const float Hand : { 1.f, -1.f }) // 1 is the left
		{
			const bool bLeft = Hand > 0;
			const float Sweep = (28 + 92 * (1 - Way) * .4f + 80 * Pull * Way);
			Turned(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"), Side, (-(118 * Way + 34 * (1 - Way)) + 46 * Pull * Way + 8 * Tread) * W);
			Turned(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"), Ahead, Hand * -Sweep * .42f * W);
			Turned(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"), Up, Hand * (18 + 48 * Pull * Way + 22 * (1 - Way) * (1 + Tread)) * W);
			Turned(bLeft ? TEXT("thigh_l") : TEXT("thigh_r"), Side, (-62 * Kick - (24 + 14 * Tread * Hand) * (1 - Way)) * W);
			Turned(bLeft ? TEXT("thigh_l") : TEXT("thigh_r"), Ahead, Hand * 26 * Kick * W);
			Turned(bLeft ? TEXT("calf_l") : TEXT("calf_r"), Side, (95 * Kick + (34 - 16 * Tread * Hand) * (1 - Way)) * W);
			Turned(bLeft ? TEXT("foot_l") : TEXT("foot_r"), Side, 34 * Way * W);
		}
	}
	if (S.Climb > .01f)
		for (const float Hand : { 1.f, -1.f })
		{
			const bool bLeft = Hand > 0;
			const float Step = .5f + .5f * FMath::Sin(S.Stride * PI + (bLeft ? 0 : PI));
			Turned(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"), Side, -(75 + 45 * Step) * S.Climb);
			Turned(bLeft ? TEXT("thigh_l") : TEXT("thigh_r"), Side, -(18 + 52 * (1 - Step)) * S.Climb);
			Turned(bLeft ? TEXT("calf_l") : TEXT("calf_r"), Side, (24 + 60 * (1 - Step)) * S.Climb);
		}
	if (S.Reach > .01f) Turned(TEXT("upperarm_r"), Side, -62 * S.Reach);
	// Looking up and down goes through the spine and the neck.
	const float Look = S.Look * (1 - .5f * S.Swim);
	Turned(TEXT("spine_03"), Side, Look * .22f);
	Turned(TEXT("neck_01"), Side, Look * .26f);
	Turned(TEXT("head"), Side, Look * .3f);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Space), Out.Pose);
	return true;
}
