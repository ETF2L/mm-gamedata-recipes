// Copyright 2026 ETF2L Contributors, davenonymous

#include "report.hpp"

#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;
using namespace gamedata_check;

namespace {

const std::string kGamedata = R"("Games"
{
	"tf"
	{
		"Offsets"
		{
			"same"    { "linux" "38" }
			"changed" { "linux" "0x27" }
			"missing" { "linux64" "1" }
		}
		"MemPatches"
		{
			"patch" { "signature" "Func"  "linux" { "offset" "48h" } }
		}
	}
}
)";

// A check of kGamedata in which every entry got the outcome given for it,
// in file order.
CheckResult result_with(const std::vector<Outcome::Status> &statuses, const std::vector<long> &values,
                        std::vector<std::string> orphans = {}) {
	GamedataFile file = GamedataFile::parse(kGamedata);
	std::vector<CheckedValue> checked;
	for (std::size_t i = 0; i < file.entries().size(); ++i) {
		const OffsetEntry &entry = file.entries()[i];
		checked.push_back(judge({&entry, *parse_platform(entry.platform), statuses[i], values[i], "why"}));
	}
	return CheckResult(std::move(file), std::move(orphans), std::move(checked));
}

using Status = Outcome::Status;

std::vector<std::string> formatted(const Report &report) {
	std::vector<std::string> lines;
	for (const auto &line : report.lines) {
		lines.push_back(format_line(line));
	}
	return lines;
}

void formats_lines_in_columns() {
	CHECK_EQ(format_line({ReportLine::Status::Ok, "linux", "tf", "CNetChan::SendNetMsg", "38"}),
	         std::string("ok       linux    tf       CNetChan::SendNetMsg: 38"));
	CHECK_EQ(format_line({ReportLine::Status::Differs, "linux64", "#default", "MemPatches/p", "148h -> 149h"}),
	         std::string("differs  linux64  #default MemPatches/p: 148h -> 149h"));
	CHECK_EQ(format_line({ReportLine::Status::Failed, "-", "left4dead2", "n", "d"}),
	         std::string("failed   -        left4dead2 n: d"));
}

void reports_orphans_first_then_every_value() {
	const auto result = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Failed},
	                                {38, 40, 0, 0}, {"gone"});
	const Report report = make_report(result, "x.txt", false);
	const std::vector<std::string> expected = {
	    "failed   -        -        gone: has a recipe but no offset in x.txt",
	    "ok       linux    tf       same: 38",
	    "differs  linux    tf       changed: 0x27 -> 0x28",
	    "skipped  linux64  tf       missing: why",
	    "failed   linux    tf       MemPatches/patch: why",
	};
	CHECK(formatted(report) == expected);
	CHECK(!report.text_to_write);
}

void exits_with_the_worst_status() {
	const auto all_ok = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Computed},
	                                {38, 39, 0, 0x48});
	CHECK_EQ(make_report(all_ok, "x.txt", false).exit_code(), kExitEqual);
	const auto differs = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Computed},
	                                 {38, 40, 0, 0x48});
	CHECK_EQ(make_report(differs, "x.txt", false).exit_code(), kExitDiffers);
	CHECK_EQ(make_report(differs, "x.txt", true).exit_code(), kExitEqual);
	const auto failed = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Failed},
	                                {38, 40, 0, 0});
	CHECK_EQ(make_report(failed, "x.txt", false).exit_code(), kExitFailed);
	CHECK_EQ(make_report(all_ok, "x.txt", false).lines.size(), 4u);
	const auto orphan = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Computed},
	                                {38, 39, 0, 0x48}, {"gone"});
	CHECK_EQ(make_report(orphan, "x.txt", false).exit_code(), kExitFailed);
}

void writes_the_changed_values() {
	const auto result = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Computed},
	                                {38, 40, 0, 0x4a});
	const Report report = make_report(result, "x.txt", true);
	CHECK_EQ(format_line(report.lines[1]), std::string("written  linux    tf       changed: 0x27 -> 0x28"));
	CHECK_EQ(format_line(report.lines[3]), std::string("written  linux    tf       MemPatches/patch: 48h -> 4ah"));
	CHECK(report.text_to_write && report.text_to_write->find("\"changed\" { \"linux\" \"0x28\" }") != std::string::npos);
	const auto unchanged = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Computed},
	                                   {38, 39, 0, 0x48});
	CHECK(!make_report(unchanged, "x.txt", true).text_to_write);
}

void a_failed_write_fails_the_written_values() {
	const auto result = result_with({Status::Computed, Status::Computed, Status::MissingBinary, Status::Computed},
	                                {38, 40, 0, 0x48});
	const Report report = with_write_failure(make_report(result, "x.txt", true), "cannot write x.txt: Read-only");
	CHECK_EQ(format_line(report.lines[0]), std::string("ok       linux    tf       same: 38"));
	CHECK_EQ(format_line(report.lines[1]),
	         std::string("failed   linux    tf       changed: 0x27 -> 0x28, not written: cannot write x.txt: Read-only"));
	CHECK(!report.text_to_write);
	CHECK_EQ(report.exit_code(), kExitFailed);
}

void a_key_of_every_platform_differs_but_is_never_written() {
	GamedataFile file = GamedataFile::parse(R"("Games" { "tf" { "Keys" { "Info::m_flDamage" "48" } } })");
	std::vector<CheckedValue> checked = {judge({&file.entries()[0], Platform::Linux, Status::Computed, 52, {}})};
	const CheckResult result(std::move(file), {}, std::move(checked));
	const Report report = make_report(result, "x.txt", true);
	CHECK_EQ(format_line(report.lines[0]),
	         std::string("differs  linux    tf       Keys/Info::m_flDamage: 48 -> 52 (a key of every platform, never "
	                     "written)"));
	CHECK(!report.text_to_write);
	CHECK_EQ(report.exit_code(), kExitDiffers);
}

} // namespace

int main() {
	RUN_TEST(formats_lines_in_columns);
	RUN_TEST(reports_orphans_first_then_every_value);
	RUN_TEST(exits_with_the_worst_status);
	RUN_TEST(writes_the_changed_values);
	RUN_TEST(a_failed_write_fails_the_written_values);
	RUN_TEST(a_key_of_every_platform_differs_but_is_never_written);
	return gdr_test::exit_code();
}
