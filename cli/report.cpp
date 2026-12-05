// Copyright 2026 ETF2L Contributors, davenonymous

#include "report.hpp"

#include <algorithm>
#include <utility>

namespace gamedata_check {

namespace gr = gamedata_recipes;

namespace {

const char *status_key(ReportLine::Status status) {
	switch (status) {
	case ReportLine::Status::Ok:
		return "ok";
	case ReportLine::Status::Differs:
		return "differs";
	case ReportLine::Status::Written:
		return "written";
	case ReportLine::Status::Skipped:
		return "skipped";
	case ReportLine::Status::Failed:
		return "failed";
	}
	return "";
}

// The text in a column of eight characters, or longer when it does not fit.
std::string padded(const std::string &text) {
	constexpr std::size_t kWidth = 8;
	return text.size() >= kWidth ? text : text + std::string(kWidth - text.size(), ' ');
}

std::string display_name(const gr::OffsetEntry &entry) {
	const gr::Section section = entry.section();
	return section == gr::Section::Offsets ? entry.name : std::string(gr::section_key(section)) + "/" + entry.name;
}

ReportLine line_of(const gr::CheckedValue &value, bool write) {
	const gr::OffsetEntry &entry = *value.entry;
	const auto line = [&](ReportLine::Status status, std::string detail) {
		return ReportLine{status, gr::platform_key(value.platform), entry.game, display_name(entry), std::move(detail)};
	};
	switch (value.verdict) {
	case gr::CheckedValue::Verdict::Ok:
		return line(ReportLine::Status::Ok, entry.value);
	case gr::CheckedValue::Verdict::Differs: {
		const std::string change = entry.value + " -> " + gr::format_like(entry.value, *value.computed);
		if (entry.is_for_every_platform()) {
			return line(ReportLine::Status::Differs, change + " (a key of every platform, never written)");
		}
		return line(write ? ReportLine::Status::Written : ReportLine::Status::Differs, change);
	}
	case gr::CheckedValue::Verdict::Skipped:
		return line(ReportLine::Status::Skipped, value.message);
	case gr::CheckedValue::Verdict::Failed:
		break;
	}
	return line(ReportLine::Status::Failed, value.message);
}

} // namespace

std::string format_line(const ReportLine &line) {
	return padded(status_key(line.status)) + " " + padded(line.platform) + " " + padded(line.game) + " " + line.name +
	       ": " + line.detail;
}

int Report::exit_code() const {
	const auto has = [&](ReportLine::Status status) {
		return std::any_of(lines.begin(), lines.end(), [&](const ReportLine &line) { return line.status == status; });
	};
	if (has(ReportLine::Status::Failed)) {
		return kExitFailed;
	}
	return has(ReportLine::Status::Differs) ? kExitDiffers : kExitEqual;
}

Report make_report(const gr::CheckResult &result, const std::string &gamedata_name, bool write) {
	Report report;
	for (const auto &name : result.orphan_recipes) {
		report.lines.push_back(
		    {ReportLine::Status::Failed, "-", "-", name, "has a recipe but no offset in " + gamedata_name});
	}
	for (const auto &value : result.values) {
		report.lines.push_back(line_of(value, write));
	}
	const auto changed = result.changed_values();
	if (write && !changed.empty()) {
		report.text_to_write = result.gamedata.with_values(changed);
	}
	return report;
}

Report with_write_failure(Report report, const std::string &reason) {
	for (auto &line : report.lines) {
		if (line.status == ReportLine::Status::Written) {
			line.status = ReportLine::Status::Failed;
			line.detail += ", not written: " + reason;
		}
	}
	report.text_to_write.reset();
	return report;
}

} // namespace gamedata_check
