#include "AlScreen.h"

#include "AlSky.h"
#include "AlVisitor.h"
#include "AudioDevice.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/CompositeFont.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "UnrealClient.h"
#include "Widgets/Colors/SComplexGradient.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#if AL_DLSS
#include "DLSSLibrary.h"
#endif

#define LOCTEXT_NAMESPACE "Afterlight"

namespace
{
/** The web version's starting points, with its own names. */
const struct { const TCHAR* Start; const TCHAR* Title; } Starts[] = {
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

// Bone-white paper, brass, dried blood and lamp-black ink.
const FLinearColor Bone = FLinearColor(FColor(232, 223, 204)), Faded = FLinearColor(FColor(150, 141, 124)), Brass = FLinearColor(FColor(182, 146, 92)),
	Blood = FLinearColor(FColor(122, 22, 18)), Ink(.004f, .0035f, .003f, 1);

/** Cormorant Garamond (SIL Open Font License), read from Content/Interface/Fonts. */
FSlateFontInfo Serif(float Size, FName Face = TEXT("Regular"), int32 Spacing = 0)
{
	static const TSharedPtr<const FCompositeFont> Font = []
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Interface/Fonts"));
		TSharedRef<FStandaloneCompositeFont> F = MakeShared<FStandaloneCompositeFont>(TEXT("Regular"), Dir / TEXT("CormorantGaramond-Regular.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		F->DefaultTypeface.AppendFont(TEXT("Medium"), Dir / TEXT("CormorantGaramond-Medium.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		F->DefaultTypeface.AppendFont(TEXT("Italic"), Dir / TEXT("CormorantGaramond-Italic.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		return F;
	}();
	FSlateFontInfo Info(Font, Size, Face);
	Info.LetterSpacing = Spacing;
	return Info;
}

/** The painted brushes in Content/Interface/Brushes (tools/ui.py): white, tinted where they are used. */
const FSlateBrush* Painted(const TCHAR* Name)
{
	static TMap<FString, TSharedPtr<FSlateDynamicImageBrush>> Kept;
	TSharedPtr<FSlateDynamicImageBrush>& B = Kept.FindOrAdd(Name);
	if (!B)
	{
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Interface/Brushes") / Name + TEXT(".png"));
		B = MakeShared<FSlateDynamicImageBrush>(FName(*Path), FVector2D(64, 64));
	}
	return B.Get();
}
const FSlateBrush* Flat() { return FCoreStyle::Get().GetBrush("GenericWhiteBox"); }

void Set(const TCHAR* Name, int32 Value)
{
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) V->Set(Value, ECVF_SetByGameOverride);
}

const FButtonStyle& Bare()
{
	static const FButtonStyle Style = FButtonStyle().SetNormal(FSlateNoResource()).SetHovered(FSlateNoResource()).SetPressed(FSlateNoResource()).SetDisabled(FSlateNoResource())
		.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
	return Style;
}

const FSliderStyle& Groove()
{
	static const FSliderStyle Style = []
	{
		FSliderStyle S = FCoreStyle::Get().GetWidgetStyle<FSliderStyle>("Slider");
		FSlateBrush Handle = *Painted(TEXT("diamond"));
		Handle.ImageSize = FVector2D(15, 15);
		return S.SetNormalBarImage(*Flat()).SetHoveredBarImage(*Flat()).SetDisabledBarImage(*Flat()).SetBarThickness(1)
			.SetNormalThumbImage(Handle).SetHoveredThumbImage(Handle).SetDisabledThumbImage(Handle);
	}();
	return Style;
}

/** A button that shows it has the keys by its ink alone, not by the engine's focus frame. */
class SInkButton : public SButton
{
public:
	virtual const FSlateBrush* GetFocusBrush() const override { return nullptr; }
};

/** A word of the menu: in capitals, laid on a stroke of ink when it is pointed at, chosen or has the focus. */
class SInk : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SInk) : _Size(22), _Spacing(220), _Lit(false) {}
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ARGUMENT(float, Size)
		SLATE_ARGUMENT(int32, Spacing)
		SLATE_ATTRIBUTE(bool, Lit)
		SLATE_EVENT(FSimpleDelegate, OnPressed)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Lit = Args._Lit;
		Pressed = Args._OnPressed;
		ChildSlot
		[
			SAssignNew(Button, SInkButton).ButtonStyle(&Bare()).IsFocusable(true).OnClicked_Lambda([this] { Pressed.ExecuteIfBound(); return FReply::Handled(); })
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SImage).Image(Painted(TEXT("stroke"))).ColorAndOpacity_Lambda([this] { return FSlateColor(Blood.CopyWithNewOpacity(.92f * Glow)); })
				]
				+ SOverlay::Slot().Padding(26, 7, 30, 5).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(Args._Text).Font(Serif(Args._Size, TEXT("Medium"), Args._Spacing))
						.ColorAndOpacity_Lambda([this] { return FSlateColor(FMath::Lerp(Faded, Bone, FMath::Max(Glow, Near))); })
						.ShadowOffset(FVector2D(0, 1)).ShadowColorAndOpacity(FLinearColor(0, 0, 0, .6f))
				]
			]
		];
	}
	TSharedRef<SWidget> Focusable() const { return Button.ToSharedRef(); }
	virtual void Tick(const FGeometry& Geometry, const double Now, const float Seconds) override
	{
		SCompoundWidget::Tick(Geometry, Now, Seconds);
		const bool bHot = Button->IsHovered() || Button->HasKeyboardFocus();
		Glow = FMath::FInterpTo(Glow, Lit.Get() || bHot ? 1.f : 0.f, Seconds, 14.f);
		Near = FMath::FInterpTo(Near, bHot ? 1.f : 0.f, Seconds, 14.f);
	}

