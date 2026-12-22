// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotesEditorModule.h"

#include "ContentBrowserMenuContexts.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "LevelEditor.h"
#include "ToolMenus.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "AssetRegistry/AssetData.h"
#include "Dialogs/Dialogs.h"
#include "Engine/World.h"
#include "Framework/Commands/Commands.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"

#include "STheNotesBrowser.h"
#include "TheNotesEditorStyle.h"
#include "TheNotesReportOpener.h"
#include "TheNotesEditorSubsystem.h"
#include "TheNotesModule.h"
#include "TheNotesSettings.h"
#include "TheNotesViewportLabels.h"
#include "Engine/Selection.h"

#define LOCTEXT_NAMESPACE "TheNotesEditor"

/**
 * The plugin's commands, so the editor owns their key bindings.
 *
 * Declared rather than hard-bound: a chord registered this way appears in Editor Preferences → Keyboard
 * Shortcuts under «The Notes», where a project whose Shift+N already means something else can move it.
 */
class FTheNotesCommands : public TCommands<FTheNotesCommands>
{
public:
    FTheNotesCommands() : TCommands<FTheNotesCommands>(TEXT("TheNotes"), LOCTEXT("CommandsContext", "The Notes"), NAME_None, FTheNotesEditorStyle::StyleName()) { }

    virtual void RegisterCommands() override
    {
        UI_COMMAND(CreateNoteHere, "Create DEV Note Here", "Puts a developer note where the cursor is pointing", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Shift, EKeys::N));
        UI_COMMAND(TogglePin, "Pin DEV Note", "Keeps the note under the cursor open while you work on what it is about", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Shift, EKeys::P));
        UI_COMMAND(ShowAllNotes, "Show All DEV Notes", "Shows every note's title at once instead of only the one under the cursor", EUserInterfaceActionType::ToggleButton, FInputChord());
    }

    TSharedPtr<FUICommandInfo> CreateNoteHere;
    TSharedPtr<FUICommandInfo> TogglePin;
    TSharedPtr<FUICommandInfo> ShowAllNotes;
};

namespace TheNotesEditorLocal
{
static const FName BrowserTabName("TheNotesBrowser");
static const FName SectionName("TheNotes");

/** The two viewport menus a note can be created from: with something selected, and with nothing. */
static const TCHAR* ContextMenus[] = {TEXT("LevelEditor.ActorContextMenu"), TEXT("LevelEditor.EmptySelectionContextMenu")};

/** The content browser's right-click menu over assets, where a comment on an asset is written from. */
static const TCHAR* AssetContextMenu = TEXT("ContentBrowser.AssetContextMenu");

/** Room for a paragraph without room for an essay — a comment is a thought, not a document. */
static constexpr float CommentBoxWidth = 480.0f;
static constexpr float CommentBoxHeight = 160.0f;

/** How far down the cursor ray a note lands when the ray hits nothing at all. */
static constexpr double UnobstructedDistance = 1000.0;

UTheNotesEditorSubsystem* Subsystem()
{
    return GEditor ? GEditor->GetEditorSubsystem<UTheNotesEditorSubsystem>() : nullptr;
}

/**
 * Where a note goes when the command came from a key rather than from a right-click.
 *
 * `GEditor->ClickLocation` is what the context-menu entry reads, and it is the last place the mouse was
 * CLICKED — right for a menu that was opened by that click, wrong for a key pressed some time later
 * while the cursor has moved on. So the ray under the cursor is traced instead, and a ray that hits
 * nothing puts the note out in front of the camera rather than at the world origin.
 */
FVector CursorPlacement()
{
    FEditorViewportClient* Client = GEditor ? static_cast<FEditorViewportClient*>(GEditor->GetActiveViewport()->GetClient()) : nullptr;
    UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
    if(!Client || !World)
    {
        return GEditor ? GEditor->ClickLocation : FVector::ZeroVector;
    }

    const FViewportCursorLocation Cursor = Client->GetCursorWorldLocationFromMousePos();
    const FVector Start = Cursor.GetOrigin();
    const FVector End = Start + Cursor.GetDirection() * HALF_WORLD_MAX;

    FHitResult Hit;
    if(World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic))
    {
        return Hit.Location;
    }
    return Start + Cursor.GetDirection() * UnobstructedDistance;
}

void CreateNoteAtClickLocation()
{
    if(UTheNotesEditorSubsystem* Notes = Subsystem())
    {
        // The editor caches the click point for exactly this purpose — it is what the engine's own
        // "place actor here" entries read.
        Notes->CreateNoteAt(GEditor->ClickLocation);
    }
}

/** How long the first stretch of a new path is: long enough to read its direction, short enough to drag into shape. */
static constexpr double FirstStretch = 400.0;

