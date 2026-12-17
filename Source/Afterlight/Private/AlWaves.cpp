#include "AlWaves.h"

#include "AlMover.h"
#include "AlPool.h"
#include "Camera/PlayerCameraManager.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "RHIGPUReadback.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "ShaderParameterStruct.h"
#include "TextureResource.h"

// The passes of WaveWorks' local waves simulation (Source/ThirdParty/WaveWorks/Source/Simulations/LocalWavesSimulation.hpp),
// recorded into Unreal's render graph instead of the library's own dispatch lists. The shaders are the library's, made
// into Unreal shader files by tools/convert/waveworks.js.

namespace
{
constexpr uint32 MipsPerPass = 5;         // kLocalWavesMipsPerPass
constexpr float Damping = .95f;           // kLocalWavesDamping: the waves keep 95% of their height a second
constexpr int32 MaxCells = 4 * 256 * 128; // kMaxLocalWavesQueuedDisturbances

class FAlWaveShader : public FGlobalShader
{
public:
	FAlWaveShader() = default;
	FAlWaveShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer) : FGlobalShader(Initializer) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5); }
};

/** The FFT size a row or column pass is built for: half as many threads in a group. */
class FFFTSize : SHADER_PERMUTATION_SPARSE_INT("MAX_FFT_RESOLUTION", 256, 512, 1024, 2048);

BEGIN_SHADER_PARAMETER_STRUCT(FFFTConstants, )
	SHADER_PARAMETER(uint32, g_simulationGridSize)
	SHADER_PARAMETER(uint32, g_32minusLog2Resolution)
	SHADER_PARAMETER(float, g_simulationWorldspaceSize)
	SHADER_PARAMETER(float, g_dT)
	SHADER_PARAMETER(float, g_damping)
	SHADER_PARAMETER(uint32, pad0)
	SHADER_PARAMETER(float, g_verticalScaler)
	SHADER_PARAMETER(float, g_lateralScaler)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FFoamConstants, )
	SHADER_PARAMETER(uint32, g_simulationGridSize)
	SHADER_PARAMETER(float, g_simulationWorldspaceSize)
	SHADER_PARAMETER(float, g_dT)
	SHADER_PARAMETER(float, g_foamTemporalDissipation)
	SHADER_PARAMETER(float, g_foamSpatialDissipation)
	SHADER_PARAMETER(float, g_foamGenerationThreshold)
	SHADER_PARAMETER(float, g_foamGenerationAmount)
END_SHADER_PARAMETER_STRUCT()

class FClearCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FClearCS);
	SHADER_USE_PARAMETER_STRUCT(FClearCS, FAlWaveShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, g_simulationGridSize)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, g_foamEnergyOutput)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_simulationData)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FClearCS, "/Afterlight/WaveWorks/LocalWaves_Clear.usf", "MainCS", SF_Compute);

class FDisturbCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FDisturbCS);
	SHADER_USE_PARAMETER_STRUCT(FDisturbCS, FAlWaveShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, Count)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, Cells)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_simulationData)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FDisturbCS, "/Afterlight/WaveWorks/AlDisturb.usf", "MainCS", SF_Compute);

class FForwardRowsCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FForwardRowsCS);
	SHADER_USE_PARAMETER_STRUCT(FForwardRowsCS, FAlWaveShader);
	using FPermutationDomain = TShaderPermutationDomain<FFFTSize>;
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FFFTConstants, FFT)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, g_input1)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_output1)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FForwardRowsCS, "/Afterlight/WaveWorks/LocalWaves_ForwardFFTStep1Rows.usf", "MainCS", SF_Compute);

class FForwardColumnsCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FForwardColumnsCS);
	SHADER_USE_PARAMETER_STRUCT(FForwardColumnsCS, FAlWaveShader);
	using FPermutationDomain = TShaderPermutationDomain<FFFTSize>;
	using FParameters = FForwardRowsCS::FParameters;
};
IMPLEMENT_GLOBAL_SHADER(FForwardColumnsCS, "/Afterlight/WaveWorks/LocalWaves_ForwardFFTStep2Columns.usf", "MainCS", SF_Compute);

class FEvolveCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FEvolveCS);
	SHADER_USE_PARAMETER_STRUCT(FEvolveCS, FAlWaveShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FFFTConstants, FFT)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_verticalDisplacementAndVelocityPotentialFS)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_lateralDisplacementsFS)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FEvolveCS, "/Afterlight/WaveWorks/LocalWaves_EvolveInFrequencySpace.usf", "MainCS", SF_Compute);

class FReverseRowsCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FReverseRowsCS);
	SHADER_USE_PARAMETER_STRUCT(FReverseRowsCS, FAlWaveShader);
	using FPermutationDomain = TShaderPermutationDomain<FFFTSize>;
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FFFTConstants, FFT)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, g_input1)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, g_input2)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_output1)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_output2)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FReverseRowsCS, "/Afterlight/WaveWorks/LocalWaves_ReverseFFTStep1Rows.usf", "MainCS", SF_Compute);

class FReverseColumnsCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FReverseColumnsCS);
	SHADER_USE_PARAMETER_STRUCT(FReverseColumnsCS, FAlWaveShader);
	using FPermutationDomain = TShaderPermutationDomain<FFFTSize>;
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FFFTConstants, FFT)
		SHADER_PARAMETER(FVector4f, AlPool)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, g_input1)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, g_input2)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, g_displacementsOutput)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_output1)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, g_output2)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FReverseColumnsCS, "/Afterlight/WaveWorks/LocalWaves_ReverseFFTStep2ColumnsAndWriteDisplacements.usf", "MainCS", SF_Compute);

class FGradientsCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FGradientsCS);
	SHADER_USE_PARAMETER_STRUCT(FGradientsCS, FAlWaveShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FFoamConstants, Foam)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, g_foamEnergyInput)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, g_displacementsInput)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, g_gradientsOutput)
		SHADER_PARAMETER_SAMPLER(SamplerState, g_bilinearSampler)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FGradientsCS, "/Afterlight/WaveWorks/LocalWaves_BlurFoamAndCalculateGradients.usf", "MainCS", SF_Compute);

class FFoamCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FFoamCS);
	SHADER_USE_PARAMETER_STRUCT(FFoamCS, FAlWaveShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FFoamConstants, Foam)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, g_gradientsInput)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, g_foamEnergyOutput)
		SHADER_PARAMETER_SAMPLER(SamplerState, g_bilinearSampler)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FFoamCS, "/Afterlight/WaveWorks/LocalWaves_InjectAndBlurFoam.usf", "MainCS", SF_Compute);

class FMipsCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FMipsCS);
	SHADER_USE_PARAMETER_STRUCT(FMipsCS, FAlWaveShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, g_sourceMipSize)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, g_sourceMip)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, g_targetMip1)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, g_targetMip2)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, g_targetMip3)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, g_targetMip4)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, g_targetMip5)
		SHADER_PARAMETER_SAMPLER(SamplerState, g_bilinearSampler)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FMipsCS, "/Afterlight/WaveWorks/LocalWaves_GenerateMipmaps.usf", "MainCS", SF_Compute);

class FHeightsCS : public FAlWaveShader
{
	DECLARE_GLOBAL_SHADER(FHeightsCS);
	SHADER_USE_PARAMETER_STRUCT(FHeightsCS, FAlWaveShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, Size)
		SHADER_PARAMETER(float, Mip)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, Displacements)
		SHADER_PARAMETER_SAMPLER(SamplerState, Bilinear)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float>, Heights)
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FHeightsCS, "/Afterlight/WaveWorks/AlHeights.usf", "MainCS", SF_Compute);

TAutoConsoleVariable<int32> CVarWaves(TEXT("al.Waves"), 1, TEXT("NVIDIA WaveWorks' local waves in the pool the visitor is at: 0 off, 1 on."));

uint32 Log2(uint32 N) { return FMath::FloorLog2(N); }
uint32 MipCount(uint32 N) { return Log2(N) + 1; }
} // namespace

/** One step of the simulation, as the game thread hands it to the render thread. */
struct FAlWaveStep
{
	uint32 Grid = 0;
	float Side = 0, Seconds = 0;
	bool bClear = false;
	FVector4f Water = FVector4f(0);
	uint32 Generation = 0;
	TArray<FUintVector4> Cells;
	FTextureRenderTargetResource* Ripples = nullptr;
	FTextureRenderTargetResource* Slopes = nullptr;
};

/** What the simulation keeps on the GPU between steps, and the heights read back from it. Lives on the render thread. */
struct FAlWavesGPU
{
	uint32 Grid = 0;
	TRefCountPtr<FRDGPooledBuffer> Data; // vertical displacement and velocity potential, the state of the water
	TRefCountPtr<IPooledRenderTarget> Foam;

