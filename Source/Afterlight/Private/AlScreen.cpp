#include "AlScreen.h"

#include "AlSky.h"
#include "AlVisitor.h"
#include "AudioDevice.h"
#include "Components/SpotLightComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "Styling/CoreStyle.h"
#include "UnrealClient.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "Afterlight"

namespace
{
/** The web version's starting points, with its own names. */
const struct { const TCHAR* Start; const TCHAR* Title; } Chapters[] = {
	{ TEXT("bassin"), TEXT("Piscine des Ormes") }, { TEXT("filters"), TEXT("Filtration") }, { TEXT("passage"), TEXT("Passage") }, { TEXT("changing"), TEXT("Vestiaires") },
	{ TEXT("showers"), TEXT("Douches") }, { TEXT("basin2"), TEXT("Bassin n° 2") }, { TEXT("slide"), TEXT("Toboggan") }, { TEXT("splash"), TEXT("Pataugeoire") },
	{ TEXT("gallery2"), TEXT("Galerie vitrée") }, { TEXT("iris"), TEXT("Bassin des Iris") }, { TEXT("lantern"), TEXT("Verrière") }, { TEXT("archive"), TEXT("Salle des films") },
	{ TEXT("foyer3"), TEXT("Foyer des Naïades") }, { TEXT("theatre"), TEXT("Théâtre d’eau") }, { TEXT("regie"), TEXT("La Régie") }, { TEXT("plunge"), TEXT("Le Plongeoir") },
	{ TEXT("vigie"), TEXT("Vigie") }, { TEXT("jardin"), TEXT("Jardin d’hiver") }, { TEXT("marees"), TEXT("Les Marées") }, { TEXT("ecume"), TEXT("Les Marées · Écume") },
	{ TEXT("promenade"), TEXT("Les Marées · Promenade") }, { TEXT("cabines"), TEXT("Cabines") }, { TEXT("nocturne"), TEXT("La Nocturne") }, { TEXT("diner"), TEXT("La Nocturne · Le Diner") },
	{ TEXT("flipper"), TEXT("La Nocturne · Salle de jeux") }, { TEXT("minuit"), TEXT("La Nocturne · À fleur d’eau") } };

/** Name, scalability level, share of the screen's pixels that are drawn before the upscaler. */
const struct { FText Name; int32 Level; float Pixels; } Qualities[] = {
	{ LOCTEXT("Performance", "Performance"), 1, 50 }, { LOCTEXT("Smooth", "Smooth"), 2, 58 }, { LOCTEXT("Balanced", "Balanced"), 3, 67 }, { LOCTEXT("Native", "Native"), 3, 100 }, { LOCTEXT("Ultra", "Ultra"), 4, 100 } };

// The web page's colours.
FLinearColor Hex(const TCHAR* Code) { return FLinearColor(FColor::FromHex(Code)); }
const FLinearColor Ink = Hex(TEXT("fffcf6")), Dim = Hex(TEXT("ded9d1")), Accent = Hex(TEXT("ffcd87")), Glass = Hex(TEXT("11110fe0")), Paper = Hex(TEXT("f6f1e9")), Print = Hex(TEXT("1c1916")), Faint(1, 1, 1, .08f);
FSlateFontInfo Font(int32 Size, const char* Face = "Regular") { return FCoreStyle::GetDefaultFontStyle(Face, Size); }
const FSlateBrush* Flat() { return FCoreStyle::Get().GetBrush("GenericWhiteBox"); }

void Set(const TCHAR* Name, int32 Value)
{
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) V->Set(Value, ECVF_SetByGameOverride);
}

