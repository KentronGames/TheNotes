// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "TheNoteRecord.h"

/**
 * The lasting codes of notes - G1, G2, P84: a short name a text can call a note by that does not go stale when the
 * order changes. A kind gives its notes codes when it has a Code Prefix (Project Settings, #Notes -> Kinds); kinds of
 * one prefix count together.
 *
 * A code is kept once given, whoever gave it - the plugin or a person typing one. Two holders of one code - two people
 * added notes on their branches and git merged both - leave it to the oldest; the rest are planned anew.
 */
struct THENOTES_API FTheNoteCodes
{
    /** The prefix a note of this kind is coded under; empty when the kind gives no codes. */
    static FString PrefixOf(FName Kind);

    /** The number a code of this prefix carries (P84 -> 84), 0 when it is not the prefix and digits. */
    static int32 NumberOf(const FString& Code, const FString& Prefix);

    /** The next free code of a prefix among these notes: one above the highest. */
    static FString Next(const TArray<const FTheNoteRecord*>& Notes, const FString& Prefix);

    /**
     * What a pass over the notes of one prefix gives: the index into Notes of each note that needs a code, with the
     * code. A note with none, and every later holder of a repeated code, takes a number above the highest, oldest
     * first; ties fall to the id, so every machine that reads the merged files plans the same codes.
     */
    static TArray<TPair<int32, FString>> Plan(const TArray<const FTheNoteRecord*>& Notes, const FString& Prefix);
};