	struct FReadback
	{
		TUniquePtr<FRHIGPUBufferReadback> Buffer;
		uint32 Generation = 0, Size = 0, Serial = 0;
		bool bBusy = false;
	};
	FReadback Ring[4];
	uint32 Serial = 0;

	// Read on the game thread.
	mutable FCriticalSection Lock;
	TArray<float> Heights;
	uint32 HeightsSize = 0, HeightsGeneration = 0, HeightsSerial = 0;

	void Collect()
	{
		for (FReadback& R : Ring)
		{
			if (!R.bBusy || !R.Buffer->IsReady()) continue;
			const uint32 Bytes = R.Size * R.Size * sizeof(float);
			const float* From = static_cast<const float*>(R.Buffer->Lock(Bytes));
			{
				FScopeLock Hold(&Lock);
				if (R.Serial > HeightsSerial)
				{
					Heights.SetNumUninitialized(R.Size * R.Size);
					FMemory::Memcpy(Heights.GetData(), From, Bytes);
					HeightsSize = R.Size;
					HeightsGeneration = R.Generation;
					HeightsSerial = R.Serial;
				}
			}
			R.Buffer->Unlock();
			R.bBusy = false;
		}
	}

	void Run(FRHICommandListImmediate& RHICmdList, const FAlWaveStep& S)
	{
		Collect();
		if (!S.Ripples || !S.Slopes || !S.Ripples->GetRenderTargetTexture() || !S.Slopes->GetRenderTargetTexture()) return;
		const uint32 N = S.Grid;
		const bool bNew = Grid != N || !Data || !Foam;
		// Without time passing, a clear or a push, the water stays as it is (as WaveWorks does).
		if (!bNew && !S.bClear && S.Cells.IsEmpty() && S.Seconds <= 0) return;

		FRDGBuilder Graph(RHICmdList);
		FGlobalShaderMap* Shaders = GetGlobalShaderMap(GMaxRHIFeatureLevel);
		FRHISamplerState* Wrap = TStaticSamplerState<SF_Bilinear, AM_Wrap, AM_Wrap, AM_Wrap>::GetRHI();
		FRHISamplerState* Clamp = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		const FRDGBufferDesc Field = FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f), N * N);

		FRDGBufferRef State;
		FRDGTextureRef FoamTexture;
		if (bNew)
		{
			Grid = N;
			State = Graph.CreateBuffer(Field, TEXT("WaveWorks.SimulationData"));
			FoamTexture = Graph.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(N), PF_R16F, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV), TEXT("WaveWorks.FoamEnergy"));
			Data = Graph.ConvertToExternalBuffer(State);
			Foam = Graph.ConvertToExternalTexture(FoamTexture);
		}
		else
		{
			State = Graph.RegisterExternalBuffer(Data);
			FoamTexture = Graph.RegisterExternalTexture(Foam);
		}
		FRDGTextureRef Displacements = Graph.RegisterExternalTexture(CreateRenderTarget(S.Ripples->GetRenderTargetTexture(), TEXT("WaveWorks.Displacements")));
		FRDGTextureRef Gradients = Graph.RegisterExternalTexture(CreateRenderTarget(S.Slopes->GetRenderTargetTexture(), TEXT("WaveWorks.Gradients")));
		const uint32 Groups = FMath::Max(N / 16, 1u);

		if (bNew || S.bClear)
		{
			auto* P = Graph.AllocParameters<FClearCS::FParameters>();
			P->g_simulationGridSize = N;
			P->g_foamEnergyOutput = Graph.CreateUAV(FoamTexture);
			P->g_simulationData = Graph.CreateUAV(State);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Clear"), TShaderMapRef<FClearCS>(Shaders), P, FIntVector(Groups, Groups, 1));
		}

		if (!S.Cells.IsEmpty())
		{
			auto* P = Graph.AllocParameters<FDisturbCS::FParameters>();
			P->Count = S.Cells.Num();
			P->Cells = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("WaveWorks.Disturbances"), sizeof(FUintVector4), S.Cells.Num(), S.Cells.GetData(), S.Cells.Num() * sizeof(FUintVector4)));
			P->g_simulationData = Graph.CreateUAV(State);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Add disturbances"), TShaderMapRef<FDisturbCS>(Shaders), P, FIntVector(FMath::DivideAndRoundUp(S.Cells.Num(), 64), 1, 1));
		}

		FFFTConstants FFT;
		FFT.g_simulationGridSize = N;
		FFT.g_32minusLog2Resolution = 32 - Log2(N);
		FFT.g_simulationWorldspaceSize = S.Side;
		FFT.g_dT = S.Seconds;
		FFT.g_damping = Damping;
		FFT.pad0 = 0;
		FFT.g_verticalScaler = 1;
		FFT.g_lateralScaler = .7f;
		FForwardRowsCS::FPermutationDomain Size;
		Size.Set<FFFTSize>(int32(N));
		const FIntVector Lines(1, N, 1);

		FRDGBufferRef Spectrum = Graph.CreateBuffer(Field, TEXT("WaveWorks.SimulationDataFS"));
		FRDGBufferRef LateralSpectrum = Graph.CreateBuffer(Field, TEXT("WaveWorks.LateralDisplacementsFS"));
		FRDGBufferRef Lateral = Graph.CreateBuffer(Field, TEXT("WaveWorks.LateralDisplacements"));
		FRDGBufferRef Half1 = Graph.CreateBuffer(Field, TEXT("WaveWorks.FFTIntermediate1"));
		FRDGBufferRef Half2 = Graph.CreateBuffer(Field, TEXT("WaveWorks.FFTIntermediate2"));
		{
			auto* P = Graph.AllocParameters<FForwardRowsCS::FParameters>();
			P->FFT = FFT;
			P->g_input1 = Graph.CreateSRV(State);
			P->g_output1 = Graph.CreateUAV(Half1);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Forward FFT for rows"), TShaderMapRef<FForwardRowsCS>(Shaders, Size), P, Lines);
		}
		{
			auto* P = Graph.AllocParameters<FForwardColumnsCS::FParameters>();
			P->FFT = FFT;
			P->g_input1 = Graph.CreateSRV(Half1);
			P->g_output1 = Graph.CreateUAV(Spectrum);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Forward FFT for columns"), TShaderMapRef<FForwardColumnsCS>(Shaders, Size), P, Lines);
		}
		{
			auto* P = Graph.AllocParameters<FEvolveCS::FParameters>();
			P->FFT = FFT;
			P->g_verticalDisplacementAndVelocityPotentialFS = Graph.CreateUAV(Spectrum);
			P->g_lateralDisplacementsFS = Graph.CreateUAV(LateralSpectrum);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Evolve in frequency space"), TShaderMapRef<FEvolveCS>(Shaders), P, FIntVector(Groups, Groups, 1));
		}
		{
			auto* P = Graph.AllocParameters<FReverseRowsCS::FParameters>();
			P->FFT = FFT;
			P->g_input1 = Graph.CreateSRV(Spectrum);
			P->g_input2 = Graph.CreateSRV(LateralSpectrum);
			P->g_output1 = Graph.CreateUAV(Half1);
			P->g_output2 = Graph.CreateUAV(Half2);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Reverse FFT for rows"), TShaderMapRef<FReverseRowsCS>(Shaders, Size), P, Lines);
		}
		{
			auto* P = Graph.AllocParameters<FReverseColumnsCS::FParameters>();
			P->FFT = FFT;
			P->AlPool = S.Water;
			P->g_input1 = Graph.CreateSRV(Half1);
			P->g_input2 = Graph.CreateSRV(Half2);
			P->g_displacementsOutput = Graph.CreateUAV(FRDGTextureUAVDesc(Displacements, 0));
			P->g_output1 = Graph.CreateUAV(State);
			P->g_output2 = Graph.CreateUAV(Lateral);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Reverse FFT for columns and displacement output"), TShaderMapRef<FReverseColumnsCS>(Shaders, Size), P, Lines);
		}

		// Foam as the library sets it: per second and in metres, turned into amounts for one step.
		const float Texel = S.Side / N, Seconds = FMath::Max(S.Seconds, 0.f);
		FFoamConstants Foamy;
		Foamy.g_simulationGridSize = N;
		Foamy.g_simulationWorldspaceSize = S.Side;
		Foamy.g_dT = Seconds;
		Foamy.g_foamTemporalDissipation = FMath::Pow(.55f, Seconds);
		Foamy.g_foamSpatialDissipation = FMath::Min(.5f, .25f * Seconds / Texel) / N;
		Foamy.g_foamGenerationThreshold = .45f;
		Foamy.g_foamGenerationAmount = 6 * Seconds;
		{
			auto* P = Graph.AllocParameters<FGradientsCS::FParameters>();
			P->Foam = Foamy;
			P->g_foamEnergyInput = Graph.CreateSRV(FoamTexture);
			P->g_displacementsInput = Graph.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(Displacements, 0));
			P->g_gradientsOutput = Graph.CreateUAV(FRDGTextureUAVDesc(Gradients, 0));
			P->g_bilinearSampler = Wrap;
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Blur foam and calculate gradients"), TShaderMapRef<FGradientsCS>(Shaders), P, FIntVector(Groups, Groups, 1));
		}
		{
			auto* P = Graph.AllocParameters<FFoamCS::FParameters>();
			P->Foam = Foamy;
			P->g_gradientsInput = Graph.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(Gradients, 0));
			P->g_foamEnergyOutput = Graph.CreateUAV(FoamTexture);
			P->g_bilinearSampler = Wrap;
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Inject and blur foam"), TShaderMapRef<FFoamCS>(Shaders), P, FIntVector(Groups, Groups, 1));
		}

		// Mips, five levels a pass; targets past the last level are bound to the last and not written.
		const uint32 Mips = FMath::Min<uint32>(MipCount(N), Displacements->Desc.NumMips);
		for (FRDGTextureRef Output : { Displacements, Gradients })
			for (uint32 Source = 0; Source + 1 < Mips; Source += MipsPerPass)
			{
				const uint32 SourceSize = FMath::Max(N >> Source, 1u), MipGroups = FMath::Max((SourceSize / 2) / 16, 1u);
				auto* P = Graph.AllocParameters<FMipsCS::FParameters>();
				P->g_sourceMipSize = SourceSize;
				P->g_sourceMip = Graph.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(Output, Source));
				FRDGTextureUAVRef Targets[MipsPerPass];
				for (uint32 T = 0; T < MipsPerPass; ++T) Targets[T] = Graph.CreateUAV(FRDGTextureUAVDesc(Output, FMath::Min(Source + 1 + T, Mips - 1)));
				P->g_targetMip1 = Targets[0];
				P->g_targetMip2 = Targets[1];
				P->g_targetMip3 = Targets[2];
				P->g_targetMip4 = Targets[3];
				P->g_targetMip5 = Targets[4];
				P->g_bilinearSampler = Wrap;
				FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Generate mips"), TShaderMapRef<FMipsCS>(Shaders), P, FIntVector(MipGroups, MipGroups, 1));
			}

		// The heights for what floats, on a coarse grid, read back a few frames later.
		FReadback* Free = nullptr;
		for (FReadback& R : Ring)
			if (!R.bBusy) { Free = &R; break; }
		if (Free)
		{
			const uint32 M = FMath::Min(128u, N / 2);
			FRDGBufferRef Read = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(float), M * M), TEXT("WaveWorks.Heights"));
			auto* P = Graph.AllocParameters<FHeightsCS::FParameters>();
			P->Size = M;
			P->Mip = float(Log2(N / M));
			P->Displacements = Graph.CreateSRV(Displacements);
			P->Bilinear = Clamp;
			P->Heights = Graph.CreateUAV(Read);
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("WaveWorks Heights"), TShaderMapRef<FHeightsCS>(Shaders), P, FIntVector(FMath::DivideAndRoundUp(M, 8u), FMath::DivideAndRoundUp(M, 8u), 1));
			if (!Free->Buffer) Free->Buffer = MakeUnique<FRHIGPUBufferReadback>(TEXT("WaveWorks.Heights"));
			AddEnqueueCopyPass(Graph, Free->Buffer.Get(), Read, M * M * sizeof(float));
			Free->bBusy = true;
			Free->Size = M;
			Free->Generation = S.Generation;
			Free->Serial = ++Serial;
		}

		Graph.SetTextureAccessFinal(Displacements, ERHIAccess::SRVMask);
		Graph.SetTextureAccessFinal(Gradients, ERHIAccess::SRVMask);
		Graph.Execute();
	}
};