private:
	TSharedPtr<SInkButton> Button;
	TAttribute<bool> Lit;
	FSimpleDelegate Pressed;
	float Glow = 0, Near = 0;
};

TSharedRef<SWidget> Rule(float Width, float Opacity = .8f)
{
	return SNew(SBox).WidthOverride(Width).HeightOverride(Width * 48 / 1024)[ SNew(SImage).Image(Painted(TEXT("rule"))).ColorAndOpacity(Brass.CopyWithNewOpacity(Opacity)) ];
}

TSharedRef<SWidget> Words(const FText& Text, float Size, const FLinearColor& Colour, FName Face = TEXT("Regular"), int32 Spacing = 0)
{
	return SNew(STextBlock).Text(Text).Font(Serif(Size, Face, Spacing)).ColorAndOpacity(Colour).ShadowOffset(FVector2D(0, 1)).ShadowColorAndOpacity(FLinearColor(0, 0, 0, .55f));
}

/** A key as it is printed on the key: a small brass-edged cap. */
TSharedRef<SWidget> Cap(const FText& Key)
{
	static const FSlateRoundedBoxBrush Edge(FLinearColor(0, 0, 0, .55f), FLinearColor(Brass.CopyWithNewOpacity(.85f)), 1.f);
	return SNew(SBorder).BorderImage(&Edge).Padding(FMargin(9, 1, 9, 2)).VAlign(VAlign_Center)
	[
		Words(Key, 17, Bone, TEXT("Medium"), 60)
	];
}

/** Holds a screen and listens for the key that goes back, or for any key at all. */
class SAlMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAlMenu) : _AnyKey(false) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_EVENT(FSimpleDelegate, OnBack)
		SLATE_ARGUMENT(bool, AnyKey)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args)
	{
		Back = Args._OnBack;
		bAny = Args._AnyKey;
		ChildSlot[Args._Content.Widget];
	}
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Key) override
	{
		const FKey K = Key.GetKey();
		if (!bAny && K != EKeys::Escape && K != EKeys::P && K != EKeys::Gamepad_Special_Right && K != EKeys::Gamepad_FaceButton_Right) return FReply::Unhandled();
		Back.ExecuteIfBound();
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override
	{
		if (!bAny) return FReply::Unhandled();
		Back.ExecuteIfBound();
		return FReply::Handled();
	}

private:
	FSimpleDelegate Back;
	bool bAny = false;
};

