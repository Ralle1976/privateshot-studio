#pragma once

// Card number glued onto its label, and the shape of a printed card.
//
// Measured on Windows.Media.Ocr: a label one pixel ahead of the card comes back
// glued to its first group ('Kartennummer:5555 4444 3333 1111'), and the card rule
// that starts at a pure digit word then left the whole number readable.
// Pure string logic: no Win32, no network DLLs.
// The cross-platform mirror is src/pipeline/pii_patterns.py::klebte_ziffern and
// src/pipeline/span_rules.py::_vierer_bloecke / _ist_kartenblock.

#include <string>
#include <vector>

namespace privateshot {

// A word that is only digits and hyphens: its digits and its printed groups
// ('4012-8888-8888-1881' -> '4012888888881881', 4 4 4 4). False for any other character.
bool ParseDigitRun(const std::string& word, std::string& out_digits, std::vector<int>& out_groups);

// Splits a digit run glued behind a label ('kartennummer:5555' -> 'kartennummer:' / '5555').
// One digit and one letter are enough: the card verdict over the whole run decides.
bool SplitGluedDigitRun(const std::string& word, std::string& out_label, std::string& out_run);

// True when sixteen digits are printed in blocks of four. The groups are walked
// greedily: a group that is a multiple of four fills whole blocks, smaller ones
// have to sum to exactly four. {4,4,4,4}, {12,4}, {8,8} and {4,4,4,1,1,1,1} are
// shapes; {16} prints no group at all, {4,4,4,5,1} is not a shape.
bool IsCardShape(const std::string& digits, const std::vector<int>& groups);

// Returns 0 when the module behaves as specified.
int RunCardGlueSelfTest();

} // namespace privateshot