void UAlWaves::Deinitialize()
{
	if (GPU)
	{
		// The readbacks and pooled resources go on the render thread.
		ENQUEUE_RENDER_COMMAND(AlWavesFree)([Gone = MoveTemp(GPU)](FRHICommandListImmediate&) mutable { Gone.Reset(); });
	}
	Super::Deinitialize();
}

const AAlPool* UAlWaves::Choose(const FVector& Eye) const
{
	const AAlPool* Best = nullptr;
	double BestScore = 1e30;
	for (TActorIterator<AAlPool> It(GetWorld()); It; ++It)
	{
		const AAlPool* P = *It;
		if (P->Absorption.R > 2) continue; // the black water at the foot of the high board: still as ink
		const double Dz = FMath::Abs(Eye.Z - P->Top);
		if (Dz > 900) continue;
		const FVector2D Flat(Eye);
		const double Out = FMath::Sqrt(P->Plan.ComputeSquaredDistanceToPoint(Flat));
		if (Out > 2500) continue;
		// Being over the water counts most; then how near its edge, and keeping the one already running.
		double Score = Out + Dz * .3;
		if (P == Pool.Get()) Score -= 400;
		if (Score < BestScore) { BestScore = Score; Best = P; }
	}
	return Best;
}

void UAlWaves::Start(AAlPool* To)
{
	if (AAlPool* Was = Pool.Get()) Was->ShowWaves(nullptr, nullptr, FLinearColor(0, 0, 1, 0));
	Pool = To;
	++Generation;
	Cells.Reset();
	if (!To) return;

	// A square over the pool with a margin beyond its walls, where the domain's own border damping can work unseen.
	const FVector2D Size = To->Plan.GetSize() / 100;
	Side = float(FMath::Max(Size.X, Size.Y) * 1.2 + 1.5);
	const int32 Want = Side < 7 ? 256 : Side < 15 ? 512 : 1024;
	Centre = To->Plan.GetCenter() / 100;
	auto Texel = [&](const FVector2D& P) { return FVector2f((P / 100 - Centre) / Side + .5) * float(Want) - .5f; };
	const FVector2f Lo = Texel(To->Plan.Min), Hi = Texel(To->Plan.Max);
	Water = FVector4f(Lo.X, Lo.Y, Hi.X, Hi.Y);

	if (Grid != Want || !Ripples)
	{
		Grid = Want;
		auto Make = [&](const TCHAR* Name)
		{
			UTextureRenderTarget2D* T = NewObject<UTextureRenderTarget2D>(this, Name);
			T->RenderTargetFormat = RTF_RGBA16f;
			T->bCanCreateUAV = true;
			T->bAutoGenerateMips = true; // for the full chain of mips: the simulation writes them itself
			T->ClearColor = FLinearColor::Black;
			T->AddressX = T->AddressY = TA_Clamp;
			T->InitAutoFormat(Want, Want);
			T->UpdateResourceImmediate(true);
			return T;
		};
		Ripples = Make(TEXT("WaveWorksDisplacements"));
		Slopes = Make(TEXT("WaveWorksGradients"));
	}
	bClear = true;

	// Falling water that lands in this pool.
	Falls.Reset();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const AAlMover* Mover = Cast<AAlMover>(*It);
		const bool bFalls = (Mover && Mover->Kind == EAlMover::Curtain) || It->Tags.ContainsByPredicate([](const FName& T) { return T.ToString().StartsWith(TEXT("stream:")); });
		if (!bFalls) continue;
		UPrimitiveComponent* Piece = It->FindComponentByClass<UPrimitiveComponent>();
		if (!Piece) continue;
		const FBox Box = Piece->Bounds.GetBox();
		const FBox2D Foot = FBox2D(FVector2D(Box.Min), FVector2D(Box.Max)).Overlap(To->Plan);
		if (!Foot.bIsValid || Foot.GetArea() <= 0 || Box.Min.Z > To->Top + 40 || Box.Max.Z < To->Top) continue;
		Falls.Add({ Piece, Foot.ExpandBy(-FMath::Min(Foot.GetExtent().GetMin() * .4, 15.)) });
	}
	// The mesh moves by the mip whose texels are as far apart as its vertices (SM_Water: 128 cells a side, SM_Waves: 96 by 240).
	const double Spacing = To->bWaves ? FMath::Max(Size.X / 96, Size.Y / 240) : FMath::Max(Size.X, Size.Y) / 128;
	const float Mip = float(FMath::Max(0., FMath::Log2(Spacing / (Side / Want))));
	To->ShowWaves(Ripples, Slopes, FLinearColor(float(Centre.X), float(Centre.Y), Side, 1 + Mip));
	if (!GPU) GPU = MakeShared<FAlWavesGPU, ESPMode::ThreadSafe>();
}

