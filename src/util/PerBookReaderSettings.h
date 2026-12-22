#pragma once

#include <ArduinoJson.h>

#include <cstdint>
#include <string>

namespace per_book {

// Per-book reader settings override (CrossInk port). While a book is open
// with the opt-in setting on, the reader fields below live in SETTINGS as
// usual -- every existing editor keeps working -- but they belong to the
// book: begin() snapshots the global values and applies the book's saved
// differences from <cachePath>/per-book-settings.json, and
// saveAndRestore() writes back only the fields that differ from global
// and puts the global values back. A field the reader never touched
// keeps following the global choice, exactly like CrossInk.
//
// The global settings file is protected while a book is open:
// CrossPointSettings::toJson() substitutes the snapshot for these fields
// (substituteGlobalIntoJson), so any saveToFile() from inside the reader
// persists the global values, never the book's override.
bool begin(const std::string& cachePath);
bool active();
// Write the current differences without restoring (sleep path: deep
// sleep resets RAM, and the global file was never polluted).
void save();
// Write differences, restore global values, end the session.
void saveAndRestore();
// True when this cache dir holds a per-book override file. Prepare Books
// While Charging skips such books: it builds with the global spec, and a
// section cache built for the wrong spec is discarded on open.
bool hasOverrideFile(const std::string& cachePath);
void substituteGlobalIntoJson(JsonDocument& doc);

}  // namespace per_book