/** The engine's own widget style is nearly black and darkens every tint laid over it; these are plain. */
const FButtonStyle& Plain()
{
	static const FButtonStyle Style = []
	{
		FSlateBrush Rest = *Flat(), Over = Rest, Down = Rest;
		Rest.TintColor = FLinearColor(1, 1, 1, .88f);
		Over.TintColor = FLinearColor::White;
		Down.TintColor = FLinearColor(1, 1, 1, .7f);
		return FButtonStyle().SetNormal(Rest).SetHovered(Over).SetPressed(Down).SetDisabled(Rest);
	}();
	return Style;
}
const FSliderStyle& Groove()
{
	static const FSliderStyle Style = []
	{
		FSliderStyle S = FCoreStyle::Get().GetWidgetStyle<FSliderStyle>("Slider");
		return S.SetNormalBarImage(*Flat()).SetHoveredBarImage(*Flat()).SetBarThickness(2);
	}();
	return Style;
}

TSharedRef<SWidget> Press(const FText& Text, TFunction<void()> Do, bool bMain = false)
{
	return SNew(SButton).ButtonStyle(&Plain()).ButtonColorAndOpacity(bMain ? Paper : Faint).ContentPadding(FMargin(14, 9)).HAlign(HAlign_Center).VAlign(VAlign_Center).OnClicked_Lambda([Do] { Do(); return FReply::Handled(); })
	[
		SNew(STextBlock).Text(Text).Font(Font(11, bMain ? "Bold" : "Regular")).ColorAndOpacity(bMain ? Print : Ink)
	];
}

/** Holds the menu and listens for the key that closes it. */
class SAlMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAlMenu) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_EVENT(FSimpleDelegate, OnBack)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args)
	{
		Back = Args._OnBack;
		ChildSlot[Args._Content.Widget];
	}
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Key) override
	{
		const FKey K = Key.GetKey();
		if (K != EKeys::Escape && K != EKeys::P && K != EKeys::Gamepad_Special_Right && K != EKeys::Gamepad_FaceButton_Right) return FReply::Unhandled();
		Back.ExecuteIfBound();
		return FReply::Handled();
	}

private:
	FSimpleDelegate Back;
};
}

AAlScreen::AAlScreen()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
}

AAlVisitor* AAlScreen::Visitor() const { return PlayerOwner ? Cast<AAlVisitor>(PlayerOwner->GetPawn()) : nullptr; }

void AAlScreen::BeginPlay()
{
	Super::BeginPlay();
	FString Unused;
	if (FParse::Value(FCommandLine::Get(), TEXT("altour="), Unused) || !GetWorld()->GetGameViewport())
	{
		SetActorTickEnabled(false);
		return;
	}
	const FLinearColor Shade(0, 0, 0, .7f);
	SAssignNew(Layer, SOverlay)
	+ SOverlay::Slot()
	[
		SNew(SImage).Image(Flat()).Visibility(EVisibility::HitTestInvisible).ColorAndOpacity_Lambda([this] { return FLinearColor(0, 0, 0, Veil); })
	]
	+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 92)
	[
		SNew(STextBlock).Font(Font(13)).Visibility(EVisibility::HitTestInvisible).ShadowOffset(FVector2D(0, 1)).ShadowColorAndOpacity(Shade)
			.Text_Lambda([this] { return Hint; }).ColorAndOpacity_Lambda([this] { return FSlateColor(Ink.CopyWithNewOpacity(HintShown * .9f)); })
	]
	+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(54, 0, 0, 44)
	[
		SNew(STextBlock).Font(Font(24, "Light")).Visibility(EVisibility::HitTestInvisible).ShadowOffset(FVector2D(0, 1)).ShadowColorAndOpacity(Shade)
			.Text_Lambda([this] { return Title; }).ColorAndOpacity_Lambda([this] { return FSlateColor(Ink.CopyWithNewOpacity(Panel ? 0.f : FMath::Clamp(FMath::Min(TitleAge - .6f, 5.2f - TitleAge), 0.f, 1.f))); })
	];
	GetWorld()->GetGameViewport()->AddViewportWidgetContent(Layer.ToSharedRef(), 10);
}

