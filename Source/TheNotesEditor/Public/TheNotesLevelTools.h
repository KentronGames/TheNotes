// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "TheNotesLevelTools.generated.h"

/**
 * The notes of the open level as an agent's tools: read them, put one where a beat of the scenario happens, move one, and
 * hold the scenario's document and the level's notes to one another. The workshop's MCP server publishes them by the
 * class meta TheMcpTools, so this plugin needs nothing of the workshop and builds in a project without it. A kind is
 * named by the project's name, a role (goal, path, enemypath) or a point's type (cover, fight...): one vocabulary for every
 * project (Project Settings, #Notes -> Kinds).
 */
UCLASS(meta = (TheMcpTools))
class THENOTESEDITOR_API UTheNotesLevelTools : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    // clang-format off
    UFUNCTION(BlueprintCallable, Category = "The|Notes", meta = (TheMcpTool, TheMcpEffect = "read", ToolTip = "The notes of the open level (The Notes plugin) in their order, grouped by outliner folder: code, what it is (a point's type or the role - goal, path, enemypath - else the kind), title, where it stands, its zone, its condition, the scenario beat it stands for (source), and its id.", Param_Level = "A level's long package name to read from its files instead of the open level, e.g. /Game/Maps/L_Main; empty: the open level.", Param_Kind = "Only notes of this kind - a kind's name, a role or a type; empty: every note."))
    static FString ListLevelNotes(const FString& Level = TEXT(""), const FString& Kind = TEXT(""));

    UFUNCTION(BlueprintCallable, Category = "The|Notes", meta = (TheMcpTool, TheMcpEffect = "update", TheMcpRerun = "idempotent", TheMcpUndo = "transaction", TheMcpVerifiedBy = "none: ListLevelNotes reads the note back; VerifyNotesAgainstSpec holds it to its beat", ToolTip = "Put one note into the open level: the note of this code is changed in place (an empty argument leaves its field as it is), a code the level does not have makes a new note of the kind - a path kind draws a first stretch along +X. The note's file is written at once.", Param_Title = "The one line shown under the mark.", Param_Kind = "The kind: the project's name, a role (goal, path, enemypath) or a point's type (note, fight, enemy, cover, interact, puzzle, line, cutscene, sound, checkpoint, fail).", Param_Location = "Where it stands, in centimetres: 'x,y,z'.", Param_Code = "Its lasting code (G3); empty gives a new note the next free code of its kind's prefix.", Param_Body = "What happens there; empty leaves an existing note's text.", Param_Source = "The scenario beat it stands for: '<document from the project root>#<beat code>', e.g. Docs/Levels/Depot.md#G3.", Param_When = "The condition it happens on, in words.", Param_Folder = "The outliner folder it stands in, e.g. Depot/#Notes; empty leaves it."))
    static FString PutNote(const FString& Title, const FString& Kind, const FString& Location, const FString& Code = TEXT(""), const FString& Body = TEXT(""), const FString& Source = TEXT(""), const FString& When = TEXT(""), const FString& Folder = TEXT(""));

    UFUNCTION(BlueprintCallable, Category = "The|Notes", meta = (TheMcpTool, TheMcpEffect = "update", TheMcpRerun = "idempotent", TheMcpUndo = "transaction", TheMcpVerifiedBy = "none: ListLevelNotes says where it stands", ToolTip = "Move a note of the open level to a place; a path moves whole, its corners with it. The note's file is written at once.", Param_Note = "The note: its code (G3) or its id.", Param_Location = "Where it goes, in centimetres: 'x,y,z'."))
    static FString MoveNote(const FString& Note, const FString& Location);

    UFUNCTION(BlueprintCallable, Category = "The|Notes", meta = (TheMcpTool, TheMcpVerify, ToolTip = "Verify the scenario's document and the open level's notes say the same: every beat of the document (a line starting with its code in brackets, **[G3]** ...) has exactly one note whose source is <doc>#G3, every note naming the document names a beat it has, and no scenario note of the level stands for no beat (paths aside).", Param_Doc = "The scenario document's path from the project's root, as the notes' sources name it, e.g. Docs/Levels/Depot.md."))
    static FString VerifyNotesAgainstSpec(const FString& Doc);
    // clang-format on
};