void UAlWaves::Push(const FVector& At, float Radius, float Metres)
{
	if (!Pool.IsValid() || Grid == 0 || !FMath::IsFinite(Metres) || Metres == 0) return;
	const float Cell = Side / Grid, R = FMath::Max(Radius / 100, Cell * .75f);
	const FVector2f C = FVector2f((FVector2D(At) / 100 - Centre) / Side + .5) * float(Grid) - .5f;
	const int32 Reach = FMath::CeilToInt(R / Cell);
	if (C.X < -Reach || C.Y < -Reach || C.X > Grid + Reach || C.Y > Grid + Reach) return;
	const int32 X0 = FMath::RoundToInt(C.X), Y0 = FMath::RoundToInt(C.Y);
	for (int32 Y = FMath::Max(Y0 - Reach, 1); Y <= FMath::Min(Y0 + Reach, Grid - 2); ++Y)
		for (int32 X = FMath::Max(X0 - Reach, 1); X <= FMath::Min(X0 + Reach, Grid - 2); ++X)
		{
			const float D = FVector2f(X - C.X, Y - C.Y).Size() * Cell / R;
			if (D >= 1) continue;
			const float Weight = FMath::Square(1 - D * D);
			if (Cells.Num() >= MaxCells) return;
			// The simulation data is transposed relative to the textures.
			Cells.FindOrAdd(uint32(X) * Grid + uint32(Y)) += -Metres * Weight;
		}
}