void AAlScreen::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UGameViewportClient* View = GetWorld()->GetGameViewport())
	{
		if (Panel) View->RemoveViewportWidgetContent(Panel.ToSharedRef());
		if (Layer) View->RemoveViewportWidgetContent(Layer.ToSharedRef());
	}
	Panel.Reset();
	Layer.Reset();
	Super::EndPlay(Reason);
}

void AAlScreen::Tick(float Seconds)
{
	Super::Tick(Seconds);
	AAlVisitor* V = Visitor();
	if (!V) return;
	if (!bReady)
	{
		// The visitor stands: settings can be given, and the title shown.
		bReady = true;
		Load();
		Apply();
		Title = FText::FromString(Chapters[0].Title);
		FString Start;
		const bool bStraightIn = FParse::Value(FCommandLine::Get(), TEXT("alstart="), Start);
		if (!bStraightIn) Show(Intro());
		else if (FParse::Param(FCommandLine::Get(), TEXT("almenu"))) Open();
		else Close();
	}
	Seconds = FMath::Min(Seconds, .05f);
	TitleAge += Seconds;
	if (!Going.IsNone())
	{
		Veil = FMath::Min(1.f, Veil + Seconds * 3.2f);
		if (Veil < 1) return;
		V->GoTo(Going);
		Going = NAME_None;
		TitleAge = 0;
		return;
	}
	Veil = FMath::Max(0.f, Veil - Seconds * .9f);
	const FText Now = V->Offer();
	if (!Now.IsEmpty()) Hint = Now;
	HintShown = FMath::FInterpTo(HintShown, Now.IsEmpty() || Panel ? 0.f : 1.f, Seconds, 9.f);
}

void AAlScreen::Visit(int32 Chapter)
{
	Going = Chapters[Chapter].Start;
	Title = FText::FromString(Chapters[Chapter].Title);
}

void AAlScreen::Show(const TSharedRef<SWidget>& What)
{
	UGameViewportClient* View = GetWorld()->GetGameViewport();
	if (!View) return;
	if (Panel) View->RemoveViewportWidgetContent(Panel.ToSharedRef());
	Panel = What;
	View->AddViewportWidgetContent(What, 20);
	PlayerOwner->SetIgnoreMoveInput(true);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(What);
	PlayerOwner->SetInputMode(Mode);
	PlayerOwner->SetShowMouseCursor(true);
}

void AAlScreen::Open()
{
	Show(Settings());
	PlayerOwner->SetPause(true);
}

void AAlScreen::Close()
{
	if (Panel)
	{
		GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Panel.ToSharedRef());
		Save();
	}
	Panel.Reset();
	TitleAge = FMath::Max(TitleAge, 0.f);
	PlayerOwner->SetPause(false);
	PlayerOwner->ResetIgnoreMoveInput();
	PlayerOwner->SetInputMode(FInputModeGameOnly());
	PlayerOwner->SetShowMouseCursor(false);
}

TSharedRef<SWidget> AAlScreen::Places(const FSlateFontInfo& Face)
{
	return SNew(SComboButton).ButtonColorAndOpacity(FLinearColor::Transparent).ContentPadding(FMargin(0, 4)).ForegroundColor(Accent)
		.ButtonContent()
		[
			SNew(STextBlock).Font(Face).ColorAndOpacity(Accent).Text_Lambda([this] { return Title; })
		]
		.OnGetMenuContent_Lambda([this]
		{
			const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
			for (int32 I = 0; I < UE_ARRAY_COUNT(Chapters); ++I)
				List->AddSlot().AutoHeight()
				[
					SNew(SButton).ButtonColorAndOpacity(FLinearColor::Transparent).ContentPadding(FMargin(14, 4)).OnClicked_Lambda([this, I]
					{
						FSlateApplication::Get().DismissAllMenus();
						// The scene behind a paused menu must move on to show the new place.
						PlayerOwner->SetPause(false);
						Visit(I);
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink).Text(FText::FromString(Chapters[I].Title))
					]
				];
			return StaticCastSharedRef<SWidget>(SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(Glass.CopyWithNewOpacity(.96f)).Padding(6)[ SNew(SBox).MaxDesiredHeight(620)[ SNew(SScrollBox) + SScrollBox::Slot()[ List ] ] ]);
		});
}