/** Blur, and lamp-black ink thickest behind the words on the left. */
TSharedRef<SWidget> Backdrop(TFunction<float()> Amount)
{
	return SNew(SOverlay)
		+ SOverlay::Slot()[ SNew(SBackgroundBlur).BlurStrength_Lambda([Amount] { return 9.f * Amount(); }) ]
		+ SOverlay::Slot()
		[
			SNew(SComplexGradient).Orientation(Orient_Vertical).GradientColors_Lambda([Amount]
			{
				const float A = Amount();
				return TArray<FLinearColor>{ Ink.CopyWithNewOpacity(.93f * A), Ink.CopyWithNewOpacity(.74f * A), Ink.CopyWithNewOpacity(.42f * A), Ink.CopyWithNewOpacity(.5f * A) };
			})
		];
}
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
	SAssignNew(Layer, SOverlay)
	+ SOverlay::Slot()
	[
		SNew(SImage).Image(Flat()).Visibility(EVisibility::HitTestInvisible).ColorAndOpacity_Lambda([this] { return FLinearColor(0, 0, 0, Veil); })
	]
	// What the hand can do, on a thin wash of ink.
	+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 84)
	[
		SNew(SBorder).BorderImage(FStyleDefaults::GetNoBrush()).Padding(0).Visibility(EVisibility::HitTestInvisible).ColorAndOpacity_Lambda([this] { return FLinearColor(1, 1, 1, HintShown); })
		[
			SNew(SOverlay)
			+ SOverlay::Slot().Padding(-60, -14)[ SNew(SImage).Image(Painted(TEXT("wash"))).ColorAndOpacity(Ink.CopyWithNewOpacity(.55f)) ]
			+ SOverlay::Slot()[ SAssignNew(HintBox, SBox) ]
		]
	]
	// The name of the place, as one comes in.
	+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(64, 0, 0, 52)
	[
		SNew(SBorder).BorderImage(FStyleDefaults::GetNoBrush()).Padding(0).Visibility(EVisibility::HitTestInvisible)
		.ColorAndOpacity_Lambda([this] { return FLinearColor(1, 1, 1, Panel ? 0.f : FMath::Clamp(FMath::Min(TitleAge - .6f, 5.2f - TitleAge), 0.f, 1.f)); })
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[ Rule(240, .7f) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(4, 2, 0, 0)
			[
				SNew(STextBlock).Font(Serif(38, TEXT("Italic"))).ColorAndOpacity(Bone).ShadowOffset(FVector2D(0, 1)).ShadowColorAndOpacity(FLinearColor(0, 0, 0, .7f)).Text_Lambda([this] { return Place; })
			]
		]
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
		FString Start;
		const bool bStraightIn = FParse::Value(FCommandLine::Get(), TEXT("alstart="), Start);
		Place = FText::FromString(Starts[0].Title);
		for (const auto& S : Starts) if (Start == S.Start) Place = FText::FromString(S.Title);
		if (!bStraightIn) Show(Title());
		else if (FParse::Param(FCommandLine::Get(), TEXT("almenu"))) Open();
		else
		{
			bStarted = true;
			Close();
		}
	}
	Seconds = FMath::Min(Seconds, .05f);
	TitleAge += Seconds;
	PanelAge += Seconds;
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
	// A screen that has lost the keys (a click outside, a window that lost focus) takes them back.
	if (Panel && !Panel->HasAnyUserFocusOrFocusedDescendants()) FSlateApplication::Get().SetAllUserFocus(Default ? Default : Panel, EFocusCause::SetDirectly);
	const FText Now = V->Offer();
	if (!Now.IsEmpty() && !Now.EqualTo(Shown))
	{
		Shown = Now;
		HintBox->SetContent(Hints(Now));
	}
	HintShown = FMath::FInterpTo(HintShown, Now.IsEmpty() || Panel ? 0.f : 1.f, Seconds, 9.f);
}

/** "E to take · Click to push" becomes a key-cap and a word for each. */
TSharedRef<SWidget> AAlScreen::Hints(const FText& Offer) const
{
	static const TSet<FString> Keys = { TEXT("E"), TEXT("F"), TEXT("G"), TEXT("V"), TEXT("C"), TEXT("Click"), TEXT("Space"), TEXT("Shift"), TEXT("Esc") };
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	TArray<FString> Parts;
	Offer.ToString().ParseIntoArray(Parts, TEXT(" · "));
	for (const FString& Part : Parts)
	{
		FString Key, Rest;
		if (!Part.Split(TEXT(" "), &Key, &Rest) || !Keys.Contains(Key))
		{
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(14, 0)[ Words(FText::FromString(Part), 21, Bone, TEXT("Italic")) ];
			continue;
		}
		// What follows the key: the deed, after its last "to" or "for".
		int32 At = Rest.Find(TEXT("to "), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (At != INDEX_NONE && (At == 0 || Rest[At - 1] == ' ')) Rest = Rest.Mid(At + 3);
		else if (Rest.StartsWith(TEXT("for "))) Rest = Rest.Mid(4);
		if (!Rest.IsEmpty()) Rest[0] = FChar::ToUpper(Rest[0]);
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(14, 0, 8, 0)[ Cap(FText::FromString(Key == TEXT("Click") ? TEXT("CLICK") : Key)) ];
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)[ Words(FText::FromString(Rest), 22, Bone) ];
	}
	return Row;
}