void UAlWaves::Splash(const FVector& At, float Strength)
{
	const float Radius = 6 + 6 * Strength, Depth = .8f * Strength;
	Push(At, Radius, Depth);
	Push(At, Radius * 2.2f, -Depth * .21f); // about as much water thrown up around it as pushed down
}

void UAlWaves::Wake(const FVector& At, const FVector& Velocity, float Radius, float Seconds)
{
	const FVector2D Flat = FVector2D(Velocity) / 100;
	const double Speed = Flat.Size();
	if (Speed > .04)
	{
		const FVector Way(Flat / Speed, 0);
		const float Bow = float(.05 * FMath::Min(Speed, 3.) * Seconds);
		Push(At + Way * Radius * .7, Radius, -Bow);
		Push(At - Way * Radius * .7, Radius, Bow);
	}
	if (FMath::Abs(Velocity.Z) > 4) Push(At, Radius, float(-Velocity.Z / 100 * Seconds * .3));
}

float UAlWaves::HeightAt(const AAlPool* For, const FVector& At) const
{
	if (!GPU || For != Pool.Get()) return 0;
	FScopeLock Hold(&GPU->Lock);
	const uint32 M = GPU->HeightsSize;
	if (GPU->HeightsGeneration != Generation || M < 2 || GPU->Heights.Num() != int32(M * M)) return 0;
	const FVector2D U = ((FVector2D(At) / 100 - Centre) / Side + .5) * double(M) - .5;
	const int32 X = FMath::Clamp(FMath::FloorToInt(U.X), 0, int32(M) - 2), Y = FMath::Clamp(FMath::FloorToInt(U.Y), 0, int32(M) - 2);
	const float Fx = FMath::Clamp(float(U.X - X), 0.f, 1.f), Fy = FMath::Clamp(float(U.Y - Y), 0.f, 1.f);
	const float* H = GPU->Heights.GetData();
	auto Get = [&](int32 I, int32 J) { return H[J * M + I]; };
	const float Z = FMath::Lerp(FMath::Lerp(Get(X, Y), Get(X + 1, Y), Fx), FMath::Lerp(Get(X, Y + 1), Get(X + 1, Y + 1), Fx), Fy);
	return 100 * Z;
}

