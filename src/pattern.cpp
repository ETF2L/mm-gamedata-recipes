// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/pattern.hpp"

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

#include <cstdint>
#include <new>
#include <stdexcept>

namespace gamedata_recipes {

namespace {

struct FreeCode {
	void operator()(pcre2_code *code) const { pcre2_code_free(code); }
};
struct FreeCompileContext {
	void operator()(pcre2_compile_context *context) const { pcre2_compile_context_free(context); }
};
struct FreeMatchContext {
	void operator()(pcre2_match_context *context) const { pcre2_match_context_free(context); }
};
struct FreeMatchData {
	void operator()(pcre2_match_data *data) const { pcre2_match_data_free(data); }
};

// How far a match may go before it fails: calls of the matching function,
// nesting of backtracking points, and the memory of those (KiB). Generous
// for a function's listing, small enough for a running server.
constexpr std::uint32_t kMatchLimit = 10'000'000;
constexpr std::uint32_t kDepthLimit = 1'000'000;
constexpr std::uint32_t kHeapLimitKib = 256 * 1024;

std::string pcre2_message(int error_code) {
	PCRE2_UCHAR text[256];
	const int length = pcre2_get_error_message(error_code, text, sizeof(text));
	if (length < 0) {
		return "PCRE2 error " + std::to_string(error_code);
	}
	return std::string(reinterpret_cast<const char *>(text), static_cast<std::size_t>(length));
}

} // namespace

struct Pattern::Code {
	std::unique_ptr<pcre2_code, FreeCode> code;
};

Pattern Pattern::compile(std::string source) {
	const std::unique_ptr<pcre2_compile_context, FreeCompileContext> context(pcre2_compile_context_create(nullptr));
	if (!context) {
		throw std::bad_alloc();
	}
	pcre2_set_newline(context.get(), PCRE2_NEWLINE_LF);
	int error_code = 0;
	PCRE2_SIZE error_offset = 0;
	std::unique_ptr<pcre2_code, FreeCode> compiled(pcre2_compile(reinterpret_cast<PCRE2_SPTR>(source.data()),
	                                                             source.size(), PCRE2_MULTILINE, &error_code,
	                                                             &error_offset, context.get()));
	if (!compiled) {
		throw PatternError("is not a valid regex: " + pcre2_message(error_code) + " at offset " +
		                   std::to_string(error_offset));
	}
	std::uint32_t capture_count = 0;
	pcre2_pattern_info(compiled.get(), PCRE2_INFO_CAPTURECOUNT, &capture_count);
	if (capture_count < 1) {
		throw PatternError("needs a capture group around the value");
	}
	return Pattern(std::move(source), std::make_shared<const Code>(Code{std::move(compiled)}));
}

std::vector<PatternMatch> Pattern::find_all(std::string_view subject, const std::string &subject_name) const {
	const pcre2_code *code = code_->code.get();
	const std::unique_ptr<pcre2_match_data, FreeMatchData> data(pcre2_match_data_create_from_pattern(code, nullptr));
	const std::unique_ptr<pcre2_match_context, FreeMatchContext> context(pcre2_match_context_create(nullptr));
	if (!data || !context) {
		throw std::bad_alloc();
	}
	pcre2_set_match_limit(context.get(), kMatchLimit);
	pcre2_set_depth_limit(context.get(), kDepthLimit);
	pcre2_set_heap_limit(context.get(), kHeapLimitKib);

	const auto text = reinterpret_cast<PCRE2_SPTR>(subject.data());
	std::vector<PatternMatch> matches;
	PCRE2_SIZE start = 0;
	std::uint32_t options = 0;
	while (start <= subject.size()) {
		const int result = pcre2_match(code, text, subject.size(), start, options, data.get(), context.get());
		if (result == PCRE2_ERROR_NOMATCH && options != 0) {
			// Nothing but the empty match fits here: go on after this character.
			options = 0;
			++start;
			continue;
		}
		if (result == PCRE2_ERROR_NOMATCH) {
			break;
		}
		if (result < 0) {
			throw PatternError("pattern " + source_ + " fails in " + subject_name + ": " + pcre2_message(result));
		}
		const PCRE2_SIZE *ovector = pcre2_get_ovector_pointer(data.get());
		if (ovector[2] == PCRE2_UNSET) {
			matches.emplace_back(std::nullopt);
		} else {
			matches.emplace_back(Capture{ovector[2], std::string(subject.substr(ovector[2], ovector[3] - ovector[2]))});
		}
		start = ovector[1];
		options = ovector[0] == ovector[1] ? PCRE2_NOTEMPTY_ATSTART | PCRE2_ANCHORED : 0;
	}
	return matches;
}

PatternMatch Pattern::find_nth(std::string_view subject, const std::string &subject_name,
                               std::optional<unsigned> nth) const {
	if (nth && *nth == 0) {
		throw std::invalid_argument("matches count from 1, there is no match 0");
	}
	const std::vector<PatternMatch> matches = find_all(subject, subject_name);
	const std::string found =
	    "pattern " + source_ + " matches " + std::to_string(matches.size()) + " time(s) in " + subject_name;
	if (!nth && matches.size() != 1) {
		throw PatternError(found + ", once without \"nth\"");
	}
	if (nth && matches.size() < *nth) {
		throw PatternError(found + ", match " + std::to_string(*nth) + " was asked for");
	}
	return matches[nth ? *nth - 1 : 0];
}

} // namespace gamedata_recipes