void AAlScreen::Visit(int32 Chapter)
{
	Going = Starts[Chapter].Start;
	Place = FText::FromString(Starts[Chapter].Title);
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
	Mode.SetWidgetToFocus(Default ? Default : What);
	PlayerOwner->SetInputMode(Mode);
	PlayerOwner->SetShowMouseCursor(true);
}

void AAlScreen::Open()
{
	Page = EPage::None;
	PanelAge = 0;
	Show(Menu());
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
	PageBox.Reset();
	TitleAge = FMath::Max(TitleAge, 0.f);
	PlayerOwner->SetPause(false);
	PlayerOwner->ResetIgnoreMoveInput();
	PlayerOwner->SetInputMode(FInputModeGameOnly());
	PlayerOwner->SetShowMouseCursor(false);
}

/** Esc: from a page to the list, from the list back to the game, or before the game to the title. */
void AAlScreen::Back()
{
	if (Page != EPage::None)
	{
		if (const TSharedPtr<SWidget>* Opener = Openers.Find(uint8(Page))) Default = *Opener;
		Page = EPage::None;
		if (PageBox) PageBox->SetContent(SNullWidget::NullWidget);
		if (Default) FSlateApplication::Get().SetAllUserFocus(Default, EFocusCause::Navigation);
		Save();
		return;
	}
	if (bStarted) Close();
	else
	{
		PanelAge = 0;
		Show(Title());
	}
}

/** The first screen: the hall behind the blur, the name, and a word that asks for any key. */
TSharedRef<SWidget> AAlScreen::Title()
{
	PanelAge = 0;
	Default.Reset();
	return SNew(SAlMenu).AnyKey(true).OnBack_Lambda([this]
	{
		if (PanelAge < .4f) return; // the key that opened the game
		PanelAge = 0;
		Show(Menu());
	})
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[ SNew(SBackgroundBlur).BlurStrength(12) ]
		+ SOverlay::Slot()[ SNew(SComplexGradient).Orientation(Orient_Horizontal).GradientColors(TArray<FLinearColor>{ Ink.CopyWithNewOpacity(.55f), Ink.CopyWithNewOpacity(.25f), Ink.CopyWithNewOpacity(.8f) }) ]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ Words(LOCTEXT("Name", "AFTERLIGHT"), 108, Bone, TEXT("Medium"), 420) ]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 4, 0, 10)[ Rule(560) ]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ Words(LOCTEXT("Where", "Piscine des Ormes"), 34, Brass, TEXT("Italic"), 40) ]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 120)
		[
			SNew(STextBlock).Text(LOCTEXT("Any", "PRESS ANY KEY")).Font(Serif(20, TEXT("Medium"), 480))
				.ColorAndOpacity_Lambda([this] { return FSlateColor(Bone.CopyWithNewOpacity(.35f + .55f * (.5f + .5f * FMath::Cos(PanelAge * 2.4f)))); })
		]
	];
}

