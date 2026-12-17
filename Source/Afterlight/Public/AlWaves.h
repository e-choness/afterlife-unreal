#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "AlWaves.generated.h"

class AAlPool;
class UTextureRenderTarget2D;
struct FAlWavesGPU;

/**
 * NVIDIA WaveWorks' local waves (Source/ThirdParty/WaveWorks), run on the GPU through Unreal's render graph for the pool
 * the visitor is at. What swims, floats, falls or rains on it pushes the water; the waves run out, fold into foam and
 * die in the gutters along the walls. The water's material draws them; what floats reads their height back.
 */
UCLASS()
class AFTERLIGHT_API UAlWaves : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override { return Type == EWorldType::Game || Type == EWorldType::PIE; }
	virtual void Deinitialize() override;
	virtual void Tick(float Seconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAlWaves, STATGROUP_Tickables); }

	/** Pushes the water down by Metres (up if negative) over a disc of Radius centimetres around a place on it. */
	void Push(const FVector& At, float Radius, float Metres);
	/** Something falls in or strikes the water: a narrow crater with a lip around it, which runs out as a train of short ripples. */
	void Splash(const FVector& At, float Strength);
	/** What moves through the surface pushes a bow wave ahead and leaves a hollow behind; what rises or sinks lifts or drops the water over it. */
	void Wake(const FVector& At, const FVector& Velocity, float Radius, float Seconds);
	/** The waves' height over a place, in centimetres, as last read back: zero in the other pools. */
	float HeightAt(const AAlPool* Pool, const FVector& At) const;
	const AAlPool* Active() const { return Pool.Get(); }
	/** Which water runs, how finely, and the highest wave read back: for the test runs. */
	FString Describe() const;

private:
	void Start(AAlPool* To);
	const AAlPool* Choose(const FVector& Eye) const;
	void Ambient(float Seconds);

	TWeakObjectPtr<AAlPool> Pool;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Ripples;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Slopes;
	int32 Grid = 0;
	/** Centre and side of the square of water simulated, in metres. */
	FVector2D Centre = FVector2D::ZeroVector;
	float Side = 0;
	/** The pool's water in texels of the grid. */
	FVector4f Water = FVector4f(0);
	bool bClear = false;
	uint32 Generation = 0;
	/** Grid cells pushed since the last step: index in the simulation data, vertical displacement. */
	TMap<uint32, float> Cells;
	TSharedPtr<FAlWavesGPU, ESPMode::ThreadSafe> GPU;
	FRandomStream Random = FRandomStream(1931);
	/** Falling water that lands in the pool (fountains, showers, the curtain): where it lands, and what shows it running. */
	struct FFall { TWeakObjectPtr<UPrimitiveComponent> Piece; FBox2D Foot; float Drops = 0; };
	TArray<FFall> Falls;
	float Inlets = 0;
};