FString UAlWaves::Describe() const
{
	const AAlPool* P = Pool.Get();
	float Highest = 0;
	uint32 Size = 0, Serial = 0, Seen = 0;
	if (GPU)
	{
		FScopeLock Hold(&GPU->Lock);
		for (float H : GPU->Heights) Highest = FMath::Max(Highest, FMath::Abs(H));
		Size = GPU->HeightsSize;
		Serial = GPU->HeightsSerial;
		Seen = GPU->HeightsGeneration;
	}
	return FString::Printf(TEXT("%d falls, %s grid %d side %.1f m centre %.1f %.1f, heights %u (read %u, generation %u of %u), highest %.2f cm"),
		Falls.Num(), P ? *P->GetActorNameOrLabel() : TEXT("none"), Grid, Side, Centre.X, Centre.Y, Size, Serial, Seen, Generation, Highest * 100);
}

void UAlWaves::Ambient(float Seconds)
{
	AAlPool* P = Pool.Get();
	if (!P || Seconds <= 0) return;
	const FBox2D& Plan = P->Plan;
	auto Anywhere = [&] { return FVector(Random.FRandRange(Plan.Min.X, Plan.Max.X), Random.FRandRange(Plan.Min.Y, Plan.Max.Y), P->Top); };
	// The filtration's inlets along the walls breathe into the water, and the air stirs it: a still pool, but not a mirror.
	Inlets += Seconds;
	while (Inlets > .45f)
	{
		Inlets -= .45f;
		const bool bLong = Random.FRand() < .5f;
		const double Along = Random.FRand();
		const FVector Wall = bLong
			? FVector(FMath::Lerp(Plan.Min.X, Plan.Max.X, Along), Random.FRand() < .5f ? Plan.Min.Y + 25 : Plan.Max.Y - 25, P->Top)
			: FVector(Random.FRand() < .5f ? Plan.Min.X + 25 : Plan.Max.X - 25, FMath::Lerp(Plan.Min.Y, Plan.Max.Y, Along), P->Top);
		Push(Wall, 14, .0012f);
	}
	for (int32 I = 0, Breaths = Random.RandRange(0, 2); I < Breaths; ++I) Push(Anywhere(), 30, Random.FRandRange(-1, 1) * .00025f);

	// Falling water drums on the surface where it lands, while it runs.
	for (FFall& Fall : Falls)
	{
		const UPrimitiveComponent* Piece = Fall.Piece.Get();
		if (!Piece || !Piece->IsVisible() || Piece->GetOwner()->IsHidden()) continue;
		Fall.Drops += Seconds * float(FMath::Clamp(Fall.Foot.GetArea() / 10000 * 140, 25., 400.));
		for (; Fall.Drops >= 1; Fall.Drops -= 1)
			Push(FVector(Random.FRandRange(Fall.Foot.Min.X, Fall.Foot.Max.X), Random.FRandRange(Fall.Foot.Min.Y, Fall.Foot.Max.Y), P->Top), Random.FRandRange(3, 6), Random.FRandRange(.015f, .05f));
	}

	// Rain on open water: a drop a few centimetres wide, many a second.
	static UMaterialParameterCollection* World = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Afterlight/World/MPC_World.MPC_World"));
	float Rain = 0;
	if (World && P->bWaves)
		if (const UMaterialParameterCollectionInstance* Now = GetWorld()->GetParameterCollectionInstance(World)) Now->GetScalarParameterValue(TEXT("Rain"), Rain);
	const int32 Drops = FMath::RoundToInt(Rain * 900 * Seconds + Random.FRand() * .99f * FMath::Min(Rain, 1.f));
	for (int32 I = 0; I < Drops; ++I) Push(Anywhere(), 4, .004f);

	// The breaker of the wave basin tumbles where it breaks: white water behind its lip.
	if (P->bWaves)
	{
		const FAlBreaker B = FAlBreaker::At(GetWorld()->GetTimeSeconds());
		if (B.Height > .1f && B.Broken > .15f)
		{
			const double Y = (B.Crest - .6) * 100 + Plan.Max.Y - B.Direction * 60;
			for (int32 I = 0; I < 14; ++I)
				Push(FVector(Random.FRandRange(Plan.Min.X, Plan.Max.X), Y + Random.FRandRange(-90, 30) * B.Direction, P->Top), Random.FRandRange(10, 30), Random.FRandRange(-1, 1) * .02f * B.Broken * B.Height);
		}
	}
}