/** The menu: a list down the left, and the page that is open beside it. */
TSharedRef<SWidget> AAlScreen::Menu()
{
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	Default.Reset();
	Openers.Reset();
	auto Item = [&](const FText& Text, EPage Opens, TFunction<void()> Do)
	{
		const TSharedRef<SInk> Word = SNew(SInk).Text(Text).Lit_Lambda([this, Opens] { return Opens != EPage::None && Page == Opens; }).OnPressed_Lambda([Do] { Do(); });
		if (!Default) Default = Word->Focusable();
		if (Opens != EPage::None) Openers.Add(uint8(Opens), Word->Focusable());
		List->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 3)[ Word ];
	};
	Item(bStarted ? LOCTEXT("Resume", "RESUME") : LOCTEXT("Begin", "BEGIN"), EPage::None, [this]
	{
		if (!bStarted) TitleAge = 0;
		bStarted = true;
		Close();
	});
	Item(LOCTEXT("ChaptersItem", "CHAPTERS"), EPage::Chapters, [this] { Page = EPage::Chapters; PageBox->SetContent(Chapters()); });
	Item(LOCTEXT("OptionsItem", "OPTIONS"), EPage::Options, [this] { Page = EPage::Options; PageBox->SetContent(Options()); });
	if (bStarted) Item(LOCTEXT("Over", "START OVER"), EPage::None, [this] { Visit(0); Close(); });
	Item(LOCTEXT("Quit", "QUIT"), EPage::None, [this] { Save(); UKismetSystemLibrary::QuitGame(this, PlayerOwner, EQuitPreference::Quit, false); });

	return SNew(SAlMenu).OnBack_Lambda([this] { Back(); })
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[ Backdrop([this] { return FMath::Clamp(PanelAge * 4, 0.f, 1.f); }) ]
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(FStyleDefaults::GetNoBrush()).Padding(0).ColorAndOpacity_Lambda([this] { return FLinearColor(1, 1, 1, FMath::Clamp(PanelAge * 3.5f, 0.f, 1.f)); })
			[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(84, 0, 40, 0).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(520)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ Words(LOCTEXT("Bar", "AFTERLIGHT"), 44, Bone, TEXT("Medium"), 260) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(2, 0, 0, 0)[ SNew(STextBlock).Font(Serif(22, TEXT("Italic"))).ColorAndOpacity(Brass).Text_Lambda([this] { return Place; }) ]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(-8, 14, 0, 26)[ Rule(380) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(-26, 0, 0, 0)[ List ]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1).Padding(40, 90, 90, 90)[ SAssignNew(PageBox, SBox).VAlign(VAlign_Center) ]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0, 0, 110, 64)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[ Cap(LOCTEXT("EscCap", "ESC")) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 26, 0)[ Words(LOCTEXT("BackWord", "Back"), 19, Faded) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[ Cap(LOCTEXT("EnterCap", "ENTER")) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words(LOCTEXT("Choose", "Choose"), 19, Faded) ]
		]
	];
}

TSharedRef<SWidget> AAlScreen::Chapters()
{
	const TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(0, 1));
	const int32 Count = UE_ARRAY_COUNT(Starts), Rows = (Count + 2) / 3;
	for (int32 I = 0; I < Count; ++I)
		Grid->AddSlot(I / Rows, I % Rows).HAlign(HAlign_Left)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				SNew(SBox).WidthOverride(34)[ Words(FText::AsNumber(I + 1), 16, Brass, TEXT("Italic")) ]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SInk).Text(FText::FromString(Starts[I].Title)).Size(18).Spacing(30).Lit_Lambda([this, I] { return Place.ToString() == Starts[I].Title; }).OnPressed_Lambda([this, I]
				{
					// The scene behind a paused menu must move on to show the new place.
					bStarted = true;
					Visit(I);
					Close();
				})
			]
		];
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Words(LOCTEXT("ChaptersHead", "CHAPTERS"), 30, Bone, TEXT("Medium"), 300) ]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(-8, 6, 0, 14)[ Rule(620, .55f) ]
		+ SVerticalBox::Slot().AutoHeight()[ Grid ];
}