/** The title over the first view, as the web page opens. */
TSharedRef<SWidget> AAlScreen::Intro()
{
	const TSharedRef<SHorizontalBox> Guide = SNew(SHorizontalBox);
	const FText Words[][2] = {
		{ LOCTEXT("WASD", "WASD"), LOCTEXT("GMove", "Move") }, { LOCTEXT("Mouse", "Mouse"), LOCTEXT("GLook", "Look") }, { LOCTEXT("Space", "Space"), LOCTEXT("GJump", "Jump") }, { LOCTEXT("KC", "C"), LOCTEXT("GDive", "Dive") },
		{ LOCTEXT("KE", "E"), LOCTEXT("GUse", "Use") }, { LOCTEXT("KF", "F"), LOCTEXT("GTorch", "Flashlight") }, { LOCTEXT("KV", "V"), LOCTEXT("GView", "View") }, { LOCTEXT("KEsc", "Esc"), LOCTEXT("GPause", "Pause") } };
	for (const auto& W : Words)
	{
		Guide->AddSlot().AutoWidth().Padding(16, 0, 5, 0)[ SNew(STextBlock).Text(W[0]).Font(Font(10, "Bold")).ColorAndOpacity(Ink) ];
		Guide->AddSlot().AutoWidth()[ SNew(STextBlock).Text(W[1]).Font(Font(10)).ColorAndOpacity(Dim) ];
	}
	return SNew(SAlMenu)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(FLinearColor(.002f, .002f, .0015f, .55f)).Padding(FMargin(54, 30, 54, 36))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 30, 0)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ SNew(STextBlock).Text(LOCTEXT("Name", "Afterlight")).Font(Font(34, "Light")).ColorAndOpacity(Ink) ]
					+ SVerticalBox::Slot().AutoHeight()[ Places(Font(9, "Mono")) ]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Press(LOCTEXT("Explore", "Explore"), [this] { TitleAge = 0; Close(); }, true) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(14, 0)[ Guide ]
				+ SHorizontalBox::Slot().FillWidth(1)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Press(LOCTEXT("Settings", "Settings"), [this] { Open(); }) ]
			]
		]
	];
}

