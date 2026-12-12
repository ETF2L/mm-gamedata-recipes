// Copyright 2026 ETF2L Contributors, davenonymous

#include "report.hpp"

#include <algorithm>

namespace gamedata_check {

namespace gr = gamedata_recipes;

namespace {

const char *status_key(gr::CheckLine::Status status) {
	switch (status) {
	case gr::CheckLine::Status::Ok:
		return "ok";
	case gr::CheckLine::Status::Differs:
		return "differs";
	case gr::CheckLine::Status::Missing:
		return "missing";
	case gr::CheckLine::Status::Written:
		return "written";
	case gr::CheckLine::Status::Skipped:
		return "skipped";
	case gr::CheckLine::Status::Failed:
		return "failed";
	}
	return "";
}

// The text in a column of eight characters, or longer when it does not fit.
std::string padded(const std::string &text) {
	constexpr std::size_t kWidth = 8;
	return text.size() >= kWidth ? text : text + std::string(kWidth - text.size(), ' ');
}

} // namespace

std::string format_line(const gr::CheckLine &line) {
	const std::string platform = line.platform ? gr::platform_key(*line.platform) : "-";
	const std::string game = line.game.empty() ? "-" : line.game;
	return padded(status_key(line.status)) + " " + padded(platform) + " " + padded(game) + " " + line.name + ": " +
	       line.detail;
}

int exit_code(const std::vector<gr::CheckLine> &lines) {
	const auto has = [&](gr::CheckLine::Status status) {
		return std::any_of(lines.begin(), lines.end(), [&](const gr::CheckLine &line) { return line.status == status; });
	};
	if (has(gr::CheckLine::Status::Failed)) {
		return kExitFailed;
	}
	return has(gr::CheckLine::Status::Differs) || has(gr::CheckLine::Status::Missing) ? kExitDiffers : kExitEqual;
}

} // namespace gamedata_check