/**
 * A note of a project's kind where the menu was opened, in the folder of the selected actor (so it lands in the place
 * being marked). A path kind draws a first stretch along the camera's flat forward, dragged and Alt-dragged into shape.
 */
void CreateNoteOfKindAtClick(const FName Kind)
{
    UTheNotesEditorSubsystem* Notes = Subsystem();
    if(!Notes || !GEditor)
    {
        return;
    }
    FName Folder;
    TArray<AActor*> Selected;
    GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
    if(Selected.Num() == 1)
    {
        Folder = Selected[0]->GetFolderPath();
    }

    const FVector Location = GEditor->ClickLocation;
    const ETheNoteRole Role = UTheNotesSettings::RoleOf(Kind);
    if(Role == ETheNoteRole::Path || Role == ETheNoteRole::EnemyPath)
    {
        FVector Forward = FVector::ForwardVector;
        if(const FEditorViewportClient* Client = GEditor->GetActiveViewport() ? static_cast<FEditorViewportClient*>(GEditor->GetActiveViewport()->GetClient()) : nullptr)
        {
            Forward = Client->GetViewRotation().Vector().GetSafeNormal2D();
        }
        Notes->CreatePath({Location, Location + (Forward.IsNearlyZero() ? FVector::ForwardVector : Forward) * FirstStretch}, Kind, Folder);
        return;
    }
    Notes->CreateNoteOfKind(Location, Kind, Folder);
}

/** The menu of the project's kinds, by role: a goal, the points by type, the paths. */
void FillKindsMenu(UToolMenu* Menu)
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    FToolMenuSection& Section = Menu->AddSection(TEXT("Kinds"));
    for(const FTheNoteKind& Kind : Settings->Kinds)
    {
        const FText Label = Kind.DisplayName.IsEmpty() ? FText::FromName(Kind.Name) : Kind.DisplayName;
        const FText Role = StaticEnum<ETheNoteRole>()->GetDisplayValueAsText(Kind.Role);
        const FText Tooltip = Kind.Role == ETheNoteRole::None ? FText::FromName(Kind.Name)
                              : Kind.Type.IsNone()            ? FText::Format(LOCTEXT("KindRoleTooltip", "{0} - {1}"), FText::FromName(Kind.Name), Role)
                                                              : FText::Format(LOCTEXT("KindTypeTooltip", "{0} - {1}, {2}"), FText::FromName(Kind.Name), Role, FText::FromName(Kind.Type));
        Section.AddMenuEntry(Kind.Name, Label, Tooltip, FSlateIcon(FTheNotesEditorStyle::StyleName(), "TheNotes.TabIcon"), FUIAction(FExecuteAction::CreateStatic(&CreateNoteOfKindAtClick, Kind.Name)));
    }
}

bool OffersOrdinaryNotes()
{
    return GetDefault<UTheNotesSettings>()->bOrdinaryNotes;
}

void AssignCodes()
{
    if(UTheNotesEditorSubsystem* Notes = Subsystem())
    {
        const int32 Given = Notes->AssignCodes();
        UE_LOG(LogTheNotes, Log, TEXT("%d note(s) given a code"), Given);
    }
}

void CreateNoteAtCursor()
{
    if(UTheNotesEditorSubsystem* Notes = Subsystem())
    {
        Notes->CreateNoteAt(CursorPlacement());
    }
}

/**
 * Asks for the comment and answers what was typed, empty when nothing was.
 *
 * Modal because the write happens the moment it closes: a dialog that answered later would have to
 * keep the selection somewhere in the meantime, and the selection is the very thing the developer is
 * about to change. Only the OK button commits — a window closed by its cross runs no delegate, so the
 * text stays empty and nothing is written, which is what closing a dialog is supposed to mean.
 */
FString AskForComment(int32 AssetCount)
{
    FString Text;

    const TSharedRef<SMultiLineEditableTextBox> Box = SNew(SMultiLineEditableTextBox).AutoWrapText(true).HintText(LOCTEXT("CommentHint", "What is wrong with it, or what has to happen to it"));

    SGenericDialogWidget::FArguments Arguments;
    Arguments.OnOkPressed_Lambda([&Box, &Text]() { Text = Box->GetText().ToString(); });

    const FText Title = AssetCount == 1 ? LOCTEXT("CommentOnAsset", "Comment on this asset") : FText::Format(LOCTEXT("CommentOnAssets", "Comment on {0} assets"), FText::AsNumber(AssetCount));

    SGenericDialogWidget::OpenDialog(Title, SNew(SBox).WidthOverride(CommentBoxWidth).HeightOverride(CommentBoxHeight)[Box], Arguments, /*bAsModalDialog*/ true);

    return Text.TrimStartAndEnd();
}