TSharedRef<SWidget> AAlScreen::Settings()
{
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	auto Row = [&](const FText& Name, const TSharedRef<SWidget>& Control, TFunction<FText()> Say = nullptr)
	{
		List->AddSlot().AutoHeight()[ SNew(SBox).HeightOverride(1)[ SNew(SImage).Image(Flat()).ColorAndOpacity(Faint) ] ];
		const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ SNew(STextBlock).Text(Name).Font(Font(11)).ColorAndOpacity(Ink) ];
		if (Say) Line->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[ SNew(STextBlock).Font(Font(9, "Mono")).ColorAndOpacity(Accent).Text_Lambda([Say] { return Say(); }) ];
		Line->AddSlot().AutoWidth().VAlign(VAlign_Center)[ Control ];
		List->AddSlot().AutoHeight()[ SNew(SBox).MinDesiredHeight(34).VAlign(VAlign_Center)[ Line ] ];
	};
	auto Slide = [&](const FText& Name, float& Value, float Min, float Max, const TCHAR* Unit = nullptr)
	{
		float* V = &Value;
		Row(Name, SNew(SBox).WidthOverride(140)
		[
			SNew(SSlider).Style(&Groove()).SliderBarColor(Dim.CopyWithNewOpacity(.35f)).SliderHandleColor(Accent).Value_Lambda([=] { return (*V - Min) / (Max - Min); })
				.OnValueChanged_Lambda([=, this](float T) { *V = FMath::GridSnap(Min + T * (Max - Min), .05f); Apply(); })
		], Unit ? TFunction<FText()>([=] { return FText::FromString(FString::Printf(TEXT("%.4g%s"), *V, Unit)); }) : nullptr);
	};
	auto Tick = [&](const FText& Name, bool& Value)
	{
		bool* V = &Value;
		Row(Name, SNew(SCheckBox).IsChecked_Lambda([=] { return *V ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; }).OnCheckStateChanged_Lambda([=, this](ECheckBoxState S) { *V = S == ECheckBoxState::Checked; Apply(); }));
	};
	AAlVisitor* V = Visitor();
	Row(LOCTEXT("StartAt", "Starting point"), Places(Font(11)));
	Slide(LOCTEXT("Exposure", "Exposure"), Exposure, -2, 2, TEXT(" EV"));
	Slide(LOCTEXT("Bodycam", "Bodycam lens"), Bodycam, 0, 1);
	Slide(LOCTEXT("Motion", "Body movement"), V->Motion, 0, 1);
	Slide(LOCTEXT("Field", "Field of view"), V->FieldOfView, 55, 100, TEXT("°"));
	Slide(LOCTEXT("Speed", "Mouse speed"), V->LookSpeed, .2f, 2.5f, TEXT("×"));
	Tick(LOCTEXT("Invert", "Invert look"), V->bInvertLook);
	Row(LOCTEXT("Quality", "Quality"), SNew(SComboButton).ButtonColorAndOpacity(Faint)
		.ButtonContent()[ SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Ink).Text_Lambda([this] { return Qualities[Quality].Name; }) ]
		.OnGetMenuContent_Lambda([this]
		{
			const TSharedRef<SVerticalBox> Choices = SNew(SVerticalBox);
			for (int32 I = 0; I < UE_ARRAY_COUNT(Qualities); ++I)
				Choices->AddSlot().AutoHeight()[ Press(Qualities[I].Name, [this, I] { Quality = I; FSlateApplication::Get().DismissAllMenus(); Apply(); }) ];
			return StaticCastSharedRef<SWidget>(SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(Glass)[ Choices ]);
		}));
	Row(LOCTEXT("Photo", "Photograph"), Press(LOCTEXT("Still", "Save still"), [this] { FScreenshotRequest::RequestScreenshot(false); }));
	Slide(LOCTEXT("Sharpness", "Sharpness"), Sharpness, 0, 1.5f);
	Tick(LOCTEXT("Torch", "Flashlight"), V->bTorch);
	Tick(LOCTEXT("Bounce", "Bounced light"), V->bBounce);
	Tick(LOCTEXT("Shafts", "Light shafts"), bShafts);
	Tick(LOCTEXT("Reflections", "Reflections"), bReflections);
	Tick(LOCTEXT("Sound", "Sound"), bSound);
	Slide(LOCTEXT("Volume", "Volume"), Volume, 0, 1);
	if (GEngine->GetGameUserSettings()->SupportsHDRDisplayOutput()) Tick(LOCTEXT("HDR", "HDR output"), bHDR);
	List->AddSlot().AutoHeight().Padding(0, 12, 0, 0)
	[
		SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Dim).LineHeightPercentage(1.3f).Text(LOCTEXT("Keys", "WASD to move · Mouse or arrows to look\nShift to run or swim faster · C to crouch or dive\nSpace to jump, surface or climb out at the edge\nE to take, work or climb · Click to push or throw\nF for flashlight · G for bounced light\nV to see yourself · Esc to pause · F11 for full screen"))
	];
	return SNew(SAlMenu).OnBack_Lambda([this] { Close(); })
	[
		SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(0, 13, 42, 13)
		[
			SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(Glass).Padding(FMargin(24, 20))
			[
				SNew(SBox).WidthOverride(360)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ SNew(STextBlock).Text(LOCTEXT("Bar", "AFTERLIGHT")).Font(Font(8, "Mono")).ColorAndOpacity(Accent) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 16)[ SNew(STextBlock).Text(LOCTEXT("Camera", "Camera & light")).Font(Font(21, "Light")).ColorAndOpacity(Ink) ]
					+ SVerticalBox::Slot().FillHeight(1)[ SNew(SScrollBox) + SScrollBox::Slot()[ List ] ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 20, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1)[ Press(LOCTEXT("Quit", "Quit"), [this] { Save(); UKismetSystemLibrary::QuitGame(this, PlayerOwner, EQuitPreference::Quit, false); }) ]
						+ SHorizontalBox::Slot().FillWidth(1).Padding(8, 0)[ Press(LOCTEXT("Over", "Start over"), [this] { Visit(0); Close(); }) ]
						+ SHorizontalBox::Slot().FillWidth(1)[ Press(LOCTEXT("Resume", "Resume"), [this] { Close(); }, true) ]
					]
				]
			]
		]
	];
}

