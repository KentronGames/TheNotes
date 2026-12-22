// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Framework/Commands/InputChord.h"
#include "TheNotesSettings.generated.h"

/** The shape of a note's mark in the world. Every mark ships as a PNG in the plugin's Resources/Icons. */
UENUM(BlueprintType)
enum class ETheNoteMark : uint8
{
    /** A round mark with a question in it - the ordinary note. */
    Disc,
    /** A diamond with an exclamation - a point where something is meant to happen. */
    Diamond,
    /** A round mark with an arrow - where a path starts. */
    Arrow,
    /** A diamond with a clapperboard - a cutscene plays here. */
    Cutscene,
    /** A diamond with a speech bubble - a line is said here. */
    Line,
    /** A diamond with a skull - an enemy is here. */
    Enemy,
    /** A diamond with a hand - something is used here. */
    Interact,
    /** A diamond with a speaker - a sound plays here. */
    Sound,
    /** A diamond with a closed eye - a place to hide. */
    Hide,
    /** A diamond with a flag - the game is saved here. */
    Checkpoint,
    /** A diamond with a cross - the player can fail here. */
    Fail
};

/**
 * What a kind of note is in a scenario laid in the level, whatever the project calls it: the words the tools - the
 * notes script, the agents' tools, the lint against the scenario's document - read every project's kinds by.
 */
UENUM(BlueprintType)
enum class ETheNoteRole : uint8
{
    /** No part of a scenario: a developer's note, a question, a reminder. */
    None,
    /** What a place or an encounter is for: one a place, its brief. */
    Goal,
    /** A beat of the scenario - something happens, or is, here. Its Type says what. */
    Point,
    /** The way the player walks through. */
    Path,
    /** A route an enemy walks: drawn like a path, never in the order the player meets the points. */
    EnemyPath
};

/**
 * A kind of note the project names: its look, and whose files it is kept in.
 *
 * A kind exists so that one team can mark the level with something that is not a developer's passing thought -
 * the points of a scenario, the route of a walk - and still have it stored, shown and edited the way notes are.
 */
USTRUCT(BlueprintType)
struct THENOTES_API FTheNoteKind
{
    GENERATED_BODY()

    /** The name stored with every note of this kind. Never rename a kind that has notes: they keep the old name. */
    UPROPERTY(EditAnywhere, Category = "Notes")
    FName Name;

    /** How the kind is called in menus and lists. */
    UPROPERTY(EditAnywhere, Category = "Notes")
    FText DisplayName;

    /** The mark its notes show in the world. */
    UPROPERTY(EditAnywhere, Category = "Notes")
    ETheNoteMark Mark = ETheNoteMark::Disc;

    /** The colour of the mark, and of the route a path of this kind draws. */
    UPROPERTY(EditAnywhere, Category = "Notes")
    FColor Tint = FColor(253, 151, 31);

    /**
     * A directory under the notes directory that holds every note of this kind, whoever wrote it - such as
     * _Scenario. Empty keeps each author's notes in the author's own directory. A shared kind is the team's:
     * one directory per level that everyone writes into, a file per note, while each note still records who wrote it.
     */
    UPROPERTY(EditAnywhere, Category = "Notes")
    FString SharedDirectory;

    /**
     * The name every note of this kind is signed with, whoever writes it - such as Scenario, for notes that are a
     * document's and not a person's. Empty signs each note with its developer. Messages in a note's thread are still
     * signed by whoever writes them.
     */
    UPROPERTY(EditAnywhere, Category = "Notes")
    FString Author;

    /** What the kind is in a scenario: the one vocabulary every project's kinds are read in, whatever their names. */
    UPROPERTY(EditAnywhere, Category = "Notes")
    ETheNoteRole Role = ETheNoteRole::None;

    /**
     * For a Point, what happens there, in the word every project shares: note, fight, enemy, cover, interact, puzzle,
     * line, cutscene, sound, checkpoint, fail. Two projects' kinds of one Type are one thing under two names.
     */
    UPROPERTY(EditAnywhere, Category = "Notes", meta = (EditCondition = "Role == ETheNoteRole::Point"))
    FName Type;

    /**
     * The letter a note of this kind is given its lasting code with - G gives G1, G2... Kinds of one prefix count
     * together. Empty: the kind's notes get no code by themselves.
     */
    UPROPERTY(EditAnywhere, Category = "Notes")
    FString CodePrefix;
};