/** Writes one comment onto every asset that was right-clicked. */
void CommentOnAssets(TArray<FAssetData> Assets)
{
    UTheNotesEditorSubsystem* Notes = Subsystem();
    if(!Notes || Assets.Num() == 0)
    {
        return;
    }

    const FString Text = AskForComment(Assets.Num());
    if(Text.IsEmpty())
    {
        return;
    }

    TArray<FString> PackageNames;
    PackageNames.Reserve(Assets.Num());
    for(const FAssetData& Asset : Assets)
    {
        PackageNames.Add(Asset.PackageName.ToString());
    }

    Notes->CommentOnAssets(PackageNames, Text);
}

void ReloadNotes()
{
    if(UTheNotesEditorSubsystem* Notes = Subsystem())
    {
        Notes->Reload();
    }
}

// The manual way out when the watcher cannot see the change — a network share, a checkout restored
// underneath the editor, a platform whose file notifications the engine does not implement.
static FAutoConsoleCommand ReloadCommand(TEXT("TheNotes.Reload"), TEXT("Read the open level's note files again, picking up notes that arrived from source control."), FConsoleCommandDelegate::CreateStatic(&ReloadNotes));

/** The path is everything after the command: an archive's name holds the words of the report, spaces and all. */
void OpenReport(const TArray<FString>& Words)
{
    const FString Path = FString::Join(Words, TEXT(" ")).TrimQuotes();
    FString Error;
    if(FTheNotesReportOpener::Open(Path, Error))
    {
        UE_LOG(LogTheNotes, Display, TEXT("Opened the bug report %s"), *Path);
    }
    else
    {
        UE_LOG(LogTheNotes, Warning, TEXT("Cannot open the bug report %s: %s"), *Path, *Error);
    }
}

static FAutoConsoleCommand OpenReportCommand(
    TEXT("TheNotes.OpenReport"), TEXT("Open the zip of a bug report written in the game: its level, its camera, a note with its text. TheNotes.OpenReport <path>"), FConsoleCommandWithArgsDelegate::CreateStatic(&OpenReport));
}

void FTheNotesEditorModule::StartupModule()
{
    FTheNotesEditorStyle::Register();
    FTheNotesCommands::Register();

    ViewportLabels = MakeUnique<FTheNotesViewportLabels>();
    ViewportLabels->Register();

    BindCommands();

    FGlobalTabmanager::Get()
        ->RegisterNomadTabSpawner(TheNotesEditorLocal::BrowserTabName, FOnSpawnTab::CreateRaw(this, &FTheNotesEditorModule::SpawnBrowserTab))
        .SetDisplayName(LOCTEXT("BrowserTabTitle", "DEV Notes"))
        .SetTooltipText(LOCTEXT("BrowserTabTooltip", "Every developer note in the project, and where it stands"))
        .SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory())
        .SetIcon(FSlateIcon(FTheNotesEditorStyle::StyleName(), "TheNotes.TabIcon"));

    UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FTheNotesEditorModule::RegisterMenus));
}

void FTheNotesEditorModule::ShutdownModule()
{
    UToolMenus::UnRegisterStartupCallback(this);
    UToolMenus::UnregisterOwner(this);

    FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TheNotesEditorLocal::BrowserTabName);

    if(ViewportLabels.IsValid())
    {
        ViewportLabels->Unregister();
        ViewportLabels.Reset();
    }

    FTheNotesCommands::Unregister();
    FTheNotesEditorStyle::Unregister();
}

void FTheNotesEditorModule::BindCommands()
{
    // Bound into the level editor's own command list, which is the one that is listening while the
    // viewport has focus — a list of our own would need a widget to attach it to and would answer only
    // while that widget had focus.
    FLevelEditorModule& LevelEditor = FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
    const TSharedRef<FUICommandList> Actions = LevelEditor.GetGlobalLevelEditorActions();
    const FTheNotesCommands& Commands = FTheNotesCommands::Get();

    Actions->MapAction(Commands.CreateNoteHere, FExecuteAction::CreateStatic(&TheNotesEditorLocal::CreateNoteAtCursor), FCanExecuteAction::CreateStatic(&TheNotesEditorLocal::OffersOrdinaryNotes));

    Actions->MapAction(Commands.TogglePin, FExecuteAction::CreateRaw(this, &FTheNotesEditorModule::TogglePin));

    Actions->MapAction(Commands.ShowAllNotes, FExecuteAction::CreateRaw(this, &FTheNotesEditorModule::ToggleShowAll), FCanExecuteAction(), FIsActionChecked::CreateRaw(this, &FTheNotesEditorModule::IsShowingAll));
}

void FTheNotesEditorModule::TogglePin()
{
    if(ViewportLabels.IsValid())
    {
        ViewportLabels->TogglePinnedToHovered();
    }
}

void FTheNotesEditorModule::ToggleShowAll()
{
    if(ViewportLabels.IsValid())
    {
        ViewportLabels->SetShowAll(!ViewportLabels->IsShowingAll());
    }
}

