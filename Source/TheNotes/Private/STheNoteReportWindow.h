// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateColor.h"
#include "Widgets/SCompoundWidget.h"

DECLARE_DELEGATE_TwoParams(FOnTheNoteReportClosed, bool /*bSave*/, const FString& /*Text*/);

/** The window over the paused game: what went wrong, Save and Cancel. Takes every key, so the game under it hears none. */
class STheNoteReportWindow : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(STheNoteReportWindow) { }
    SLATE_EVENT(FOnTheNoteReportClosed, OnClosed)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);

    /** Puts the cursor into the text. */
    void FocusText();

    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override { return FReply::Handled(); }
    virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override { return FReply::Handled(); }
    virtual FReply OnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event) override { return FReply::Handled(); }
    virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override { return FReply::Handled(); }
    virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override { return FReply::Handled(); }

private:
    bool CanSave() const;
    FReply Close(bool bSave);

    TSharedPtr<class SMultiLineEditableTextBox> TextBox;
    FOnTheNoteReportClosed OnClosed;
};

/** A line at the bottom of the screen that takes no input: where the archive is. */
class STheNoteReportMessage : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(STheNoteReportMessage) { }
    SLATE_ARGUMENT(FText, Message)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);
};