TSharedRef<SWidget> AAlScreen::Options()
{
	AAlVisitor* V = Visitor();
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	auto Row = [&](const FText& Name, const TSharedRef<SWidget>& Control)
	{
		List->AddSlot().AutoHeight()
		[
			SNew(SBox).HeightOverride(56).VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ Words(Name, 22, Bone) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(SBox).WidthOverride(340).HAlign(HAlign_Center)[ Control ] ]
			]
		];
		List->AddSlot().AutoHeight()[ SNew(SBox).HeightOverride(1)[ SNew(SImage).Image(Flat()).ColorAndOpacity(Brass.CopyWithNewOpacity(.14f)) ] ];
	};
	// ‹ value ›: the arrows step through the choices.
	auto Choice = [&](const FText& Name, TFunction<FText()> Say, TFunction<void(int32)> Step)
	{
		auto Arrow = [Step](const TCHAR* Glyph, int32 Way)
		{
			return SNew(SInk).Text(FText::FromString(Glyph)).Size(34).Spacing(0).OnPressed_Lambda([Step, Way] { Step(Way); });
		};
		Row(Name, SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Arrow(TEXT("‹"), -1) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(190).HAlign(HAlign_Center)[ SNew(STextBlock).Font(Serif(21, TEXT("Medium"), 60)).ColorAndOpacity(Brass).Text_Lambda([Say] { return Say(); }) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Arrow(TEXT("›"), 1) ]);
	};
	auto Toggle = [&](const FText& Name, bool& Value)
	{
		bool* B = &Value;
		Choice(Name, [B] { return *B ? LOCTEXT("On", "ON") : LOCTEXT("Off", "OFF"); }, [this, B](int32) { *B = !*B; Apply(); });
	};
	auto Slide = [&](const FText& Name, float& Value, float Min, float Max, const TCHAR* Unit = TEXT(""))
	{
		float* F = &Value;
		Row(Name, SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(200)
				[
					SNew(SSlider).Style(&Groove()).SliderBarColor(Brass.CopyWithNewOpacity(.5f)).SliderHandleColor(Bone).Value_Lambda([=] { return (*F - Min) / (Max - Min); })
						.OnValueChanged_Lambda([=, this](float T) { *F = FMath::GridSnap(Min + T * (Max - Min), .05f); Apply(); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(14, 0, 0, 0)
			[
				SNew(SBox).WidthOverride(70)[ SNew(STextBlock).Font(Serif(19, TEXT("Italic"))).ColorAndOpacity(Brass).Text_Lambda([=] { return FText::FromString(FString::Printf(TEXT("%.3g%s"), *F, Unit)); }) ]
			]);
	};
	switch (Tab)
	{
	case 0:
	{
		Choice(LOCTEXT("Quality", "Quality"), [this] { return Qualities[Quality].Name; }, [this](int32 Way) { Quality = (Quality + Way + UE_ARRAY_COUNT(Qualities)) % UE_ARRAY_COUNT(Qualities); Apply(); });
#if AL_DLSS
		if (UDLSSLibrary::IsDLSSSupported())
		{
			Choice(LOCTEXT("Upscaler", "Upscaling"), [this] { return bDLSS ? LOCTEXT("DLSS", "NVIDIA DLSS") : LOCTEXT("TSR", "UNREAL TSR"); }, [this](int32) { bDLSS = !bDLSS; Apply(); });
			if (UDLSSLibrary::IsDLSSRRSupported())
				Choice(LOCTEXT("RR", "Ray Reconstruction"), [this] { return !bDLSS ? LOCTEXT("NeedsDLSS", "NEEDS DLSS") : bRR ? LOCTEXT("On", "ON") : LOCTEXT("Off", "OFF"); }, [this](int32) { if (bDLSS) { bRR = !bRR; Apply(); } });
		}
#endif
		Toggle(LOCTEXT("VSync", "Vertical sync"), bVSync);
		if (GEngine->GetGameUserSettings()->SupportsHDRDisplayOutput()) Toggle(LOCTEXT("HDR", "HDR output"), bHDR);
		Slide(LOCTEXT("Exposure", "Exposure"), Exposure, -2, 2, TEXT(" EV"));
		Slide(LOCTEXT("Sharpness", "Sharpness"), Sharpness, 0, 1.5f);
		Toggle(LOCTEXT("Shafts", "Light shafts"), bShafts);
		Toggle(LOCTEXT("Reflections", "Reflections"), bReflections);
		Toggle(LOCTEXT("Bounce", "Bounced light"), V->bBounce);
		break;
	}
	case 1:
		Slide(LOCTEXT("Bodycam", "Bodycam lens"), Bodycam, 0, 1);
		Slide(LOCTEXT("Motion", "Body movement"), V->Motion, 0, 1);
		Slide(LOCTEXT("Field", "Field of view"), V->FieldOfView, 55, 100, TEXT("°"));
		Slide(LOCTEXT("Speed", "Mouse speed"), V->LookSpeed, .2f, 2.5f, TEXT("×"));
		Toggle(LOCTEXT("Invert", "Invert look"), V->bInvertLook);
		Toggle(LOCTEXT("Torch", "Flashlight"), V->bTorch);
		Row(LOCTEXT("Photo", "Photograph"), SNew(SInk).Text(LOCTEXT("Still", "SAVE A STILL")).Size(18).Spacing(160).OnPressed_Lambda([] { FScreenshotRequest::RequestScreenshot(false); }));
		break;
	case 2:
		Toggle(LOCTEXT("Sound", "Sound"), bSound);
		Slide(LOCTEXT("Volume", "Volume"), Volume, 0, 1);
		break;
	default:
	{
		const FText Keys[][2] = {
			{ LOCTEXT("KMove", "W A S D"), LOCTEXT("GMove", "Walk") }, { LOCTEXT("KLook", "MOUSE"), LOCTEXT("GLook", "Look") }, { LOCTEXT("KRun", "SHIFT"), LOCTEXT("GRun", "Run, swim faster") },
			{ LOCTEXT("KJump", "SPACE"), LOCTEXT("GJump", "Jump, surface, climb out at the edge") }, { LOCTEXT("KDive", "C"), LOCTEXT("GDive", "Crouch, dive") },
			{ LOCTEXT("KUse", "E"), LOCTEXT("GUse", "Take, work, sit, climb") }, { LOCTEXT("KThrow", "CLICK"), LOCTEXT("GThrow", "Push, throw") },
			{ LOCTEXT("KTorch", "F"), LOCTEXT("GTorch", "Flashlight") }, { LOCTEXT("KBounce", "G"), LOCTEXT("GBounce", "Bounced light") }, { LOCTEXT("KView", "V"), LOCTEXT("GView", "See yourself") },
			{ LOCTEXT("KPause", "ESC"), LOCTEXT("GPause", "Menu") }, { LOCTEXT("KFull", "F11"), LOCTEXT("GFull", "Full screen") } };
		for (const auto& K : Keys)
			List->AddSlot().AutoHeight().Padding(0, 5)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(150).HAlign(HAlign_Left)[ Cap(K[0]) ] ]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ Words(K[1], 21, Bone) ]
			];
	}
	}

	const FText Tabs[] = { LOCTEXT("TPicture", "PICTURE"), LOCTEXT("TCamera", "CAMERA"), LOCTEXT("TSound", "SOUND"), LOCTEXT("TControls", "CONTROLS") };
	const TSharedRef<SHorizontalBox> Strip = SNew(SHorizontalBox);
	for (int32 I = 0; I < UE_ARRAY_COUNT(Tabs); ++I)
	{
		const TSharedRef<SInk> Word = SNew(SInk).Text(Tabs[I]).Size(19).Spacing(260).Lit_Lambda([this, I] { return Tab == I; }).OnPressed_Lambda([this, I]
		{
			Tab = I;
			PageBox->SetContent(Options());
			FSlateApplication::Get().SetAllUserFocus(TabFocus, EFocusCause::Navigation); // the tab just rebuilt, not the list
		});
		if (I == Tab) TabFocus = Word->Focusable();
		Strip->AddSlot().AutoWidth().Padding(0, 0, 6, 0)[ Word ];
	}
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(-26, 0, 0, 0)[ Strip ]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(-8, 4, 0, 10)[ Rule(720, .55f) ]
		+ SVerticalBox::Slot().AutoHeight()[ SNew(SBox).WidthOverride(720).MaxDesiredHeight(600)[ SNew(SScrollBox).ScrollBarVisibility(EVisibility::Collapsed) + SScrollBox::Slot()[ List ] ] ];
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
#if AL_DLSS
	// Ray Reconstruction rides on DLSS: off before it goes, on after it comes. Without it the denoisers and TSR stay.
	if (UDLSSLibrary::IsDLSSSupported())
	{
		const bool bWantRR = bDLSS && bRR && UDLSSLibrary::IsDLSSRRSupported();
		if (UDLSSLibrary::IsDLSSRREnabled() && !bWantRR) UDLSSLibrary::EnableDLSSRR(false);
		if (UDLSSLibrary::IsDLSSEnabled() != bDLSS) UDLSSLibrary::EnableDLSS(bDLSS);
		if (bWantRR && !UDLSSLibrary::IsDLSSRREnabled()) UDLSSLibrary::EnableDLSSRR(true);
	}
#endif
	// Tearing is the default's worst look: the frames wait for the screen unless told not to.
	const bool bSync = S->IsVSyncEnabled() != bVSync;
	if (bSync) S->SetVSyncEnabled(bVSync);
	if (Quality == Drawn)
	{
		if (bSync) S->ApplyNonResolutionSettings();
		return;
	}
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
	Switch(TEXT("VSync"), bVSync);
	Switch(TEXT("DLSS"), bDLSS);
	Switch(TEXT("RayReconstruction"), bRR);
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
