// finds a name in a long list
#pragma once
#include <stddef.h>
#include <string>

struct ImGuiTextFilter;

// a list with more rows gets a search
static constexpr size_t SearchedRows = 10;

// next to a heading
static constexpr float SearchWidth = 320;

struct ListSearch { char Text[64]; };

// the text field, with a cross to clear it. call it right before the list, that goes to its top when the text changes.
// true if the window should scroll to the list: the field was used, or a controller came to it. that one can only go on
// to a list that is in view
bool ListSearch_Draw(ListSearch& search, const char* hint, float width);
// the same for imgui's filter, which also takes "a,b" and "-c". true if it changed
bool ListSearch_DrawFilter(ImGuiTextFilter& filter, const char* hint, float width);
// in the list, if no name matches
void ListSearch_DrawNothing();
// what the keyboard can't type, or only slowly, doesn't matter: large letters, accents, and the ™ in names of games
bool ListSearch_Matches(const ListSearch& search, const std::string& name);