void UAlWaves::Tick(float Seconds)
{
	Super::Tick(Seconds);
	UWorld* World = GetWorld();
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Player->PlayerCameraManager) return;
	const AAlPool* Best = CVarWaves.GetValueOnGameThread() ? Choose(Player->PlayerCameraManager->GetCameraLocation()) : nullptr;
	if (Best != Pool.Get()) Start(const_cast<AAlPool*>(Best));
	if (!Pool.IsValid() || !GPU || !Ripples || !Slopes) return;

	const float Step = FMath::Clamp(Seconds, 0.f, .05f);
	Ambient(Step);

	FAlWaveStep S;
	S.Grid = Grid;
	S.Side = Side;
	S.Seconds = Step;
	S.bClear = bClear;
	S.Water = Water;
	S.Generation = Generation;
	S.Cells.Reserve(Cells.Num());
	for (const TPair<uint32, float>& C : Cells)
		S.Cells.Add(FUintVector4(C.Key, 0, FMath::AsUInt(C.Value), 0)); // x: cell, z: vertical displacement, w: velocity potential
	S.Ripples = Ripples->GameThread_GetRenderTargetResource();
	S.Slopes = Slopes->GameThread_GetRenderTargetResource();
	Cells.Reset();
	bClear = false;
	ENQUEUE_RENDER_COMMAND(AlWaves)([Sim = GPU, Step = MoveTemp(S)](FRHICommandListImmediate& RHICmdList) { Sim->Run(RHICmdList, Step); });
}