/**
 * What the whole team shares about notes: where they are kept, what a note looks like in the world,
 * and which actor class carries one. Lives in DefaultGame.ini because a packaged build reads it too.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "#Notes"))
class THENOTES_API UTheNotesSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    virtual FName GetCategoryName() const override { return TEXT("#The"); }

    UTheNotesSettings();

    static const TCHAR* DefaultNotesDirectory() { return TEXT("DevNotes"); }

    /**
     * The amber the plugin's own mark ships as. It is also the tint's default, which is what makes the
     * default the IDENTITY: the shift below is by the difference from this colour, so leaving the setting
     * alone changes no pixel.
     */
    static FColor DefaultIconTint() { return FColor(253, 151, 31); }

    /**
     * Where note files are kept, relative to the project directory. Deliberately outside Content:
     * a note is text a human reads in a diff, not an asset. Note that files outside Content are not
     * staged into a packaged build by any packaging setting, so a shipped build reads a baked copy.
     */
    UPROPERTY(EditAnywhere, config, Category = "Notes", meta = (RelativeToGameDir))
    FString NotesDirectory;

    /**
     * The sprite a note shows in the world. Faces the camera by virtue of being a billboard.
     * Empty means the plugin's own mark, read from its Resources folder rather than shipped as an
     * asset, so a project gets a note that looks like a note without importing anything.
     */
    UPROPERTY(EditAnywhere, config, Category = "Notes")
    TSoftObjectPtr<UTexture2D> NoteSprite;

    /**
     * What colour the plugin's own mark is drawn in. Shared by the team rather than set per developer:
     * the icon is how everyone recognises a note across a scene, so it belongs with the sprite itself.
     *
     * Applies to the built-in mark only. A project that names its own Note Sprite colours that texture
     * when it makes it, and this setting leaves it alone.
     */
    UPROPERTY(EditAnywhere, config, Category = "Notes")
    FColor NoteIconTint;

    /**
     * A colour per collection, for telling one kind of note from another across a scene — a blocker from
     * an idea, say. A collection named here is drawn in its colour; anything else, and every note with no
     * collection at all, takes the tint above.
     *
     * Ships empty, which is what makes the feature invisible until a project wants it.
     */
    UPROPERTY(EditAnywhere, config, Category = "Notes")
    TMap<FString, FColor> CollectionIconTints;

    /** The colour a note of this collection is marked in: its own if it has one, the general tint if not. */
    static FColor ResolvedIconTint(const FString& Collection);

    /**
     * Offers the ordinary note, of no kind: Shift+N and Create DEV Note Here in the viewport's menu. Off in a project
     * whose kinds already have a place for a plain thought, so there is one way to write one. Notes that exist stay.
     */
    UPROPERTY(EditAnywhere, config, Category = "Notes")
    bool bOrdinaryNotes = true;

    /** The kinds of note this project has besides the ordinary one. Ships empty. */
    UPROPERTY(EditAnywhere, config, Category = "Notes", meta = (TitleProperty = "Name"))
    TArray<FTheNoteKind> Kinds;

    /** The kind with this name, or null for an ordinary note and for a name nobody configured. */
    static const FTheNoteKind* FindKind(const FName Kind);

    /** What a note of this kind is in a scenario: None for an ordinary note and for a name nobody configured. */
    static ETheNoteRole RoleOf(const FName Kind);

    /** The first kind of this role (and, for a Point, of this Type when one is given), or null. */
    static const FTheNoteKind* FindKindOfRole(ETheNoteRole Role, FName Type = NAME_None);

    /**
     * The kind a word names: a kind's own name, a role (goal, path, enemypath) or a point's type (cover), case aside.
     * None when the project has no kind for it; an empty word is the ordinary note.
     */
    static const FTheNoteKind* ResolveKind(const FString& Word);

    /**
     * The looks a path arrow can be drawn in - materials of different colours and liveliness (the plugin ships
     * M_NotePath and its instances under /TheNotes/Materials/Looks). A path picks one by name in its settings; the
     * first is what a path that picked none is drawn in. Empty draws every path in the engine's debug colour.
     */
    UPROPERTY(EditAnywhere, config, Category = "Notes")
    TArray<TSoftObjectPtr<class UMaterialInterface>> PathLooks;

    /** The names a path's Look is picked from: the asset names of Path Looks, in their order. */
    UFUNCTION()
    static TArray<FString> GetPathLookNames();

    /** The look a path with this name draws in: the one so named, else the first; null when there are none. */
    static class UMaterialInterface* ResolvePathLook(const FString& Name);

    /**
     * The actor class spawned for a note. A project with its own interaction system points this at
     * a subclass carrying its components; the plugin itself never names another module's types.
     */
    UPROPERTY(EditAnywhere, config, Category = "Notes", meta = (MetaClass = "/Script/TheNotes.TheNote"))
    FSoftClassPath NoteActorClass;

    /**
     * Lets whoever plays the game - in the editor or in a packaged build, Shipping included - press the report key and
     * write what went wrong. The game pauses, and a zip with the text, a picture and everything the game knew at that
     * moment is put on the desktop. Nothing is sent anywhere. Takes effect the next time the game starts.
     */
    UPROPERTY(EditAnywhere, config, Category = "Bug Reports")
    bool bBugReports = false;

    /** The key that opens a bug report in the game. */
    UPROPERTY(EditAnywhere, config, Category = "Bug Reports", meta = (EditCondition = "bBugReports"))
    FInputChord BugReportKey = FInputChord(EModifierKey::Alt, EKeys::B);

    /** The notes directory as a full path. */
    static FString ResolvedNotesDirectory();

    /** The configured note class, or ATheNote when the project has named none. */
    static TSubclassOf<class ATheNote> ResolvedNoteActorClass();
};

/**
 * Who this machine's notes are signed by. Per developer and per project, so it belongs in the user
 * settings ini and not in anything committed — a shared author name would sign everyone's notes
 * with whoever configured the project first.
 */
UCLASS(config = EditorPerProjectUserSettings, meta = (DisplayName = "#Notes (this developer)"))
class THENOTES_API UTheNotesUserSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    virtual FName GetCategoryName() const override { return TEXT("#The"); }

    UTheNotesUserSettings();

    /** The name new notes are signed with. Empty means the account this editor runs under. */
    UPROPERTY(EditAnywhere, config, Category = "Notes")
    FString AuthorName;

    /** The configured author, or the operating system account when none is configured. */
    static FString ResolvedAuthorName();
};