bool FTheNotesEditorModule::IsShowingAll() const
{
    return ViewportLabels.IsValid() && ViewportLabels->IsShowingAll();
}

void FTheNotesEditorModule::RegisterMenus()
{
    FToolMenuOwnerScoped OwnerScoped(this);

    const FTheNotesCommands& Commands = FTheNotesCommands::Get();

    for(const TCHAR* MenuName : TheNotesEditorLocal::ContextMenus)
    {
        UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(FName(MenuName));
        if(!Menu)
        {
            continue;
        }

        FToolMenuSection& Section = Menu->FindOrAddSection(TheNotesEditorLocal::SectionName, LOCTEXT("NotesSection", "DEV Notes"));

        // Its own entry rather than the command's: this one places the note where the menu was opened,
        // and the command places it under the cursor. Same intent, two different right answers.
        Section.AddMenuEntry(TEXT("CreateDevNoteHere"),
            LOCTEXT("CreateDevNoteHere", "Create DEV Note Here"),
            LOCTEXT("CreateDevNoteHereTooltip", "Puts a developer note at this point in the scene"),
            FSlateIcon(FTheNotesEditorStyle::StyleName(), "TheNotes.TabIcon"),
            FUIAction(FExecuteAction::CreateStatic(&TheNotesEditorLocal::CreateNoteAtClickLocation), FCanExecuteAction(), FIsActionChecked(), FIsActionButtonVisible::CreateStatic(&TheNotesEditorLocal::OffersOrdinaryNotes)));

        // The project's kinds - a scenario's goal, points and paths - so a level is marked by hand in any project,
        // without a window of its own. Shown only where the project has named kinds.
        if(GetDefault<UTheNotesSettings>()->Kinds.Num() > 0)
        {
            Section.AddSubMenu(TEXT("CreateNoteOfKind"),
                LOCTEXT("CreateNoteOfKind", "Create Note of Kind"),
                LOCTEXT("CreateNoteOfKindTooltip", "Puts a note of one of the project's kinds (Project Settings, #Notes -> Kinds) at this point; a path starts here"),
                FNewToolMenuDelegate::CreateStatic(&TheNotesEditorLocal::FillKindsMenu),
                false,
                FSlateIcon(FTheNotesEditorStyle::StyleName(), "TheNotes.TabIcon"));
            Section.AddMenuEntry(TEXT("AssignNoteCodes"),
                LOCTEXT("AssignNoteCodes", "Give Notes Their Codes"),
                LOCTEXT("AssignNoteCodesTooltip", "Gives every note of a coded kind that has no code, or shares one with an older note, the next free code of its prefix"),
                FSlateIcon(),
                FUIAction(FExecuteAction::CreateStatic(&TheNotesEditorLocal::AssignCodes)));
        }

        Section.AddMenuEntryWithCommandList(Commands.ShowAllNotes, FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor")).GetGlobalLevelEditorActions());
        Section.AddMenuEntryWithCommandList(Commands.TogglePin, FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor")).GetGlobalLevelEditorActions());
    }

    RegisterAssetMenu();
}

void FTheNotesEditorModule::RegisterAssetMenu()
{
    UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(FName(TheNotesEditorLocal::AssetContextMenu));
    if(!Menu)
    {
        return;
    }

    FToolMenuSection& Section = Menu->FindOrAddSection(TheNotesEditorLocal::SectionName, LOCTEXT("NotesSection", "DEV Notes"));

    // A dynamic entry rather than a static one, because the entry has to carry the assets that were
    // right-clicked, and those are known only when the menu is built. The context is also what says
    // whether there is anything to comment on at all.
    Section.AddDynamicEntry(TEXT("AddComment"),
        FNewToolMenuSectionDelegate::CreateLambda(
            [](FToolMenuSection& InSection)
            {
                const UContentBrowserAssetContextMenuContext* Context = InSection.FindContext<UContentBrowserAssetContextMenuContext>();
                if(!Context || Context->SelectedAssets.Num() == 0)
                {
                    return;
                }

                InSection.AddMenuEntry(TEXT("AddComment"),
                    LOCTEXT("AddComment", "Add Comment"),
                    LOCTEXT("AddCommentTooltip", "Writes a comment about this asset into the DEV Notes store, where a person or an agent reads it without opening the editor"),
                    FSlateIcon(FTheNotesEditorStyle::StyleName(), "TheNotes.TabIcon"),
                    FUIAction(FExecuteAction::CreateStatic(&TheNotesEditorLocal::CommentOnAssets, Context->SelectedAssets)));
            }));
}

TSharedRef<SDockTab> FTheNotesEditorModule::SpawnBrowserTab(const FSpawnTabArgs& Args)
{
    return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(STheNotesBrowser)];
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FTheNotesEditorModule, TheNotesEditor)
