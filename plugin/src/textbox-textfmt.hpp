/*
 * textbox-textfmt.hpp — color and text formatting helpers for Textbox (v3).
 *
 * Purpose:
 *   - Converts hex color codes (#RRGGBB) into 32-bit color values (0xRRGGBB).
 *   - Checks whether a card contains visible text (rows 1 to 3).
 *
 * Note: header-only, free of libobs; used in standalone tests (test-textfmt).
 */

#pragma once

#include "textbox-state.hpp"

#include <cstdint>
#include <string>

/**
 * Converts a "#RRGGBB" string into a 32-bit RGB value.
 *
 * @param hex - hexadecimal color string.
 * @param fallback - replacement value for an invalid format.
 * @returns 24-bit RGB integer value.
 */
inline uint32_t parse_hex_color(const std::string &hex, uint32_t fallback)
{
	// Normalize the #RGB short form (CSS) to #RRGGBB.
	std::string full = hex;
	if (full.size() == 4 && full[0] == '#') {
		std::string expanded;
		expanded.reserve(7);
		expanded += '#';
		for (size_t i = 1; i < 4; ++i) {
			expanded += full[i];
			expanded += full[i];
		}
		full = expanded;
	}
	if (full.size() != 7 || full[0] != '#')
		return fallback;

	uint32_t value = 0;
	for (size_t i = 1; i < 7; ++i) {
		const unsigned char ch = static_cast<unsigned char>(full[i]);
		uint32_t nibble = 0;
		if (ch >= '0' && ch <= '9') {
			nibble = static_cast<uint32_t>(ch - '0');
		} else if (ch >= 'a' && ch <= 'f') {
			nibble = static_cast<uint32_t>(ch - 'a' + 10);
		} else if (ch >= 'A' && ch <= 'F') {
			nibble = static_cast<uint32_t>(ch - 'A' + 10);
		} else {
			return fallback;
		}
		value = (value << 4) | nibble;
	}

	return value & 0xFFFFFFu;
}

// Converts alpha (0–255) to a rounded percentage (0–100).
inline int opacity_pct(int alpha_0_255)
{
	int clamped = alpha_0_255;
	if (clamped < 0)
		clamped = 0;
	else if (clamped > 255)
		clamped = 255;

	return (clamped * 100 + 127) / 255;
}

// Builds the display text from zeile1..zeile3 (empty rows are skipped).
inline std::string card_text(const TextboxCard &card)
{
	std::string out;
	const std::string *lines[3] = {&card.zeile1, &card.zeile2, &card.zeile3};
	for (const std::string *line : lines) {
		if (line->empty())
			continue;
		if (!out.empty())
			out += '\n';
		out += *line;
	}
	return out;
}