void AAlScreen::Apply()
{
	for (TActorIterator<AAlSky> It(GetWorld()); It; ++It)
	{
		It->Exposure = Exposure;
		It->Bodycam = Bodycam;
		It->Sharpness = Sharpness;
	}
	if (FAudioDeviceHandle Audio = GetWorld()->GetAudioDevice()) Audio->SetTransientPrimaryVolume(bSound ? Volume : 0);
	Set(TEXT("r.VolumetricFog"), bShafts);
	Set(TEXT("r.Lumen.Reflections.Allow"), bReflections);
	UGameUserSettings* S = GEngine->GetGameUserSettings();
	if (S->IsHDREnabled() != bHDR && S->SupportsHDRDisplayOutput()) S->EnableHDRDisplayOutput(bHDR);
	if (Quality == Drawn) return;
	Drawn = Quality;
	S->SetOverallScalabilityLevel(Qualities[Quality].Level);
	S->SetResolutionScaleValueEx(Qualities[Quality].Pixels);
	S->ApplyNonResolutionSettings();
}

void AAlScreen::Keep(bool bWrite)
{
	const TCHAR* Part = TEXT("Afterlight");
	auto Number = [&](const TCHAR* Name, float& Value) { if (bWrite) GConfig->SetFloat(Part, Name, Value, GGameUserSettingsIni); else GConfig->GetFloat(Part, Name, Value, GGameUserSettingsIni); };
	auto Switch = [&](const TCHAR* Name, bool& Value) { if (bWrite) GConfig->SetBool(Part, Name, Value, GGameUserSettingsIni); else GConfig->GetBool(Part, Name, Value, GGameUserSettingsIni); };
	Number(TEXT("Exposure"), Exposure);
	Number(TEXT("Bodycam"), Bodycam);
	Number(TEXT("Sharpness"), Sharpness);
	Number(TEXT("Volume"), Volume);
	Switch(TEXT("Shafts"), bShafts);
	Switch(TEXT("Reflections"), bReflections);
	Switch(TEXT("Sound"), bSound);
	Switch(TEXT("HDR"), bHDR);
	float Level = float(Quality);
	Number(TEXT("Quality"), Level);
	Quality = FMath::Clamp(FMath::RoundToInt(Level), 0, UE_ARRAY_COUNT(Qualities) - 1);
	AAlVisitor* V = Visitor();
	if (!V) return;
	Number(TEXT("Field"), V->FieldOfView);
	Number(TEXT("Look"), V->LookSpeed);
	Number(TEXT("Motion"), V->Motion);
	Switch(TEXT("Invert"), V->bInvertLook);
	Switch(TEXT("Bounce"), V->bBounce);
}

void AAlScreen::Load() { Keep(false); }

void AAlScreen::Save()
{
	Keep(true);
	GConfig->Flush(false, GGameUserSettingsIni);
	GEngine->GetGameUserSettings()->SaveSettings();
}

#undef LOCTEXT_NAMESPACE
