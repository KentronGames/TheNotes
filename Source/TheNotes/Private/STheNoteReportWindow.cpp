// (c) 2026 Kentron Cowboys. All rights reserved.

#include "STheNoteReportWindow.h"

#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "TheNotesReport"

namespace TheNoteReportWindowLocal
{
const FLinearColor Dim(0.0f, 0.0f, 0.0f, 0.55f);
const FLinearColor Panel(0.012f, 0.012f, 0.014f, 0.97f);
const FLinearColor Quiet(0.55f, 0.55f, 0.55f, 1.0f);

/** Says what the archive holds: the log is promised only by a build that writes one, which Shipping by itself does not. */
FText Contents()
{
#if NO_LOGGING
    return LOCTEXT("ContentsNoLog", "The report is saved to your desktop as one file and is not sent anywhere. It holds a picture of the screen, your place in the game, the saved game, the game's settings, and what this computer is.");
#else
    return LOCTEXT("Contents", "The report is saved to your desktop as one file and is not sent anywhere. It holds a picture of the screen, your place in the game, the saved game, the game's log and settings, and what this computer is.");
#endif
}

const FSlateBrush* White()
{
    return FCoreStyle::Get().GetBrush("GenericWhiteBox");
}
}

void STheNoteReportWindow::Construct(const FArguments& InArgs)
{
    using namespace TheNoteReportWindowLocal;

    OnClosed = InArgs._OnClosed;
    SetCursor(EMouseCursor::Default);

    const auto MakeButton = [this](const FText& Label, const bool bSave)
    {
        return SNew(SButton)
            .ContentPadding(FMargin(18.0f, 8.0f))
            .HAlign(HAlign_Center)
            .IsEnabled_Lambda([this, bSave]() { return !bSave || CanSave(); })
            .OnClicked_Lambda([this, bSave]() { return Close(bSave); })[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).Text(Label)];
    };

    ChildSlot[SNew(SBorder)
            .BorderImage(White())
            .BorderBackgroundColor(Dim)
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)[SNew(SBox).WidthOverride(760.0f)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Panel).Padding(
                28.0f)[SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 20)).ColorAndOpacity(FLinearColor::White).Text(LOCTEXT("Title", "Bug report"))] +
                       SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 14.0f)
                           [SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(Quiet).AutoWrapText(true).Text(LOCTEXT("Hint", "What went wrong, and what did you expect instead?"))] +
                       SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(220.0f)[SAssignNew(TextBox, SMultiLineEditableTextBox).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).AutoWrapText(true).AllowMultiLine(true)]] +
                       SVerticalBox::Slot().AutoHeight().Padding(0.0f, 14.0f, 0.0f, 18.0f)[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).ColorAndOpacity(Quiet).AutoWrapText(true).Text(Contents())] +
                       SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[SNew(SHorizontalBox) + SHorizontalBox::Slot().AutoWidth()[MakeButton(LOCTEXT("Cancel", "Cancel (Esc)"), false)] +
                                                                              SHorizontalBox::Slot().AutoWidth().Padding(12.0f, 0.0f, 0.0f, 0.0f)[MakeButton(LOCTEXT("Save", "Save (Ctrl+Enter)"), true)]]]]]];
}

void STheNoteReportWindow::FocusText()
{
    FSlateApplication::Get().SetAllUserFocus(TextBox, EFocusCause::SetDirectly);
}

FReply STheNoteReportWindow::OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if(Event.GetKey() == EKeys::Escape)
    {
        return Close(false);
    }
    if(Event.GetKey() == EKeys::Enter && Event.IsControlDown())
    {
        return CanSave() ? Close(true) : FReply::Handled();
    }
    return FReply::Unhandled();
}

FReply STheNoteReportWindow::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    // A click past the text would otherwise give the keyboard to the game under the window.
    return FReply::Handled().SetUserFocus(TextBox.ToSharedRef(), EFocusCause::Mouse);
}

bool STheNoteReportWindow::CanSave() const
{
    return TextBox.IsValid() && !TextBox->GetText().ToString().TrimStartAndEnd().IsEmpty();
}

FReply STheNoteReportWindow::Close(const bool bSave)
{
    const FString Text = TextBox->GetText().ToString();
    OnClosed.ExecuteIfBound(bSave, Text);
    return FReply::Handled();
}

void STheNoteReportMessage::Construct(const FArguments& InArgs)
{
    using namespace TheNoteReportWindowLocal;

    SetVisibility(EVisibility::HitTestInvisible);
    ChildSlot.HAlign(HAlign_Center)
        .VAlign(VAlign_Bottom)
        .Padding(0.0f, 0.0f, 0.0f, 60.0f)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Panel).Padding(
            FMargin(20.0f, 12.0f))[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(FLinearColor::White).Justification(ETextJustify::Center).Text(InArgs._Message)]];
}

#undef LOCTEXT_NAMESPACE
